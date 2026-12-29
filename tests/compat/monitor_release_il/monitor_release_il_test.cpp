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

const metadata::Method& entry(const metadata::Image& image, const char* name, const char* type = "ExitCases") {
    const metadata::Method* method = nullptr;
    check(metadata::resolve_method(image, type, name, "i32(i32)", method) == 0 && method, name);
    return *method;
}

class Gates {
public:
    explicit Gates(const Images& images) {
        const auto& app = *images.front();
        for (const auto* name : {"State", "Enter", "Leave", "BadOwner", "Probe", "Unwind"})
            plans_.emplace(name, index_.compile(app, entry(app, name), images));
        const auto& plan = plans_.at("BadOwner");
        for (const auto& ins : plan.methods.at(plan.entry).code) {
            if (ins.op != 0x28) continue;
            const auto found = plan.linked_calls.find(ins.operand);
            if (found == plan.linked_calls.end()) continue;
            const auto& body = found->second->root();
            if (body.function.method->name != "Exit") continue;
            check(body.function.origin == images.back() && body.monitor() &&
                  body.function.method->il_size && body.function.method->flags == 0x96, "missing Exit IL");
            call_ = ins.il;
            wrapper_ = body.function.method->token;
            for (const auto& edge : body.edges) {
                if (edge.second.kind != typed::LinkedKind::MonitorExit) continue;
                check(edge.second.service && edge.second.service->impl_flags == 0x1000 &&
                      !edge.second.service->il_size, "invalid Exit service");
                release_ = edge.first;
            }
        }
        check(call_ && wrapper_ && release_, "missing Exit service boundary");
    }

    int run(const char* name, std::int32_t key = 0, std::uint64_t budget = 100000) {
        return typed::execute(plans_.at(name), &key, 1, budget, 64, &state_);
    }

    void other(bool contended) {
        std::exception_ptr failed;
        std::thread worker([&] {
            try {
                const auto wrong = run("BadOwner");
                const auto probe = run("Probe");
                const auto state = run("State");
                std::printf("worker %d %d %d\n", wrong, probe, state);
                check(wrong == 7 && probe == static_cast<int>(!contended), "wrong owner affected the lock");
                if (!contended) return;
                for (int mode : {0, 1}) {
                    try {
                        (void)run("Enter", mode);
                        throw std::runtime_error("contended Enter did not stop");
                    } catch (const Error& error) {
                        if (error.status != 5 || !error.reason ||
                            std::string(error.reason) != "contended monitor requires a scheduler") throw;
                    }
                    check(run("State") == 0 && run("BadOwner") == 7 && !run("Probe"), "ownership changed");
                }
            } catch (...) {
                failed = std::current_exception();
            }
        });
        worker.join();
        if (failed) std::rethrow_exception(failed);
    }

    void compare() {
        const auto first = run("Enter");
        const auto second = run("Enter", 1);
        std::printf("start %d %d\n", first, second);
        other(true);
        std::printf("release %d\n", run("Leave"));
        other(true);
        std::printf("release %d\n", run("Leave"));
        other(false);
        const auto wrong = run("BadOwner");
        const auto result = run("Unwind", -1);
        std::printf("recover %d %d %d\n", wrong, result, run("State"));
    }

    // Once the release service runs, the ownership change is visible even
    // when the next instruction exhausts the budget. Before that boundary
    // the caller must be able to release exactly the original depth.
    void budgets(bool nested) {
        bool before = false, after = false;
        for (std::uint64_t budget = 1; budget <= 128; ++budget) {
            check(!run("State") && run("Enter") == 1, "dirty release sweep");
            if (nested) check(run("Enter") == 1, "failed nested acquisition");
            bool released = false, done = false;
            try {
                check(run("BadOwner", 0, budget) == -1, "unexpected ownership exception");
                released = done = true;
            } catch (const Error& error) {
                if (error.status != 7) throw;
                if (error.token == wrapper_) {
                    before |= error.il_offset == release_;
                    released = error.il_offset > release_;
                    after |= released;
                } else if (error.token == plans_.at("BadOwner").entry) {
                    released = error.il_offset > call_;
                }
            }
            check(run("State") == static_cast<int>(nested || !released), "incorrect release timing");
            if (!released) check(run("Leave") == static_cast<int>(nested), "unbalanced release");
            if (nested) check(run("Leave") == 0, "lost outer recursion");
            check(run("BadOwner") == 7, "hidden acquisition");
            if (done) {
                check(before && after, "release boundary not reached");
                return;
            }
        }
        throw std::runtime_error("release sweep limit");
    }

private:
    typed::ModuleIndex index_;
    std::map<std::string, typed::Plan> plans_;
    typed::StaticState state_;
    std::uint32_t call_ = 0;
    std::uint32_t wrapper_ = 0;
    std::uint32_t release_ = 0;
};

enum class Damage { Fast, Slow, Import, Local, Handle, Pointer, Constructor };

void reject(Images images, Damage damage) {
    auto copy = *images.back();
    images.back() = &copy;
    auto find = [&](const char* owner, const char* name, std::uint16_t flags) -> metadata::Method& {
        for (auto& item : copy.methods)
            if (item.type == owner && item.name == name && item.impl_flags == flags) return item;
        throw std::runtime_error(name);
    };
    constexpr auto monitor = "System.Threading.Monitor";
    constexpr auto handle = "System.Runtime.CompilerServices.ObjectHandleOnStack";
    switch (damage) {
    case Damage::Fast: find(monitor, "Exit_FastPath", 0x1000).impl_flags = 0; break;
    case Damage::Slow: find(monitor, "Exit_Slowpath", 8).impl_flags = 0x1000; break;
    case Damage::Import: find(monitor, "Exit_Slowpath", 0x80).impl_flags = 0; break;
    case Damage::Local: find(monitor, "Exit", 0).local_signature = find(monitor, "TryEnter", 0).local_signature; break;
    case Damage::Handle: find(handle, "Create", 0).impl_flags = 0x1000; break;
    case Damage::Pointer:
        find("System.Runtime.CompilerServices.Unsafe", "AsPointer", 0x100).impl_flags = 0x1000;
        break;
    case Damage::Constructor: copy.bytes.at(find(handle, ".ctor", 0).il_offset + 2) = 0x7b; break;
    }
    try {
        typed::ModuleIndex index;
        (void)index.compile(*images.front(), entry(*images.front(), "BadOwner"), images);
    } catch (const Error& error) {
        if (error.status == 5) return;
        throw;
    }
    throw std::runtime_error("invalid Monitor metadata accepted");
}

}  // namespace

int main(int argc, char** argv) {
    try {
        check(argc == 3, "expected framework directory and ExitCases.dll");
        const Path framework(argv[1]);
        const auto app = load(argv[2]);
        const auto threading = load(framework / "System.Threading.dll");
        const auto runtime = load(framework / "System.Runtime.dll");
        const auto core = load(framework / "System.Private.CoreLib.dll");
        const Images images{&app, &threading, &runtime, &core};
        Gates gates(images);
        gates.compare();
        gates.budgets(false);
        gates.budgets(true);
        for (auto damage : {Damage::Fast, Damage::Slow, Damage::Import, Damage::Local,
                            Damage::Handle, Damage::Pointer, Damage::Constructor}) reject(images, damage);
        check(gates.run("Enter", 1) == 3 && !gates.run("Leave"), "stale monitor after rejection");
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
