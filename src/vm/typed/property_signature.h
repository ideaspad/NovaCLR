#ifndef NOVACLR_VM_TYPED_PROPERTY_SIGNATURE_H
#define NOVACLR_VM_TYPED_PROPERTY_SIGNATURE_H

#include "vm/typed/plan.h"

#include <algorithm>
#include <string_view>

namespace novaclr::vm::typed::property_signature {

// These element tags have no image-relative operands. Check the original
// signature before evaluation-stack widening or reference conversion.
inline Kind value(uint8_t tag) {
    switch (tag) {
    case 8: return Kind::I32;
    case 14: return Kind::String;
    case 28: return Kind::Object;
    default: return Kind::Void;
    }
}

inline bool index(uint8_t tag) {
    return tag == 8 || tag == 14;
}

// Ordinary static properties on G<T> can use the first declaring
// parameter as their value. Its original VAR must match on both sides.
inline Kind declaration(std::string_view sig, Kind argument = Kind::Void) {
    if (sig.size() == 4 && sig[0] == 8 && sig[1] == 0 && sig[2] == 0x13 && sig[3] == 0)
        return argument;
    if (sig.size() < 3 || (sig[0] != 0x28 && sig[0] != 0x08)) return Kind::Void;
    const auto count = static_cast<uint8_t>(sig[1]);
    if (count > 31 || sig.size() != 3u + count ||
        !std::all_of(sig.begin() + 3, sig.end(), index))
        return Kind::Void;
    return value(static_cast<uint8_t>(sig[2]));
}

inline Kind accessor(const uint8_t* sig, size_t size, bool write, bool is_static = false,
                     Kind argument = Kind::Void) {
    if (is_static && size == 4u + write && !sig[0] && sig[1] == static_cast<uint8_t>(write) &&
        (!write || sig[2] == 1) && sig[size - 2] == 0x13 && !sig[size - 1])
        return argument;
    if (size < 3u + write || sig[0] != (is_static ? 0 : 0x20) || size != 3u + sig[1] ||
        sig[1] > 31u + write || (write && sig[2] != 1) ||
        !std::all_of(sig + 3, sig + size - write, index))
        return Kind::Void;
    return value(write ? sig[size - 1] : sig[2]);
}

}  // namespace novaclr::vm::typed::property_signature

#endif
