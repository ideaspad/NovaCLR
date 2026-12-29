#ifndef NOVACLR_VM_TYPED_IDN_LABELS_H
#define NOVACLR_VM_TYPED_IDN_LABELS_H

#include "vm/typed/char_bind.h"
#include "vm/typed/strings.h"

#include <algorithm>

namespace novaclr::vm::typed::idn_labels {

struct Invalid {};
struct Unsupported {};

// RFC 3492 Bootstring parameters for Punycode. Enforce DNS label lengths
// on GetAscii only. Check digit runs before they can overflow the decoder.
inline uint32_t bias(uint64_t delta, uint32_t count, bool first) {
    delta /= first ? 700 : 2;
    delta += delta / count;
    uint32_t k = 0;
    while (delta > 455) {
        delta /= 35;
        k += 36;
    }
    return k + static_cast<uint32_t>(36 * delta / (delta + 38));
}

inline uint32_t threshold(uint32_t k, uint32_t b) {
    return k <= b ? 1u : std::min(26u, k - b);
}

inline char16_t digit(uint32_t value) {
    return static_cast<char16_t>(value < 26 ? 'a' + value : '0' + value - 26);
}

inline uint32_t value(char16_t unit) {
    if (unit >= 'a' && unit <= 'z') return unit - 'a';
    if (unit >= '0' && unit <= '9') return unit - '0' + 26;
    throw Invalid{};
}

inline std::u16string encode(const std::u32string& label) {
    std::u16string out;
    for (const auto cp : label) if (cp < 128) out.push_back(static_cast<char16_t>(cp));
    if (out.size() == label.size()) return out;
    const auto basic = static_cast<uint32_t>(out.size());
    out.insert(0, u"xn--");
    if (basic) out.push_back('-');
    uint32_t n = 128, b = 72, count = basic;
    uint64_t delta = 0;
    while (count < label.size()) {
        uint32_t next = 0x110000;
        for (const auto cp : label) if (cp >= n && cp < next) next = cp;
        delta += uint64_t{next - n} * (count + 1);
        n = next;
        for (const auto cp : label) {
            if (cp < n) ++delta;
            if (cp != n) continue;
            auto q = delta;
            for (uint32_t k = 36;; k += 36) {
                const auto t = threshold(k, b);
                if (q < t) break;
                out.push_back(digit(t + static_cast<uint32_t>((q - t) % (36 - t))));
                q = (q - t) / (36 - t);
            }
            out.push_back(digit(static_cast<uint32_t>(q)));
            b = bias(delta, count + 1, count == basic);
            delta = 0;
            ++count;
        }
        ++n;
        ++delta;
    }
    return out;
}

inline std::u32string decode(std::u16string_view input) {
    if (input.empty()) throw Invalid{};
    if (input.size() > 4096) throw Unsupported{};
    std::u32string out;
    const auto split = input.rfind('-');
    if (split != input.npos) {
        if (!split) throw Invalid{};
        for (const auto unit : input.substr(0, split)) {
            if (unit >= 128) throw Invalid{};
            out.push_back(unit);
        }
        input.remove_prefix(split + 1);
    }
    uint32_t n = 128, b = 72, i = 0;
    while (!input.empty()) {
        const auto before = i;
        uint32_t weight = 1;
        for (uint32_t k = 36;; k += 36) {
            if (input.empty()) throw Invalid{};
            const auto v = value(input.front());
            input.remove_prefix(1);
            if (v > (UINT32_MAX - i) / weight) throw Invalid{};
            i += v * weight;
            const auto t = threshold(k, b);
            if (v < t) break;
            if (weight > UINT32_MAX / (36 - t)) throw Invalid{};
            weight *= 36 - t;
        }
        const auto count = static_cast<uint32_t>(out.size()) + 1;
        b = bias(i - before, count, before == 0);
        if (i / count > 0x10ffff - n) throw Invalid{};
        n += i / count;
        i %= count;
        if (n - 0xd800u < 1024 * 2) throw Invalid{};
        out.insert(out.begin() + i, static_cast<char32_t>(n));
        ++i;
    }
    return out;
}

inline void append(std::u16string& target, uint32_t cp) {
    if (cp > 65535) {
        target.push_back(static_cast<char16_t>(0xd800 + ((cp - 65536) >> 10)));
        cp = 0xdc00 + (cp & 1023);
    }
    target.push_back(static_cast<char16_t>(cp));
}

inline std::u32string points(std::u16string_view label) {
    std::u32string out;
    for (size_t i = 0; i < label.size(); ++i) {
        uint32_t cp = label[i];
        if (cp - 0xd800u < 2048) {
            if (cp >= 0xdc00 || ++i >= label.size() || label[i] - 0xdc00u >= 1024) throw Invalid{};
            cp = 0x10000 + ((cp - 0xd800) << 10) + (label[i] - 0xdc00);
        }
        out.push_back(static_cast<char32_t>(cp));
    }
    return out;
}

inline void validate(const std::u32string& label, bool strict, bool unicode) {
    if (label.empty() || label.front() == '-' || label.back() == '-') throw Invalid{};
    if (unicode && label.size() >= 4 && label[2] == '-' && label[3] == '-') throw Invalid{};
    bool first = true;
    for (const auto cp : label) {
        if (cp < 128) {
            const bool ldh = (cp >= 'a' && cp <= 'z') || (cp >= '0' && cp <= '9') || cp == '-';
            if (cp < 32 || cp == 127 || cp == '.' || (strict && !ldh)) throw Invalid{};
        } else {
            if (cp <= 0x9f || cp == 0xfffd || cp == 0xfffe || cp == 0xffff ||
                cp == 0x200c || cp == 0x200d) throw Invalid{};
            // No supported script permits a contextual joiner. Reject other
            // scripts that need contextual, bidirectional or extended mapping rules.
            if (!(cp <= 0x052f || (cp >= 0x1e00 && cp <= 0x1fff) || (cp >= 0x2600 && cp <= 0x27bf) ||
                  (cp >= 0x3041 && cp <= 0x30ff) || (cp >= 0x3400 && cp <= 0x9fff) ||
                  (cp >= 0xac00 && cp <= 0xd7a3) || (cp >= 0x1f300 && cp <= 0x1faff)))
                throw Unsupported{};
            if (cp <= 65535) {
                const auto category = char_value(CharOp::GetUnicodeCategory, static_cast<int32_t>(cp));
                if (category == 29 || (first && category >= 5 && category <= 7)) throw Invalid{};
            }
        }
        first = false;
    }
}

inline std::u16string convert(std::u16string_view input, bool unicode, bool strict) {
    if (input.empty()) throw Invalid{};
    if (input.size() > 4096) throw Unsupported{};
    std::u16string mapped;
    for (const auto cp : points(input)) {
        if (cp == 0x00ad || cp == 0x034f || cp == 0x200b || cp == 0xfeff ||
            (cp >= 0xfe00 && cp <= 0xfe0f)) continue;
        if (cp == 0x3002 || cp == 0xff61) mapped.push_back('.');
        else append(mapped, cp);
    }
    const auto normalized = normalize_text(mapped, 5);
    mapped.clear();
    for (const auto unit : normalized) {
        if (unit == 0x0130) mapped += u"i\u0307";
        else mapped.push_back(static_cast<char16_t>(char_case(unit, false)));
    }
    mapped = normalize_text(mapped, 1);
    if (mapped.empty()) throw Invalid{};
    size_t total = 0;
    std::u16string result;
    for (size_t start = 0; start < mapped.size();) {
        auto end = mapped.find('.', start);
        if (end == mapped.npos) end = mapped.size();
        const auto part = std::u16string_view(mapped).substr(start, end - start);
        const bool ace = part.substr(0, 4) == u"xn--";
        if (!unicode && ace && part.size() > 63) throw Invalid{};
        auto label = ace ? decode(part.substr(4)) : points(part);
        std::u16string text;
        if (ace || unicode) {
            for (auto cp : label) append(text, cp);
            if (ace && normalize_text(text, 5) != text) throw Invalid{};
        }
        validate(label, strict, unicode || ace);
        if (unicode) {
            result += text;
        } else {
            if (label.size() > 63) throw Invalid{};
            const auto encoded = ace ? std::u16string(part) : encode(label);
            if (encoded.size() > 63) throw Invalid{};
            total += encoded.size();
            result += encoded;
        }
        if (end != mapped.size()) {
            ++total;
            result.push_back('.');
        }
        start = end + 1;
    }
    if (!unicode && total > (mapped.back() == '.' ? 254u : 253u)) throw Invalid{};
    if (input.size() == result.size() && std::equal(input.begin(), input.end(), result.begin(),
            [](char16_t a, char16_t b) { return char_case(a, false) == char_case(b, false); }))
        return std::u16string(input);
    return result;
}

}  // namespace novaclr::vm::typed::idn_labels
#endif
