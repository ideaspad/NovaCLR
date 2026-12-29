#ifndef NOVACLR_VM_TYPED_PARAMETER_SIGNATURE_H
#define NOVACLR_VM_TYPED_PARAMETER_SIGNATURE_H

#include "bcl/net10/corelib.h"
#include "metadata/type_spec.h"
#include "vm/typed/enum_bind.h"
#include "vm/typed/member_scope.h"

#include <array>
#include <functional>

namespace novaclr::vm::typed::member_query {

// A projected Type identity only. This cannot designate managed storage or
// serve as an address. Direction belongs to Param, not the element handle.
inline constexpr uint32_t parameter_byref_tag = 0xf6000000u;

inline uint32_t byref_element(uint32_t id) {
    return (id & 0xffff0000u) == parameter_byref_tag ? id & 0xffffu : 0u;
}

struct ParameterSlot {
    uint32_t type = 0;
    bool required_in = false;
    uint8_t enum_tag = 0;

    bool operator==(const ParameterSlot& other) const {
        return type == other.type && required_in == other.required_in && enum_tag == other.enum_tag;
    }
};

struct ParameterResolver {
    uint32_t type_arity = 0;
    std::function<uint32_t(uint32_t)> type_var;
    std::function<uint32_t(uint32_t)> class_token;
    std::function<uint32_t(uint32_t)> vector_element;
};

inline ParameterSlot parameter_slot(const metadata::Tables& tables, const Image& image,
                                    const metadata::TypeNode& root, const Plan* local,
                                    const ParameterResolver* resolver = nullptr) {
    using E = metadata::ElementType;
    const auto* node = &root;
    const bool required_in = node->kind == E::RequiredModifier;
    if (required_in) {
        const auto token = node->type_token;
        if (token >> 24 != 1 || node->children.size() != 1 ||
            !bcl::net10::is_runtime_ref(tables, token & 0xffffffu, image.bytes,
                                         "System.Runtime.InteropServices", "InAttribute"))
            throw StorageError{5, "unsupported reflected parameter modifier"};
        node = &node->children.front();
    }
    const bool byref = node->kind == E::ByRef;
    if (byref) {
        if (node->children.size() != 1 || node->children.front().kind == E::Void)
            throw StorageError{3, "invalid reflected byref"};
        node = &node->children.front();
    } else if (required_in) {
        throw StorageError{5, "readonly modifier requires a managed reference"};
    }
    if (node->kind == E::Var && resolver && resolver->type_var) {
        const auto resolved = resolver->type_var(node->variable);
        if (byref) {
            if (!projected_kind_id(resolved) || resolved >= static_cast<uint32_t>(Kind::VoidType))
                throw StorageError{5, "unsupported reflected generic byref"};
            return {parameter_byref_tag | resolved, required_in};
        }
        if (local && local->image == &image && (resolved >> 24) == 2) {
            const auto tag = enum_storage_tag(tables, image, local->classes, resolved);
            if (tag) return {resolved, false, tag};
        }
        return {resolved};
    }
    if (node->kind == E::Class && !byref && resolver && resolver->class_token) {
        return {resolver->class_token(node->type_token)};
    }
    if (node->kind == E::SzArray && !byref && node->children.size() == 1 && resolver && resolver->vector_element) {
        const auto element = parameter_slot(tables, image, node->children.front(), local, resolver);
        if (element.required_in || byref_element(element.type))
            throw StorageError{5, "unsupported reflected array element"};
        return {resolver->vector_element(element.type)};
    }
    if (node->kind == E::ValueType && !byref && node->type_token >> 24 == 1) {
        const auto ref = node->type_token & 0xffffffu;
        if (bcl::net10::is_runtime_ref(tables, ref, image.bytes, "System", "Decimal"))
            return {static_cast<uint32_t>(Kind::Decimal)};
        if (bcl::net10::is_runtime_ref(tables, ref, image.bytes, "System", "DateTime"))
            return {static_cast<uint32_t>(Kind::DateTime)};
    }
    if (node->kind == E::ValueType && !byref && local && local->image == &image) {
        const auto tag = enum_storage_tag(tables, image, local->classes, node->type_token);
        if (tag) return {node->type_token, false, tag};
        const auto found = local->classes.find(node->type_token);
        if (found != local->classes.end() && found->second.value_type && !found->second.generic)
            return {node->type_token};
    }
    const auto scalar = member_scalar(static_cast<uint32_t>(node->kind));
    return {byref ? parameter_byref_tag | scalar : scalar, required_in};
}

// MethodDef and Property signatures have the same type slots after their
// headers. Check the original convention, then give the existing signature
// decoder a private copy with only the PROPERTY convention bit removed.
struct ParameterSignature {
    ParameterSlot result;
    std::array<ParameterSlot, 64> arguments{};
    uint32_t count = 0;
    bool instance = false;

    ParameterSignature(const metadata::Tables& tables, const Image& image, metadata::FileRange blob,
                       bool is_property, const Plan* local = nullptr,
                       const ParameterResolver* resolver = nullptr) {
        if (blob.size < 3) throw StorageError{3, "truncated reflected signature"};
        if (blob.size > 1024) throw StorageError{5, "reflected signature size limit"};
        const auto* raw = image.bytes.data() + blob.offset;
        instance = (raw[0] & 0x20) != 0;
        if ((raw[0] & ~0x20u) != (is_property ? 8u : 0u) || raw[1] > arguments.size())
            throw StorageError{5, "unsupported reflected calling convention"};
        std::vector<uint8_t> copy;
        if (is_property) {
            copy.assign(raw, raw + blob.size);
            copy[0] ^= 8u;
            raw = copy.data();
        }
        const auto decoded = metadata::decode_method_signature_tree(
            raw, blob.size, blob.offset,
            {tables.count(2), tables.count(1), resolver ? resolver->type_arity : 0u, 0},
            metadata::MethodSignatureKind::Definition);
        const auto& slots = decoded.signature.children;
        count = raw[1];
        if (slots.size() != count + 1u) throw StorageError{3, "invalid reflected signature arity"};
        result = parameter_slot(tables, image, slots.front(), local, resolver);
        if (is_property && result.type == static_cast<uint32_t>(Kind::VoidType))
            throw StorageError{3, "void property type"};
        for (uint32_t i = 0; i < count; ++i)
            arguments[i] = parameter_slot(tables, image, slots[i + 1], local, resolver);
    }
};

}  // namespace novaclr::vm::typed::member_query

#endif
