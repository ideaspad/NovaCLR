#include "aot/bridge.h"
#include "gc/heap.h"

#include <array>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <string_view>
#include <vector>

// TEST-006 / TEST-008. Generated methods remain scalar. These test-only
// wrappers supply explicit shadow slots and a simulated type initializer.
// No managed references are smuggled through scalar registers or the ABI.
namespace {

using namespace novaclr;

void check(bool condition, int line) {
    if (!condition) {
        std::fprintf(stderr, "roots_test.cpp:%d failed\n", line);
        std::exit(1);
    }
}

#define CHECK(condition) check((condition), __LINE__)

enum class Scenario { Temporary, Interior, Static, Exception };

// Compare logical identities rather than heap-specific allocation IDs.
constexpr unsigned temporary = 1;
constexpr unsigned published = 2;
using Snapshots = std::array<unsigned, 4>;

class Run : public aot::Plan {
public:
    Run(const metadata::Image& image, const ir::Program& program,
        const std::vector<uint32_t>& interpret, Scenario scenario)
        : Plan(image, program, aot::generated(), interpret), program_(program), scenario_(scenario) {
        heap_.set_stress(true);
        on_aot = [](aot::Trace* trace, uint32_t token) noexcept {
            auto& run = *static_cast<Run*>(trace);
            CHECK(run.program_.functions.at(run.current_).method->token == token);
            const unsigned bit = 1u << run.current_;
            CHECK(!(run.compiled_ & bit));
            run.compiled_ |= bit;
        };
    }

    Snapshots invoke(unsigned expected_mask) {
        auto opts = options();
        select_ = opts.select;
        opts.select = [](void* user, const ir::Program& program, uint32_t index) -> interp::Entry {
            auto& run = from(user);
            run.current_ = index;
            const auto entry = run.select_(user, program, index);
            CHECK(entry == run.slots().at(index).entry);
            return entry ? wrapped : nullptr;
        };
        opts.on_enter = [](void* user, const metadata::Method& method, uint32_t depth) noexcept {
            auto& run = from(user);
            CHECK(run.current_ == run.entered_ && ++run.entered_ == depth);
            CHECK(run.program_.functions.at(run.current_).method == &method);
            if (depth > 1) {
                run.in_callee(depth);
            }
        };
        opts.on_call = [](void* user, const metadata::Method& caller, const ir::Instruction& site,
                          const metadata::Method& callee) noexcept {
            auto& run = from(user);
            CHECK(run.program_.functions.at(run.calls_).method == &caller);
            CHECK(run.program_.functions.at(++run.calls_).method == &callee);
            CHECK(site.immediate == callee.token && run.heap_.frame_depth() > 0);
        };

        const bool fault = scenario_ == Scenario::Exception;
        const int32_t args[] = {10, fault ? 0 : 2};
        interp::Result result;
        if (slots().front().entry) {
            result = interp::execute(program_, args, 2, opts);
        } else {
            // For an interpreted root the harness supplies the same outer
            // shadow slot for the duration of execute().
            gc::Frame frame(heap_, 1);
            protect(frame);
            result = interp::execute(program_, args, 2, opts);
        }
        CHECK(entered_ == 3 && calls_ == 2 && compiled_ == expected_mask);
        CHECK(heap_.frame_depth() == 0);
        if (fault) {
            CHECK(result.status == 6 && result.method == program_.functions[2].method);
            CHECK(std::string_view(result.reason) == "System.DivideByZeroException");
        } else {
            CHECK(result.status == 0 && result.value == 16);
        }
        CHECK(initializations_ == (scenario_ == Scenario::Static ? 1u : 0u));
        snapshots_[2] = collect_live();
        CHECK(snapshots_[2] == (handle_.id ? published : 0u));
        if (handle_.id) {
            CHECK(heap_.release(handle_));
        }
        snapshots_[3] = collect_live();
        CHECK(snapshots_[3] == 0 && heap_.frame_depth() == 0);
        return snapshots_;
    }

private:
    static Run& from(void* user) {
        return *static_cast<Run*>(static_cast<aot::Trace*>(user));
    }

    static int32_t wrapped(interp::Frame& frame) {
        auto& run = from(frame.user);
        // Save the slot before the next nested selection. No second lookup
        // after failure and no replay of the generated method.
        const auto index = run.current_;
        const auto body = run.slots()[index].entry;
        const auto depth = run.heap_.frame_depth();
        int32_t status;
        {
            const auto version = aot::generated().root_map_version;
            gc::Frame roots(run.heap_, index == 0 ? 1 : 0, 1, version);
            CHECK(roots.valid() && run.heap_.frame_depth() == depth + 1);
            if (index == 0) {
                run.protect(roots);
            }
            status = body(frame);
            CHECK(run.heap_.frame_depth() == depth + 1);
            CHECK(run.collect_live() == (temporary | (run.handle_.id ? published : 0u)));
        }
        CHECK(run.heap_.frame_depth() == depth);
        return status;
    }

    void protect(gc::Frame& frame) {
        CHECK(heap_.frame_depth() == 1 && !location_.owner);
        if (scenario_ == Scenario::Interior) {
            location_ = {heap_.allocate_i32_array(3), 2 * sizeof(int32_t)};
            CHECK(frame.set_byref(0, location_));
        } else {
            location_ = {heap_.allocate(sizeof(int32_t)), 0};
            CHECK(frame.set(0, location_.owner));
        }
        CHECK(heap_.write_i32(location_.owner, location_.offset, 73));
    }

    void ensure_static() {
        if (handle_.id) {
            return;
        }
        ++initializations_;
        // An initializer-local shadow slot protects the new object until
        // the static handle takes ownership. The caller stays live as well.
        gc::Frame local(heap_, 1);
        payload_ = heap_.allocate(sizeof(int32_t));
        CHECK(local.set(0, payload_) && heap_.write_i32(payload_, 0, 91));
        CHECK(collect_live() == (temporary | published));
        handle_ = heap_.retain(payload_, gc::RootKind::Static);
        CHECK(handle_.id);
    }

    void in_callee(uint32_t depth) {
        const auto before = heap_.frame_depth();
        CHECK(before > 0);
        if (scenario_ == Scenario::Static) {
            ensure_static();
        } else if (scenario_ == Scenario::Exception && depth == 3) {
            // Stage a test exception root before the real Divide fault. The
            // scalar backend propagates a status, not this synthetic object.
            CHECK(!handle_.id);
            payload_ = heap_.allocate(sizeof(int32_t));
            CHECK(heap_.write_i32(payload_, 0, 91));
            handle_ = heap_.retain(payload_, gc::RootKind::Exception);
            CHECK(handle_.id);
        }
        CHECK(heap_.frame_depth() == before);
        snapshots_[depth - 2] = collect_live();
        CHECK(snapshots_[depth - 2] == (temporary | (handle_.id ? published : 0u)));
    }

    unsigned collect_live() {
        // The unregistered control must die even while the tested slot lives.
        const auto garbage = heap_.allocate(sizeof(int32_t));
        CHECK(garbage && heap_.collect() && !heap_.alive(garbage));
        unsigned mask = 0;
        int32_t value = 0;
        if (heap_.alive(location_.owner)) {
            CHECK(heap_.read_i32(location_.owner, location_.offset, value) && value == 73);
            mask |= temporary;
        }
        if (heap_.alive(payload_)) {
            CHECK(heap_.read_i32(payload_, 0, value) && value == 91);
            mask |= published;
        }
        CHECK(heap_.live_count() == (mask & temporary) + ((mask & published) >> 1));
        return mask;
    }

    const ir::Program& program_;
    Scenario scenario_;
    interp::Select select_ = nullptr;
    gc::Heap heap_;
    gc::ByRef location_{};
    gc::Ref payload_ = 0;
    gc::Handle handle_;
    Snapshots snapshots_{};
    uint32_t current_ = 0;
    unsigned entered_ = 0, compiled_ = 0, calls_ = 0, initializations_ = 0;
};

}  // namespace

int main(int argc, char** argv) try {
    CHECK(argc == 2);
    std::ifstream file(argv[1], std::ios::binary);
    CHECK(file.good());
    const std::vector<uint8_t> bytes(std::istreambuf_iterator<char>{file}, {});
    const auto image = novaclr::metadata::parse_image(bytes.data(), bytes.size());
    const novaclr::metadata::Method* entry = nullptr;
    CHECK(resolve_method(image, "Scalar", "Top", "i32(i32,i32)", entry) == 0);
    const auto program = novaclr::ir::compile(image, *entry);
    CHECK(program.functions.size() == 3 && program.functions[1].method->name == "Scale" &&
          program.functions[2].method->name == "Divide");
    for (const auto scenario : {Scenario::Temporary, Scenario::Interior,
                                Scenario::Static, Scenario::Exception}) {
        Snapshots reference{};
        for (unsigned mask = 0; mask < 8; ++mask) {
            std::vector<uint32_t> interpret;
            for (unsigned i = 0; i < 3; ++i) {
                if (!(mask & (1u << i))) {
                    interpret.push_back(program.functions[i].method->token);
                }
            }
            Run run(image, program, interpret, scenario);
            const auto actual = run.invoke(mask);
            if (mask == 0) {
                reference = actual;
            }
            CHECK(reference == actual);
        }
    }
    std::puts("Scalar bridge with explicit test roots: 8 routes x 4 cases, final depth/live 0/0");
    return 0;
} catch (const novaclr::metadata::ParseError& error) {
    std::fprintf(stderr, "metadata: %s\n", error.reason);
    return 1;
} catch (const novaclr::ir::Error& error) {
    std::fprintf(stderr, "IR %08x IL_%04x: %s\n", error.token, error.il_offset, error.reason);
    return 1;
}
