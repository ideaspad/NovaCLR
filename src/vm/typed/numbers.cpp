#include "vm/typed/numbers.h"

#include "vm/numeric/float_ops.h"
#include "vm/numerics/wide.h"
#include "vm/typed/arithmetic.h"

namespace novaclr::vm::typed {
namespace {

using numeric::FloatKind;
using numerics::Fault;
using numerics::Integer;
using numerics::Width;

bool is_float(Kind kind) {
    return kind == Kind::F32 || kind == Kind::F64;
}

Number validate(Number value) {
    switch (value.kind) {
    case Kind::I32: case Kind::F32:
        if (value.bits > UINT32_MAX) {
            throw StorageError{3, "invalid 32-bit numeric payload"};
        }
        return value;
    case Kind::I64: case Kind::F64: return value;
    default: throw StorageError{3, "expected numeric operand"};
    }
}

numeric::FloatValue operand(Number value) {
    switch (value.kind) {
    case Kind::I32: return {FloatKind::I32, value.bits};
    case Kind::I64: return {FloatKind::I64, value.bits};
    case Kind::F32: return {FloatKind::F32, value.bits};
    case Kind::F64: return {FloatKind::F64, value.bits};
    default: throw StorageError{3, "expected numeric operand"};
    }
}

Number result(numeric::FloatResult output) {
    if (output.status) {
        throw StorageError{output.status, output.reason};
    }
    switch (output.value.kind) {
    case FloatKind::I32: return {Kind::I32, output.value.bits};
    case FloatKind::I64: return {Kind::I64, output.value.bits};
    case FloatKind::F32: return {Kind::F32, output.value.bits};
    case FloatKind::F64: return {Kind::F64, output.value.bits};
    default: throw StorageError{3, "invalid numeric result"};
    }
}

Number result(Fault fault, const Integer& output) {
    switch (fault) {
    case Fault::None: return {output.width == Width::I64 ? Kind::I64 : Kind::I32, output.bits};
    case Fault::Overflow: throw StorageError{6, "System.OverflowException"};
    case Fault::DivideByZero: throw StorageError{6, "System.DivideByZeroException"};
    default: throw StorageError{5, "unsupported integer opcode"};
    }
}

Number wide(ir::Op op, uint64_t left, uint64_t right = 0, uint32_t immediate = 0) {
    Integer output{};
    const auto fault = numerics::evaluate_wide(op, left, right, immediate, output);
    return result(fault, output);
}

ir::Op binary_op(uint32_t op) {
    using ir::Op;
    switch (op) {
    case 0x58: return Op::Add;
    case 0x59: return Op::Sub;
    case 0x5a: return Op::Mul;
    case 0x5b: return Op::Div;
    case 0x5c: return Op::DivUn;
    case 0x5d: return Op::Rem;
    case 0x5e: return Op::RemUn;
    case 0x5f: return Op::And;
    case 0x60: return Op::Or;
    case 0x61: return Op::Xor;
    case 0x62: return Op::Shl;
    case 0x63: return Op::Shr;
    case 0x64: return Op::ShrUn;
    case 0xd6: case 0xd7: case 0xd8: case 0xd9: case 0xda: case 0xdb: return Op::Checked;
    case 0x2e: case 0x3b: case 0xfe01: return Op::Ceq;
    case 0x2f: case 0x3c: return Op::Bge;
    case 0x30: case 0x3d: case 0xfe02: return Op::Cgt;
    case 0x31: case 0x3e: return Op::Ble;
    case 0x32: case 0x3f: case 0xfe04: return Op::Clt;
    case 0x33: case 0x40: return Op::BneUn;
    case 0x34: case 0x41: return Op::BgeUn;
    case 0x35: case 0x42: case 0xfe03: return Op::CgtUn;
    case 0x36: case 0x43: return Op::BleUn;
    case 0x37: case 0x44: case 0xfe05: return Op::CltUn;
    default: throw StorageError{5, "unsupported binary i64 opcode"};
    }
}

int32_t signed_i32(Number value) {
    return interp::signed_bits(static_cast<uint32_t>(value.bits));
}

}  // namespace

Number numeric_constant(uint32_t op, uint64_t bits) {
    switch (op) {
    case 0x20: return validate({Kind::I32, bits});
    case 0x21: return {Kind::I64, bits};
    case 0x22: return validate({Kind::F32, bits});
    case 0x23: return {Kind::F64, bits};
    default: throw StorageError{5, "unsupported numeric constant"};
    }
}

Number numeric_unary(uint32_t op, Number value) {
    validate(value);
    if (is_float(value.kind)) {
        // Match the verifier's evaluation width on the execution target.
        constexpr bool wide_native = sizeof(void*) == 8;
        switch (op) {
        case 0xd3: op = wide_native ? 0x6a : 0x69; break;
        case 0xe0: op = wide_native ? 0x6e : 0x6d; break;
        case 0xd4: op = wide_native ? 0xb9 : 0xb7; break;
        case 0xd5: op = wide_native ? 0xba : 0xb8; break;
        case 0x8a: case 0x8b: throw StorageError{3, "unsigned conversion requires integer input"};
        default: break;
        }
    }
    if (is_float(value.kind) || op == 0x6b || op == 0x6c || op == 0x76) {
        return result(numeric::float_unary(op, operand(value)));
    }
    if ((op >= 0x67 && op <= 0x6e) || (op >= 0xd1 && op <= 0xd5) || op == 0xe0 ||
        (op >= 0x82 && op <= 0x8b) || (op >= 0xb3 && op <= 0xba)) {
        Integer output{};
        const Integer source{value.kind == Kind::I32 ? Width::I32 : Width::I64, value.bits};
        const auto native = sizeof(void*) == 4 ? Width::I32 : Width::I64;
        const auto fault = numerics::convert_integer(op, source, native, output);
        return result(fault, output);
    }
    if (value.kind == Kind::I32) {
        try {
            return {Kind::I32, static_cast<uint32_t>(unary(0, 0, op, signed_i32(value)))};
        } catch (const ir::Error& error) {
            throw StorageError{error.status, error.reason};
        }
    }
    switch (op) {
    case 0x65: return wide(ir::Op::Neg, value.bits);
    case 0x66: return wide(ir::Op::Not, value.bits);
    case 0x2c: case 0x39: return wide(ir::Op::BrFalse, value.bits);
    case 0x2d: case 0x3a: return wide(ir::Op::BrTrue, value.bits);
    default: throw StorageError{5, "unsupported unary i64 opcode"};
    }
}

Number numeric_binary(uint32_t op, Number left, Number right) {
    validate(left);
    validate(right);
    if (is_float(left.kind) && is_float(right.kind)) {
        if (left.kind != right.kind) {
            if (left.kind == Kind::F32) {
                left = numeric_unary(0x6c, left);
            } else {
                right = numeric_unary(0x6c, right);
            }
        }
        return result(numeric::float_binary(op, operand(left), operand(right)));
    }
    const bool shift = op >= 0x62 && op <= 0x64;
    if (is_float(left.kind) || right.kind != (shift ? Kind::I32 : left.kind)) {
        throw StorageError{3, "incompatible numeric operands"};
    }
    if (left.kind == Kind::I64) {
        return wide(binary_op(op), left.bits, right.bits, op);
    }
    try {
        const auto value = binary(0, 0, op, signed_i32(left), signed_i32(right));
        return {Kind::I32, static_cast<uint32_t>(value)};
    } catch (const ir::Error& error) {
        throw StorageError{error.status, error.reason};
    }
}

}  // namespace novaclr::vm::typed
