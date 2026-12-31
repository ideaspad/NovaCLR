#ifndef NOVACLR_TYPES_BINDING_H
#define NOVACLR_TYPES_BINDING_H

#include "metadata/cli_image.h"

#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <string_view>
#include <tuple>
#include <vector>

namespace novaclr::loader {
class FrameworkInput;
}

namespace novaclr::types {

// Local to one BindingScope. Never cache across contexts or use the pair as
// the identity of a closed generic instance.
struct Definition {
    std::uint32_t image;  // zero-based index in the sealed directory
    std::uint32_t token;  // complete TypeDef or MethodDef token
};

struct MissingBase {
    std::uint32_t image;
    std::uint32_t type_ref;
};

constexpr bool operator==(Definition a, Definition b) noexcept {
    return a.image == b.image && a.token == b.token;
}

constexpr bool operator!=(Definition a, Definition b) noexcept {
    return !(a == b);
}

// Immutable, one module per assembly. All images must outlive the scope.
// Resolves declarations only. Access, constraints, initialization and execution
// eligibility remain separate obligations of the consumer.
class BindingScope {
public:
    explicit BindingScope(std::vector<const metadata::CliImage*> images);
    // Every grant must own the exact image already present in the directory.
    BindingScope(std::vector<const metadata::CliImage*> images,
                 const std::vector<const loader::FrameworkInput*>& framework);
    std::optional<std::uint32_t> core_library() const noexcept { return core_; }
    bool is_framework(std::uint32_t index) const;
    std::size_t image_count() const noexcept { return images_.size(); }
    const loader::FrameworkInput* framework_input(std::uint32_t index) const {
        return is_framework(index) ? framework_[index] : nullptr;
    }
    const metadata::CliImage& image(std::uint32_t index) const;
    std::uint32_t assembly(std::uint32_t source, std::uint32_t assembly_ref) const;
    Definition type(std::uint32_t source, std::uint32_t token) const;
    std::uint32_t enclosing(Definition type) const;  // outer TypeDef token, or zero
    Definition find_type(std::uint32_t image, std::string_view name_space, std::string_view name) const;
    Definition method(std::uint32_t source, std::uint32_t token) const;
    // Match a MemberRef against its already resolved declaring type, before
    // substituting type or method arguments. Returns Field or MethodDef token.
    std::uint32_t find_declaration(std::uint32_t source, std::uint32_t token,
                                   Definition target, bool field) const;
    // Validates the nominal Extends chain, not generic expansion/constraints.
    void validate_bases(Definition type) const;
    // Only for static calls independent of the missing base. An absent
    // assembly stops the walk. A present but mismatched identity still fails.
    [[nodiscard]] std::optional<MissingBase> validate_static_bases(Definition type) const;

private:
    std::optional<std::uint32_t> lookup_assembly(std::uint32_t source, std::uint32_t token) const;
    std::optional<MissingBase> walk_bases(Definition type, bool allow_missing) const;
    using TypeKey = std::tuple<std::uint32_t, std::string_view, std::string_view>;
    std::vector<const metadata::CliImage*> images_;
    std::vector<const loader::FrameworkInput*> framework_;
    std::optional<std::uint32_t> core_;
    std::vector<std::vector<std::uint32_t>> owners_;
    std::vector<std::map<TypeKey, std::uint32_t>> types_;
};

}  // namespace novaclr::types

#endif
