#ifndef NOVACLR_METADATA_CLI_TABLES_H
#define NOVACLR_METADATA_CLI_TABLES_H

#include "base/kernel.h"

#include <array>
#include <string_view>
#include <vector>

namespace novaclr::metadata {

// Borrows the complete BSJB directory from immutable, image-owned storage.
// Callers pass full metadata tokens and zero-based column numbers. Coded
// indices remain encoded so the signature/binding layer controls resolution.
class CliTables {
public:
    CliTables(Bytes metadata, std::uint32_t metadata_file_offset);
    std::uint32_t rows(std::uint32_t table) const;
    std::uint32_t column(std::uint32_t token, std::uint32_t column) const;
    std::uint32_t file_offset(std::uint32_t token, std::uint32_t column = 0) const;

    std::string_view string(std::uint32_t index) const;
    Bytes guid(std::uint32_t index) const;
    Bytes blob(std::uint32_t index) const;
    std::uint32_t blob_file_offset(std::uint32_t index) const;
    // Offset within #US (without the 0x70 tag). UTF-16LE, excluding the flag.
    Bytes user_string(std::uint32_t index) const;

private:
    friend class CliImage;
    // The ordinary constructor checks ECMA-335 II.24.2.4 exactly. Only
    // the framework parser can select compatibility with shipped IL.
    CliTables(Bytes metadata, std::uint32_t metadata_file_offset, bool framework)
        : CliTables(metadata, metadata_file_offset) {
        framework_strings_ = framework;
    }

    struct Table {
        std::uint32_t start;
        std::uint32_t count;
        std::uint8_t stride;
        std::array<std::uint8_t, 10> offsets;
    };
    struct Heap {
        Bytes bytes{};
        std::uint32_t offset{};
    };

    void parse_directory(Bytes metadata);
    void parse_tables();
    void validate_indices() const;
    void validate_heaps();
    Bytes record(const Heap& heap, std::uint32_t index, std::uint32_t origin,
                 std::uint32_t token) const;
    std::uint32_t read_cell(const Table& table, std::uint32_t row_start,
                            std::uint32_t column) const;

    std::uint32_t base_;
    Bytes tables_{};
    std::uint32_t tables_offset_{};
    std::array<Table, 45> layout_{};
    Heap strings_;
    Heap guids_;
    Heap blobs_;
    Heap user_strings_;
    std::vector<bool> valid_strings_;
    bool framework_strings_ = false;
};

}  // namespace novaclr::metadata

#endif
