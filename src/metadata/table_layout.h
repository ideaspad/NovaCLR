#ifndef NOVACLR_METADATA_TABLE_LAYOUT_H
#define NOVACLR_METADATA_TABLE_LAYOUT_H

#include <array>
#include <cstdint>

namespace novaclr::metadata {

class Tables;

// Describes a verified row without retaining its source bytes. The final
// offset is the row width. An empty table still has column widths.
struct TableLayout {
    std::array<uint8_t, 10> offsets{};
    uint8_t columns = 0;
    uint8_t size() const { return offsets[columns]; }
};

TableLayout table_layout(const Tables& tables, uint32_t table, uint8_t heap_flags);
TableLayout empty_table_layout(uint32_t table, uint8_t heap_flags);

}  // namespace novaclr::metadata
#endif
