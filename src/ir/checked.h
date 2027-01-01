#ifndef NOVACLR_IR_CHECKED_H
#define NOVACLR_IR_CHECKED_H

#include <cstddef>
#include <cstdint>
#include <vector>

namespace novaclr::ir {

// R1 has one register kind, a 32-bit pattern. Signedness belongs to the
// operation. Registers are numbered from zero, unused operands are zero.
enum class Op : std::uint16_t {
    Nop, ConstI32, Move,
    Add, Sub, Mul, And, Or, Xor, Shl, Shr, ShrUn, Neg, Not,
    Ceq, Cgt, CgtUn, Clt, CltUn,
    Br, Brtrue, Brfalse, Beq, BneUn, Bge, BgeUn, Bgt, BgtUn, Ble, BleUn, Blt, BltUn,
    Ret, Call, LoadStatic, StoreStatic, RetVoid,
    ConvU1, ConvI1, ConvU2, ConvI2, ConvI, ConvU, ConvI4,
    Add64, Sub64, Mul64, And64, Xor64, Or64, Not64, Neg64,
    Shl64, Shr64, ShrUn64, AddNativeI32, SubNativeI32, RemUn64,
    Bge64, Bgt64, Ble64, Blt64, Cgt64, Clt64,
    ConstF32, ConstF64, ConstI64, Move64, NegF32, NegF64,
    I32ToF32, U32ToF32, I64ToF32, U64ToF32, I32ToF64, U32ToF64, I64ToF64, U64ToF64,
    F32ToF64, F64ToF32,
    F32ToI8, F32ToU8, F32ToI16, F32ToU16, F32ToI32, F32ToU32, F32ToI64, F32ToU64,
    F64ToI8, F64ToU8, F64ToI16, F64ToU16, F64ToI32, F64ToU32, F64ToI64, F64ToU64,
    Div, Rem, // Operation families only. Never emitted without operand widths.
    // Four adjacent representations per binary family, ordered by operand widths.
    AddF32, AddF32F64, AddF64F32, AddF64,
    SubF32, SubF32F64, SubF64F32, SubF64,
    MulF32, MulF32F64, MulF64F32, MulF64,
    DivF32, DivF32F64, DivF64F32, DivF64,
    RemF32, RemF32F64, RemF64F32, RemF64,
    CeqF32, CeqF32F64, CeqF64F32, CeqF64,
    CgtF32, CgtF32F64, CgtF64F32, CgtF64,
    CgtUnF32, CgtUnF32F64, CgtUnF64F32, CgtUnF64,
    CltF32, CltF32F64, CltF64F32, CltF64,
    CltUnF32, CltUnF32F64, CltUnF64F32, CltUnF64,
    BeqF32, BeqF32F64, BeqF64F32, BeqF64,
    BneUnF32, BneUnF32F64, BneUnF64F32, BneUnF64,
    BgeF32, BgeF32F64, BgeF64F32, BgeF64,
    BgeUnF32, BgeUnF32F64, BgeUnF64F32, BgeUnF64,
    BgtF32, BgtF32F64, BgtF64F32, BgtF64,
    BgtUnF32, BgtUnF32F64, BgtUnF64F32, BgtUnF64,
    BleF32, BleF32F64, BleF64F32, BleF64,
    BleUnF32, BleUnF32F64, BleUnF64F32, BleUnF64,
    BltF32, BltF32F64, BltF64F32, BltF64,
    BltUnF32, BltUnF32F64, BltUnF64F32, BltUnF64,
    Managed
};

// Resource has a closed pointer signature but carries only a revocable
// read-only window. Its slot bits are never a native address.
enum class Kind : std::uint8_t { Void, I32, NativeInt, Ref, ByRef, Value, I64, Function, Resource, F32, F64, TypedRef };

inline constexpr Op floating_families[] = {
    Op::Add, Op::Sub, Op::Mul, Op::Div, Op::Rem, Op::Ceq, Op::Cgt, Op::CgtUn, Op::Clt, Op::CltUn,
    Op::Beq, Op::BneUn, Op::Bge, Op::BgeUn, Op::Bgt, Op::BgtUn, Op::Ble, Op::BleUn, Op::Blt, Op::BltUn
};

constexpr bool floating_binary(Op op) noexcept {
    return op >= Op::AddF32 && op <= Op::BltUnF64;
}

constexpr bool floating_branch(Op op) noexcept {
    return op >= Op::BeqF32 && op <= Op::BltUnF64;
}

constexpr std::uint32_t floating_index(Op op) noexcept {
    return static_cast<std::uint32_t>(op) - static_cast<std::uint32_t>(Op::AddF32);
}

static_assert(floating_index(Op::BltUnF64) + 1 == 4 * sizeof(floating_families) / sizeof(Op));

// A missing transfer rule yields a non-encodable value, never a silent Nop.
constexpr Op floating_op(Op family, Kind left, Kind right) noexcept {
    if ((left == Kind::F32 || left == Kind::F64) && (right == Kind::F32 || right == Kind::F64)) {
        unsigned index = static_cast<unsigned>(Op::AddF32);
        for (const auto item : floating_families) {
            if (item == family) {
                return static_cast<Op>(index + (left == Kind::F64 ? 2u : 0u) +
                                       (right == Kind::F64 ? 1u : 0u));
            }
            index += 4;
        }
    }
    return static_cast<Op>(UINT16_MAX);
}

struct ValueType {
    Kind kind = Kind::Void;
    std::uint32_t type = 0; // Closed type id. ByRef uses the referent; Ref 0 is null.
    bool readonly_byref = false; // Controlled mutability. Never strengthen to writable.
};

// Facts apply only under the current plan's entry assumptions. Array denotes
// a non-null vector of exactly bits elements, never object identity.
enum class FactKind : std::uint8_t {
    Unknown, I32, Array, NonNull, TypeToken, Type, NativeUInt32, Null, Fresh,
    StringLiteral, // Non-null. bits is the exact UTF-16 length, never identity.
    InitialByte, // Private local address, valid only for an immediate entry load.
    MaybeArray, // May be null. Unknown length. Exact element id if non-null.
    SpanLength, // Exact length only. Never an alias or a writable grant.
    NonEmptyString,
    TypedReferent, // Exact type tag only. Never an address or an owner.
    ActiveArgumentHandle, ActiveIterator, NonEmptyIterator,
    NonzeroWord, // Truth only. No arithmetic value or ordering.
    I32AtLeast, // Signed lower bound on a normal return. Never an exact integer.
    NativeLength, // Symbolic ldlen with a method-local relation key.
    BelowUnsigned, // Unsigned value strictly below bits (> 0), with signed lower bound in high_bits.
    MaybeReference, // Exact class if non-null. No identity or truth value.
    MaybeReducedArray, // May be null; if non-null, SZArray of integral/enum in reduced class bits.
    F32, // Exact IEEE-754 binary32 pattern in bits (high_bits == 0). Never an integer predicate.
    F64, // Exact IEEE-754 binary64 pattern in bits (low) and high_bits (high). Never an integer predicate.
    MaybeType // Possibly-null RuntimeType instance with unknown represented type.
};

struct Fact {
    FactKind kind = FactKind::Unknown;
    std::uint32_t bits = 0;
    std::uint32_t element_type = 0; // Exact vector element id under the corresponding fact.
    std::uint32_t object_type = 0; // Exact class under the corresponding reference fact.
    std::uint32_t length_key = 0; // Method-local relation, never transferable by identity.
    // Positive keys form one chain of nonnegative mathematical integers
    // within this method invocation. Keys on vectors denote their lengths.
    std::uint32_t order_key = 0;
    std::uint32_t high_bits = 0; // High 32 bits for FactKind::F64; lower bound for BelowUnsigned; zero otherwise.
};

inline bool operator==(Fact a, Fact b) {
    return a.kind == b.kind && a.bits == b.bits && a.element_type == b.element_type &&
           a.object_type == b.object_type && a.length_key == b.length_key &&
           a.order_key == b.order_key && a.high_bits == b.high_bits;
}

constexpr bool valid_below_unsigned(Fact value) noexcept {
    if (value.kind != FactKind::BelowUnsigned || value.bits == 0) {
        return false;
    }
    if (value.bits <= 0x80000000u) {
        return value.high_bits < value.bits;
    }
    return value.high_bits == 0 || (value.high_bits >= 0x80000000u && value.high_bits < value.bits);
}

// Loop/cycle widening for fixpoint drivers when a BelowUnsigned interval grows.
// Soundly drops the rising upper bound to the enclosing signed lower bound.
inline Fact widen_fact(Fact old, Fact joined) noexcept {
    if (!valid_below_unsigned(joined)) {
        return joined;
    }
    bool grew = old.kind == FactKind::I32;
    if (!grew && valid_below_unsigned(old)) {
        const auto old_lo = old.bits <= 0x80000000u ? old.high_bits
                          : (old.high_bits ? old.high_bits : 0x80000000u);
        const auto new_lo = joined.bits <= 0x80000000u ? joined.high_bits
                          : (joined.high_bits ? joined.high_bits : 0x80000000u);
        grew = joined.bits > old.bits || (new_lo ^ 0x80000000u) < (old_lo ^ 0x80000000u);
    }
    if (!grew) {
        return joined;
    }
    if (joined.bits <= 0x80000000u) {
        return {FactKind::I32AtLeast, joined.high_bits, 0, 0, joined.length_key, joined.order_key, 0};
    }
    if (joined.high_bits >= 0x80000000u) {
        return {FactKind::I32AtLeast, joined.high_bits, 0, 0, joined.length_key, joined.order_key, 0};
    }
    return {};
}

// Length and element identity are independent of non-nullness.
inline Fact meet_fact(Fact a, Fact b) {
    if (a.order_key != b.order_key) a.order_key = b.order_key = 0;
    if (a.length_key != b.length_key) {
        a.length_key = b.length_key = 0;
    }
    // With no shared relation, symbolic native lengths have no remaining payload.
    if (!a.length_key && !a.order_key &&
        (a.kind == FactKind::NativeLength || b.kind == FactKind::NativeLength)) {
        return {};
    }
    if (a == b) {
        return a;
    }
    if (a.kind == FactKind::Type && b.kind == FactKind::Type) {
        return {FactKind::Type, 0};
    }
    if ((a.kind == FactKind::Type || a.kind == FactKind::MaybeType) &&
        (b.kind == FactKind::Type || b.kind == FactKind::MaybeType || b.kind == FactKind::Null)) {
        return {FactKind::MaybeType};
    }
    if (a.kind == FactKind::Null && (b.kind == FactKind::Type || b.kind == FactKind::MaybeType)) {
        return {FactKind::MaybeType};
    }
    // A lazy initializer can join a field load and a new instance. Keep
    // only the one possible non-null class, never a particular object.
    const auto reference_class = [](Fact value) {
        return value.kind == FactKind::MaybeReference || value.kind == FactKind::NonNull ||
               value.kind == FactKind::Fresh ? value.object_type : 0u;
    };
    if (a.kind == FactKind::Null && reference_class(b)) {
        return {FactKind::MaybeReference, 0, 0, b.object_type};
    }
    if (b.kind == FactKind::Null && reference_class(a)) {
        return {FactKind::MaybeReference, 0, 0, a.object_type};
    }
    if ((a.kind == FactKind::MaybeReference || b.kind == FactKind::MaybeReference) &&
        reference_class(a) && reference_class(a) == reference_class(b)) {
        return {FactKind::MaybeReference, 0, 0, a.object_type};
    }
    // Exact join on the product lattice (signed lower bound L, exclusive unsigned upper bound U).
    // Preserves associativity, monotonicity, subsumption, positive lower bounds, and BelowUnsigned bounds.
    const auto integer_bounds = [](Fact f, std::uint32_t& low, std::uint64_t& upper) noexcept {
        if (f.kind == FactKind::I32) {
            low = f.bits;
            upper = std::uint64_t{f.bits} + 1u;
            return true;
        }
        if (f.kind == FactKind::I32AtLeast) {
            low = f.bits;
            upper = f.bits < 0x80000000u ? UINT64_C(0x80000000) : UINT64_C(0x100000000);
            return true;
        }
        if (valid_below_unsigned(f)) {
            low = f.bits <= 0x80000000u ? f.high_bits : (f.high_bits ? f.high_bits : 0x80000000u);
            upper = f.bits;
            return true;
        }
        return false;
    };
    std::uint32_t low_a = 0, low_b = 0;
    std::uint64_t up_a = 0, up_b = 0;
    if (integer_bounds(a, low_a, up_a) && integer_bounds(b, low_b, up_b)) {
        const std::uint32_t low = (low_a ^ 0x80000000u) < (low_b ^ 0x80000000u) ? low_a : low_b;
        std::uint64_t up = up_a >= up_b ? up_a : up_b;
        if (low < 0x80000000u) {
            if (up > UINT64_C(0x80000000)) up = UINT64_C(0x80000000);
            if (up == std::uint64_t{low} + 1u) {
                return {FactKind::I32, low, 0, 0, a.length_key, a.order_key, 0};
            }
            if (up == UINT64_C(0x80000000)) {
                return {FactKind::I32AtLeast, low, 0, 0, a.length_key, a.order_key, 0};
            }
            return {FactKind::BelowUnsigned, static_cast<std::uint32_t>(up), 0, 0,
                    a.length_key, a.order_key, low};
        }
        if (up <= UINT64_C(0x80000000)) {
            if (up == 1u) {
                return {FactKind::I32, 0, 0, 0, a.length_key, a.order_key, 0};
            }
            if (up == UINT64_C(0x80000000)) {
                return {FactKind::I32AtLeast, 0, 0, 0, a.length_key, a.order_key, 0};
            }
            return {FactKind::BelowUnsigned, static_cast<std::uint32_t>(up), 0, 0,
                    a.length_key, a.order_key, 0};
        }
        if (up <= std::uint64_t{low}) {
            return {FactKind::I32AtLeast, 0, 0, 0, a.length_key, a.order_key, 0};
        }
        if (up == UINT64_C(0x100000000)) {
            return {FactKind::I32AtLeast, low, 0, 0, a.length_key, a.order_key, 0};
        }
        return {FactKind::BelowUnsigned, static_cast<std::uint32_t>(up), 0, 0,
                a.length_key, a.order_key, low == 0x80000000u ? 0u : low};
    }
    if ((a.kind == FactKind::ActiveIterator && b.kind == FactKind::NonEmptyIterator) ||
        (a.kind == FactKind::NonEmptyIterator && b.kind == FactKind::ActiveIterator)) {
        return {FactKind::ActiveIterator};
    }
    const auto nonempty = [](Fact f) {
        return f.kind == FactKind::NonEmptyString || (f.kind == FactKind::StringLiteral && f.bits);
    };
    if (nonempty(a) && nonempty(b)) {
        return {FactKind::NonEmptyString};
    }
    const auto nonnull = [](Fact f) {
        return f.kind == FactKind::NonNull || f.kind == FactKind::Array || f.kind == FactKind::Fresh ||
               f.kind == FactKind::StringLiteral || f.kind == FactKind::NonEmptyString;
    };
    const auto element = a.element_type == b.element_type ? a.element_type : 0u;
    if (nonnull(a) && nonnull(b)) {
        if (a.kind == FactKind::Array && b.kind == FactKind::Array && a.bits == b.bits) {
            return {FactKind::Array, a.bits, element, 0, a.length_key, a.order_key};
        }
        const auto object = a.object_type == b.object_type ? a.object_type : 0u;
        const auto zero_key = [](Fact f) {
            return f.kind == FactKind::Array || f.kind == FactKind::StringLiteral ||
                   (f.kind == FactKind::NonNull && f.bits == 0);
        };
        const bool same_field = a.kind == FactKind::NonNull && b.kind == FactKind::NonNull &&
                                a.bits != 0 && a.bits == b.bits;
        const bool keep_rel = same_field || (zero_key(a) && zero_key(b));
        return {FactKind::NonNull, same_field ? a.bits : 0u, element, object,
                keep_rel ? a.length_key : 0u, keep_rel ? a.order_key : 0u};
    }
    if (a.kind == FactKind::Null && b.element_type) {
        return {FactKind::MaybeArray, 0, b.element_type};
    }
    if (b.kind == FactKind::Null && a.element_type) {
        return {FactKind::MaybeArray, 0, a.element_type};
    }
    if (element && (a.kind == FactKind::MaybeArray || b.kind == FactKind::MaybeArray)) {
        return {FactKind::MaybeArray, 0, element};
    }
    if (a.kind == FactKind::Null && b.kind == FactKind::MaybeReducedArray && b.bits) {
        return {FactKind::MaybeReducedArray, b.bits};
    }
    if (b.kind == FactKind::Null && a.kind == FactKind::MaybeReducedArray && a.bits) {
        return {FactKind::MaybeReducedArray, a.bits};
    }
    if (a.kind == FactKind::MaybeReducedArray && b.kind == FactKind::MaybeReducedArray &&
        a.bits && a.bits == b.bits) {
        return {FactKind::MaybeReducedArray, a.bits};
    }
    return {};
}

// Callers establish equal frame or argument shapes before merging. A
// conflicting field snapshot also invalidates every potential alias.
inline bool meet_facts(std::vector<Fact>& existing, const std::vector<Fact>& incoming) {
    bool changed = false;
    bool aliased = false;
    for (std::size_t i = 0; i < existing.size(); ++i) {
        const auto a = existing[i], b = incoming[i];
        if (!(a == b)) {
            aliased = aliased || a.kind == FactKind::Fresh || b.kind == FactKind::Fresh;
            existing[i] = meet_fact(a, b);
            changed = changed || !(a == existing[i]);
        }
    }
    if (aliased) {
        for (auto& item : existing) {
            if (item.kind == FactKind::Fresh) {
                item = {FactKind::NonNull, 0, 0, item.object_type};
                changed = true;
            }
        }
    }
    return changed;
}

struct BranchProof {
    std::uint32_t il_offset;
    Op op;
    Fact left, right;
    bool taken;
    std::uint32_t target_il;
    std::uint32_t fallthrough_il;
};

enum class ManagedOp : std::uint8_t {
    Copy, Address, Null, NewArray, ArrayLength, ElementAddress, LoadElement, StoreElement,
    NewObject, LoadField, StoreField, FieldAddress, LoadStatic, StoreStatic, StaticAddress,
    LoadIndirect, StoreIndirect, InitObject, Call, CallVirt, Return,
    IsInstance, CastClass, Box, UnboxAny, Throw, Rethrow, Leave, EndFilter, EndFinally,
    AddOvf, SubOvf, MulOvf, TypeToken, SizeOf, LoadString, Switch, LocalAlloc,
    LoadFunction, LoadVirtualFunction, NewDelegate, InvokeDelegate, CallIndirect,
    ResourceScale, ResourceAdd, Numeric,
    CopyBlock, InitBlock, CopyObject, Unbox, Break,
    MkRefAny, RefAnyVal, RefAnyType, Arglist,
    AddressNull, AddressCast, AddressScale, AddressAdd, AddressSub, AddressLoad
};

// A Jump forwards the current arguments. A Tail consumes the evaluation
// stack. Neither returns to this frame after entering its callee.
enum class CallTransfer : std::uint8_t { Normal, Jump, Tail };

// Typed operations that may require VM exception dispatch. Never use the
// original CIL byte as an executable selector.
enum class Numeric : std::uint8_t {
    None, Div, DivUn, Rem, RemUn, AddOvfUn, SubOvfUn, MulOvfUn, Ckfinite,
    ConvOvfI1, ConvOvfU1, ConvOvfI2, ConvOvfU2, ConvOvfI4, ConvOvfU4,
    ConvOvfI8, ConvOvfU8, ConvOvfI, ConvOvfU,
    ConvOvfI1Un, ConvOvfU1Un, ConvOvfI2Un, ConvOvfU2Un, ConvOvfI4Un, ConvOvfU4Un,
    ConvOvfI8Un, ConvOvfU8Un, ConvOvfIUn, ConvOvfUUn,
    MulOvfUnNativeI32
};

constexpr unsigned numeric_inputs(Numeric op) noexcept {
    if ((op >= Numeric::Div && op <= Numeric::MulOvfUn) || op == Numeric::MulOvfUnNativeI32) return 2;
    if (op >= Numeric::Ckfinite && op <= Numeric::ConvOvfUUn) return 1;
    return 0;
}

// Void means no valid signature. A binary input kind applies to both operands.
constexpr Kind numeric_result(Numeric op, Kind source) noexcept {
    const bool integer = source == Kind::I32 || source == Kind::I64 || source == Kind::NativeInt;
    const bool real = source == Kind::F32 || source == Kind::F64;
    if (!numeric_inputs(op) || (!integer && !real)) return Kind::Void;
    if (op == Numeric::MulOvfUnNativeI32) return source == Kind::NativeInt ? Kind::NativeInt : Kind::Void;
    if (numeric_inputs(op) == 2) return integer ? source : Kind::Void;
    if (op == Numeric::Ckfinite) return real ? source : Kind::Void;
    switch (op) {
    case Numeric::ConvOvfI8: case Numeric::ConvOvfU8:
    case Numeric::ConvOvfI8Un: case Numeric::ConvOvfU8Un:
        return Kind::I64;
    case Numeric::ConvOvfI: case Numeric::ConvOvfU:
    case Numeric::ConvOvfIUn: case Numeric::ConvOvfUUn:
        return Kind::NativeInt;
    default:
        return Kind::I32;
    }
}

// symbol is a plan method id (call/constructor), field id (fields), or
// type id (type tokens). 0 means no symbol. An ordinary call has service
// zero and no explicit host callback authorization.
// Method parameters exclude this. Void owner means static. NewObject returns
// owner. Array operations use owner for array and value for element.
struct ManagedBinding {
    std::uint32_t symbol = 0;
    ValueType owner;
    ValueType value;
    std::vector<ValueType> parameters;
    std::uint32_t service = 0;
    std::uint32_t constrained_type = 0;
    std::uint32_t receiver_type = 0; // Static incoming upper bound, not a devirtualization proof.
    bool constructor = false;
    bool delegate = false; // Exact runtime delegate constructor or Invoke.
    std::uint32_t function = 0; // Verified MethodId. Never a native address.
    std::uint32_t string_length = UINT32_MAX; // Unknown unless supplied by the literal binder.
    // Proven by the binder, not inferred from an Out flag. The byref is
    // never read or escaped before a whole write on every normal return.
    bool writes_last_argument = false;
    bool writes_receiver = false; // Certified value constructor starts with a whole write.
    Numeric numeric = Numeric::None; // Only ManagedOp::Numeric, value.kind is the input width.
    std::uint8_t unaligned = 0; // Explicit alignment 1, 2 or 4. Zero means no prefix.
    bool readonly_element = false; // Only readonly. ldelema may create this address.
    CallTransfer transfer = CallTransfer::Normal; // Only a direct managed call can replace a frame.
    std::uint32_t vararg_start = UINT32_MAX; // First optional parameter of a static call.
    bool returns_typed_reference = false; // Authenticated active-frame producer only.
    bool argument_frame = false; // Checked use of an active argument frame.
    bool nonzero_result = false; // Authenticated field or call with proven input state.
    bool host_callback = false; // Authorized direct MethodId only. No host address is retained.
    bool readonly_field = false; // Read-only ldflda on an initonly instance field outside owner .ctor.
    bool readonly_receiver = false; // Direct value-type Call or constrained virtual CallVirt proven read-only on receiver.
};

struct Root {
    std::uint32_t slot;
    ValueType value;
};

// Op::Managed has x=source, y=site index, z=count. Consecutive inputs are
// read before committing destination. Copy and Address name their actual
// source and destination explicitly. A void result has no destination.
struct ManagedSite {
    ManagedOp op;
    ManagedBinding binding;
    std::uint32_t il_offset;
    std::uint32_t source, count, destination;
    ValueType result;
    std::vector<Root> roots; // Live references, borrows and resource windows before executing.
    std::vector<Fact> input_facts; // Ordered call inputs. NewObject excludes implicit this.
    std::vector<std::uint32_t> switch_targets; // Absolute IL offsets, in selector order.
    std::uint64_t switch_selector = UINT64_C(0x100000000); // Out of uint32 range means unknown.
    std::uint32_t switch_fallthrough = UINT32_MAX;
};

struct ExceptionRegion {
    std::uint32_t flags, try_offset, try_length, handler_offset, handler_length;
    std::uint32_t type_or_filter; // Closed catch id or IL filter offset.
};

inline bool operator==(ValueType a, ValueType b) {
    return a.kind == b.kind && a.type == b.type && a.readonly_byref == b.readonly_byref;
}

inline bool operator==(const ManagedBinding& a, const ManagedBinding& b) {
    return a.symbol == b.symbol && a.owner == b.owner && a.value == b.value &&
           a.parameters == b.parameters && a.service == b.service &&
           a.constrained_type == b.constrained_type && a.receiver_type == b.receiver_type &&
           a.constructor == b.constructor && a.delegate == b.delegate && a.function == b.function &&
           a.string_length == b.string_length &&
           a.writes_last_argument == b.writes_last_argument && a.writes_receiver == b.writes_receiver &&
           a.numeric == b.numeric &&
           a.unaligned == b.unaligned && a.readonly_element == b.readonly_element &&
           a.transfer == b.transfer && a.host_callback == b.host_callback &&
           a.vararg_start == b.vararg_start && a.returns_typed_reference == b.returns_typed_reference &&
           a.argument_frame == b.argument_frame && a.nonzero_result == b.nonzero_result &&
           a.readonly_field == b.readonly_field && a.readonly_receiver == b.readonly_receiver;
}

inline bool operator==(Root a, Root b) {
    return a.slot == b.slot && a.value == b.value;
}

inline bool operator==(const ManagedSite& a, const ManagedSite& b) {
    return a.op == b.op && a.binding == b.binding && a.il_offset == b.il_offset &&
           a.source == b.source && a.count == b.count && a.destination == b.destination &&
           a.result == b.result && a.roots == b.roots && a.input_facts == b.input_facts &&
           a.switch_targets == b.switch_targets && a.switch_selector == b.switch_selector &&
           a.switch_fallthrough == b.switch_fallthrough;
}

inline bool operator==(ExceptionRegion a, ExceptionRegion b) {
    return a.flags == b.flags && a.try_offset == b.try_offset && a.try_length == b.try_length &&
           a.handler_offset == b.handler_offset && a.handler_length == b.handler_length &&
           a.type_or_filter == b.type_or_filter;
}

// ConstI32/F32: x <- y (raw bits). ConstI64/F64: y low, z high.
// Move/unary: x <- op(y).
// Binary: x <- op(y,z). Read sources before overwriting x.
// Branch: z is an absolute instruction index, x/y are compared sources
// (only x for Brtrue/Brfalse, neither for Br). Ret reads x.
// R2 static calls consume z consecutive slots starting at x, which is
// also the result location for an i32 call. A zero-argument void call
// may have x == slot_count. y is the plan-local method id.
// LoadStatic and StoreStatic use x as destination and source respectively,
// y as the plan-local field id. Unused operands, including RetVoid, are 0.
struct Instruction {
    Op op;
    std::uint32_t x, y, z;
    std::uint32_t il_offset;
};

struct Block {
    std::uint32_t first, count; // Range in instructions.
    std::uint32_t stack_height; // i32 block arguments, in increasing stack depth.
};

struct CheckedMethod {
    std::uint32_t argument_count = 0;
    std::uint32_t local_count = 0;
    std::uint32_t slot_count = 0; // Arguments, locals, then observed peak stack.
    bool init_locals = false;
    std::vector<Instruction> instructions;
    std::vector<Block> blocks;
    bool returns_value = true;
    std::vector<ManagedSite> sites;
    std::vector<ExceptionRegion> regions;
    std::vector<ValueType> locals;
    std::vector<BranchProof> proofs;
};

}  // namespace novaclr::ir

#endif
