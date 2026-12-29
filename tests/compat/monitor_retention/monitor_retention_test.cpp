#include "metadata/image.h"
#include "vm/typed/plan.h"

#include <novaclr.h>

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
using Bytes = std::vector<std::uint8_t>;
using namespace std::chrono_literals;

void check(bool ok, const char* message) {
    if (!ok) {
        throw std::runtime_error(message);
    }
}

Bytes load(const char* path) {
    std::ifstream stream(path, std::ios::binary | std::ios::ate);
    const auto count = static_cast<std::streamoff>(stream.tellg());
    check(count > 0 && count <= 64 * 1024 * 1024, "invalid probe length");
    Bytes result(static_cast<std::size_t>(count));
    stream.seekg(0);
    check(static_cast<bool>(stream.read(reinterpret_cast<char*>(result.data()), count)), "probe read");
    return result;
}

class Gates {
public:
    explicit Gates(const Bytes& bytes) : image_(metadata::parse_image(bytes.data(), bytes.size())) {}

    int run(const char* name, std::int32_t key, const char* type = "Gate") {
        const metadata::Method* method = nullptr;
        check(metadata::resolve_method(image_, type, name, "i32(i32)", method) == 0, name);
        const auto plan = typed::compile(image_, *method);
        return typed::execute(plan, &key, 1, 100000, 64, &state_);
    }

    void refused(const char* name, int key, int status) {
        try {
            (void)run(name, key);
        } catch (const novaclr::ir::Error& error) {
            if (error.status == status) {
                return;
            }
            throw;
        }
        throw std::runtime_error(std::string(name) + " expected status " + std::to_string(status));
    }

    void probe(const char* label, int key) {
        const int before = run("Held", key);
        const int acquired = run("Attempts", key);
        const int signals = run("Signals", key);
        const int released = run("Leave", key);
        const int after = run("Held", key);
        std::printf("%s %d %d %d %d %d\n", label, before, acquired, signals, released, after);
    }

    void lazy(const char* label) {
        const int success = run("Initialize", 0);
        const int failure = run("Initialize", 1);
        std::printf("%s %d %d %d\n", label, success, failure, run("Calls", 0));
    }

    void local(const char* label, const char* method) {
        const int acquire = run(method, 1, "LocalGate");
        const int held = run(method, 0, "LocalGate");
        const int leave = run(method, 2, "LocalGate");
        std::printf("%s %d %d %d\n", label, acquire, held, leave);
    }

    void compare() {
        const int initial = run("Held", 0);
        const int first = run("Acquire", 0);
        const int nested = run("Acquire", 0);
        std::printf("start %d %d %d\n", initial, first, nested);

        // Every access to state_ is ordered by a handshake or join. The two
        // owners are both alive, but only one has permission to execute.
        std::promise<void> ready;
        std::promise<void> resume;
        auto pending = ready.get_future();
        auto allowed = resume.get_future();
        std::exception_ptr failure;
        std::thread worker([&] {
            try {
                probe("worker-foreign", 0);
                refused("Initialize", 0, 5);
                check(run("Calls", 0) == 0, "factory ran before contention failure");
                std::printf("worker-acquire %d\n", run("Acquire", 1));
                ready.set_value();
                check(allowed.wait_for(20s) == std::future_status::ready, "resume timeout");
                allowed.get();
                probe("worker-own", 1);
                probe("worker-free", 0);
                std::printf("abandon %d\n", run("Acquire", 2));
            } catch (...) {
                failure = std::current_exception();
                try {
                    ready.set_exception(failure);
                } catch (const std::future_error&) {
                    // Errors after ready are delivered at join.
                }
            }
        });
        try {
            check(pending.wait_for(20s) == std::future_status::ready, "publication timeout");
            pending.get();
            probe("host-foreign", 1);
            lazy("nested-lazy");
            probe("host-nested", 0);
            probe("host-release", 0);
            // A scheduler would have to let this worker run before we could
            // enter. The single-owner VM must refuse without taking the lock.
            refused("Timed", 1, 5);
            refused("Acquire", 1, 5);
        } catch (...) {
            resume.set_exception(std::current_exception());
            worker.join();
            throw;
        }
        resume.set_value();
        worker.join();
        if (failure) {
            std::rethrow_exception(failure);
        }
        probe("host-free", 1);
        lazy("free-lazy");
        probe("host-ended", 2);
        refused("EnterThenThrow", 0, 6);
        probe("host-fault", 0);
        local("current", "ThreadObject");
        local("literal", "Literal");
    }

private:
    const metadata::Image image_;
    typed::StaticState state_;
};

class Owner {
public:
    Owner() { check(novaclr_create(NOVACLR_ABI_V1, &context_) == 0, "create"); }
    Owner(const Owner&) = delete;
    Owner& operator=(const Owner&) = delete;
    ~Owner() {
        if (context_) {
            (void)novaclr_destroy(context_);
        }
    }

    std::uint64_t image(const Bytes& bytes) const {
        std::uint64_t id = 0;
        check(novaclr_load(context_, bytes.data(), static_cast<std::uint32_t>(bytes.size()), &id) == 0,
              "ABI load");
        return id;
    }

    void call(std::uint64_t image_id, const char* name, std::int32_t expected,
              std::int32_t status = 0) const {
        std::uint64_t method = 0;
        check(novaclr_resolve(context_, image_id, "Gate", name, "i32(i32)", &method) == 0, name);
        const std::int32_t key = 0;
        std::int32_t value = -93;
        const auto actual = novaclr_invoke_i32(context_, method, &key, 1, &value);
        if (actual != status || value != expected) {
            throw std::runtime_error(std::string(name) + " returned status " + std::to_string(actual) +
                                     " and value " + std::to_string(value));
        }
    }

    void verify(const Bytes& bytes) {
        const auto first = image(bytes);
        const auto second = image(bytes);
        check(first && second && first != second, "distinct image handles");
        call(first, "Acquire", 1);
        call(first, "EnterThenThrow", -93, 6);
        call(second, "Held", 0);
        call(second, "Leave", 0);
        call(first, "Held", 1);
        call(first, "Leave", 1);
        call(first, "Held", 1);
        call(first, "Leave", 1);
        call(first, "Held", 0);
        check(novaclr_destroy(context_) == 0, "destroy");
        context_ = 0;
    }

private:
    std::uint64_t context_ = 0;
};

}  // namespace

int main(int argc, char** argv) {
    try {
        check(argc == 2, "expected MonitorProbe.dll");
        const auto bytes = load(argv[1]);
        Gates(bytes).compare();
        Owner().verify(bytes);
        return 0;
    } catch (const novaclr::ir::Error& error) {
        std::fprintf(stderr, "status=%d method=%08X IL_%04X %s\n", error.status, error.token,
                     error.il_offset, error.reason);
    } catch (const std::exception& error) {
        std::fprintf(stderr, "%s\n", error.what());
    } catch (...) {
        std::fprintf(stderr, "unexpected error\n");
    }
    return 1;
}
