#ifndef NOVACLR_VM_TYPED_ENUM_BIND_H
#define NOVACLR_VM_TYPED_ENUM_BIND_H

#include "vm/typed/bind_extension.h"

namespace novaclr::vm::typed {

// A closed local enum retains its TypeDef. The backing field selects
// the storage conversion for by-value slots and array elements.
inline uint8_t enum_storage_tag(const metadata::Tables& t, const Image& image,
                                const std::map<uint32_t, Class>& classes, uint32_t token) {
    const uint32_t rid = token & 0xffffffu;
    if (token >> 24 != 2 || !rid || rid > t.count(2)) return 0;
    const auto base = t.get(2, rid, 3);
    const auto owner = classes.find(token);
    if ((base & 3u) != 1 || !bcl::net10::is_runtime_ref(t, base >> 2, image.bytes, "System", "Enum") ||
        owner == classes.end() || owner->second.generic ||
        (t.get(2, rid, 0) & 0x1a0u) != 0x100u) return 0;
    const uint32_t first = t.get(2, rid, 4);
    const uint32_t end = rid == t.count(2) ? t.count(4) + 1 : t.get(2, rid + 1, 4);
    if (!first || first >= end || t.get(4, first, 0) != 0x606 ||
        t.string(t.get(4, first, 1)) != "value__") return 0;
    const auto field = t.blob(t.get(4, first, 2));
    if (field.size != 2 || image.bytes[field.offset] != 6) return 0;
    const auto tag = image.bytes[field.offset + 1];
    return tag >= 4 && tag <= 11 ? tag : 0; // I1, U1, I2, U2, I4, U4, I8, U8
}

inline uint8_t enum_storage_tag(const Module& module, uint32_t token) {
    return enum_storage_tag(module.tables, module.image, module.classes, token);
}

// Boxing and System.Enum operations retain their Int32 contract.
inline bool enum_type(const Module& module, uint32_t token) {
    return enum_storage_tag(module, token) == 8;
}

inline uint8_t enum_slot_storage(const Module& module, Type type) {
    if ((type.token >> 24) != 2 || (type.kind != Kind::I32 && type.kind != Kind::I64)) return 0;
    const auto tag = enum_storage_tag(module, type.token);
    return type.kind == (tag >= 10 ? Kind::I64 : Kind::I32) ? tag : 0;
}

void validate_enum_storage(const Module& module, uint32_t token);

enum class EnumOperation : uint32_t {
    Name, Names, Values, UnderlyingValues, UnderlyingType, Defined, Parse, TryParse,
    ToObject, Format, TypeCode, Compare, Equal, Hash, HasFlag, ToString, TryFormat
};

// Specialization tag for linking virtual Object.ToString on boxed enums
// through the same pinned CoreLib interpolation registry without altering layouts.
inline constexpr uint32_t enum_object_tostring_spec = 0x454e554du;

// All five System.Enum formatting entry points (four instance ToString
// overloads and static Enum.Format) share the pinned CoreLib IL graph.
inline bool enum_format_member(const Call& call) {
    if (call.builtin != Builtin::EnumOperation) return false;
    if (call.id == static_cast<uint32_t>(EnumOperation::ToString)) {
        return call.signature.instance && call.owner == Type{Kind::Object} &&
               call.signature.result == Type{Kind::String} && call.signature.parameters.size() <= 2;
    }
    if (call.id == static_cast<uint32_t>(EnumOperation::Format)) {
        return !call.signature.instance && call.owner == Type{} &&
               call.signature.result == Type{Kind::String} && call.signature.parameters.size() == 3 &&
               call.signature.parameters[0] == Type{Kind::RuntimeType} &&
               call.signature.parameters[1] == Type{Kind::Object} &&
               call.signature.parameters[2] == Type{Kind::String};
    }
    return false;
}

inline bool enum_constrained_format(const Call& call) {
    return call.builtin == Builtin::EnumOperation &&
           call.id == static_cast<uint32_t>(EnumOperation::ToString) &&
           call.signature.instance && call.signature.result == Type{Kind::String} &&
           (call.owner.kind == Kind::I32 || call.owner.kind == Kind::I64) &&
           (call.owner.token >> 24) == 2 && call.signature.parameters.size() <= 2;
}

bool bind_enum(const BindingRequest& request, Call& result);
bool bind_constrained_enum_format(const Module& module, uint32_t token, uint32_t constraint, Call& result);
void prepare_enum(const Module& module, Plan& plan, uint32_t token);
EnumInfo read_enum(const Module& module, uint32_t token);
// Private formatter boxes can carry a byte-backed enum from a linked image.
EnumInfo read_byte_enum(const Module& module, uint32_t token);
bool enum_has_flags(const Module& module, uint32_t token);
// Read enum literal values in declaration order across all eight integer widths.
bool read_enum_metadata(const Module& module, uint32_t token, uint8_t& tag, bool& flags,
                        std::vector<uint64_t>& values, std::vector<std::u16string>& names,
                        bool need_names);

enum class EnumParse { Success, Invalid, Overflow };
EnumParse parse_enum(const EnumInfo& info, std::u16string_view value, bool ignore_case, uint32_t& bits);
const std::u16string* enum_name(const EnumInfo& info, uint32_t bits);
std::u16string format_enum(const EnumInfo& info, uint32_t bits, std::u16string_view format);
bool enum_defined(const EnumInfo& info, std::u16string_view name);

}  // namespace novaclr::vm::typed

#endif
