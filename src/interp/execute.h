#ifndef NOVACLR_INTERP_EXECUTE_H
#define NOVACLR_INTERP_EXECUTE_H

#include "ir/program.h"

#include <cstdint>
#include <map>

namespace novaclr::aot { class WidePlan; class MixedWidePlan; class MixedWideTable; }

namespace novaclr::interp {

struct Result {
    int32_t status = 0;
    int32_t value = 0;  // Valid only on success.
    const metadata::Method* method = nullptr;  // First failure, borrows image.
    uint32_t il_offset = 0;
    const char* reason = nullptr;
    uint64_t steps = 0;
    const metadata::Method* initializer = nullptr;
    bool cached = false;
    const metadata::Image* image = nullptr;  // Owner of the failing MethodDef.
};

#ifdef NOVACLR_BCL_AUDIT
extern "C" void priority_managed(const uint8_t* source, uint32_t caller, uint32_t il, uint32_t operand,
                                 const uint8_t* target, uint32_t callee, const char* type, const char* name);
#endif

// One declaring type in one linked context. No data is shared across loads.
struct Initialization {
    enum class Phase { Cold, Running, Ready, Failed };
    Phase phase = Phase::Cold;
    bool before_field_init = false;
    std::vector<int32_t> fields;
    Result failure;
};

// Context-local static state shared across all roots and generated/interpreted
// helpers bound to the same loaded image instances. Never shared across loads.
struct StaticStore {
    struct Key {
        const metadata::Image* image;
        uint32_t type_token;
        bool operator<(const Key& other) const noexcept {
            return image < other.image || (image == other.image && type_token < other.type_token);
        }
    };
    std::map<Key, Initialization> cells;

    Initialization* cell(const ir::StaticTypeDesc& desc) {
        auto [it, inserted] = cells.try_emplace(Key{desc.image, desc.type_token});
        auto& state = it->second;
        if (inserted) {
            state.before_field_init = desc.before_field_init;
            state.fields.resize(desc.word_count, 0);
        } else if (state.before_field_init != desc.before_field_init ||
                   state.fields.size() != desc.word_count) {
            return nullptr;
        }
        return &state;
    }

    void reset() noexcept { cells.clear(); }
};

class Frame;
using Entry = int32_t (*)(Frame&);
// A dependency helper has a distinct, private return convention. The low
// word is Frame::value, the second word is committed only on success.
using WideEntry = int32_t (*)(Frame&, int32_t& high);
using Select = Entry (*)(void* user, const ir::Program& program, uint32_t index);

constexpr uint32_t depth_limit = 64;
struct Options {
    uint64_t budget = 1'000'000;
    uint32_t max_depth = depth_limit;  // May lower the limit. Entry depth is 1.
    void* user = nullptr;
    // Internal observers borrow all inputs. Called after frame setup, once
    // per actual entry. No trace allocation on ordinary ABI invocations.
    void (*on_enter)(void*, const metadata::Method&, uint32_t depth) noexcept = nullptr;
    void (*on_call)(void*, const metadata::Method& caller, const ir::Instruction& call,
                    const metadata::Method& callee) noexcept = nullptr;
    // Single-image graphs only. Linked graphs always use the interpreter.
    // Invoked once per frame before entry. nullptr selects interpretation.
    Select select = nullptr;
    // Internal VM poll after charging the call or taken backedge. The method
    // and depth describe the source frame. Scalar registers contain no roots;
    // the owner publishes any outer roots before execute() and controls GC.
    void (*on_safepoint)(void*, const metadata::Method&, const ir::Instruction&,
                         uint32_t depth) noexcept = nullptr;
    Initialization* (*initialization)(void*, const ir::Function&) noexcept = nullptr;
};

struct Execution;

// Both backends charge step() before each original IL operation. Stop on a
// false step or any nonzero call status. Set value only on normal return.
class Frame {
public:
    int32_t* const regs;
    void* const user;
    int32_t value = 0;

    [[nodiscard]] bool step(uint32_t il_offset) noexcept;
    [[nodiscard]] int32_t call(uint32_t pc) noexcept;

    // A statically linked direct edge can be inlined by the native compiler.
    // Keep the callee's own high words, diagnostic owner and nesting depth.
    // Select must authorize exactly the entry that will run, with no retry.
    template<Entry compiled>
    [[nodiscard]]
#if defined(_MSC_VER)
    __forceinline
#elif defined(__clang__) || defined(__GNUC__)
    __attribute__((always_inline))
#endif
    int32_t call_direct(uint32_t pc) {
        int32_t storage[inline_registers]{};
        CallSite site{};
        if (const auto status = prepare_direct(pc, compiled, storage, site)) {
            return status;
        }
        Frame child(execution_, *site.callee, storage, depth_ + 1);
        return child.complete(compiled(child), regs[site.instruction->dst]);
    }

    // MemberRef calls poll at the original site without creating a managed
    // callee frame. Preserve the first exception before writing the result.
    [[nodiscard]] int32_t intrinsic(uint32_t pc) noexcept;
    [[nodiscard]] int32_t field(const ir::Instruction& ins) noexcept;
    // Checked cross-assembly static field boundary shared by both backends.
    [[nodiscard]] int32_t static_field(uint32_t pc) noexcept;
    // Checked managed reference (byref) boundary shared by both backends.
    [[nodiscard]] int32_t addr_local(uint32_t pc) noexcept;
    [[nodiscard]] int32_t addr_static(uint32_t pc) noexcept;
    [[nodiscard]] int32_t load_ind(uint32_t pc) noexcept;
    [[nodiscard]] int32_t store_ind(uint32_t pc) noexcept;
    // Both backends poll immediately before a taken jump to pc or earlier.
    // For switch the selector must remain in its original register until poll.
    [[nodiscard]] int32_t backedge(uint32_t pc) noexcept;
    int32_t fail(int32_t status, const char* static_reason) noexcept;

private:
    friend struct Execution;
    static constexpr uint32_t inline_registers = 16;
    struct CallSite {
        const ir::Instruction* instruction;
        const ir::Function* callee;
    };

    [[nodiscard]] int32_t complete(int32_t status, int32_t& output) noexcept;
    [[nodiscard]] int32_t check_call(uint32_t pc, CallSite& site) noexcept;
    [[nodiscard]] int32_t prepare_direct(uint32_t pc, Entry compiled,
                                         int32_t (&storage)[inline_registers], CallSite& site);
    Frame(Execution& execution, const ir::Function& function, int32_t* registers,
          uint32_t depth) noexcept;

    Execution& execution_;
    const ir::Function& function_;
    Initialization* initialization_ = nullptr;
    uint32_t depth_;
    uint32_t il_offset_ = 0;
};

// Accepts immutable, verified IR. Check every frame descriptor once before
// selecting a backend or running an initializer. No instruction decoding in
// this check. All callbacks and input storage must remain valid until return.
[[nodiscard]] Result execute(const ir::Program& program, const int32_t* args,
                             uint32_t count, const Options& options = {}) noexcept;
[[nodiscard]] Result execute(const ir::Program& program, const ir::StaticLayout& layout,
                             StaticStore& store, const int32_t* args, uint32_t count,
                             const Options& options = {}) noexcept;
[[nodiscard]] Result execute(const ir::Program& program, const ir::StaticLayout& static_layout,
                             const ir::ByRefLayout& byref_layout, StaticStore& store,
                             const int32_t* args, uint32_t count,
                             const Options& options = {}) noexcept;

// The ordinary linked interpreter never calls Options::select. Only an
// independently bound two-image package may provide its I4 root and
// optional dependency helper entries.
class WideDispatch {
    friend class novaclr::aot::WidePlan;
    friend class novaclr::aot::MixedWidePlan;
    friend class novaclr::aot::MixedWideTable;
    static Result execute(const ir::Program& program, const int32_t* args, uint32_t count,
                          const Options& options, Entry root) noexcept;
    static Result execute(const ir::Program& program, const int32_t* args, uint32_t count,
                          const Options& options, Entry root, const std::vector<WideEntry>& helpers,
                          void (*on_interpret)(void*, uint32_t) noexcept = nullptr,
                          const ir::StaticLayout* layout = nullptr,
                          StaticStore* store = nullptr,
                          const ir::ByRefLayout* byref_layout = nullptr) noexcept;
};

}  // namespace novaclr::interp

#endif
