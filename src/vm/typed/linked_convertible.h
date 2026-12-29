#ifndef NOVACLR_VM_TYPED_LINKED_CONVERTIBLE_H
#define NOVACLR_VM_TYPED_LINKED_CONVERTIBLE_H

#include "vm/typed/boxed_address.h"

#include <cstdint>
#include <string_view>

namespace novaclr::vm::typed::linked_convertible {

// CLI signatures, heap boxes and evaluation-stack types carry different
// amounts of information. Keep them together through interface dispatch.
struct Primitive {
    uint8_t tag;
    Kind box;
    std::string_view type;
    std::string_view operation;
    uint8_t load;

    Kind stack() const { return boxed_address::stack(box); }
    uint16_t bit() const { return static_cast<uint16_t>(1u << (tag - 2)); }
};

inline constexpr Primitive types[] = {
    {2, Kind::Boolean, "System.Boolean", "ToBoolean", 0x47},
    {3, Kind::Character, "System.Char", "ToChar", 0x49},
    {4, Kind::I8, "System.SByte", "ToSByte", 0x46},
    {5, Kind::U8, "System.Byte", "ToByte", 0x47},
    {6, Kind::I16, "System.Int16", "ToInt16", 0x48},
    {7, Kind::U16, "System.UInt16", "ToUInt16", 0x49},
    {8, Kind::I32, "System.Int32", "ToInt32", 0x4a},
    {9, Kind::U32, "System.UInt32", "ToUInt32", 0x4b},
    {10, Kind::I64, "System.Int64", "ToInt64", 0x4c},
    {11, Kind::U64, "System.UInt64", "ToUInt64", 0x4c},
    {12, Kind::F32, "System.Single", "ToSingle", 0x4e},
    {13, Kind::F64, "System.Double", "ToDouble", 0x4f}
};

inline const Primitive* scalar(uint8_t tag) {
    for (const auto& type : types)
        if (type.tag == tag) return &type;
    return nullptr;
}

inline bool operation(std::string_view name) {
    for (const auto& type : types)
        if (type.operation == name) return true;
    return false;
}

} // namespace novaclr::vm::typed::linked_convertible
#endif
