#ifndef NOVACLR_IR_INTRINSIC_H
#define NOVACLR_IR_INTRINSIC_H

#include "bcl/net10/integer.h"
#include "metadata/member_ref.h"

#include <algorithm>
#include <cstdint>
#include <string_view>

namespace novaclr::ir {

inline constexpr std::string_view runtime_assembly =
    "System.Runtime, Version=10.0.0.0, Culture=neutral, PublicKeyToken=b03f5f7f11d50a3a, Flags=0";

// Only the net10.0 reference assemblies below are allowed to declare these
// operations. Signature bytes include calling convention, arity and result.
// All matched argument and result types have the CLI evaluation type int32.
inline int32_t resolve_intrinsic(const metadata::MemberIdentity& member,
                                 uint32_t& id, uint32_t& arity) {
    constexpr std::string_view memory =
        "System.Memory, Version=10.0.0.0, Culture=neutral, PublicKeyToken=cc7b13ffcd2ddd51, Flags=0";
    enum Owner { Int, Bits, Binary };
    Owner owner;
    if (member.assembly == runtime_assembly && member.type == "System.Int32") {
        owner = Int;
    } else if (member.assembly == runtime_assembly && member.type == "System.Numerics.BitOperations") {
        owner = Bits;
    } else if (member.assembly == memory && member.type == "System.Buffers.Binary.BinaryPrimitives") {
        owner = Binary;
    } else {
        return 5;
    }
    using Op = bcl::IntegerOp;
    struct Entry {
        Owner owner;
        std::string_view name;
        Op operation;
        uint8_t signature[6];
    };
    constexpr uint8_t i = 8, u = 9, boolean = 2;
    static constexpr Entry entries[] = {
        {Int, "LeadingZeroCount", Op::LeadingZeroCount, {0, 1, i, i}},
        {Int, "TrailingZeroCount", Op::TrailingZeroCount, {0, 1, i, i}},
        {Int, "PopCount", Op::PopCount, {0, 1, i, i}},
        {Int, "RotateLeft", Op::RotateLeft, {0, 2, i, i, i}},
        {Int, "RotateRight", Op::RotateRight, {0, 2, i, i, i}},
        {Int, "Log2", Op::Log2, {0, 1, i, i}},
        {Bits, "LeadingZeroCount", Op::LeadingZeroCount, {0, 1, i, u}},
        {Bits, "TrailingZeroCount", Op::TrailingZeroCount, {0, 1, i, u}},
        {Bits, "PopCount", Op::PopCount, {0, 1, i, u}},
        {Bits, "RotateLeft", Op::RotateLeft, {0, 2, u, u, i}},
        {Bits, "RotateRight", Op::RotateRight, {0, 2, u, u, i}},
        {Bits, "Log2", Op::UnsignedLog2, {0, 1, i, u}},
        {Bits, "IsPow2", Op::UnsignedIsPow2, {0, 1, boolean, u}},
        {Bits, "RoundUpToPowerOf2", Op::RoundUpToPowerOf2, {0, 1, u, u}},
        {Binary, "ReverseEndianness", Op::ReverseEndianness, {0, 1, i, i}},
        {Binary, "ReverseEndianness", Op::ReverseEndianness, {0, 1, u, u}},
    };
    for (const auto& entry : entries) {
        const auto count = entry.signature[1];
        if (entry.owner == owner && entry.name == member.name &&
            member.signature.size() == 3u + count &&
            std::equal(member.signature.begin(), member.signature.end(), entry.signature)) {
            id = static_cast<uint32_t>(entry.operation);
            arity = count;
            return 0;
        }
    }
    return 5;
}

}  // namespace novaclr::ir

#endif
