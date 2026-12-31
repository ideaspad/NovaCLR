#include "float_ops.h"

#include "base/floating.h"
#include "base/kernel.h"
#include "slot_code.h"

#include <cmath>
#include <limits>

namespace novaclr::interp {
namespace {

using ir::Op;
using std::uint32_t;
using std::uint64_t;

using floating::pack;
using floating::unpack;

// .NET 10 x64 unchecked casts saturate at i4/u4/i8/u8. Comparing in the
// source precision is safe: a rounded-up maximum is the first out-of-range
// power of two. No out-of-range C++ float-to-integer cast is evaluated.
template<class Integer, class Float>
Integer saturate(Float value) noexcept {
    using Range = std::numeric_limits<Integer>;
    if (std::isnan(value)) return 0;
    if (value <= static_cast<Float>(Range::lowest())) return Range::lowest();
    if (value >= static_cast<Float>(Range::max())) return Range::max();
    return static_cast<Integer>(value);
}

template<class Float>
uint64_t to_integer(Op op, Float value) {
    switch (op) {
    case Op::F32ToU32: case Op::F64ToU32: return saturate<uint32_t>(value);
    case Op::F32ToI64: case Op::F64ToI64: return static_cast<uint64_t>(saturate<std::int64_t>(value));
    case Op::F32ToU64: case Op::F64ToU64: return saturate<uint64_t>(value);
    default: break;
    }
    // In .NET 10 small destinations narrow the signed i4 intermediate.
    const auto bits = static_cast<uint32_t>(saturate<std::int32_t>(value));
    switch (op) {
    case Op::F32ToI8: case Op::F64ToI8: return ((bits & 0xffu) ^ 0x80u) - 0x80u;
    case Op::F32ToU8: case Op::F64ToU8: return bits & 0xffu;
    case Op::F32ToI16: case Op::F64ToI16: return ((bits & 0xffffu) ^ 0x8000u) - 0x8000u;
    case Op::F32ToU16: case Op::F64ToU16: return bits & 0xffffu;
    case Op::F32ToI32: case Op::F64ToI32: return bits;
    default: throw Failure{Error::InternalError, "invalid floating conversion"};
    }
}

template<class Float>
Float divide(Float a, Float b) noexcept {
    if (std::isnan(a)) return a + a;
    if (std::isnan(b)) return b + b;
    if (b != 0) return a / b;
    if (a == 0) return -std::numeric_limits<Float>::quiet_NaN();
    const auto infinity = std::numeric_limits<Float>::infinity();
    return std::signbit(a) == std::signbit(b) ? infinity : -infinity;
}

template<class Float>
Float remainder(Float a, Float b) noexcept {
    if (std::isnan(a)) return a + a;
    if (std::isnan(b)) return b + b;
    if (b == 0 || std::isinf(a)) return -std::numeric_limits<Float>::quiet_NaN();
    return std::fmod(a, b);
}

template<class Float>
uint32_t binary(Op family, const SlotInstruction& ins, uint64_t* slots, Float a, Float b) {
    // The .un predicates include unordered (either operand NaN). Negate
    // the opposite ordered predicate rather than reinterpreting the bits.
    auto& result = slots[ins.x];
    switch (family) {
    case Op::Add: result = pack(a + b); break;
    case Op::Sub: result = pack(a - b); break;
    case Op::Mul: result = pack(a * b); break;
    case Op::Div: result = pack(divide(a, b)); break;
    case Op::Rem: result = pack(remainder(a, b)); break;
    case Op::Ceq: result = a == b; break;
    case Op::Cgt: result = a > b; break;
    case Op::CgtUn: result = !(a <= b); break;
    case Op::Clt: result = a < b; break;
    case Op::CltUn: result = !(a >= b); break;
    case Op::Beq: return a == b ? ins.z : ins.next;
    case Op::BneUn: return a != b ? ins.z : ins.next;
    case Op::Bge: return a >= b ? ins.z : ins.next;
    case Op::BgeUn: return !(a < b) ? ins.z : ins.next;
    case Op::Bgt: return a > b ? ins.z : ins.next;
    case Op::BgtUn: return !(a <= b) ? ins.z : ins.next;
    case Op::Ble: return a <= b ? ins.z : ins.next;
    case Op::BleUn: return !(a > b) ? ins.z : ins.next;
    case Op::Blt: return a < b ? ins.z : ins.next;
    case Op::BltUn: return !(a >= b) ? ins.z : ins.next;
    default: throw Failure{Error::InternalError, "invalid floating family"};
    }
    return ins.next;
}

}  // namespace

uint32_t execute_floating(const SlotInstruction& ins, uint64_t* slots) {
    const auto [op, x, y, z, next] = ins;
    switch (op) {
    case Op::ConstF32: slots[x] = y; return next;
    case Op::ConstF64: case Op::ConstI64: slots[x] = y | (uint64_t{z} << 32); return next;
    case Op::Move64: slots[x] = slots[y]; return next;
    case Op::NegF32: slots[x] = static_cast<uint32_t>(slots[y]) ^ 0x80000000u; return next;
    case Op::NegF64: slots[x] = slots[y] ^ (uint64_t{1} << 63); return next;
    default: break;
    }
#if defined(_M_X64) || defined(__x86_64__)
    const floating::FloatingEnvironment environment;
#endif
    if (ir::floating_binary(op)) {
        const uint32_t index = ir::floating_index(op);
        const Op family = ir::floating_families[index / 4];
        const uint64_t a = slots[ir::floating_branch(op) ? x : y];
        const uint64_t b = slots[ir::floating_branch(op) ? y : z];
        if ((index & 3u) == 0) {
            return binary(family, ins, slots, unpack<float>(a), unpack<float>(b));
        }
        return binary(family, ins, slots,
                      index & 2u ? unpack<double>(a) : unpack<float>(a),
                      index & 1u ? unpack<double>(b) : unpack<float>(b));
    }
    const auto value = slots[y];
    switch (op) {
    case Op::I32ToF32: slots[x] = pack(static_cast<float>(unpack<std::int32_t>(value))); break;
    case Op::U32ToF32: slots[x] = pack(static_cast<float>(static_cast<uint32_t>(value))); break;
    case Op::I64ToF32: slots[x] = pack(static_cast<float>(unpack<std::int64_t>(value))); break;
    case Op::U64ToF32: slots[x] = pack(static_cast<float>(value)); break;
    case Op::I32ToF64: slots[x] = pack(static_cast<double>(unpack<std::int32_t>(value))); break;
    case Op::U32ToF64: slots[x] = pack(static_cast<double>(static_cast<uint32_t>(value))); break;
    case Op::I64ToF64: slots[x] = pack(static_cast<double>(unpack<std::int64_t>(value))); break;
    case Op::U64ToF64: slots[x] = pack(static_cast<double>(value)); break;
    case Op::F32ToF64: slots[x] = pack(static_cast<double>(unpack<float>(value))); break;
    case Op::F64ToF32: slots[x] = pack(static_cast<float>(unpack<double>(value))); break;
    default:
        if (op >= Op::F32ToI8 && op <= Op::F32ToU64) {
            slots[x] = to_integer(op, unpack<float>(value));
        } else if (op >= Op::F64ToI8 && op <= Op::F64ToU64) {
            slots[x] = to_integer(op, unpack<double>(value));
        } else {
            throw Failure{Error::InternalError, "invalid floating operation"};
        }
    }
    return next;
}

}  // namespace novaclr::interp
