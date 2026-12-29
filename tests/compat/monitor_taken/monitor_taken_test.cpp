#include "metadata/image.h"
#include "vm/typed/plan.h"

#include <novaclr.h>

#include <cstdint>
#include <cstdio>
#include <exception>
#include <fstream>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

namespace {

namespace typed = novaclr::vm::typed;
namespace metadata = novaclr::metadata;
using Bytes = std::vector<std::uint8_t>;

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

    int run(const char* name, std::int32_t key, const char* type = "Taken") {
        const metadata::Method* method = nullptr;
        check(metadata::resolve_method(image_, type, name, "i32(i32)", method) == 0, name);
        const auto plan = typed::compile(image_, *method);
        return typed::execute(plan, &key, 1, 100000, 64, &state_);
    }

    void expect_failure(const char* name, int status, const char* reason) {
        try {
            (void)run(name, 0);
        } catch (const novaclr::ir::Error& error) {
            if (error.status == status && error.reason && std::string(error.reason) == reason) return;
            throw;
        }
        throw std::runtime_error(std::string(name) + " unexpectedly succeeded");
    }

    void probe() {
        const int direct = run("Probe", 0);
        const int timed = run("Probe", 1);
        const int state = run("State", 0);
        std::printf("probe %d %d %d\n", direct, timed, state);
    }

    void worker(bool held) {
        std::exception_ptr failure;
        // The owner stays outside the VM until join. No concurrent heap access.
        std::thread other([&] {
            try {
                probe();
                if (held) {
                    // NovaCLR cannot block on another owner in a serialized heap.
                    expect_failure("Acquire", 5, "contended monitor requires a scheduler");
                    check(run("State", 0) == 0, "refusal changed lockTaken or owner");
                    check(run("Probe", 0) == 0, "refusal released the owner's lock");
                }
            } catch (...) {
                failure = std::current_exception();
            }
        });
        other.join();
        if (failure) std::rethrow_exception(failure);
    }

    void compare() {
        const int first = run("Acquire", 0);
        const int second = run("Acquire", 0);
        std::printf("start %d %d\n", first, second);
        probe();
        worker(true);
        std::printf("release %d\n", run("Release", 0));
        worker(true);
        std::printf("release %d\n", run("Release", 0));
        worker(false);
        expect_failure("Bad", 6, "System.ArgumentException");
        const int prior = run("State", 0);
        const int retry = run("Probe", 0);
        const int after = run("State", 0);
        std::printf("recover %d %d %d\n", prior, retry, after);
    }

private:
    const metadata::Image image_;
    typed::StaticState state_;
};

// Redirect consumes its second argument as lockTaken. Change only the ldarg
// index to select an otherwise identical in or unassigned out Boolean&.
void reject_alias(const Bytes& bytes, std::uint8_t opcode, const char* reason) {
    const auto image = metadata::parse_image(bytes.data(), bytes.size());
    for (const auto& method : image.methods) {
        if (method.type != "Taken" || method.name != "Redirect") continue;
        const auto start = method.il_offset;
        check(method.il_size >= 7 && bytes.at(start) == 0x02 && bytes.at(start + 1) == 0x03 &&
              bytes.at(start + 2) == 0x28, "unexpected Redirect body");
        auto altered = bytes;
        altered.at(start + 1) = opcode;
        Gates invalid(altered);
        invalid.expect_failure("Bound", 3, reason);
        check(invalid.run("Local", 0) == 21, "failed verification contaminated next call");
        return;
    }
    throw std::runtime_error("missing Redirect");
}

// The public context belongs to its creating thread. The worker below only
// checks the refusal and observes its own return value after join.
void check_abi(const Bytes& bytes) {
    std::uint64_t context = 0;
    check(novaclr_create(NOVACLR_ABI_V1, &context) == 0 && context, "create");
    try {
        std::uint64_t assembly = 0;
        check(novaclr_load(context, bytes.data(), static_cast<std::uint32_t>(bytes.size()), &assembly) == 0 &&
              assembly, "load");
        const auto resolve = [&](const char* name) {
            std::uint64_t method = 0;
            check(novaclr_resolve(context, assembly, "Taken", name, "i32(i32)", &method) == 0 && method, name);
            return method;
        };
        for (const auto* name : {"Local", "Handoff", "Field", "Owner", "Invalid", "Null", "Integer",
                                 "Interior", "Bound", "Interval"}) {
            const auto method = resolve(name);
            for (const std::int32_t key : {0, 1, -1, INT32_MIN, INT32_MAX}) {
                std::int32_t result = -77;
                check(novaclr_invoke_i32(context, method, &key, 1, &result) == 0, name);
                std::printf("Taken\t%s\t%d\t%d\n", name, key, result);
            }
        }
        const auto acquire = resolve("Acquire");
        const auto release = resolve("Release");
        const auto state = resolve("State");
        const auto bad = resolve("Bad");
        const std::int32_t key = 0;
        std::int32_t result = -77;
        check(novaclr_invoke_i32(context, acquire, &key, 1, &result) == 0 && result == 3, "ABI owner");
        result = -77;
        std::int32_t refused = -1;
        std::thread other([&] { refused = novaclr_invoke_i32(context, release, &key, 1, &result); });
        other.join();
        check(refused == 8 && result == -77, "ABI foreign release");
        check(novaclr_invoke_i32(context, bad, &key, 1, &result) == 6 && result == -77, "ABI published failure");
        check(novaclr_invoke_i32(context, state, &key, 1, &result) == 0 && result == 3, "ABI changed owner");
        check(novaclr_invoke_i32(context, release, &key, 1, &result) == 0 && !result, "ABI retained extra depth");
    } catch (...) {
        (void)novaclr_destroy(context);
        throw;
    }
    check(novaclr_destroy(context) == 0, "destroy");
}

}  // namespace

int main(int argc, char** argv) {
    try {
        check(argc == 2, "expected TakenProbe.dll");
        const auto bytes = load(argv[1]);
        Gates(bytes).compare();
        check_abi(bytes);
        reject_alias(bytes, 0x04, "invalid Monitor lockTaken address");
        reject_alias(bytes, 0x05, "read from unassigned out parameter");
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
