#ifndef NOVACLR_METADATA_CLI_PE_H
#define NOVACLR_METADATA_CLI_PE_H

#include "base/kernel.h"

#include <cstdint>
#include <memory>
#include <vector>

namespace novaclr::metadata {

// FrameworkIL requires a separately authenticated runtime pack. This view
// never binds or enters any native code from a ReadyToRun directory.
enum class PeMode { Ordinary, FrameworkIL };

struct EhClause {
    std::uint32_t flags;
    std::uint32_t try_offset;
    std::uint32_t try_length;
    std::uint32_t handler_offset;
    std::uint32_t handler_length;
    std::uint32_t class_token_or_filter_offset;
    std::uint32_t file_offset;
};

struct MethodBody {
    Bytes il{};
    std::uint32_t file_offset = 0;  // First IL byte, not the method header.
    std::uint32_t max_stack = 0;
    std::uint32_t local_signature = 0;
    bool init_locals = false;
    bool has_eh = false;
    std::vector<EhClause> clauses;
};

// The caller owns the immutable file. All returned byte views borrow it.
class CliPe {
public:
    explicit CliPe(Bytes file, PeMode mode = PeMode::Ordinary);
    Bytes metadata() const noexcept { return metadata_; }
    std::uint32_t entry_point() const noexcept { return entry_point_; }
    std::uint32_t entry_point_offset() const noexcept { return entry_point_offset_; }
    std::uint16_t machine() const noexcept { return machine_; }
    std::uint32_t flags() const noexcept { return flags_; }
    bool pe32_plus() const noexcept { return pe32_plus_; }
    Bytes at_rva(std::uint32_t rva, std::uint32_t size) const;
    MethodBody body(std::uint32_t rva) const;

private:
    friend class ManifestResource;
    Bytes mapped_tail(std::uint32_t rva, std::uint32_t source_offset) const;
    void read_sections(std::uint32_t offset, std::uint32_t count, std::uint32_t optional);
    void read_cli(std::uint32_t directory, PeMode mode);

    struct Section {
        std::uint32_t rva;
        std::uint32_t size;
        std::uint32_t file_offset;
    };

    Bytes file_;
    Bytes metadata_{};
    // A cold allocation only for images with a managed resource directory.
    // Its identity distinguishes identical files and reused image addresses.
    std::shared_ptr<const Bytes> resources_;
    std::uint32_t entry_point_ = 0;
    std::uint32_t entry_point_offset_ = 0;
    std::uint16_t machine_ = 0;
    std::uint32_t flags_ = 0;
    bool pe32_plus_ = false;
    std::vector<Section> sections_;
    std::vector<Bytes> directories_;
};

}  // namespace novaclr::metadata

#endif
