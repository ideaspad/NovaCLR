#ifndef NOVACLR_IR_PROGRAM_H
#define NOVACLR_IR_PROGRAM_H

#include "ir/frame_layout.h"
#include "metadata/image.h"

#include <cstddef>
#include <cstdint>
#include <vector>

namespace novaclr::metadata {
struct MemberIdentity;
}

namespace novaclr::ir {

enum class Optimization { None, CopyPropagation, RedundantConstants };

enum class Op : uint8_t {
    Nop, Const, Move,
    Add, Sub, Mul, Div, DivUn, Rem, RemUn, And, Or, Xor, Shl, Shr, ShrUn, Neg, Not,
    Ceq, Cgt, CgtUn, Clt, CltUn,
    Br, BrFalse, BrTrue, Beq, Bge, Bgt, Ble, Blt, BneUn, BgeUn, BgtUn, BleUn, BltUn,
    Call, Ret, Switch, Checked, Convert, Intrinsic, LoadStatic, StoreStatic,
    WideConst, NativeSize, LoadWideLocal, StoreWideLocal,
    LoadLocalAddr, LoadStaticAddr, LoadIndirect, StoreIndirect
};

// Conversion-only I8/native values derived from I4 need just the low word
// plus a proof of how to recover their high bits. Native values have no high
// word on Wasm32. An I8 produced from a native value may have a different
// extension on each target. Keep the proof independent of the AOT host.
enum class Extension : uint32_t {
    None, Signed64, Unsigned64, SignedNative, UnsignedNative,
    Signed64OnX64, Signed64OnWasm32,
    // An operation can produce arbitrary high bits. These cases own
    // another 32-bit non-root word at the same evaluation-stack depth.
    Pair64, PairNative,
    // IEEE-754 binary32 (1 word) and binary64 (2 words) in explicit FloatGraph scope.
    Float32, Float64,
    // Checked managed reference (byref) handle in explicit ByRefGraph scope.
    // Occupies 1 slot (opaque 1-based cell ID; 0 = null byref). Never a raw pointer.
    ByRef
};

constexpr bool native_width(Extension kind) noexcept {
    return kind == Extension::SignedNative || kind == Extension::UnsignedNative ||
           kind == Extension::PairNative;
}

constexpr bool floating(Extension kind) noexcept {
    return kind == Extension::Float32 || kind == Extension::Float64;
}

constexpr bool paired(Extension kind) noexcept {
    return kind == Extension::Pair64 || kind == Extension::PairNative || kind == Extension::Float64;
}

constexpr Extension pair_width(Extension kind) noexcept {
    return native_width(kind) ? Extension::PairNative : Extension::Pair64;
}

// Keep the original Op so that policy checks (including linked
// stateless methods) still recognize every throwing operation.
// The bridge matches both input widths and the checked opcode.
constexpr uint32_t wide_operands(Extension left, Extension right, uint32_t opcode = 0) noexcept {
    return opcode | (static_cast<uint32_t>(left) << 16) | (static_cast<uint32_t>(right) << 24);
}

constexpr bool sign_extended(Extension kind, bool word64) noexcept {
    return kind == Extension::Signed64 || (word64 ? kind == Extension::SignedNative ||
        kind == Extension::Signed64OnX64 : kind == Extension::Signed64OnWasm32);
}

constexpr Extension extension(uint32_t opcode) noexcept {
    switch (opcode) {
    case 0x6a: case 0xb9: return Extension::Signed64;      // conv.i8, conv.ovf.i8
    case 0x6e: case 0xba: case 0x85: case 0x89:           // conv.u8, ovf.u8, ovf.i8.un, ovf.u8.un
        return Extension::Unsigned64;
    case 0xd3: case 0xd4: return Extension::SignedNative;  // conv.i, conv.ovf.i
    case 0xe0: case 0xd5: case 0x8a: case 0x8b:           // conv.u, ovf.u, ovf.i.un, ovf.u.un
        return Extension::UnsignedNative;
    default: return Extension::None;
    }
}

// Equal-width integer conversions preserve all bits on success. Only a
// widening from 32 bits chooses a new sign or zero extension.
constexpr Extension converted_width(Extension from, Extension to) noexcept {
    if (from == Extension::None || to == Extension::None) return to;
    if (paired(from)) return pair_width(to);
    const bool sign64 = sign_extended(from, true);
    if (native_width(to)) return sign64 ? Extension::SignedNative : Extension::UnsignedNative;
    const bool sign32 = sign_extended(native_width(from) ? to : from, false);
    if (sign64 != sign32) return sign64 ? Extension::Signed64OnX64 : Extension::Signed64OnWasm32;
    return sign64 ? Extension::Signed64 : Extension::Unsigned64;
}

// One budget point per original IL instruction, even for optimized Nops.
// a and b are source registers (Ret reads a). Branch target is a code index.
// Call reads b consecutive registers from a, writes dst, targets a function
// index and keeps the original MethodDef, linked MemberRef or MethodSpec in immediate.
// A module initializer's local void() helper has dst = UINT32_MAX.
// Intrinsic uses the same register convention, target = original MemberRef,
// immediate = resolved intrinsic ID. Checked and Convert keep the IL opcode
// in the low byte of immediate. Convert stores its input Extension above it.
// For a narrow stloc this is the equivalent unchecked
// conversion opcode. A narrow ldarg uses the same conversion and a narrow
// Ret carries it in immediate (zero for a plain return). Original IL offsets
// and step counts are unchanged.
// Switch reads a and indexes Function::switches with target.
// WideConst stores the low and high words in immediate and target.
// LoadWideLocal and StoreWideLocal move the low word from a to dst. b
// is the absolute register of the local or argument high word. A load
// pushes the verified pair width. A store materializes the source
// Extension recorded in immediate.
// NativeSize stores the verified TypeRef token in immediate and its native
// element type in target. Its I4 result depends on the execution target.
// LoadLocalAddr creates a checked byref cell for argument/local slot a
// (paired high register in b, or UINT32_MAX) with pointee ElementType in target.
// LoadStaticAddr creates a checked byref cell for StaticLayout::fields[target]
// (b = 1 if read-only/initonly) with original FieldDef/MemberRef in immediate.
// LoadIndirect dereferences byref register a into dst (ElementType in target,
// IL opcode in immediate). StoreIndirect writes register b (Extension in dst)
// through byref register a (ElementType in target, IL opcode in immediate).
struct Instruction {
    Op op = Op::Nop;
    uint32_t il_offset = 0;
    uint32_t dst = 0;
    uint32_t a = 0;
    uint32_t b = 0;
    uint32_t target = 0;
    uint32_t immediate = 0;
};

// Constants, tokens and field operands can also set the high bytes of
// immediate. Only arithmetic, comparisons, dup and conversions use them
// for width information. The left operand of a wide operation is never I4.
constexpr bool has_wide_operands(const Instruction& ins) noexcept {
    return (ins.immediate >> 16) != 0 &&
           ((ins.op >= Op::Move && ins.op <= Op::BltUn) || ins.op == Op::Checked || ins.op == Op::Convert);
}

struct Block {
    uint32_t begin;  // Inclusive code index.
    uint32_t end;    // Exclusive code index.
    uint32_t entry_height;  // All slots are i32.
};

// A borrowed view of a verified, ordinary static MethodDef. Slot zero
// is the result. Slots are I4, I8 or U8. The explicit mixed-integer graph
// also accepts native integers, U4, Boolean, Char, I1, U1, I2 and U2. I1
// and I2 sign extend from narrow storage. Native pairs keep target width.
// Local calls and the separately bound wide bridge use this convention.
// No generated or ABI entry accepts the extra words.
struct WideSignature {
    const uint8_t* slots = nullptr;
    uint32_t parameter_count = 0;
    explicit operator bool() const noexcept { return slots != nullptr; }
    Extension pair(uint32_t slot) const noexcept;
    bool wide(uint32_t slot) const noexcept;
    stack::Kind result_kind() const noexcept;
};

struct ByRefSlot {
    uint8_t element_type = 0;
    bool byref = false;
    bool read_only = false;
    bool out_param = false;
    bool operator==(const ByRefSlot& other) const noexcept {
        return element_type == other.element_type && byref == other.byref &&
               read_only == other.read_only && out_param == other.out_param;
    }
    bool operator!=(const ByRefSlot& other) const noexcept { return !(*this == other); }
};

struct ByRefFunctionSig {
    std::vector<ByRefSlot> slots;
    bool has_byref() const noexcept {
        for (size_t i = 1; i < slots.size(); ++i)
            if (slots[i].byref) return true;
        return false;
    }
    bool returns_void() const noexcept {
        return !slots.empty() && slots[0].element_type == 0x01u;
    }
    Extension slot_extension(uint32_t slot) const noexcept;
    bool wide(uint32_t slot) const noexcept { return paired(slot_extension(slot)); }
    stack::Kind result_kind() const noexcept;
};

struct ByRefLayout {
    std::vector<ByRefFunctionSig> functions;
};

struct Function {
    const metadata::Method* method = nullptr;
    uint32_t register_count = 0;  // Kept in sync with frame for existing artifact records.
    std::vector<Instruction> code;
    std::vector<Block> blocks;  // Reachable blocks. Successors follow the final instruction.
    // Ordered code indices. Selectors outside the table fall through to pc+1.
    std::vector<std::vector<uint32_t>> switches;
    const metadata::Image* image = nullptr;
    // Only linked graphs may have an implicit, verified void initializer.
    uint32_t initializer = UINT32_MAX;
    bool initializer_body = false;
    bool bootstrap = false;
    uint32_t generic_arity = 0;  // Nonzero only for an all-Int32 method closure.
    uint32_t module_initializer = UINT32_MAX;
    FrameLayout frame;

    // Evaluation register r has its high word at r + frame.stack_capacity.
    // High words of paired locals follow that verified suffix, one per local.
    // A wide helper reserves a final argument_count words indexed by
    // argument number. Low words and call operands stay contiguous.
    uint32_t high_words() const noexcept { return verified_high_words_; }
    bool returns_pair() const noexcept {
        return wide_signature().wide(0) || byref_returns_pair();
    }
    WideSignature wide_signature() const noexcept;
    // Package binding also needs the exact signature of scalar integer helpers.
    // These have no argument high words in the interpreter.
    WideSignature integer_signature() const noexcept;
    ByRefFunctionSig byref_signature() const noexcept;
    bool byref_returns_pair() const noexcept;

private:
    friend class ProgramCompiler;
    friend bool is_valid_frame(const Function&) noexcept;
    // The public layout and the legacy register count can be overwritten
    // together. Keep the actual IL peak independent of both consumers.
    uint32_t verified_stack_capacity_ = UINT32_MAX;
    uint32_t verified_high_words_ = 0;
};

// Constant-time check against the owning MethodDef and the peak measured
// before optimization. The verified code must remain immutable.
bool is_valid_frame(const Function& function) noexcept;

struct Program {
    std::vector<Function> functions;  // Entry first. Borrows immutable image metadata.
    bool linked = false;  // Always excludes single-image backend selection.

    // Call indices belong to the image and MethodDef selected at lowering.
    bool owns_frame(size_t index) const noexcept;

private:
    friend class ProgramCompiler;
    struct Owner {
        const metadata::Image* image;
        const metadata::Method* method;
    };
    std::vector<Owner> owners_;
    bool compiled_linked_ = false;
};

struct Error {
    int32_t status;
    uint32_t token;
    uint32_t il_offset;
    const char* reason;
    const metadata::Image* image = nullptr;  // Borrowed on linked verification errors.
    // Preserve the original failure while crossing a managed call boundary.
    const metadata::Image* caller_image = nullptr;
    uint32_t caller_token = 0;
    uint32_t caller_il = 0;
};

// Each TypeDef belongs to its own image. The load context must prove the
// path from the referenced type to the actual declaration.
struct MemberDeclaration {
    const metadata::Image* image = nullptr;
    const metadata::Method* method = nullptr;
    const metadata::Image* reference_image = nullptr;
    uint32_t referenced_type = 0;
    uint32_t declaring_type = 0;
};

// The owning load context enforces assembly identity, type forwarding and
// visibility. Resolve an ordinary MemberRef before considering an intrinsic.
// A successful resolution with both outputs null alone permits legacy lookup.
// Returned images and methods must stay immutable for the program lifetime.
struct Linker {
    void* user = nullptr;
    int32_t (*resolve)(void*, const metadata::Image& caller, uint32_t member_ref,
                       const metadata::MemberIdentity&, const metadata::Image*& target,
                       const metadata::Method*& method) = nullptr;
    const metadata::Method* (*initializer)(void*, const metadata::Image&,
                                           const metadata::Method&) = nullptr;
    // Resolve a declaring type's i32 FieldDef to its context-local slot.
    int32_t (*field)(void*, const metadata::Image&, const metadata::Method&,
                     uint32_t token, uint32_t& slot) = nullptr;
    const metadata::Method* (*module_initializer)(void*, const metadata::Image&) = nullptr;
    // Verify a local or external MethodSpec in its caller's generic context. The
    // resolved method stays open in metadata. The resolver must validate
    // every parameter, return slot and local after Int32 substitution.
    int32_t (*generic_i32)(void*, const metadata::Image&, uint32_t method_spec,
                          uint32_t caller_arity, const metadata::Image*& target,
                          const metadata::Method*& method, uint32_t& arity) = nullptr;
    uint32_t max_functions = UINT32_MAX;
    // Optional replacement for resolve. A null request denotes a TypeSpec
    // parent whose identity and constraints must be closed by this callback.
    // Only ordinary Int32 methods on a non-generic owner can be returned.
    int32_t (*declaration)(void*, const metadata::Image&, uint32_t token,
                           uint32_t caller_arity, const metadata::MemberIdentity* request,
                           MemberDeclaration&) = nullptr;
    // An optional resolver can leave local graphs eligible for AOT when
    // every MemberRef uses the ordinary intrinsic fallback.
    bool optional_resolver = false;
};

Program compile_linked(const metadata::Image& image, const metadata::Method& entry,
                       const Linker& linker, Optimization optimization = Optimization::None);

// MixedInteger permits Boolean, Char, I1, U1, I2, U2, I4, U4 and native
// integer edges alongside I8/U8 between named dependencies. FloatGraph
// additionally opts in to IEEE-754 Single (R4) and Double (R8) edges and locals.
// StaticGraph further opts in to cross-assembly static fields (ldsfld/stsfld)
// and lazy/ordered type & module initialization (.cctor).
// ByRefGraph further opts in to checked managed references (ref/in/out,
// ldloca/ldarga/ldsflda and ldind/stind) with zero raw host pointers.
enum class IntegerScope { DirectWide, ChainedWide, MixedInteger, FloatGraph, StaticGraph, ByRefGraph };
Program compile_wide_graph(const metadata::Image& image, const metadata::Method& entry,
                           const std::vector<const metadata::Image*>& dependencies, const Linker& linker,
                           Optimization optimization, IntegerScope scope);

// Immutable static-type and static-field layout produced for a verified
// StaticGraph root. Indices are scoped to that root's Program; runtime cells
// are keyed by exact (image, type_token) across roots in one context.
struct StaticTypeDesc {
    const metadata::Image* image = nullptr;
    uint32_t type_token = 0;
    uint32_t cctor_function = UINT32_MAX;
    uint32_t module_cctor_type = UINT32_MAX;
    bool before_field_init = false;
    uint32_t word_count = 0;
};

struct StaticFieldDesc {
    uint32_t type_index = 0;
    uint32_t field_token = 0;
    uint32_t word_offset = 0;
    uint8_t element_type = 0;
    bool init_only = false;
};

struct StaticLayout {
    std::vector<StaticTypeDesc> types;
    std::vector<StaticFieldDesc> fields;
    std::vector<uint32_t> function_type;
    std::vector<uint32_t> function_module_type;
};

struct ResolvedStaticField {
    const metadata::Image* image = nullptr;
    uint32_t type_token = 0;
    uint32_t field_token = 0;
    uint32_t word_offset = 0;
    uint32_t type_word_count = 0;
    uint8_t element_type = 0;
    bool init_only = false;
    bool before_field_init = false;
    const metadata::Method* type_cctor = nullptr;
    const metadata::Method* module_cctor = nullptr;
};

struct ResolvedStaticOwner {
    uint32_t type_token = 0;
    uint32_t type_word_count = 0;
    bool before_field_init = false;
    const metadata::Method* type_cctor = nullptr;
    const metadata::Method* module_cctor = nullptr;
};

struct StaticLinker {
    void* user = nullptr;
    int32_t (*resolve_field)(void*, const metadata::Image& caller, const metadata::Method& method,
                             uint32_t token, bool write, ResolvedStaticField& out) = nullptr;
    int32_t (*resolve_owner)(void*, const metadata::Image& image, const metadata::Method& method,
                             ResolvedStaticOwner& out) = nullptr;
};

struct ByRefLinker {
    void* user = nullptr;
    int32_t (*resolve_params)(void*, const metadata::Image& image, const metadata::Method& method,
                              std::vector<ByRefSlot>& slots) = nullptr;
};

Program compile_static_graph(const metadata::Image& image, const metadata::Method& entry,
                             const std::vector<const metadata::Image*>& dependencies,
                             const Linker& linker, const StaticLinker& static_linker,
                             StaticLayout& layout, Optimization optimization = Optimization::None);

Program compile_byref_graph(const metadata::Image& image, const metadata::Method& entry,
                            const std::vector<const metadata::Image*>& dependencies,
                            const Linker& linker, const StaticLinker& static_linker,
                            const ByRefLinker& byref_linker, StaticLayout& static_layout,
                            ByRefLayout& byref_layout, Optimization optimization = Optimization::None);

// Separate from the ordinary linked path. A verified I4 root calls only
// wide MemberRefs in this exact dependency. The VM must bind both images,
// check the complete stateless graph and keep the images immutable.
Program compile_wide_bridge(const metadata::Image& image, const metadata::Method& entry,
                            const metadata::Image& dependency, const Linker& linker,
                            Optimization optimization = Optimization::None);
// A closed group allows MemberRefs only from the root. Each dependency
// may use its own MethodDefs, never a second hop to another image.
Program compile_wide_group(const metadata::Image& image, const metadata::Method& entry,
                           const std::vector<const metadata::Image*>& dependencies, const Linker& linker,
                           Optimization optimization = Optimization::None);
// Explicit chain mode also accepts MemberRefs between named dependencies.
// The VM resolves each from its own metadata scope and verifies closure.
Program compile_wide_chain(const metadata::Image& image, const metadata::Method& entry,
                           const std::vector<const metadata::Image*>& dependencies, const Linker& linker,
                           Optimization optimization = Optimization::None);

// Return the graph indices of explicitly requested I4 MethodDefs reached
// directly from interpreted I8/U8 helpers. A token never adds a new root.
// The first roots functions are the only starting points for reachability.
std::vector<uint32_t> wide_callback_indices(const metadata::Image& image, const Program& program,
                                            size_t roots, const std::vector<uint32_t>& tokens);

// Caller validates the generic signature and slot types separately.
// This lowering never follows a token operand.
Program compile_generic_leaf(const metadata::Image& image, const metadata::Method& entry);

// Verifies the reachable call graph before returning. Throws Error for bad or
// unsupported IL. The image and its methods must remain stable for the program.
Program compile(const metadata::Image& image, const metadata::Method& entry,
                Optimization optimization = Optimization::None);
// Multiple roots in first-seen order, followed by transitive call targets.
Program compile(const metadata::Image& image, const std::vector<const metadata::Method*>& entries,
                Optimization optimization = Optimization::None);

}  // namespace novaclr::ir

#endif
