#ifndef NOVACLR_TYPES_SIGNATURE_MODIFIERS_H
#define NOVACLR_TYPES_SIGNATURE_MODIFIERS_H

#include "binding.h"
#include "metadata/cli_signature.h"

#include <algorithm>

namespace novaclr::types {

enum class ModifierContext { Return, Parameter, Field, Nested };

// A modreq(InAttribute) on the outer BYREF is part of the declaration.
// It does not prove read-only behaviour, initialization or non-escape.
// The resolver accepts no substitute from another assembly or TypeSpec.
inline bool required_input_reference(const BindingScope& scope, std::uint32_t image,
                                     const metadata::TypeSignature& type) {
    const auto core = scope.core_library();
    if (!core || type.element != 0x10 || type.pinned || type.children.size() != 1 ||
        type.modifiers.size() != 1 || !type.modifiers.front().required ||
        (type.modifiers.front().token >> 24) == 27) {
        return false;
    }
    const auto marker = scope.type(image, type.modifiers.front().token);
    return marker.image == *core && scope.is_framework(*core) &&
           marker == scope.find_type(*core, "System.Runtime.InteropServices", "InAttribute");
}

// C# init-only setters carry modreq(IsExternalInit) on a VOID return.
// The marker remains part of method identity in BindingScope and
// same_modifiers; it implies no runtime ABI beyond VOID.
inline bool required_external_init(const BindingScope& scope, std::uint32_t image,
                                   const metadata::TypeSignature& type) {
    const auto core = scope.core_library();
    if (!core || type.element != 0x01 || type.pinned || !type.children.empty() ||
        type.modifiers.size() != 1 || !type.modifiers.front().required ||
        (type.modifiers.front().token >> 24) == 27) {
        return false;
    }
    const auto marker = scope.type(image, type.modifiers.front().token);
    return marker.image == *core && scope.is_framework(*core) &&
           marker == scope.find_type(*core, "System.Runtime.CompilerServices", "IsExternalInit");
}

// Volatile fields carry modreq(IsVolatile) on their outer storage type.
// Original modifiers are still matched by BindingScope; IL volatile. orders access.
inline bool required_volatile_field(const BindingScope& scope, std::uint32_t image,
                                    const metadata::TypeSignature& type) {
    const auto core = scope.core_library();
    if (!core || type.pinned || type.element == 0x01 || type.element == 0x10 ||
        type.element == 0x16 || type.modifiers.size() != 1 || !type.modifiers.front().required ||
        (type.modifiers.front().token >> 24) == 27) {
        return false;
    }
    const auto marker = scope.type(image, type.modifiers.front().token);
    return marker.image == *core && scope.is_framework(*core) &&
           marker == scope.find_type(*core, "System.Runtime.CompilerServices", "IsVolatile");
}

// Optional modifiers remain part of signature matching. Only explicitly
// audited CoreLib markers that are strictly optional hints with no ABI or
// concurrency semantics (IsConst) may be ignored when closing storage or
// executable method signatures. Required-only markers (InAttribute,
// IsExternalInit, IsVolatile) are never admitted as modopt.
inline bool ignorable_optional_modifier(const BindingScope& scope, std::uint32_t image,
                                        const metadata::CustomModifier& modifier,
                                        std::uint8_t element, ModifierContext) {
    const auto core = scope.core_library();
    if (modifier.required || !core || !scope.is_framework(*core) || (modifier.token >> 24) == 27) {
        return false;
    }
    const auto marker = scope.type(image, modifier.token);
    if (marker.image != *core) {
        return false;
    }
    return element != 0x01 && element != 0x16 && element != 0x1b &&
           marker == scope.find_type(*core, "System.Runtime.CompilerServices", "IsConst");
}

// Validate modifiers for executable storage/signature projection without
// erasing them from raw metadata matching. Rejects pinned locals, unknown
// modreq/modopt (including CallConv*), duplicate modreq, and spoofed markers.
inline bool check_executable_modifiers(const BindingScope& scope, std::uint32_t image,
                                       const metadata::TypeSignature& type, ModifierContext where,
                                       bool* read_only_return = nullptr) {
    if (type.pinned) {
        return false;
    }
    if (type.modifiers.empty()) {
        return true;
    }
    const auto core = scope.core_library();
    if (!core || !scope.is_framework(*core)) {
        return false;
    }
    bool saw_required = false;
    bool read_only = false;
    for (const auto& modifier : type.modifiers) {
        if (!modifier.required) {
            if (!ignorable_optional_modifier(scope, image, modifier, type.element, where)) {
                return false;
            }
            continue;
        }
        if (saw_required || (modifier.token >> 24) == 27) {
            return false;
        }
        saw_required = true;
        const auto marker = scope.type(image, modifier.token);
        if (marker.image != *core) {
            return false;
        }
        if ((where == ModifierContext::Return || where == ModifierContext::Parameter) &&
            type.element == 0x10 && type.children.size() == 1 &&
            marker == scope.find_type(*core, "System.Runtime.InteropServices", "InAttribute")) {
            if (where == ModifierContext::Return) {
                read_only = true;
            }
            continue;
        }
        if (where == ModifierContext::Return && type.element == 0x01 && type.children.empty() &&
            marker == scope.find_type(*core, "System.Runtime.CompilerServices", "IsExternalInit")) {
            continue;
        }
        if (where == ModifierContext::Field && type.element != 0x01 && type.element != 0x10 &&
            type.element != 0x16 &&
            marker == scope.find_type(*core, "System.Runtime.CompilerServices", "IsVolatile")) {
            continue;
        }
        return false;
    }
    if (read_only_return && read_only) {
        *read_only_return = true;
    }
    return true;
}

namespace modifier_detail {

constexpr std::uint32_t max_modifier_depth = 64;

inline metadata::SignatureTree signature(const BindingScope& scope, Definition method) {
    return metadata::parse_signature(scope.image(method.image).method(method.token).signature,
                                     metadata::SignatureKind::MethodDef);
}

inline bool modified(const metadata::TypeSignature& type) {
    return !type.modifiers.empty() ||
           std::any_of(type.children.begin(), type.children.end(), modified);
}

inline bool same_exact_type(const BindingScope& scope, std::uint32_t left,
                            const metadata::TypeSignature& a, std::uint32_t right,
                            const metadata::TypeSignature& b, std::uint32_t depth);

inline bool same_modifier_token(const BindingScope& scope, std::uint32_t left, std::uint32_t a,
                                std::uint32_t right, std::uint32_t b, std::uint32_t depth) {
    const bool a_spec = (a >> 24) == 27;
    const bool b_spec = (b >> 24) == 27;
    if (!a_spec && !b_spec) {
        return scope.type(left, a) == scope.type(right, b);
    }
    if (depth >= max_modifier_depth) {
        throw Failure{Error::LimitExceeded, "CLI modifier comparison depth exceeded"};
    }
    const auto decode = [&](std::uint32_t image, std::uint32_t token) {
        const auto& tables = scope.image(image).tables();
        return metadata::parse_signature(tables.blob(tables.column(token, 0)),
                                         metadata::SignatureKind::TypeSpec).return_type;
    };
    if (a_spec && b_spec) {
        return same_exact_type(scope, left, decode(left, a), right, decode(right, b), depth + 1);
    }
    const auto spec = a_spec ? decode(left, a) : decode(right, b);
    const auto spec_image = a_spec ? left : right;
    const auto other_image = a_spec ? right : left;
    const auto other_token = a_spec ? b : a;
    return spec.modifiers.empty() && !spec.pinned &&
           (spec.element == 0x11 || spec.element == 0x12) &&
           scope.type(spec_image, spec.token) == scope.type(other_image, other_token);
}

inline bool same_exact_type(const BindingScope& scope, std::uint32_t left,
                            const metadata::TypeSignature& a, std::uint32_t right,
                            const metadata::TypeSignature& b, std::uint32_t depth) {
    if (a.element != b.element || a.generic_kind != b.generic_kind || a.index != b.index ||
        a.pinned != b.pinned || a.rank != b.rank || a.sizes != b.sizes ||
        a.lower_bounds != b.lower_bounds || a.calling_convention != b.calling_convention ||
        a.generic_count != b.generic_count || a.sentinel != b.sentinel ||
        a.children.size() != b.children.size() || a.modifiers.size() != b.modifiers.size()) {
        return false;
    }
    if (a.token || b.token) {
        if (!a.token || !b.token || scope.type(left, a.token) != scope.type(right, b.token)) {
            return false;
        }
    }
    for (std::size_t i = 0; i < a.modifiers.size(); ++i) {
        if (a.modifiers[i].required != b.modifiers[i].required ||
            !same_modifier_token(scope, left, a.modifiers[i].token, right, b.modifiers[i].token, depth)) {
            return false;
        }
    }
    for (std::size_t i = 0; i < a.children.size(); ++i) {
        if (!same_exact_type(scope, left, a.children[i], right, b.children[i], depth)) {
            return false;
        }
    }
    return true;
}

inline bool same(const BindingScope& scope, std::uint32_t left, const metadata::TypeSignature& a,
                 std::uint32_t right, const metadata::TypeSignature& b) {
    if (a.modifiers.size() != b.modifiers.size()) {
        return false;
    }
    for (std::size_t i = 0; i < a.modifiers.size(); ++i) {
        const auto& x = a.modifiers[i];
        const auto& y = b.modifiers[i];
        if (x.required != y.required ||
            !same_modifier_token(scope, left, x.token, right, y.token, 0)) {
            return false;
        }
    }
    // A substituted VAR can have a different source tree. Only descend
    // below matching constructors. An unmatched subtree must be bare.
    if (a.element != b.element || a.children.size() != b.children.size()) {
        return !std::any_of(a.children.begin(), a.children.end(), modified) &&
               !std::any_of(b.children.begin(), b.children.end(), modified);
    }
    for (std::size_t i = 0; i < a.children.size(); ++i) {
        if (!same(scope, left, a.children[i], right, b.children[i])) {
            return false;
        }
    }
    return true;
}

}  // namespace modifier_detail

inline bool has_modifiers(const BindingScope& scope, Definition method) {
    const auto tree = modifier_detail::signature(scope, method);
    return modifier_detail::modified(tree.return_type) ||
           std::any_of(tree.parameters.begin(), tree.parameters.end(), modifier_detail::modified);
}

// Additional condition for declaration matching after comparing closed
// types and calling conventions. Delegate target compatibility is distinct.
inline bool same_modifiers(const BindingScope& scope, Definition left, Definition right) {
    if (left == right) {
        return true;
    }
    const auto a = modifier_detail::signature(scope, left);
    const auto b = modifier_detail::signature(scope, right);
    if (a.parameters.size() != b.parameters.size() ||
        !modifier_detail::same(scope, left.image, a.return_type, right.image, b.return_type)) {
        return false;
    }
    for (std::size_t i = 0; i < a.parameters.size(); ++i) {
        if (!modifier_detail::same(scope, left.image, a.parameters[i], right.image, b.parameters[i])) {
            return false;
        }
    }
    return true;
}

}  // namespace novaclr::types

#endif
