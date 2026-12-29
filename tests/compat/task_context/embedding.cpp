#include "threading/coordinator.h"
#include "threading/identity.h"
#include "threading/task.h"

#include <novaclr.h>

#include <array>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <fstream>
#include <future>
#include <memory>
#include <stdexcept>
#include <string>
#include <vector>

namespace {

using namespace novaclr::threading;
using Row = std::array<std::int32_t, 5>;
using Results = std::vector<Row>;
constexpr Row inputs{0, 1, -1, INT32_MIN, INT32_MAX};

void check(bool ok, const char* reason) {
    if (!ok) {
        throw std::runtime_error(reason);
    }
}

void success(std::int32_t status, const char* operation) {
    if (status != 0) {
        char message[1024]{};
        std::uint32_t needed = 0;
        (void)novaclr_diagnostic(message, sizeof(message), &needed);
        throw std::runtime_error(std::string(operation) + " status=" + std::to_string(status) + " " + message);
    }
}

std::vector<std::uint8_t> read_file(const char* path) {
    std::ifstream input(path, std::ios::binary | std::ios::ate);
    const auto length = static_cast<std::streamoff>(input.tellg());
    check(length > 0 && length <= 64 * 1024 * 1024, "assembly size");
    std::vector<std::uint8_t> bytes(static_cast<std::size_t>(length));
    input.seekg(0);
    check(static_cast<bool>(input.read(reinterpret_cast<char*>(bytes.data()), length)), "assembly read");
    return bytes;
}

// ABI v1 permits one active context. Each owner drains and closes before
// the next one enters. The mailbox carries only scalar results.
class Context {
public:
    Context() {
        success(novaclr_create(NOVACLR_ABI_V1, &handle_), "create");
    }
    Context(const Context&) = delete;
    Context& operator=(const Context&) = delete;
    ~Context() {
        if (handle_) (void)novaclr_destroy(handle_);
    }

    void load(const std::vector<std::uint8_t>& bytes) {
        success(novaclr_load(handle_, bytes.data(), static_cast<std::uint32_t>(bytes.size()), &image_), "load");
        thread_ = resolve("Boundary", "ThreadId");
        check_identity();
    }

    void close() {
        success(novaclr_destroy(handle_), "destroy");
        handle_ = 0;
    }

    bool rejects_foreign_access() const {
        const std::int32_t depth = 2;
        std::int32_t value = -77;
        std::uint64_t duplicate = UINT64_MAX;
        return novaclr_create(NOVACLR_ABI_V1, &duplicate) == 8 && duplicate == UINT64_MAX &&
               novaclr_invoke_i32(handle_, thread_, &depth, 1, &value) == 8 && value == -77 &&
               novaclr_invoke_i32_batch(handle_, thread_, &depth, 1, 1, &value) == 8 && value == -77 &&
               novaclr_destroy(handle_) == 8;
    }

    void reject_retired_method(const Context& previous) const {
        const std::int32_t depth = 2;
        std::int32_t value = -77;
        check(novaclr_invoke_i32(handle_, previous.thread_, &depth, 1, &value) == 2 && value == -77,
              "retired method accessed a replacement context");
    }

    Results run(const std::vector<std::string>& names) const {
        check_identity();
        const Row sentinels{91, 92, 93, 94, 95};
        Row failed = sentinels;
        const auto fault = resolve("Boundary", "Fault");
        check(novaclr_invoke_i32_batch(handle_, fault, inputs.data(), 1,
              static_cast<std::uint32_t>(inputs.size()), failed.data()) == 6 && failed == sentinels,
              "partial batch publication");
        for (const auto* negative : {"ThreadLocalSpill", "WideLocalSpill"}) {
            const auto method = resolve("Boundary", negative);
            check(novaclr_invoke_i32(handle_, method, inputs.data(), 1, failed.data()) == 5 &&
                  failed == sentinels, "unsupported spill accepted");
        }
        Results result;
        for (const auto& name : names) {
            const auto method = resolve("ContextCases", name.c_str());
            Row row{};
            success(novaclr_invoke_i32_batch(handle_, method, inputs.data(), 1,
                    static_cast<std::uint32_t>(inputs.size()), row.data()), name.c_str());
            result.push_back(row);
        }
        check_identity();
        return result;
    }

private:
    std::uint64_t resolve(const char* type, const char* name) const {
        std::uint64_t method = 0;
        success(novaclr_resolve(handle_, image_, type, name, "i32(i32)", &method), name);
        return method;
    }
    void check_identity() const {
        const std::int32_t depth = 3;
        std::int32_t value = 0;
        success(novaclr_invoke_i32(handle_, thread_, &depth, 1, &value), "ThreadId");
        check(value > 0 && static_cast<std::uint32_t>(value) == require_thread_id(), "managed/native thread id");
    }
    std::uint64_t handle_ = 0;
    std::uint64_t image_ = 0;
    std::uint64_t thread_ = 0;
};

Results invoke_on_owner(const Context& context, Coordinator& coordinator,
                        const std::vector<std::string>& names) {
    ScopedAttachment attachment(coordinator);
    check(attachment.status() == Status::Ok &&
          coordinator.enter(attachment.ticket(), Access::Write) == Status::Ok, "acquire execution rights");
    auto result = context.run(names);
    check(coordinator.leave(attachment.ticket()) == Status::Ok, "release execution rights");
    return result;
}

Results exercise(const std::vector<std::uint8_t>& bytes, const std::vector<std::string>& names) {
    Context owner;
    owner.load(bytes);
    const auto thread = require_thread_id();
    auto target = std::make_shared<SynchronizationContext>();
    SynchronizationContext::set_current(target);
    AsyncLocal<int> logical;
    logical.set(11);
    std::promise<bool> inspected;
    auto rejected = inspected.get_future();
    TaskExecutor executor(1, 2);
    // The release promise is destroyed before the executor, so a failed
    // registration cannot leave join waiting forever on an unopened gate.
    std::promise<void> release;
    logical.set(23);
    const auto batch = executor.submit([&, ready = release.get_future().share()](const CancellationToken&) {
        inspected.set_value(owner.rejects_foreign_access());
        ready.get();
        check(require_thread_id() != thread && !SynchronizationContext::current() &&
              logical.get() == 23, "invalid worker capture");
        logical.set(47);
        Context worker;
        worker.load(bytes);
        worker.reject_retired_method(owner);
        Coordinator group;
        auto result = invoke_on_owner(worker, group, names);
        check(group.close() == Status::Ok, "worker did not detach");
        worker.close();
        return result;
    });
    logical.set(59);
    int callbacks = 0;
    const auto resumed = batch.continue_on_current([&](const Task<Results>& completed) {
        check(require_thread_id() == thread && SynchronizationContext::current() == target &&
              logical.get() == 59, "continuation entered with wrong owner or logical context");
        ++callbacks;
        logical.set(71);
        const auto rows = completed.get();
        Context next;
        next.load(bytes);
        next.reject_retired_method(owner);
        Coordinator owner_group;
        const auto caller = invoke_on_owner(next, owner_group, names);
        check(owner_group.close() == Status::Ok, "owner did not detach");
        next.close();
        check(rows == caller, "independent ABI owners disagree");
        return caller;
    }, true);
    CancellationTokenSource cancellation;
    cancellation.cancel();
    const auto canceled = executor.submit([](const CancellationToken&) -> int {
        throw std::logic_error("a pre-canceled job was executed");
    }, cancellation.token());
    logical.set(83);
    check(rejected.wait_for(std::chrono::seconds(30)) == std::future_status::ready && rejected.get(),
          "foreign invocation or duplicate context accepted");
    owner.close();
    release.set_value();
    executor.join();
    check(canceled.status() == TaskStatus::Canceled && resumed.status() == TaskStatus::Pending &&
          callbacks == 0, "owner callback ran before pumping");
    check(target->run_one(), "missing owner callback");
    const auto result = resumed.get();
    check(!target->run_one() && callbacks == 1 && logical.get() == 83 &&
          SynchronizationContext::current() == target, "duplicate callback or leaked context");
    logical.clear();
    SynchronizationContext::set_current({});
    return result;
}

}  // namespace

int main(int argc, char** argv) {
    try {
        check(argc > 2, "usage: task_context_test TaskContext.dll method ...");
        const std::vector<std::string> names(argv + 2, argv + argc);
        const auto result = exercise(read_file(argv[1]), names);
        for (std::size_t index = 0; index < result.size(); ++index) {
            std::printf("ContextCases\t%s", names[index].c_str());
            for (const auto value : result[index]) std::printf("\t%d", value);
            std::putchar('\n');
        }
        return 0;
    } catch (const std::exception& failure) {
        std::fprintf(stderr, "%s\n", failure.what());
        return 1;
    }
}
