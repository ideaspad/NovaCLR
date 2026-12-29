#ifndef NOVACLR_METADATA_IMAGE_H
#define NOVACLR_METADATA_IMAGE_H

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace novaclr::metadata {

struct ParseError {
    int32_t status;
    size_t offset;  // File offset, not an IL offset.
    const char* reason;
};

struct Method {
    std::string type;
    std::string name;
    std::string signature; // Canonical ABI spelling, e.g. i32(i32,i32).
    uint32_t token = 0;
    uint32_t rva = 0;
    uint16_t flags = 0;
    uint16_t impl_flags = 0;
    size_t signature_offset = 0;
    size_t signature_size = 0;
    size_t body_offset = 0;
    size_t body_size = 0;
    size_t il_offset = 0;
    size_t il_size = 0;
    uint32_t parameter_count = 0;
    uint8_t calling_convention = 0;
    uint32_t local_signature = 0;
    uint32_t local_count = 0;
    bool locals_i32 = true;
    uint16_t max_stack = 0;
    bool init_locals = false;
    bool has_sections = false;
    bool supported = false;
    // Internal integer calls only. The mixed graph separately validates
    // Boolean/Char/I1/U1/I2/U2/I4/U4 signatures. This never grants public ABI resolution.
    bool narrow_scalar = false;
};

struct Image {
    std::vector<uint8_t> bytes;
    std::array<uint8_t, 32> sha256{};
    std::string assembly_name;
    std::string assembly_identity;
    std::string module_name;
    std::array<uint8_t, 16> mvid{};
    std::vector<Method> methods; // MethodDef row order, including non-scalar methods.
};

// Owns its bytes. No view into the caller's buffer survives the call.
Image parse_image(const uint8_t* data, size_t size);
// Returns 0, 4 (absent/ambiguous) or 5 (unsupported). Commit only on success.
int32_t resolve_method(const Image& image, std::string_view type, std::string_view name,
                       std::string_view signature, const Method*& result) noexcept;

}  // namespace novaclr::metadata

#endif
