#include "host/context.h"
#include "metadata/image.h"
#include "threading/identity.h"
#include "vm/typed/plan.h"

#include <novaclr.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <exception>
#include <fstream>
#include <future>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

namespace {

namespace typed = novaclr::vm::typed;
namespace metadata = novaclr::metadata;
using novaclr::threading::require_thread_id;
using Bytes = std::vector<std::uint8_t>;
using namespace std::chrono_literals;

void check(bool ok, const char* operation) {
    if (!ok) {
        throw std::runtime_error(operation);
    }
}

std::string diagnostic() {
    char message[1024]{};
    std::uint32_t length = 0;
    check(novaclr_diagnostic(message, sizeof(message), &length) == 0 && length &&
          length <= sizeof(message), "invalid diagnostic");
    return message;
}

void success(std::int32_t status, const char* label) {
    if (status) {
        throw std::runtime_error(std::string(label) + " status=" + std::to_string(status) + " " + diagnostic());
    }
}

Bytes read_file(const char* path) {
    std::ifstream file(path, std::ios::binary | std::ios::ate);
    const auto count = static_cast<std::streamoff>(file.tellg());
    check(count > 0 && count <= 64 * 1024 * 1024, "probe file size");
    Bytes result(static_cast<std::size_t>(count));
    file.seekg(0);
    check(static_cast<bool>(file.read(reinterpret_cast<char*>(result.data()), count)), "probe file read");
    return result;
}

// Deliberately share only the image's retained state. Each execution has a
// freshly verified entry plan. The handshakes below grant exclusive access.
class Witness {
public:
    explicit Witness(const Bytes& bytes) : image_(metadata::parse_image(bytes.data(), bytes.size())) {}

    typed::Plan compile(const char* name) const {
        const metadata::Method* method = nullptr;
        check(metadata::resolve_method(image_, "ThreadProbe", name, "i32(i32)", method) == 0, name);
        return typed::compile(image_, *method);
    }

    int run(const char* name, std::int32_t input) {
        const auto plan = compile(name);
        return typed::execute(plan, &input, 1, 100000, 64, &state_);
    }

    // Recheck the exact field and MethodDef declarations. All changes here
    // are to private plans. No invalid plan is ever executed.
    void validate() const {
        const typed::Module module(image_);
        auto fields = compile("Mark");
        auto& entry = fields.methods.at(fields.entry);
        const auto load = std::find_if(entry.code.begin(), entry.code.end(),
            [](const auto& instruction) { return instruction.op == 0x7e; });
        check(load != entry.code.end(), "expected ldsfld");
        auto& field = fields.fields.at(load->operand);
        const auto reject = [&](const typed::Plan& plan, const typed::Function& fn, int status) {
            try {
                typed::verify(module, plan, fn);
            } catch (const novaclr::ir::Error& error) {
                if (error.status == status && error.token == fn.method->token) {
                    return;
                }
                throw;
            }
            throw std::runtime_error("invalid thread plan accepted");
        };
        typed::verify(module, fields, entry);
        fields.reference_statics = false;
        reject(fields, entry, 5);
        fields.reference_statics = true;
        field.read_only = true;
        reject(fields, entry, 3);
        field.read_only = false;
        field.storage_element = 8;
        reject(fields, entry, 3);
        field.storage_element = 0;
        load->op = 0x7f;
        reject(fields, entry, 5);
        load->op = 0x7e;
        load->is_volatile = true;
        reject(fields, entry, 5);
        load->is_volatile = false;
        typed::verify(module, fields, entry);

        auto calls = compile("Recurse");
        const auto body = std::find_if(calls.methods.begin(), calls.methods.end(),
            [](const auto& member) { return member.second.method->name == "Forward"; });
        check(body != calls.methods.end(), "expected Forward method");
        auto& fn = body->second;
        const auto original = fn.signature;
        typed::verify(module, calls, fn);
        fn.signature.parameters.at(0) = {typed::Kind::Object};
        reject(calls, fn, 3);
        fn.signature = original;
        fn.signature.result = {typed::Kind::Object};
        reject(calls, fn, 3);
        fn.signature = original;
        typed::verify(module, calls, fn);
    }

    void observe(const char* label, int role) {
        const auto identity = require_thread_id();
        const int visits = run("Visit", role);
        std::array<int, 5> values{};
        for (int i = 0; i < 5; ++i) {
            values[i] = run("Query", i);
        }
        const int monitor = run("Synchronized", role);
        const int distinct = run("Independent", 0);
        check(identity == require_thread_id(), "thread changed in nested execution");
        std::printf("%s %d %d %d %d %d %d %d %d\n", label, visits, values[0], values[1], values[2],
                    values[3], values[4], monitor, distinct);
    }

    std::size_t slot_count(std::uint32_t owner) const {
        return static_cast<std::size_t>(std::count_if(state_.closed_keys.begin(), state_.closed_keys.end(),
            [owner](const auto& item) { return !item.first.empty() && (item.first.back() >> 32) == owner; }));
    }

    void transfer(bool no_slot) {
        const auto host_id = require_thread_id();
        std::uint32_t worker_id = 0;
        std::promise<void> ready;
        auto published = ready.get_future();
        std::promise<void> resume;
        auto allowed = resume.get_future();
        std::exception_ptr error;
        std::thread worker([&] {
            try {
                worker_id = require_thread_id();
                if (no_slot) {
                    std::printf("publish %d\n", run("Publish", 1));
                } else {
                    observe("worker", 1);
                }
                ready.set_value();
                check(allowed.wait_for(15s) == std::future_status::ready, "resume timeout");
                allowed.get();
                if (!no_slot) observe("resumed", 2);
            } catch (...) {
                error = std::current_exception();
                try {
                    ready.set_exception(error);
                } catch (const std::future_error&) {
                    // The first observation was already published.
                }
            }
        });
        try {
            check(published.wait_for(15s) == std::future_status::ready, "ready timeout");
            published.get();
            check(worker_id && worker_id != host_id, "shared thread ID");
            check(slot_count(worker_id) == (no_slot ? 0u : 2u), "wrong count of live thread slots");
            if (no_slot) {
                std::printf("alive %d\n", run("Publish", 0));
            } else {
                observe("waiting", 2);
            }
        } catch (...) {
            resume.set_exception(std::current_exception());
            worker.join();
            throw;
        }
        resume.set_value();
        worker.join();
        if (error) {
            std::rethrow_exception(error);
        }
        if (no_slot) {
            const int ended = run("Publish", 0);
            std::printf("ended %d %d\n", ended, run("Publish", -1));
            return;
        }
        observe("retired", 2);
        check(slot_count(worker_id) == 0 && slot_count(host_id) == 2, "thread slot retirement failed");
        const auto finite = run("RetiredJoin", 1);
        const auto infinite = run("RetiredJoin", -1);
        std::printf("joined %d %d\n", finite, infinite);
    }

private:
    const metadata::Image image_;
    typed::StaticState state_;
};

struct ActiveCall {
    const Bytes& bytes;
    std::uint64_t context;
    std::uint64_t image;
    std::uint64_t method;
    std::uint32_t owner;
    bool visited = false;
    bool accepted = false;

    void reject_nested() const {
        std::uint64_t out = UINT64_MAX;
        std::int32_t value = -77;
        const std::int32_t key = 2;
        check(novaclr_create(NOVACLR_ABI_V1, &out) == 8 && out == UINT64_MAX, "nested create");
        check(novaclr_load(context, bytes.data(), static_cast<std::uint32_t>(bytes.size()), &out) == 8 &&
              out == UINT64_MAX, "nested load");
        check(novaclr_resolve(context, image, "ThreadProbe", "Recurse", "i32(i32)", &out) == 8 &&
              out == UINT64_MAX, "nested resolve");
        check(novaclr_invoke_i32(context, method, &key, 1, &value) == 8 && value == -77,
              "nested invoke");
        check(novaclr_invoke_i32_batch(context, method, &key, 1, 1, &value) == 8 && value == -77,
              "nested batch");
        check(novaclr_destroy(context) == 8, "nested destruction");
    }

    void check_boundary() {
        visited = true;
        check(require_thread_id() == owner, "entry owner changed");
        reject_nested();
        const auto before = diagnostic();
        check(!before.empty(), "missing nested diagnostic");
        std::exception_ptr error;
        std::thread foreign([&] {
            try {
                check(require_thread_id() != owner && diagnostic().empty(), "foreign identity or TLS");
                reject_nested();
                check(!diagnostic().empty() && diagnostic() != before, "missing foreign diagnostic");
            } catch (...) {
                error = std::current_exception();
            }
        });
        foreign.join();
        if (error) {
            std::rethrow_exception(error);
        }
        check(diagnostic() == before && require_thread_id() == owner, "foreign diagnostic or ID leaked");
        accepted = true;
    }
};

#ifdef NOVACLR_PRIORITY_TRACE
thread_local ActiveCall* active = nullptr;
#endif

class Context {
public:
    Context() { success(novaclr_create(NOVACLR_ABI_V1, &handle), "create"); }
    Context(const Context&) = delete;
    Context& operator=(const Context&) = delete;
    ~Context() {
        if (handle) {
            (void)novaclr_destroy(handle);
        }
    }

    std::uint64_t handle = 0;
};

void check_host(const Bytes& bytes) {
    Context owner;
    const auto context = owner.handle;
    std::uint64_t image = 0;
    success(novaclr_load(context, bytes.data(), static_cast<std::uint32_t>(bytes.size()), &image), "load");
    const auto resolve = [&](const char* name) {
        std::uint64_t method = 0;
        success(novaclr_resolve(context, image, "ThreadProbe", name, "i32(i32)", &method), name);
        return method;
    };
    const auto method = resolve("Recurse");
    ActiveCall call{bytes, context, image, method, require_thread_id()};
    std::int32_t result = -91;
    const std::int32_t depth = 3;
    const std::int32_t query = 0;
    success(novaclr_invoke_i32(context, resolve("Mark"), &query, 1, &result), "initial state");
    check(result == 0, "new context inherited a thread reference");
#ifdef NOVACLR_PRIORITY_TRACE
    active = &call;
#else
    // The plain build also checks the same owner gate without an IL callback.
    {
        novaclr::host::ExecutionScope scope(context);
        success(scope.status(), "enter");
        call.check_boundary();
    }
#endif
    const auto status = novaclr_invoke_i32(context, method, &depth, 1, &result);
#ifdef NOVACLR_PRIORITY_TRACE
    active = nullptr;
#endif
    success(status, "Recurse");
    check(call.visited && call.accepted && result == 59, "failed nested callback or recovery");

    for (const auto* name : {"Blocking", "Address", "OtherArgument"}) {
        result = -91;
        check(novaclr_invoke_i32(context, resolve(name), &depth, 1, &result) == 5 &&
              result == -91 && !diagnostic().empty(), name);
        success(novaclr_invoke_i32(context, method, &depth, 1, &result), "recovery");
        check(result == 59, "identity lost after rejection");
    }
    const std::int32_t inputs[]{1, 2, 3};
    std::int32_t outputs[]{-9, -8, -7};
    check(novaclr_invoke_i32_batch(context, resolve("Fault"), inputs, 1, 3, outputs) == 6 &&
          outputs[0] == -9 && outputs[1] == -8 && outputs[2] == -7, "batch must not publish");
    success(novaclr_invoke_i32(context, resolve("Mark"), &query, 1, &result), "batch recovery");
    check(result == 59, "earlier writes missing or later writes executed");
    success(novaclr_destroy(context), "destroy");
    owner.handle = 0;
}

}  // namespace

#ifdef NOVACLR_PRIORITY_TRACE
extern "C" void priority_trace(const char*, const char*, std::uint32_t, std::uint32_t,
                               std::uint32_t, std::uint32_t) {
    if (active && !active->visited) {
        try {
            active->check_boundary();
        } catch (const std::exception& failure) {
            std::fprintf(stderr, "reentry: %s\n", failure.what());
        } catch (...) {
            std::fprintf(stderr, "reentry: nonstandard exception\n");
        }
    }
}
#endif

int main(int argc, char** argv) {
    try {
        check(argc == 2, "expected Probe.dll");
        const auto bytes = read_file(argv[1]);
        check_host(bytes);
        std::exception_ptr error;
        std::thread other([&] {
            try {
                check_host(bytes);
            } catch (...) {
                error = std::current_exception();
            }
        });
        other.join();
        if (error) {
            std::rethrow_exception(error);
        }
        check_host(bytes);
        Witness trace(bytes);
        trace.validate();
        trace.transfer(true);
        trace.observe("host", 0);
        for (int i = 0; i < 4; ++i) {
            trace.transfer(false);
        }
        std::printf("clear %d\n", trace.run("Clear", 0));
        return 0;
    } catch (const novaclr::ir::Error& error) {
        std::fprintf(stderr, "typed status=%d 0x%08X IL_%04X: %s\n", error.status, error.token,
                     error.il_offset, error.reason);
    } catch (const std::exception& error) {
        std::fprintf(stderr, "%s\n", error.what());
    } catch (...) {
        std::fprintf(stderr, "unexpected error\n");
    }
    return 1;
}
