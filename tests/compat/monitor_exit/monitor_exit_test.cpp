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

    int run(const char* name, std::int32_t key, const char* type = "ExitGate") {
        const metadata::Method* method = nullptr;
        check(metadata::resolve_method(image_, type, name, "i32(i32)", method) == 0, name);
        const auto plan = typed::compile(image_, *method);
        return typed::execute(plan, &key, 1, 100000, 64, &state_);
    }

    void refused(const char* name, int key, const char* reason) {
        try {
            (void)run(name, key);
        } catch (const novaclr::ir::Error& error) {
            if (error.status == 5 && error.reason && std::string(error.reason) == reason) {
                return;
            }
            throw;
        }
        throw std::runtime_error(std::string(name) + " expected status 5");
    }

    void probe(const char* label) {
        const int owner = run("Owner", 0);
        const int collected = run("Collect", 0);
        const int attempt = run("Attempt", 0);
        const int wrong = run("WrongExit", 0);
        std::printf("%s %d %d %d %d\n", label, owner, collected, attempt, wrong);
    }

    void observe(int kind, int depth, int release, bool drop_live) {
        // Only one thread at a time executes a plan or modifies state_.
        // The worker has left all managed frames before reporting ready.
        std::promise<void> ready;
        std::promise<void> resume;
        auto pending = ready.get_future();
        auto allowed = resume.get_future();
        std::exception_ptr failure;
        std::thread worker([&] {
            try {
                const int initial = run("Begin", kind);
                const int held = run("Take", depth);
                const int left = run("Release", release);
                const int identity = run("Owner", 0);
                const int attempt = run("Attempt", 0);
                std::printf("take %d %d %d %d %d\n", initial, held, left, identity, attempt);
                if (drop_live) run("Drop", 0);
                ready.set_value();
                check(allowed.wait_for(20s) == std::future_status::ready, "resume timeout");
                allowed.get();
                const int resumed = run("Owner", 0);
                const int after = run("Attempt", 0);
                const int drained = kind == 2 && drop_live ? run("Drain", 5) : -1;
                std::printf("resume %d %d %d\n", resumed, after, drained);
            } catch (...) {
                failure = std::current_exception();
                try {
                    ready.set_exception(failure);
                } catch (const std::future_error&) {
                    // If the worker had signaled ready, observe failure after join.
                }
            }
        });
        try {
            check(pending.wait_for(20s) == std::future_status::ready, "handoff timeout");
            pending.get();
            probe("live");
        } catch (...) {
            resume.set_exception(std::current_exception());
            worker.join();
            throw;
        }
        resume.set_value();
        worker.join();
        if (failure) std::rethrow_exception(failure);
        probe("ended");
        std::thread other([&] {
            try {
                probe("next");
            } catch (...) {
                failure = std::current_exception();
            }
        });
        other.join();
        if (failure) std::rethrow_exception(failure);
        // These calls are NovaCLR boundary checks, not .NET observations.
        if (depth > release && !drop_live) {
            refused("Block", 0, "contended monitor requires a scheduler");
            refused("Block", 1, "contended monitor requires a scheduler");
            check(run("Attempt", 0) == 0, "refusal changed abandoned owner");
        }
        run("Drop", 0);
        probe("forgot");
        run("Drop", 0);
        probe("cleared");
    }

    void compare() {
        refused("Untyped", 0, "unsupported thread static reference");
        observe(0, 0, 0, false);
        observe(0, 1, 0, false);
        observe(0, 3, 0, false);
        observe(0, 3, 2, false);
        observe(0, 3, 3, false);
        observe(0, 3, 0, true);
        observe(1, 2, 1, false);
        observe(2, 3, 1, false);
        observe(2, 3, 1, true);
        observe(3, 3, 1, true);
        observe(4, 3, 2, true);
    }

private:
    const metadata::Image image_;
    typed::StaticState state_;
};

}  // namespace

int main(int argc, char** argv) {
    try {
        check(argc == 2, "expected ExitProbe.dll");
        const auto bytes = load(argv[1]);
        Gates(bytes).compare();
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
