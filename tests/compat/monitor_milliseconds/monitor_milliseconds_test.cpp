#include "vm/typed/linked_scalar.h"
#include "vm/typed/module_index.h"

#include <cstdint>
#include <cstdio>
#include <exception>
#include <filesystem>
#include <fstream>
#include <map>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

namespace {

namespace typed = novaclr::vm::typed;
namespace metadata = novaclr::metadata;
using Path = std::filesystem::path;
using Error = novaclr::ir::Error;
using Images = std::vector<const metadata::Image*>;

void check(bool ok, const char* message) {
    if (!ok) throw std::runtime_error(message);
}

metadata::Image load(const Path& path) {
    std::ifstream input(path, std::ios::binary | std::ios::ate);
    const auto count = static_cast<std::streamoff>(input.tellg());
    check(count > 0 && count <= 64 * 1024 * 1024, "invalid image size");
    std::vector<std::uint8_t> bytes(static_cast<std::size_t>(count));
    input.seekg(0);
    check(static_cast<bool>(input.read(reinterpret_cast<char*>(bytes.data()), count)), "image read");
    return metadata::parse_image(bytes.data(), bytes.size());
}

const metadata::Method& entry(const metadata::Image& image, const char* name, const char* type) {
    const metadata::Method* method = nullptr;
    check(metadata::resolve_method(image, type, name, "i32(i32)", method) == 0 && method, name);
    return *method;
}

class Gates {
public:
    Gates(const Images& images, const char* type, typed::Kind argument) {
        const auto& app = *images.front();
        for (const auto* name : {"Quick", "Try", "State", "Release", "Field", "Plain"})
            plans_.emplace(name, index_.compile(app, entry(app, name, type), images));
        for (const auto* name : {"Quick", "Try"}) {
            const auto& calls = plans_.at(name).linked_calls;
            check(calls.size() == 1, "expected one timed wrapper");
            const auto& fn = calls.begin()->second->root().function;
            const auto& p = fn.signature.parameters;
            const auto count = std::string(name) == "Quick" ? 2u : 3u;
            check(fn.origin == images.back() && fn.method->type == "System.Threading.Monitor" &&
                  fn.method->name == "TryEnter" && fn.method->il_size && !fn.method->impl_flags &&
                  p.size() == count && p[1] == typed::Type{argument}, "missing timed Monitor IL");
        }
    }

    int run(const char* name, std::int32_t key = 0, std::uint64_t budget = 100000) {
        return typed::execute(plans_.at(name), &key, 1, budget, 64, &state_);
    }

    void reject(const char* name, int timeout, int status, const char* message) {
        try {
            (void)run(name, timeout);
        } catch (const Error& error) {
            if (error.status == status && error.reason && std::string(error.reason) == message) return;
            throw;
        }
        throw std::runtime_error("unexpected success");
    }

    void worker(bool contended) {
        std::exception_ptr failed;
        std::thread other([&] {
            try {
                const auto plain = run("Quick");
                if (plain) run("Release");
                const auto taken = run("Try");
                const auto state = run("State");
                if (taken) run("Release");
                std::printf("probe %d %d %d\n", plain, taken, state);
                if (contended) {
                    for (const auto* name : {"Quick", "Try"}) {
                        for (int timeout : {-1, 1, INT32_MAX}) {
                            reject(name, timeout, 5, "contended monitor requires a scheduler");
                            check(!run("State") && !run("Try"), "refusal changed ownership");
                        }
                        reject(name, -2, 6, "System.ArgumentOutOfRangeException");
                        check(!run("State"), "unexpected publication after invalid timeout");
                    }
                }
            } catch (...) {
                failed = std::current_exception();
            }
        });
        other.join();
        if (failed) std::rethrow_exception(failed);
    }

    void compare() {
        const int basic = run("Quick", 12);
        const int recursive = run("Try", -1);
        std::printf("start %d %d %d\n", basic, recursive, run("State"));
        worker(true);
        std::printf("release %d\n", run("Release"));
        worker(true);
        std::printf("release %d\n", run("Release"));
        worker(false);
        const auto invalid = run("Field", -2);
        const auto recover = run("Plain");
        std::printf("recover %d %d %d\n", invalid, recover, run("State"));
    }

    // A successful by-value call publishes its Boolean at the return to
    // the fixture, including when CoreLib delegates to a second overload.
    void value_fuel(bool nested) {
        const auto& plan = plans_.at("Quick");
        const auto& root = plan.linked_calls.begin()->second->root().function;
        std::uint32_t call = 0;
        for (const auto& ins : plan.methods.at(plan.entry).code)
            if (ins.op == 0x28) call = ins.il;
        check(call != 0, "missing Quick call");
        bool stopped_at_return = false;
        for (std::uint64_t budget = 1; budget <= 256; ++budget) {
            check(!run("State"), "dirty before value sweep");
            if (nested) check(run("Quick", -1) == 1, "failed to take outer lock");
            bool done = false, published = false;
            try {
                check(run("Quick", 1, budget) == 1, "value acquisition failed");
                done = published = true;
            } catch (const Error& error) {
                if (error.status != 7) throw;
                published = error.token == plan.entry && error.il_offset > call;
                if (error.token == root.method->token) {
                    for (const auto& ins : root.code)
                        if (ins.op == 0x2a && error.il_offset == ins.il) stopped_at_return = true;
                }
            }
            check(run("State") == static_cast<int>(nested || published), "premature Boolean publication");
            if (published) check(run("Release") == static_cast<int>(nested), "lost value recursion");
            if (nested) check(!run("Release"), "hidden value recursion");
            if (done) {
                check(stopped_at_return, "missing wrapper return boundary");
                return;
            }
        }
        throw std::runtime_error("value sweep limit");
    }

    // A stopped wrapper may have committed lockTaken. If so, exactly one
    // additional release must consume that acquisition, even under recursion.
    void fuel(int timeout, bool nested) {
        const bool invalid = timeout < -1;
        for (std::uint64_t budget = 1; budget <= 256; ++budget) {
            check(!run("State"), "dirty before budget sweep");
            if (nested) check(run("Quick", -1) == 1, "failed to take outer lock");
            bool done = false;
            try {
                const auto result = run("Try", timeout, budget);
                check(!invalid && result == 1, "unexpected timed acquisition");
                done = true;
            } catch (const Error& error) {
                if (error.status == 6 && invalid && error.reason &&
                    std::string(error.reason) == "System.ArgumentOutOfRangeException") done = true;
                else if (error.status != 7) throw;
            }
            const auto state = run("State");
            const bool published = (state & 2) != 0;
            check(!invalid || !published, "invalid timeout published lockTaken");
            check((state & 1) == static_cast<int>(nested || published), "inconsistent publication");
            if (published) check(run("Release") == static_cast<int>(nested), "lost recursion");
            if (nested) check(!run("Release"), "hidden recursion");
            if (done) {
                check(published != invalid && budget > 1, "incomplete budget sweep");
                return;
            }
        }
        throw std::runtime_error("budget limit");
    }

private:
    typed::ModuleIndex index_;
    std::map<std::string, typed::Plan> plans_;
    typed::StaticState state_;
};


// Invalid declarations must be rejected before an uncontended fast path
// could hide the problem. Operate on a fresh metadata copy, never the source.
void reject_invalid_helper(Images images, const char* type, const char* name, const char* app_type, uint8_t compare = 0) {
    auto copy = *images.back();
    images.back() = &copy;
    for (auto& method : copy.methods) {
        if (method.type != type || method.name != name) continue;
        if (compare && (method.signature_size != 4 || copy.bytes.at(method.signature_offset + 3) != compare))
            continue;
        const bool abstract_slot = method.type == "System.IComparable`1";
        check((method.il_size == 0) == abstract_slot && !method.impl_flags, "unexpected helper implementation");
        method.impl_flags = 0x1000;
        typed::ModuleIndex index;
        const auto& app = *images.front();
        try {
            (void)index.compile(app, entry(app, "Quick", app_type), images);
        } catch (const Error& error) {
            if (error.status == 5) return;
            throw;
        }
        throw std::runtime_error("helper accepted as an InternalCall");
    }
    throw std::runtime_error("missing CoreLib helper");
}

}  // namespace

int main(int argc, char** argv) {
    try {
        const bool duration = argc == 4 && std::string(argv[3]) == "--duration";
        check(argc == 3 || duration, "expected framework directory, fixture and optional --duration");
        const auto type = duration ? "Durations" : "Milliseconds";
        const Path framework(argv[1]);
        const auto app = load(argv[2]);
        const auto threading = load(framework / "System.Threading.dll");
        const auto runtime = load(framework / "System.Runtime.dll");
        const auto core = load(framework / "System.Private.CoreLib.dll");
        const Images images{&app, &threading, &runtime, &core};
        Gates gates(images, type, duration ? typed::Kind::TimeSpan : typed::Kind::I32);
        gates.compare();
        gates.value_fuel(false);
        gates.value_fuel(true);
        for (int key : {-2, -1, 1}) {
            gates.fuel(key, false);
            gates.fuel(key, true);
        }
        reject_invalid_helper(images, "System.ArgumentOutOfRangeException", "ThrowIfLessThan", type);
        reject_invalid_helper(images, "System.ArgumentOutOfRangeException", "ThrowLess", type);
        reject_invalid_helper(images, "System.IComparable`1", "CompareTo", type);
        if (duration) {
            reject_invalid_helper(images, "System.Threading.WaitHandle", "ToTimeoutMilliseconds", type);
            reject_invalid_helper(images, "System.TimeSpan", "get_TotalMilliseconds", type);
            reject_invalid_helper(images, "System.ArgumentOutOfRangeException", "ThrowIfGreaterThan", type);
            reject_invalid_helper(images, "System.ArgumentOutOfRangeException", "ThrowGreater", type);
            reject_invalid_helper(images, "System.Int64", "CompareTo", type, 10);
        } else {
            reject_invalid_helper(images, "System.Int32", "CompareTo", type, 8);
        }
        check(gates.run("Quick", 2) == 1 && !gates.run("Release"), "stale metadata after rejection");
        return 0;
    } catch (const Error& error) {
        std::fprintf(stderr, "status=%d method=%08X IL_%04X %s\n", error.status, error.token,
                     error.il_offset, error.reason);
    } catch (const std::exception& error) {
        std::fprintf(stderr, "%s\n", error.what());
    } catch (...) {
        std::fprintf(stderr, "unexpected error\n");
    }
    return 1;
}
