#include "metadata/image.h"
#include "threading/coordinator.h"
#include "threading/identity.h"
#include "threading/task.h"
#include "vm/typed/plan.h"

#include <novaclr.h>

#include <array>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <fstream>
#include <future>
#include <set>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

namespace {

using namespace novaclr::threading;
namespace typed = novaclr::vm::typed;
namespace metadata = novaclr::metadata;

void check(bool condition, const char* label) {
    if (!condition) {
        throw std::runtime_error(label);
    }
}

void success(std::int32_t status, const char* label) {
    if (status != 0) {
        char message[1024]{};
        std::uint32_t size = 0;
        (void)novaclr_diagnostic(message, sizeof(message), &size);
        throw std::runtime_error(std::string(label) + " status=" + std::to_string(status) + " " + message);
    }
}

// Exercise the allocator with its last two values without changing global state.
void exercise_identities() {
    std::atomic<std::uint32_t> issued{INT32_MAX - 2};
    check(identity_detail::reserve(issued) == INT32_MAX - 1, "penultimate identity");
    check(identity_detail::reserve(issued) == INT32_MAX, "last identity");
    check(!identity_detail::reserve(issued) && !identity_detail::reserve(issued) &&
          issued.load() == INT32_MAX, "exhausted identity recycled");

    std::set<std::uint32_t> retired;
    for (int round = 0; round < 4; ++round) {
        std::array<std::uint32_t, 8> ids{};
        std::promise<void> start;
        const auto ready = start.get_future().share();
        std::vector<std::thread> workers;
        for (auto& id : ids) {
            workers.emplace_back([&id, ready] {
                ready.wait();
                const auto first = managed_thread_id();
                id = managed_thread_id() == first ? first : 0;
            });
        }
        start.set_value();
        for (auto& worker : workers) {
            worker.join();
        }
        for (const auto id : ids) {
            check(id && id <= INT32_MAX && retired.insert(id).second, "duplicate or unstable identity");
        }
    }
    check(retired.count(require_thread_id()) == 0, "retired identity reused by owner");
}

void exercise_attachment() {
    using namespace std::chrono_literals;
    const auto owner = require_thread_id();
    Coordinator group;
    Ticket first = 0;
    check(group.attach(first) == Status::Ok && group.enter(first, Access::Write) == Status::Ok,
          "attach owner");
    check(group.yield(first, {17}) == Status::Ok, "publish roots");
    check(group.collect(1s, [&](const Roots& roots) {
        return roots == Roots{17} && require_thread_id() == owner &&
               group.resume(first) == Status::Conflict &&
               group.collect(0ms, [](const Roots&) { return true; }) == Status::Invalid;
    }) == Status::Ok, "recursive collection or resume during collection");
    check(group.resume(first) == Status::Ok && group.leave(first) == Status::Ok &&
          group.detach(first) == Status::Ok, "resume owner");
    Ticket second = 0;
    check(group.attach(second) == Status::Ok && first != second &&
          group.enter(first, Access::Read) == Status::Invalid && require_thread_id() == owner,
          "ticket and thread lifetimes confused");
    bool rejected = false;
    auto control = ExecutionContext::suppress_flow();
    std::thread foreign([&] {
        const auto other = ExecutionContext::suppress_flow();
        try {
            control.undo();
        } catch (const std::logic_error&) {
            rejected = ExecutionContext::is_flow_suppressed() && require_thread_id() != owner &&
                       group.enter(second, Access::Read) == Status::Invalid;
        }
    });
    foreign.join();
    check(rejected && ExecutionContext::is_flow_suppressed(), "foreign thread acquired ownership");
    control.undo();
    check(group.detach(second) == Status::Ok && group.close() == Status::Ok, "drain owner");
}

std::vector<std::uint8_t> load_bytes(const char* path) {
    std::ifstream file(path, std::ios::binary | std::ios::ate);
    const auto size = static_cast<std::streamoff>(file.tellg());
    check(size > 0 && size <= 64 * 1024 * 1024, "probe file size");
    std::vector<std::uint8_t> bytes(static_cast<std::size_t>(size));
    file.seekg(0);
    check(static_cast<bool>(file.read(reinterpret_cast<char*>(bytes.data()), size)), "probe file read");
    return bytes;
}

struct Context {
    std::uint64_t handle = 0;

    Context() {
        success(novaclr_create(NOVACLR_ABI_V1, &handle), "create");
    }

    Context(const Context&) = delete;
    Context& operator=(const Context&) = delete;

    ~Context() {
        if (handle) {
            (void)novaclr_destroy(handle);
        }
    }

    void close() {
        success(novaclr_destroy(handle), "destroy");
        handle = 0;
    }
};

void reject_foreign_invocation(std::uint64_t context, std::uint64_t method) {
    bool rejected = false;
    std::thread foreign([&] {
        const std::int32_t arg = 1;
        std::int32_t result = -97;
        rejected = novaclr_invoke_i32(context, method, &arg, 1, &result) == 8 && result == -97 &&
                   novaclr_invoke_i32_batch(context, method, &arg, 1, 1, &result) == 8 &&
                   result == -97 && novaclr_destroy(context) == 8;
    });
    foreign.join();
    check(rejected, "foreign ABI access or result overwrite");
}

typed::Plan compile_witness(const metadata::Image& image) {
    const metadata::Method* method = nullptr;
    check(metadata::resolve_method(image, "ThreadWitness", "Add", "i32(i32)", method) == 0,
          "missing thread-static witness");
    return typed::compile(image, *method);
}

// The main thread runs before submission and after join. Only one worker
// handles the queue. Keep a single image for the thread-static witness, but
// open an independent, owner-bound ABI context for every ordinary static.
class Observations {
public:
    explicit Observations(const char* path)
        : bytes_(load_bytes(path)), image_(metadata::parse_image(bytes_.data(), bytes_.size())),
          witness_(compile_witness(image_)) {}

    void observe(const char* label) {
        Context context;
        std::uint64_t image = 0;
        success(novaclr_load(context.handle, bytes_.data(), static_cast<std::uint32_t>(bytes_.size()),
                             &image), "load");
        const auto resolve = [&](const char* name) {
            std::uint64_t method = 0;
            success(novaclr_resolve(context.handle, image, "IdentityProbe", name, "i32(i32)", &method), name);
            return method;
        };
        const auto visit = resolve("Visit");
        const auto add = resolve("Add");
        if (!checked_foreign_) {
            reject_foreign_invocation(context.handle, visit);
            checked_foreign_ = true;
        }

        const std::int32_t depth = 0;
        std::int32_t id = 0;
        success(novaclr_invoke_i32(context.handle, visit, &depth, 1, &id), "Visit");
        check(id > 0 && static_cast<std::uint32_t>(id) == require_thread_id(), "VM and scheduler IDs differ");
        const std::int32_t depths[] = {2, 5};
        std::int32_t nested[2]{};
        success(novaclr_invoke_i32_batch(context.handle, visit, depths, 1, 2, nested), "Visit batch");
        check(nested[0] == id && nested[1] == id, "identity changed on reentry");
        const std::int32_t steps[] = {2, 3};
        std::int32_t counts[2]{};
        success(novaclr_invoke_i32_batch(context.handle, add, steps, 1, 2, counts), "Add batch");
        context.close();
        const std::int32_t step = 1;
        const auto visits = typed::execute(witness_, &step, 1, 100000, 64, &state_);
        std::printf("%s %d %d %d %d %d\n", label, static_cast<std::uint32_t>(id) == main_,
                    visits, logical.get(), counts[0], counts[1]);
    }

    void nested(const ExecutionContext& saved, const char* label) {
        struct Unwind {};
        try {
            saved.run([&] {
                observe(label);
                logical.set(-99);
                throw Unwind{};
            });
        } catch (const Unwind&) {
            return;
        }
        throw std::runtime_error("nested exception did not propagate");
    }

    AsyncLocal<int> logical;

private:
    const std::uint32_t main_ = require_thread_id();
    const std::vector<std::uint8_t> bytes_;
    const metadata::Image image_;
    const typed::Plan witness_;
    typed::StaticState state_;
    bool checked_foreign_ = false;
};

void compare(const char* path) {
    Observations trace(path);
    TaskExecutor worker(1, 3);
    trace.logical.set(17);
    const auto saved = ExecutionContext::capture().value();
    trace.logical.set(41);
    trace.observe("main");
    trace.nested(saved, "main-nested");
    trace.observe("main-return");

    const auto first = worker.submit([&](const CancellationToken&) {
        bool refused = false;
        try {
            worker.join();
        } catch (const std::logic_error&) {
            refused = true;
        }
        check(refused, "worker joined its own pool");
        trace.observe("worker");
        trace.nested(saved, "worker-nested");
        trace.observe("worker-return");
        trace.logical.set(91);
        return 0;
    });
    const auto suppressed = [&] {
        const auto control = ExecutionContext::suppress_flow();
        return worker.submit([&](const CancellationToken&) {
            trace.observe("worker-suppressed");
            return 0;
        });
    }();
    trace.logical.set(72);
    const auto last = worker.submit([&](const CancellationToken&) {
        trace.observe("worker-again");
        return 0;
    });
    worker.join();
    (void)first.get();
    (void)suppressed.get();
    (void)last.get();
    trace.observe("main-again");
}

}  // namespace

int main(int argc, char** argv) {
    try {
        check(argc == 2, "usage: thread_identity_test Probe.dll");
        exercise_identities();
        exercise_attachment();
        compare(argv[1]);
        return 0;
    } catch (const novaclr::ir::Error& error) {
        std::fprintf(stderr, "thread witness status=%d %s\n", error.status, error.reason);
        return 1;
    } catch (const novaclr::metadata::ParseError& error) {
        std::fprintf(stderr, "probe status=%d %s\n", error.status, error.reason);
        return 1;
    } catch (const std::exception& error) {
        std::fprintf(stderr, "%s\n", error.what());
        return 1;
    }
}
