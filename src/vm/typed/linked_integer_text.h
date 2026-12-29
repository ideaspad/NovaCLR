#ifndef NOVACLR_VM_TYPED_LINKED_INTEGER_TEXT_H
#define NOVACLR_VM_TYPED_LINKED_INTEGER_TEXT_H

#include "vm/typed/linked_signature.h"

#include <string_view>

namespace novaclr::vm::typed::linked_integer_text {

// CLI element codes distinguish the actual methods even when the stack
// carrier is identical. Signed and unsigned parsers share only the X path.
struct Overload {
    uint8_t tag;
    std::string_view getter;
    std::string_view attempt;
    std::string_view core;
    std::string_view decimal;
    std::string_view number;
    std::string_view hex;
};

inline constexpr Overload overloads[]{
    {8, "GetInt32", "TryGetInt32", "TryGetInt32Core", "TryParseInt32D", "TryParseInt32N", "TryParseUInt32X"},
    {9, "GetUInt32", "TryGetUInt32", "TryGetUInt32Core", "TryParseUInt32D", "TryParseUInt32N", "TryParseUInt32X"},
    {10, "GetInt64", "TryGetInt64", "TryGetInt64Core", "TryParseInt64D", "TryParseInt64N", "TryParseUInt64X"},
    {11, "GetUInt64", "TryGetUInt64", "TryGetUInt64Core", "TryParseUInt64D", "TryParseUInt64N", "TryParseUInt64X"}
};

inline uint8_t reader_tag(std::string_view name, std::string_view Overload::*member) {
    for (const auto& type : overloads) if (type.*member == name) return type.tag;
    return 0;
}

inline Type output(uint8_t tag) {
    if (tag == 8) return {Kind::ByRef};
    if (tag == 9) return linked_u4_address;
    if (tag == 10 || tag == 11) return {Kind::NativeAddress, tag};
    return {};
}

inline Type local(uint8_t tag) {
    if (tag == 8) return {Kind::I32};
    if (tag == 9) return {Kind::I32, 9};
    if (tag == 10 || tag == 11) return {Kind::I64};
    return {};
}

} // namespace novaclr::vm::typed::linked_integer_text

#endif
