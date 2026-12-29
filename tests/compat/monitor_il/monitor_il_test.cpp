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

const metadata::Method& entry(const metadata::Image& image, const char* name, const char* type = "MonitorEdges") {
    const metadata::Method* method = nullptr;
    check(metadata::resolve_method(image, type, name, "i32(i32)", method) == 0 && method, name);
    return *method;
}

class Gates {
public:
    explicit Gates(const Images& all) : images_(all) {
        // Compile while single threaded and hold the immutable plans alive.
        for (const auto* name : {"Enter", "Try", "Plain", "Quick", "State", "Clear", "Release", "Invalid"}) {
            const auto& app = *images_.front();
            plans_.emplace(name, index_.compile(app, entry(app, name), images_));
        }
        wrapper("Enter", "Enter", 2);
        wrapper("Try", "TryEnter", 2);
        wrapper("Plain", "Enter", 1);
        wrapper("Quick", "TryEnter", 1);
        wrapper("State", "IsEntered", 1);
    }

    int run(const char* name, std::uint64_t budget = 100000, std::uint32_t depth = 64) {
        const std::int32_t key = 0;
        return typed::execute(plans_.at(name), &key, 1, budget, depth, &state_);
    }

    void failure(const char* name, int status, const char* reason) {
        try {
            (void)run(name);
        } catch (const Error& error) {
            if (error.status == status && error.reason && std::string(error.reason) == reason) return;
            throw;
        }
        throw std::runtime_error(std::string(name) + " unexpectedly succeeded");
    }

    void worker(bool contended) {
        // Join before resuming on the owner. This is a serialized image heap,
        // never a permission to use one public ABI context from a second thread.
        std::exception_ptr failed;
        std::thread other([&] {
            try {
                const int quick = run("Quick");
                if (quick) run("Release");
                const int tried = run("Try");
                const int state = run("State");
                if (tried) run("Release");
                std::printf("worker %d %d %d\n", quick, tried, state);
                if (contended) {
                    failure("Enter", 5, "contended monitor requires a scheduler");
                    failure("Plain", 5, "contended monitor requires a scheduler");
                    check(!run("State") && !run("Try"), "refusal changed ownership");
                }
            } catch (...) {
                failed = std::current_exception();
            }
        });
        other.join();
        if (failed) std::rethrow_exception(failed);
    }

    void cases() {
        const auto& app = *images_.front();
        const auto write = [&](const char* type, const char* name) {
            const auto plan = index_.compile(app, entry(app, name, type), images_);
            std::printf("%s\t%s", type, name);
            for (const std::int32_t key : {0, 1, -1, INT32_MIN, INT32_MAX})
                std::printf("\t%d", typed::execute(plan, &key, 1, 100000, 64, &state_));
            std::printf("\n");
        };
        for (const auto* name : {"Reentrant", "NullName", "SameThread", "ArrayOwner"})
            write("MonitorEdges", name);
        for (const auto* name : {"Local", "Handoff", "Field", "Owner", "Invalid", "Null", "Integer",
                                 "Interior", "Bound", "Interval"}) write("Taken", name);
    }

    void compare() {
        const auto first = run("Plain");
        const auto second = run("Enter");
        const auto before = run("State");
        std::printf("start %d %d %d\n", first, second, before);
        worker(true);
        std::printf("release %d\n", run("Release"));
        worker(true);
        std::printf("release %d\n", run("Release"));
        worker(false);
        failure("Invalid", 6, "System.ArgumentException");
        const int state = run("State");
        const int tried = run("Try");
        const int left = run("Release");
        std::printf("recover %d %d %d\n", state, tried, left);
    }

    // Sweep every instruction boundary, including between the fast path
    // and stind.i1. A prior recursive level must never be consumed by rollback.
    void fuel(const char* name, bool nested) {
        bool failed = false;
        bool completed = false;
        for (std::uint64_t budget = 1; budget <= 128; ++budget) {
            check(run("Clear") == 0, "dirty initial state");
            if (nested) check(run("Plain") == 1, "missing outer acquisition");
            try {
                check(run(name, budget) == 1, name);
                completed = true;
            } catch (const Error& error) {
                if (error.status != 7) throw;
                failed = true;
            }
            const auto state = run("State");
            const bool held = (state & 2) != 0;
            check((state & 1) == static_cast<int>(nested || held), "hidden acquisition or missing lock");
            check(!completed || held, "success without publication");
            if (held) check(run("Release") == static_cast<int>(nested), "rollback changed recursion");
            if (nested) check(!run("Release"), "hidden recursive acquisition");
            if (completed) break;
        }
        check(failed && completed, "budget sweep did not reach both outcomes");
    }

private:
    void wrapper(const char* name, const char* method, std::size_t arity) const {
        const auto& plan = plans_.at(name);
        check(plan.linked_calls.size() == 1, "expected one linked Monitor wrapper");
        const auto& fn = plan.linked_calls.begin()->second->root().function;
        check(fn.origin == images_.back() && fn.method->type == "System.Threading.Monitor" &&
              fn.method->name == method && fn.signature.parameters.size() == arity &&
              fn.method->il_size && !fn.method->impl_flags && !fn.code.empty(), name);
    }

    Images images_;
    typed::ModuleIndex index_;
    std::map<std::string, typed::Plan> plans_;
    typed::StaticState state_;
};

void reject_alias(Images images, std::uint8_t opcode, const char* reason) {
    auto copy = *images.front();
    images.front() = &copy;
    for (const auto& method : copy.methods) {
        if (method.type != "Taken" || method.name != "Redirect") continue;
        const auto start = method.il_offset;
        check(method.il_size >= 7 && copy.bytes.at(start) == 0x02 && copy.bytes.at(start + 1) == 0x03 &&
              copy.bytes.at(start + 2) == 0x28, "unexpected Redirect body");
        copy.bytes.at(start + 1) = opcode;
        typed::ModuleIndex index;
        try {
            (void)index.compile(copy, entry(copy, "Bound", "Taken"), images);
        } catch (const Error& error) {
            if (error.status == 3 && error.reason && std::string(error.reason) == reason) return;
            throw;
        }
        throw std::runtime_error("invalid Monitor reference accepted");
    }
    throw std::runtime_error("missing Redirect");
}

void reject_image(const Images& images, const char* name) {
    typed::ModuleIndex index;
    try {
        const auto& app = *images.front();
        (void)index.compile(app, entry(app, name), images);
    } catch (const Error& error) {
        if (error.status == 5) return;
        throw;
    }
    throw std::runtime_error("invalid Monitor dependency accepted");
}

void mutations(Images images) {
    // Never alter the registered platform image. Each case builds a fresh
    // registry over a temporary metadata copy with a single invalid fact.
    const auto& core = *images.back();
    images.pop_back();
    reject_image(images, "Plain");
    auto copy = core;
    images.push_back(&copy);
    const auto find = [&](const char* name, std::uint32_t count) -> metadata::Method& {
        for (auto& method : copy.methods) {
            if (method.type == "System.Threading.Monitor" && method.name == name &&
                method.parameter_count == count) return method;
        }
        throw std::runtime_error("missing Monitor method");
    };
    auto& native = find("TryEnter_FastPath", 1);
    const auto flags = native.impl_flags;
    check(flags == 0x1000 && !native.il_size, "expected InternalCall");
    native.impl_flags = 0;
    reject_image(images, "Plain");
    native.impl_flags = flags;
    auto& body = find("Enter", 1);
    check(body.il_size && !body.impl_flags, "expected IL wrapper");
    body.impl_flags = 0x1000;
    reject_image(images, "Plain");
    body.impl_flags = 0;
    // A second private InternalCall has the same signature. It must not be
    // interchangeable with the acquisition service in this managed wrapper.
    const auto other = find("IsEnteredNative", 1).token;
    const auto first = body.il_offset;
    const auto end = first + body.il_size;
    for (auto i = first; i + 5 <= end; ++i) {
        if (copy.bytes.at(i) != 0x28) continue;
        std::uint32_t token = 0;
        for (unsigned j = 0; j < 4; ++j)
            token |= static_cast<std::uint32_t>(copy.bytes.at(i + 1 + j)) << (8 * j);
        if (token != native.token) continue;
        for (unsigned j = 0; j < 4; ++j)
            copy.bytes.at(i + 1 + j) = static_cast<std::uint8_t>(other >> (8 * j));
        reject_image(images, "Plain");
        return;
    }
    throw std::runtime_error("missing acquisition call");
}

}  // namespace

int main(int argc, char** argv) {
    try {
        check(argc == 3, "expected framework directory and MonitorIL.dll");
        const Path framework(argv[1]);
        const auto app = load(argv[2]);
        const auto threading = load(framework / "System.Threading.dll");
        const auto runtime = load(framework / "System.Runtime.dll");
        const auto core = load(framework / "System.Private.CoreLib.dll");
        const Images images{&app, &threading, &runtime, &core};
        Gates gates(images);
        gates.compare();
        for (const auto* name : {"Enter", "Try"}) {
            gates.fuel(name, false);
            gates.fuel(name, true);
        }
        gates.cases();
        reject_alias(images, 0x04, "invalid Monitor lockTaken address");
        reject_alias(images, 0x05, "read from unassigned out parameter");
        mutations(images);
        check(gates.run("Try") == 1 && !gates.run("Release"), "failed compilation poisoned good registry");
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
