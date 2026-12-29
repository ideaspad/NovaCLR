#include "vm/typed/linked_scalar.h"
#include "vm/typed/module_index.h"
#include "metadata/tables.h"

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

const metadata::Method& entry(const metadata::Image& image, const char* name, const char* type = "Conditions") {
    const metadata::Method* method = nullptr;
    check(metadata::resolve_method(image, type, name, "i32(i32)", method) == 0 && method, name);
    return *method;
}

class Gates {
public:
    explicit Gates(const Images& images) {
        const auto& app = *images.front();
        for (const auto* name : {"State", "Enter", "Exit", "Wait", "Forever", "Duration",
                                 "Signal", "Probe", "NoOwner", "Recursion"})
            plans_.emplace(name, index_.compile(app, entry(app, name), images));
        const auto& plan = plans_.at("Wait");
        for (const auto& ins : plan.methods.at(plan.entry).code) {
            if (ins.op != 0x28) continue;
            const auto found = plan.linked_calls.find(ins.operand);
            if (found == plan.linked_calls.end()) continue;
            const auto& body = found->second->root();
            if (!body.monitor_wait_wrapper()) continue;
            check(body.function.origin == images.back() && body.function.method->il_size, "missing Wait IL");
            for (const auto& edge : body.edges) {
                const auto* target = edge.second.target;
                if (!target || !target->monitor_wait_bridge()) continue;
                check(target->function.origin == images.back() && target->function.method->il_size,
                      "missing Wait Boolean conversion IL");
                bridge_ = target->function.method->token;
                for (const auto& item : target->edges) {
                    if (item.second.kind != typed::LinkedKind::MonitorWait) continue;
                    check(item.second.service && item.second.service->impl_flags == 0x80 &&
                          !item.second.service->il_size, "invalid Monitor_Wait import");
                    service_ = item.first;
                }
            }
        }
        check(bridge_ && service_, "missing Wait service boundary");
    }

    int run(const char* name, std::int32_t key = 0, std::uint64_t budget = 100000) {
        return typed::execute(plans_.at(name), &key, 1, budget, 64, &state_);
    }

    // The worker may only execute while the owner is parked in join().
    // There is no concurrent access to the heap or to the public ABI.
    void worker(bool held) {
        std::exception_ptr failed;
        std::thread worker_thread([&] {
            try {
                for (int key : {0, 1, -1, INT32_MIN, INT32_MAX}) {
                    const int wrong = run("NoOwner", key);
                    check(wrong == 7, "non-owner condition accepted");
                    std::printf("%d ", wrong);
                }
                const int probe = run("Probe");
                check(probe == static_cast<int>(!held), "pulse transferred ownership");
                std::printf("%d %d\n", probe, run("State"));
                if (!held) return;
                try {
                    (void)run("Enter");
                    throw std::runtime_error("contended Enter was not rejected");
                } catch (const Error& error) {
                    if (error.status != 5 || !error.reason ||
                        std::string(error.reason) != "contended monitor requires a scheduler") throw;
                }
                check(!run("Probe") && !run("State"), "contended Enter changed ownership");
            } catch (...) {
                failed = std::current_exception();
            }
        });
        worker_thread.join();
        if (failed) std::rethrow_exception(failed);
    }

    void compare() {
        const int first = run("Enter");
        const int second = run("Enter");
        std::printf("start %d %d\n", first, second);
        worker(true);
        const int pulse = run("Signal");
        const int waited = run("Wait");
        std::printf("nested %d %d %d\n", pulse, waited, run("Exit"));
        worker(true);
        const int all = run("Signal", 1);
        const int timed = run("Duration");
        std::printf("outer %d %d %d\n", all, timed, run("Exit"));
        worker(false);
        const int recovered = run("Recursion", 1);
        std::printf("recover %d %d\n", recovered, run("State"));
    }

    void blocked(const char* name, int key) {
        try {
            (void)run(name, key);
            throw std::runtime_error("blocking Wait returned");
        } catch (const Error& error) {
            if (error.status != 5 || error.token != bridge_ || error.il_offset != service_ ||
                !error.reason || std::string(error.reason) != "blocking monitor wait requires a scheduler") throw;
        }
        check(run("State") == 1 && !run("Wait"), "blocked Wait changed ownership");
    }

    void limits() {
        check(run("Enter") == 1 && run("Enter") == 1, "nested acquisition failed");
        blocked("Forever", 0);
        for (int key : {-1, 1, INT32_MAX}) {
            blocked("Wait", key);
            blocked("Duration", key);
        }
        check(run("Exit") == 1 && !run("Exit"), "blocked Wait changed recursion");
        bool before = false, after = false;
        for (std::uint64_t budget = 1; budget <= 256; ++budget) {
            check(!run("State") && run("Enter") == 1 && run("Enter") == 1, "dirty Wait sweep");
            bool done = false;
            try {
                check(!run("Wait", 0, budget), "sticky signal");
                done = true;
            } catch (const Error& error) {
                if (error.status != 7) throw;
                if (error.token == bridge_) {
                    before |= error.il_offset == service_;
                    after |= error.il_offset > service_;
                }
            }
            check(run("State") == 1 && run("Exit") == 1 && !run("Exit"), "lost recursion on interruption");
            if (done) {
                check(before && after, "Wait service was not crossed");
                return;
            }
        }
        throw std::runtime_error("Wait budget sweep limit");
    }

private:
    typed::ModuleIndex index_;
    std::map<std::string, typed::Plan> plans_;
    typed::StaticState state_;
    std::uint32_t bridge_ = 0;
    std::uint32_t service_ = 0;
};

enum class Damage { Pulse, PulseAll, WaitImport, Bridge, Handle, Address, PulseAlias, ReturnMarshal, WaitMap };

void reject(Images images, Damage damage) {
    auto copy = *images.back();
    images.back() = &copy;
    const auto find = [&](const char* type, const char* name, std::uint16_t flags) -> metadata::Method& {
        for (auto& item : copy.methods)
            if (item.type == type && item.name == name && item.flags == flags) return item;
        throw std::runtime_error(name);
    };
    constexpr auto monitor = "System.Threading.Monitor";
    constexpr auto handle = "System.Runtime.CompilerServices.ObjectHandleOnStack";
    const char* test = "Wait";
    switch (damage) {
    case Damage::Pulse:
        test = "Signal";
        find(monitor, "Pulse", 0x2091).impl_flags = 0;
        break;
    case Damage::PulseAll:
        test = "Signal";
        find(monitor, "PulseAll", 0x2091).impl_flags = 0;
        break;
    case Damage::WaitImport: find(monitor, "<Wait>g____PInvoke|24_0", 0x2093).flags = 0x2091; break;
    case Damage::Bridge: find(monitor, "Wait", 0x91).impl_flags = 0x1000; break;
    case Damage::Handle: find(handle, "Create", 0x93).impl_flags = 0x1000; break;
    case Damage::Address: {
        auto& wrapper = find(monitor, "Wait", 0x96);
        check(wrapper.il_size > 24 && copy.bytes.at(wrapper.il_offset + 23) == 0x0f, "missing Wait ldarga");
        copy.bytes.at(wrapper.il_offset + 24) = 1;
        break;
    }
    case Damage::ReturnMarshal: {
        const auto row = find(monitor, "Wait", 0x91).token & 0x00ffffffu;
        const metadata::PeView pe(copy.bytes);
        const metadata::Tables tables(pe);
        const auto parameter = tables.get(6, row, 5);
        check(tables.get(8, parameter, 0) == 0x2000 && !tables.get(8, parameter, 1), "missing return");
        copy.bytes.at(tables.offset(8, parameter, 0) + 1) = 0;
        break;
    }
    case Damage::WaitMap: {
        const auto row = find(monitor, "<Wait>g____PInvoke|24_0", 0x2093).token & 0x00ffffffu;
        const metadata::PeView pe(copy.bytes);
        const metadata::Tables tables(pe);
        bool found = false;
        for (std::uint32_t i = 1; i <= tables.count(28); ++i) {
            if (tables.get(28, i, 1) != ((row << 1) | 1u)) continue;
            check(tables.get(28, i, 0) == 0x101, "unexpected Monitor_Wait flags");
            copy.bytes.at(tables.offset(28, i, 0)) = 0;
            found = true;
            break;
        }
        check(found, "missing Monitor_Wait import");
        break;
    }
    case Damage::PulseAlias: {
        test = "Signal";
        auto& pulse = find(monitor, "Pulse", 0x96);
        check(pulse.il_size > 22 && copy.bytes.at(pulse.il_offset + 18) == 0x28, "missing Pulse QCall");
        const auto wrong = find(monitor, "PulseAll", 0x2091).token;
        for (unsigned i = 0; i < 4; ++i)
            copy.bytes.at(pulse.il_offset + 19 + i) = static_cast<std::uint8_t>(wrong >> (8 * i));
        break;
    }
    }
    try {
        typed::ModuleIndex index;
        (void)index.compile(*images.front(), entry(*images.front(), test), images);
    } catch (const Error& error) {
        if (error.status == 5) return;
        throw;
    }
    throw std::runtime_error("damaged Monitor binding accepted");
}

}  // namespace

int main(int argc, char** argv) {
    try {
        check(argc == 3, "expected framework directory and Conditions.dll");
        const Path framework(argv[1]);
        const auto app = load(argv[2]);
        const auto threading = load(framework / "System.Threading.dll");
        const auto runtime = load(framework / "System.Runtime.dll");
        const auto core = load(framework / "System.Private.CoreLib.dll");
        const Images images{&app, &threading, &runtime, &core};
        Gates gates(images);
        gates.compare();
        gates.limits();
        for (auto damage : {Damage::Pulse, Damage::PulseAll, Damage::WaitImport, Damage::Bridge,
                            Damage::Handle, Damage::Address, Damage::PulseAlias, Damage::ReturnMarshal,
                            Damage::WaitMap}) reject(images, damage);
        check(gates.run("Recursion", 0) == 2 && !gates.run("State"), "monitor recovery failed");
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
