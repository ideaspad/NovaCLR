#ifndef NOVACLR_BCL_NET10_CORELIB_H
#define NOVACLR_BCL_NET10_CORELIB_H

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace novaclr::metadata {
struct Image;
class Tables;
}

namespace novaclr::bcl::net10 {

enum class Error {
    None, Inactive, Target, Identity, Field, ReferenceMap, Initializer, Binding, Unsupported
};

struct FieldLayout {
    uint32_t token;
    std::string name;
    std::string signature_hex;
    uint32_t offset_bytes;
};

struct TypeLayout {
    std::string assembly;
    std::array<uint8_t, 16> mvid{};
    std::string name;
    std::string base;
    uint32_t token = 0;
    uint32_t pointer_bits = sizeof(void*) * 8;
    uint32_t size_bytes = 0;
    uint32_t alignment_bytes = 1;
    bool before_field_init = false;
    bool has_initializer = false;
    std::vector<FieldLayout> fields;
    // GC payload starts at zero. Object headers belong to the allocator.
    std::vector<uint32_t> reference_offsets;
    // NativeAOT's EEType pointer and array count are header metadata, separate
    // from NovaCLR payloads. Offsets are relative to their declaring header.
    std::vector<FieldLayout> runtime_header_fields{};
};

struct Binding {
    std::string type;
    std::string name;
    std::string signature_hex;
    bool internal_call = false;
};

struct Profile {
    std::vector<TypeLayout> types;
    std::vector<Binding> bindings;
};

// Descriptors from independently pinned implementations. Copies may be used to
// validate a consumer's cached layout and binding requirements before activation.
const Profile& win_x64_profile();
const Profile& wasm32_profile();
Error compare_layout(const TypeLayout& expected, const TypeLayout& candidate) noexcept;

class CoreLib {
public:
    // The owner passes immutable implementation bytes for this call only.
    // A failed check leaves the previous state unchanged; do not reuse after an error.
    Error activate(const uint8_t* bytes, size_t size_bytes, uint32_t pointer_bits = sizeof(void*) * 8);
    Error activate(const uint8_t* bytes, size_t size_bytes, uint32_t pointer_bits,
                   const Profile& candidate);
    // Offline compilation may inspect the target profile but cannot execute it.
    Error prepare_wasm32(const uint8_t* bytes, size_t size_bytes,
                         const Profile& candidate = wasm32_profile());
    bool active() const noexcept { return active_; }
    bool prepared() const noexcept { return profile_ != nullptr; }
    uint32_t pointer_bits() const noexcept { return prepared() ? profile_->types[0].pointer_bits : 0; }
    std::array<uint8_t, 32> digest() const noexcept { return digest_; }
    bool has_span_conversion() const noexcept;
    bool has_span_indexer() const noexcept;
    bool has_binding(std::string_view type, std::string_view name,
                     std::string_view signature_hex) const noexcept;
    const TypeLayout* find_type(std::string_view name) const noexcept;

private:
    Error verify(const uint8_t* bytes, size_t size_bytes, uint32_t pointer_bits,
                 const Profile* candidate, bool offline);
    const Profile* profile_ = nullptr;
    std::array<uint8_t, 32> digest_{};
    bool active_ = false;
};

// These helpers borrow the already validated image. Pass a TypeRef row ID for a
// reference, a full TypeDef token for a definition. ParseError retains file offsets.
bool is_runtime_ref(const metadata::Tables& tables, uint32_t type_ref_rid,
                    const std::vector<uint8_t>& bytes, std::string_view type_ns,
                    std::string_view name);
bool is_object_ref(const metadata::Tables& tables, uint32_t type_ref_rid,
                   const std::vector<uint8_t>& bytes);
Error load_class(const CoreLib& core, const metadata::Image& image,
                 uint32_t type_def_token, TypeLayout& out);

}  // namespace novaclr::bcl::net10

#endif
