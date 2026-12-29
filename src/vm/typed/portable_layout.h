#ifndef NOVACLR_VM_TYPED_PORTABLE_LAYOUT_H
#define NOVACLR_VM_TYPED_PORTABLE_LAYOUT_H

#include "metadata/image.h"
#include "metadata/table_layout.h"
#include "metadata/tables.h"
#include "vm/typed/blob_reader.h"

namespace novaclr::vm::typed::symbols {

// The standalone Portable PDB stream supplies external type system row
// counts solely for sizing indices. They do not become rows in this reader.
// DLLs still go through the ordinary Tables parser with its original mask.
template<class Root>
void portable_layout(const metadata::ByteReader& source, metadata::FileRange pdb,
                     metadata::FileRange tables, Root& root) {
    if (pdb.size < 32 || tables.size < 24) bad_image();
    const auto entry = source.read32(pdb.offset + 20);
    if (entry != 0 && (entry >> 24) != 6) bad_image();
    const auto external = source.read64(pdb.offset + 24);
    constexpr auto excluded = (1ull << 3) | (1ull << 5) | (1ull << 7) | (1ull << 19) |
                              (1ull << 22) | (3ull << 30);
    if ((external >> 45) || (external & excluded)) bad_image();
    std::array<uint32_t, 56> counts{};
    const auto read_counts = [&](uint64_t mask, size_t start, size_t end) {
        for (uint32_t i = 0; i < counts.size(); ++i) {
            if ((mask & (1ull << i)) == 0) continue;
            if (start + 4 > end) bad_image();
            counts[i] = source.read32(start);
            if (counts[i] > 0xffffff) bad_image();
            start += 4;
        }
        return start;
    };
    read_counts(external, pdb.offset + 32, pdb.offset + pdb.size);
    if (source.read32(tables.offset) || source.read16(tables.offset + 4) != 2) bad_image();
    const auto flags = source.read8(tables.offset + 6);
    if (flags & ~0x47u) bad_image();
    const auto valid = source.read64(tables.offset + 8);
    if (valid & ~0xff000000000000ull) bad_image();
    const auto end = tables.offset + tables.size;
    auto at = read_counts(valid, tables.offset + 24, end);
    if (flags & 0x40u) at += 4;
    if (at > end) bad_image();
    const auto index = [&](uint32_t t) { return counts[t] < 65536 ? 2u : 4u; };
    const auto str = (flags & 1) ? 4u : 2u;
    const auto guid = (flags & 2) ? 4u : 2u;
    const auto blob = (flags & 4) ? 4u : 2u;
    uint32_t parent = 2;
    for (const auto& layout : metadata_handle::coded)
        if (layout.name == "HasCustomDebugInformation")
            for (uint32_t i = 0; i < layout.size; ++i)
                if (counts[layout.tags[i]] >= (65536u >> layout.shift)) parent = 4;

    const auto set_layout = [&](uint32_t table, std::initializer_list<uint32_t> widths) {
        auto& layout = root.layouts[table];
        for (const auto bytes : widths) {
            const auto column = layout.columns++;
            layout.offsets[column + 1] = static_cast<uint8_t>(layout.offsets[column] + bytes);
        }
    };
    set_layout(48, {blob, guid, blob, guid});
    set_layout(49, {index(48), blob});
    set_layout(50, {index(6), index(53), index(51), index(52), 4, 4});
    set_layout(51, {2, 2, str});
    set_layout(52, {str, blob});
    set_layout(53, {index(53), blob});
    set_layout(54, {index(6), index(6)});
    set_layout(55, {parent, guid, blob});
    for (uint32_t t = 0; t < root.rows.size(); ++t) {
        root.starts[t] = static_cast<uint32_t>(at);
        if (t < 45) root.layouts[t] = metadata::empty_table_layout(t, flags);
        if (t < 48) continue;
        root.rows[t] = counts[t];
        const auto bytes = uint64_t{counts[t]} * root.layouts[t].size();
        if (bytes > end - at) bad_image();
        at += static_cast<size_t>(bytes);
    }
    root.portable = true;
}

}  // namespace novaclr::vm::typed::symbols
#endif
