#ifndef NOVACLR_METADATA_UNSAFE_ACCESSOR_H
#define NOVACLR_METADATA_UNSAFE_ACCESSOR_H

#include "metadata/assembly_refs.h"
#include "metadata/utf8.h"

namespace novaclr::metadata::accessor {

// CLI compressed unsigned integer within a caller-bounded signature or SerString.
inline uint32_t compressed(const ByteReader& input, size_t& at) {
    const auto first = input.read8(at++);
    if (first < 0x80) return first;
    if (first >= 0xe0) throw ParseError{3, at - 1, "invalid accessor compressed integer"};
    const bool wide = first >= 0xc0;
    uint32_t value = first & (wide ? 31u : 63u);
    for (int i = 0; i < (wide ? 3 : 1); ++i) value = (value << 8) | input.read8(at++);
    if (value < (wide ? 16384u : 128u)) throw ParseError{3, at, "noncanonical accessor integer"};
    return value;
}

inline bool value(const PeView& pe, FileRange blob) {
    const ByteReader bytes(pe.bytes(), blob);
    const auto base = blob.offset;
    if (blob.size < 8 || bytes.read16(base) != 1 || bytes.read32(base + 2) > 4) return false;
    const auto count = bytes.read16(base + 6);
    if (!count) return blob.size == 8;
    // One optional string property named Name.
    if (count != 1 || blob.size < 16 || bytes.read16(base + 8) != 0x0e54 ||
        bytes.read8(base + 10) != 4 || bytes.read32(base + 11) != 0x656d614e) return false;
    size_t at = base + 15;
    if (bytes.read8(at) == 0xff) return blob.size == 16;
    const size_t length = compressed(bytes, at);
    if (length != base + blob.size - at) return false;
    return valid_utf8({reinterpret_cast<const char*>(pe.bytes().data() + at), length});
}

inline bool constructor(const PeView& pe, const Tables& t, uint32_t coded, bool core) {
    constexpr std::string_view ns = "System.Runtime.CompilerServices";
    const auto rid = coded >> 3;
    const bool local = (coded & 7) == 2;
    if (!local && (coded & 7) != 3) return false;
    uint32_t owner = 0;
    if (local) {
        if (!core || t.string(t.get(6, rid, 3)) != ".ctor") return false;
        uint32_t lo = 1, hi = t.count(2) + 1;
        while (lo + 1 < hi) {
            const auto mid = lo + (hi - lo) / 2;
            if (t.get(2, mid, 5) <= rid) lo = mid;
            else hi = mid;
        }
        owner = lo;
    } else {
        const auto parent = t.get(10, rid, 0);
        if ((parent & 7) != 1 || t.string(t.get(10, rid, 1)) != ".ctor") return false;
        owner = parent >> 3;
    }
    const size_t table = local ? 2 : 1;
    if (t.string(t.get(table, owner, 1)) != "UnsafeAccessorAttribute" ||
        t.string(t.get(table, owner, 2)) != ns) return false;
    const auto sig = t.blob(local ? t.get(6, rid, 4) : t.get(10, rid, 2));
    const ByteReader reader(pe.bytes(), sig);
    if (sig.size < 5 || reader.read32(sig.offset) != 0x11010120) return false;
    size_t at = sig.offset + 4;
    const auto kind = compressed(reader, at);
    const auto row = kind >> 2;
    if (at != sig.offset + sig.size || (kind & 3u) != (local ? 0u : 1u) ||
        !row || row > t.count(table) || t.string(t.get(table, row, 1)) != "UnsafeAccessorKind" ||
        t.string(t.get(table, row, 2)) != ns) return false;
    if (local) return true;
    const auto scope = t.get(1, owner, 0);
    return (scope & 3) == 2 && scope == t.get(1, row, 0) &&
        read_assembly_ref(pe, t, scope >> 2) ==
        "System.Runtime, Version=10.0.0.0, Culture=neutral, PublicKeyToken=b03f5f7f11d50a3a, Flags=0";
}

// No target is resolved here. This index only admits metadata-only declarations.
inline std::vector<bool> declarations(const PeView& pe, const Tables& t, const Image& image) {
    std::vector<bool> found(t.count(6) + 1);
    const bool core = image.assembly_name == "System.Private.CoreLib" && token_identity(pe, t) ==
        "System.Private.CoreLib, Version=10.0.0.0, Culture=neutral, PublicKeyToken=7cec85d7bea7798e, Flags=0";
    for (uint32_t i = 1; i <= t.count(12); ++i) {
        const auto parent = t.get(12, i, 0);
        const auto method = parent >> 5;
        if ((parent & 31) || t.get(6, method, 0) || (t.get(6, method, 2) & 0x2410) != 0x10 ||
            (t.get(6, method, 1) & 0x1017) || !constructor(pe, t, t.get(12, i, 1), core)) continue;
        if (found[method] || !value(pe, t.blob(t.get(12, i, 2)))) {
            throw ParseError{3, t.offset(12, i, 2), "invalid UnsafeAccessor declaration"};
        }
        found[method] = true;
    }
    return found;
}

}  // namespace novaclr::metadata::accessor
#endif
