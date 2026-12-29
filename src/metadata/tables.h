#ifndef NOVACLR_METADATA_TABLES_H
#define NOVACLR_METADATA_TABLES_H

#include "metadata/pe.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <string_view>
#include <vector>

namespace novaclr::metadata {

// Borrows immutable image bytes. Table numbers and columns are zero-based,
// row IDs and GUIDs are one-based. Offsets always refer to the file.
class Tables {
public:
    explicit Tables(const PeView& pe);
    Tables(const std::vector<uint8_t>& bytes, FileRange data, FileRange strings,
           FileRange blobs, FileRange guids, bool compressed = true);

    // Offsets in this view belong to one backing image, even for byte-identical DLLs.
    bool belongs_to(const PeView& pe) const noexcept { return &bytes_ == &pe.bytes(); }
    uint32_t count(size_t table) const;
    size_t count_offset(size_t table) const;
    size_t offset(size_t table, uint32_t rid, size_t column) const;
    uint32_t get(size_t table, uint32_t rid, size_t column) const;
    std::string_view string(uint32_t index) const;
    FileRange blob(uint32_t index) const;
    FileRange guid(uint32_t index) const;

private:
    struct Layout {
        uint32_t rows;
        size_t count_offset;
        size_t start;
        size_t columns;
        std::array<size_t, 10> offsets;  // Includes end of the last column.
    };

    const Layout& layout(size_t table) const;
    void validate_indices() const;

    const std::vector<uint8_t>& bytes_;
    ByteReader reader_;
    FileRange strings_;
    FileRange blobs_;
    FileRange guids_;
    std::array<Layout, 45> layouts_{};
};

}  // namespace novaclr::metadata

#endif
