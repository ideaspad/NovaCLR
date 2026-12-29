#ifndef NOVACLR_VM_TYPED_CONFIGURATION_TEXT_H
#define NOVACLR_VM_TYPED_CONFIGURATION_TEXT_H

#include <string_view>

namespace novaclr::vm::typed::configuration_text {

inline bool space(char16_t c) {
    return (c >= 9 && c <= 13) || c == 32 || c == 0x85 || c == 0xa0 || c == 0x1680 ||
           (c >= 0x2000 && c <= 0x200a) || c == 0x2028 || c == 0x2029 || c == 0x202f ||
           c == 0x205f || c == 0x3000;
}

inline std::u16string_view trim(std::u16string_view text) {
    while (!text.empty() && space(text.front())) text.remove_prefix(1);
    while (!text.empty() && space(text.back())) text.remove_suffix(1);
    return text;
}

inline bool matches(std::u16string_view left, std::u16string_view right) {
    if (left.size() != right.size()) return false;
    const auto fold = [](char16_t c) { return c >= u'A' && c <= u'Z' ? c + 32 : static_cast<int>(c); };
    for (size_t i = 0; i < left.size(); ++i) if (fold(left[i]) != fold(right[i])) return false;
    return true;
}

}  // namespace novaclr::vm::typed::configuration_text

#endif
