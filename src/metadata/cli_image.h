#ifndef NOVACLR_METADATA_CLI_IMAGE_H
#define NOVACLR_METADATA_CLI_IMAGE_H

#include "base/kernel.h"
#include "metadata/cli_pe.h"
#include "metadata/cli_tables.h"

#include <cstdint>
#include <memory>
#include <string_view>
#include <utility>
#include <vector>

namespace novaclr::metadata {

struct MethodInfo {
    std::uint32_t token;
    std::uint32_t owner;  // Defining TypeDef token.
    std::uint32_t rva;
    std::uint32_t impl_flags;
    std::uint32_t flags;
    std::string_view name;
    Bytes signature;
    std::uint32_t parameter_count;
    bool is_i32;  // Signature shape only, not execution eligibility.
};

struct ScalarBody {
    Bytes il;
    std::uint32_t argument_count;
    std::uint32_t local_count;
    std::uint32_t max_stack;
    bool init_locals;
    std::uint32_t file_offset;  // First IL byte in the file.
};

// Owns a private copy of the original PE. Tokens have meaning only with their
// defining image. All returned strings and byte ranges borrow this image.
class CliImage {
public:
    // Only the framework adapter may opt in to a previously authenticated
    // implementation package. No CLI flag enables this mode implicitly.
    explicit CliImage(Bytes file, PeMode mode = PeMode::Ordinary);
    // Transfers the authenticated snapshot without a second file copy.
    // This parser does not issue a framework binding grant.
    static std::unique_ptr<const CliImage> adopt_framework_file(std::vector<std::uint8_t>&& file) {
        return std::unique_ptr<const CliImage>(new CliImage(PeMode::FrameworkIL, std::move(file)));
    }
    CliImage(const CliImage&) = delete;
    CliImage& operator=(const CliImage&) = delete;

    Bytes file() const noexcept;
    const CliPe& pe() const noexcept { return pe_; }
    const CliTables& tables() const noexcept { return tables_; }
    std::string_view assembly_name() const;
    // Zero certifies no candidate for interop equivalence in this image.
    // A nonzero CustomAttribute row only withholds that negative proof.
    std::uint32_t equivalence_candidate() const noexcept { return equivalence_candidate_; }
    bool is_reference_assembly() const noexcept { return reference_assembly_; }
    void check_target_x64() const;
    void check_target_wasm32() const;

    std::uint32_t resolve_i32(std::string_view type_name, std::string_view method_name,
                              std::string_view signature) const;
    // Kinds are published only on success, result first and then parameters.
    std::uint32_t resolve_values(std::string_view type_name, std::string_view method_name,
                                 std::string_view signature,
                                 std::vector<std::uint32_t>* kinds = nullptr) const;
    void check_values_entry(std::uint32_t token) const;
    MethodInfo method(std::uint32_t token) const;
    MethodBody body(std::uint32_t token) const;
    ScalarBody scalar_body(std::uint32_t token) const;

private:
    CliImage(PeMode mode, std::vector<std::uint8_t>&& input)
        : storage_(std::move(input)),
          pe_(file(), mode),
          tables_(pe_.metadata(), static_cast<std::uint32_t>(pe_.metadata().data - storage_.data()),
                  mode == PeMode::FrameworkIL) {
        validate_directory(mode);
    }

    void validate_directory(PeMode mode);
    void validate_body(std::uint32_t token, const MethodBody& data) const;
    bool has_initializer(std::uint32_t type_token) const;
    std::uint32_t resolve_public(std::string_view type_name, std::string_view method_name,
                                 std::uint32_t count, const std::vector<std::uint32_t>* kinds) const;
    std::uint32_t method_end(std::uint32_t type_token) const;

    std::vector<std::uint8_t> storage_;
    CliPe pe_;
    CliTables tables_;
    std::vector<std::uint32_t> method_owners_;
    std::vector<bool> generic_types_;
    std::uint32_t equivalence_candidate_ = 0;
    bool reference_assembly_ = false;
};

}  // namespace novaclr::metadata

#endif
