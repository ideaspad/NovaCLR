#ifndef NOVACLR_IL_DECODE_H
#define NOVACLR_IL_DECODE_H

#include "base/kernel.h"

#include <cstdint>
#include <vector>

namespace novaclr::il {

constexpr std::uint32_t max_code_bytes = 1024 * 1024;
constexpr std::uint32_t max_instructions = 262144;

// ECMA-335 III. Macros and short forms decode to their canonical operation.
// Two-byte opcodes retain FE in the high byte. This is not the execution IR.
enum class Code : std::uint16_t {
    Nop = 0x00, Break = 0x01,
    Ldnull = 0x14, LdcI4 = 0x20, LdcI8, LdcR4, LdcR8,
    Dup = 0x25, Pop, Jmp, Call, Calli, Ret,
    Br = 0x38, Brfalse, Brtrue, Beq, Bge, Bgt, Ble, Blt,
    BneUn, BgeUn, BgtUn, BleUn, BltUn, Switch,
    LdindI1 = 0x46, LdindU1, LdindI2, LdindU2, LdindI4, LdindU4,
    LdindI8, LdindI, LdindR4, LdindR8, LdindRef,
    StindRef = 0x51, StindI1, StindI2, StindI4, StindI8, StindR4, StindR8,
    Add = 0x58, Sub, Mul, Div, DivUn, Rem, RemUn, And, Or, Xor, Shl, Shr, ShrUn, Neg, Not,
    ConvI1 = 0x67, ConvI2, ConvI4, ConvI8, ConvR4, ConvR8, ConvU4, ConvU8,
    Callvirt = 0x6f, Cpobj, Ldobj, Ldstr, Newobj, Castclass, Isinst, ConvRUn,
    Unbox = 0x79, Throw, Ldfld, Ldflda, Stfld, Ldsfld, Ldsflda, Stsfld, Stobj,
    ConvOvfI1Un = 0x82, ConvOvfI2Un, ConvOvfI4Un, ConvOvfI8Un,
    ConvOvfU1Un, ConvOvfU2Un, ConvOvfU4Un, ConvOvfU8Un, ConvOvfIUn, ConvOvfUUn,
    Box = 0x8c, Newarr, Ldlen, Ldelema,
    LdelemI1 = 0x90, LdelemU1, LdelemI2, LdelemU2, LdelemI4, LdelemU4,
    LdelemI8, LdelemI, LdelemR4, LdelemR8, LdelemRef,
    StelemI = 0x9b, StelemI1, StelemI2, StelemI4, StelemI8, StelemR4, StelemR8, StelemRef,
    Ldelem = 0xa3, Stelem, UnboxAny,
    ConvOvfI1 = 0xb3, ConvOvfU1, ConvOvfI2, ConvOvfU2,
    ConvOvfI4, ConvOvfU4, ConvOvfI8, ConvOvfU8,
    Refanyval = 0xc2, Ckfinite, Mkrefany = 0xc6,
    Ldtoken = 0xd0, ConvU2, ConvU1, ConvI, ConvOvfI, ConvOvfU,
    AddOvf = 0xd6, AddOvfUn, MulOvf, MulOvfUn, SubOvf, SubOvfUn,
    Endfinally = 0xdc, Leave, StindI = 0xdf, ConvU,

    Arglist = 0xfe00, Ceq, Cgt, CgtUn, Clt, CltUn, Ldftn, Ldvirtftn,
    Ldarg = 0xfe09, Ldarga, Starg, Ldloc, Ldloca, Stloc, Localloc,
    Endfilter = 0xfe11, Unaligned, Volatile, Tail, Initobj, Constrained,
    Cpblk, Initblk, No, Rethrow, Sizeof = 0xfe1c, Refanytype, Readonly
};

struct Prefix {
    Code code;
    std::uint32_t il_offset;
    std::uint32_t operand;
};

struct Decoded {
    Code code;
    std::uint32_t il_offset; // First prefix, or the opcode if unprefixed.
    std::uint32_t operand;   // Raw low bits, index, token, absolute branch offset or case count.
    std::uint32_t next_offset;
    std::uint32_t high;      // High bits of ldc.i8 / ldc.r8, otherwise zero.
    std::vector<std::uint32_t> targets; // Switch cases in order, absolute IL offsets.
    std::vector<Prefix> prefixes;
};

// Borrows only during decode. Checks all instruction and explicit branch boundaries.
// Token binding, typed verification, EH and execution support belong to later stages.
std::vector<Decoded> decode(Bytes il);

}  // namespace novaclr::il

#endif
