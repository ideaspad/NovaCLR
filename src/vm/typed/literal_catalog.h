#ifndef NOVACLR_VM_TYPED_LITERAL_CATALOG_H
#define NOVACLR_VM_TYPED_LITERAL_CATALOG_H

#include "vm/typed/plan.h"

#include <cstdint>
#include <string_view>
#include <vector>

namespace novaclr::vm::typed {

enum class LiteralKind : uint8_t {
    Int32Enum, Character, String, Null, SByteEnum, ByteEnum, Int16Enum, UInt16Enum, UInt32Enum,
    Int64Enum, UInt64Enum, Int64, UInt64, Int32, UInt32,
    Boolean, SByte, Byte, Int16, UInt16, Single, Double
};

// The declared result keeps its exact primitive identity. The verifier
// normalizes narrow integers only when projecting the evaluation stack.
constexpr Type literal_result(LiteralKind kind) {
    switch (kind) {
    case LiteralKind::Boolean: return {Kind::Boolean};
    case LiteralKind::Single: return {Kind::F32};
    case LiteralKind::Double: return {Kind::F64};
    case LiteralKind::SByteEnum: case LiteralKind::SByte: return {Kind::I8};
    case LiteralKind::ByteEnum: case LiteralKind::Byte: return {Kind::U8};
    case LiteralKind::Int16Enum: case LiteralKind::Int16: return {Kind::I16};
    case LiteralKind::UInt16Enum: case LiteralKind::UInt16: return {Kind::U16};
    case LiteralKind::UInt32Enum: case LiteralKind::UInt32: return {Kind::U32};
    case LiteralKind::Int64Enum: case LiteralKind::Int64: return {Kind::I64};
    case LiteralKind::UInt64Enum: case LiteralKind::UInt64: return {Kind::U64};
    case LiteralKind::Int32Enum: case LiteralKind::Int32: return {Kind::I32};
    case LiteralKind::Character: return {Kind::Character};
    case LiteralKind::String: case LiteralKind::Null: return {Kind::String};
    }
    return {};
}

struct LiteralField {
    uint64_t bits = 0; // 64-bit raw payload, or a normalized 32-bit stack value in the low word
    LiteralKind kind = LiteralKind::Int32Enum;
    uint32_t type_token = 0;
    std::string_view name; // catalog storage, valid for the life of the program
    std::u16string_view text{}; // String payload, including embedded U+0000
    // Public | Static | Literal | HasDefault on the catalog's reference fields.
    uint32_t attributes = 0x8056u;
    // Only set when a non-enum owner declares a field of an enum type.
    uint32_t enum_identity = 0;
    std::string_view enum_name{};
};

// All tokens include the metadata table tag. Reflection uses a TypeRef
// and a field name. A field instruction also requires a checked MemberRef
// whose FIELD signature identifies the same type as the declaring owner.
bool literal_type(const Module& module, uint32_t type_token);
std::string_view literal_owner_name(const Module& module, uint32_t type_token);
bool literal_enum_type(const Module& module, uint32_t type_token);
bool literal_enum_kind(const Module& module, uint32_t type_token, LiteralKind& result);
uint32_t literal_enum_identity(const Module& module, uint32_t type_token);
bool lookup_literal_field(const Module& module, uint32_t type_token,
                          std::string_view name, LiteralField& result);
bool literal_fields(const Module& module, uint32_t type_token, std::vector<LiteralField>& result);
bool resolve_literal_field(const Module& module, uint32_t member_token, LiteralField& result);
// For a known literal an ldsfld reference can be well-formed yet name a
// different signature. Such a reference can only raise MissingFieldException.
bool bind_literal_access(const Module& module, const Instruction& ins, Call& result, LiteralKind& kind);

}  // namespace novaclr::vm::typed
#endif
