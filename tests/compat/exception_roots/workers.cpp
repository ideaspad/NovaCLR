// Match the managed oracle on the same image using one owner at a time.
// No worker may invoke a public ABI handle belonging to another thread.
#include "metadata/image.h"
#include "threading/identity.h"
#include "vm/typed/plan.h"
#include "novaclr.h"

#include <cstdint>
#include <exception>
#include <fstream>
#include <iostream>
#include <map>
#include <stdexcept>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

namespace {
using namespace novaclr;
using namespace novaclr::vm;

void require(bool ok, const char* reason) {
    if (!ok) throw std::runtime_error(reason);
}

void log_step(const char* operation, int32_t value) {
    std::cout << operation << '\t' << value << '\n';
}

class Context {
public:
    explicit Context(const std::vector<uint8_t>& bytes) {
        require(novaclr_create(NOVACLR_ABI_V1, &id_) == 0, "create owner");
        uint64_t assembly = 0;
        if (novaclr_load(id_, bytes.data(), static_cast<uint32_t>(bytes.size()), &assembly) ||
            novaclr_resolve(id_, assembly, "Held", "Search", "i32(i32)", &method_)) {
            (void)novaclr_destroy(id_);
            throw std::runtime_error("load owner");
        }
    }

    Context(const Context&) = delete;
    Context& operator=(const Context&) = delete;
    ~Context() { (void)novaclr_destroy(id_); }

    void foreign() const {
        int32_t x = 23, result = -100;
        require(novaclr_invoke_i32(id_, method_, &x, 1, &result) == 8 && result == -100,
                "foreign invoke overwrote its output");
        require(novaclr_invoke_i32_batch(id_, method_, &x, 1, 1, &result) == 8 && result == -100,
                "foreign batch overwrote its output");
        require(novaclr_destroy(id_) == 8, "foreign destroy accepted");
    }

    void owner(int32_t x) const {
        const int32_t input[] = {x, x + 1};
        int32_t values[] = {-1, -2};
        require(novaclr_invoke_i32_batch(id_, method_, input, 1, 2, values) == 0,
                "owner batch failed");
        for (size_t i = 0; i < 2; ++i)
            require(values[i] == (input[i] ^ 71 ^ 123456), "owner exception or cleanup order");
    }

private:
    uint64_t id_ = 0;
    uint64_t method_ = 0;
};

void exercise(const std::vector<uint8_t>& bytes) {
    const auto image = metadata::parse_image(bytes.data(), bytes.size());
    std::map<std::string, typed::Plan> plans;
    const auto resolve = [&](const char* type, const char* name) {
        const metadata::Method* method = nullptr;
        require(!metadata::resolve_method(image, type, name, "i32(i32)", method), name);
        plans.emplace(name, typed::compile(image, *method));
    };
    for (const auto name : {"Set", "Current", "Clear", "Id", "Failing", "Bytes"}) resolve("Worker", name);
    for (const auto name : {"Search", "Reject"}) resolve("Held", name);
    typed::StaticState state;
    const auto call = [&](const char* name, int32_t x) {
        return typed::execute(plans.at(name), &x, 1, 100000, 64, &state);
    };
    const auto owner = threading::require_thread_id();
    {
        Context api(bytes);
        api.owner(11);
        std::exception_ptr failure;
        std::thread outsider([&] {
            try { api.foreign(); } catch (...) { failure = std::current_exception(); }
        });
        outsider.join();
        if (failure) std::rethrow_exception(failure);
        api.owner(11);
    }
    const auto empty = call("Bytes", 0);
    const auto used = [&] { return call("Bytes", 0) - empty; };
    log_step("fresh", call("Current", -5));
    log_step("set", call("Set", 11));
    const auto unit = used();
    require(unit > 0, "thread root was not charged");
    for (const int32_t x : {33, 45}) {
        std::exception_ptr error;
        std::thread worker([&] {
            try {
                Context local(bytes);
                local.owner(x);
                const auto id = threading::require_thread_id();
                log_step("fresh", call("Current", -1));
                log_step("id", id != owner && static_cast<uint32_t>(call("Id", 0)) == id);
                log_step("set", call("Set", x));
                require(used() == 2 * unit, "worker did not preserve both live roots");
                log_step("search", call("Search", x));
                log_step("reject", call("Reject", x));
                log_step("value", call("Current", -2));
                if (x == 33) {
                    bool caught = false;
                    try { (void)call("Failing", x + 1); }
                    catch (const ir::Error& failure) {
                        if (failure.status != 6 || std::string_view(failure.reason) != "System.InvalidOperationException")
                            throw;
                        caught = true;
                    }
                    require(caught && used() == 2 * unit, "abrupt exit lost a root or held an old one");
                    log_step("exception", call("Current", -3));
                } else {
                    log_step("clear", call("Clear", -4));
                    require(used() == unit, "cleared worker retained a root");
                }
            } catch (...) { error = std::current_exception(); }
        });
        worker.join();
        if (error) std::rethrow_exception(error);
        require(used() == unit, "retired worker retained a root");
        log_step("owner", call("Current", -6));
        log_step("search", call("Search", 11));
        log_step("id", static_cast<uint32_t>(call("Id", 0)) == owner);
    }
    const int32_t x = 11;
    for (const bool fuel : {false, true}) {
        bool rejected = false;
        try {
            (void)typed::execute(plans.at("Search"), &x, 1, fuel ? 1 : 100000, fuel ? 64 : 1, &state);
        } catch (const ir::Error& limit) {
            if (limit.status != 7) throw;
            rejected = true;
        }
        require(rejected && call("Search", x) == (x ^ 71 ^ 123456) && used() == unit,
                "budget or post-refusal root mismatch");
    }
    log_step("clear", call("Clear", -7));
    require(!used(), "owner root survived clear");
    std::cerr << "PASS joined threads, owner checks, error recovery and root release, unit="
              << unit << " bytes\n";
}
}  // namespace

int main(int argc, char** argv) {
    try {
        require(argc == 2, "usage: exception_roots <Cases.dll>");
        std::ifstream input(argv[1], std::ios::binary | std::ios::ate);
        const auto length = static_cast<std::streamoff>(input.tellg());
        require(length > 0 && length <= 64 * 1024 * 1024, "image length");
        std::vector<uint8_t> bytes(static_cast<size_t>(length));
        input.seekg(0);
        require(static_cast<bool>(input.read(reinterpret_cast<char*>(bytes.data()), length)), "read image");
        exercise(bytes);
        return 0;
    } catch (const ir::Error& error) {
        std::cerr << "status " << error.status << " " << error.reason << '\n';
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
    }
    return 1;
}
