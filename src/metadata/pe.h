#ifndef NOVACLR_METADATA_PE_H
#define NOVACLR_METADATA_PE_H

#include <array>
#include <cstddef>
#include <cstdint>
#include <map>
#include <mutex>
#include <string_view>
#include <vector>

namespace novaclr::metadata {

struct FileRange {
    size_t offset;
    size_t size;
};

// Borrows the immutable image. All reads use absolute file offsets, even
// when restricted to a particular stream or section.
class ByteReader {
public:
    explicit ByteReader(const std::vector<uint8_t>& bytes);
    ByteReader(const std::vector<uint8_t>& bytes, FileRange range);

    void require(size_t file_offset, size_t size, const char* reason) const;
    uint8_t read8(size_t file_offset) const;
    uint16_t read16(size_t file_offset) const;
    uint32_t read32(size_t file_offset) const;
    uint64_t read64(size_t file_offset) const;

private:
    const std::vector<uint8_t>& bytes_;
    FileRange range_;
};

struct MethodBody {
    FileRange body;
    FileRange il;
    uint32_t local_signature;
    uint16_t max_stack;
    bool init_locals;
    bool has_sections;
};

struct CatchTypeCounts {
    uint32_t type_ref;
    uint32_t type_def;
    uint32_t type_spec;
};

// A temporary parser over Image::bytes. Only file ranges escape the view.
class PeView {
public:
    explicit PeView(const std::vector<uint8_t>& bytes);
    const std::vector<uint8_t>& bytes() const { return bytes_; }
    FileRange cli() const noexcept { return cli_; }
    FileRange stream(std::string_view name) const;
    FileRange map_rva(uint32_t rva, size_t field_offset, const char* reason) const;
    // As above, but exclude the CLI header and metadata root including all streams.
    FileRange map_payload_rva(uint32_t rva, size_t field_offset, const char* reason) const;
    MethodBody method_body(uint32_t rva, size_t rva_field_offset, CatchTypeCounts counts) const;

private:
    friend class AssemblyCatalog;
    // A catalog can outlive this view. Compute the content key at most once
    // for a view, without retaining a pointer into the image in the catalog.
    // A copied view starts cold and does not race a reader of the original.
    struct ContentKey {
        ContentKey() = default;
        ContentKey(const ContentKey&) noexcept {}
        std::once_flag once;
        std::array<uint8_t, 32> digest{};
    };
    struct Section {
        uint32_t rva;
        FileRange mapped;
    };

    void read_streams();

    const std::vector<uint8_t>& bytes_;
    std::vector<Section> sections_;
    FileRange cli_{};
    FileRange metadata_{};
    std::map<std::string_view, FileRange> streams_;
    mutable ContentKey content_key_;
};

}  // namespace novaclr::metadata

#endif
