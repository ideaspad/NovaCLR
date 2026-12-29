#ifndef NOVACLR_VM_TYPED_REGISTERED_MATRIX_H
#define NOVACLR_VM_TYPED_REGISTERED_MATRIX_H

#include "bcl/net10/corelib.h"
#include "metadata/type_spec.h"
#include "vm/managed_calls.h"
#include "vm/typed/bind_extension.h"

namespace novaclr::vm::typed {

// 0x50 is an element. 0x51..0x70 carry the ARRAY rank, including [*].
// The low 24 bits identify one actual definition within ManagedCalls.
inline constexpr uint32_t registered_tag = 0x50000000u;

inline bool registered_type(uint32_t id) {
    return id >= registered_tag && (id >> 24) <= 0x70u && (id & 0xffffffu);
}

inline uint32_t registered_rank(uint32_t id) {
    return registered_type(id) ? (id - registered_tag) >> 24 : 0u;
}

inline uint32_t registered_element(uint32_t id) {
    return registered_rank(id) ? registered_tag | (id & 0xffffffu) : 0u;
}

struct RegisteredType {
    uint32_t handle = 0;
    std::string name;

    std::string full_name() const {
        const auto rank = registered_rank(handle);
        if (!rank) return name;
        return name + "[" + (rank == 1 ? "*" : std::string(rank - 1, ',')) + "]";
    }

    void publish(Plan& plan, uint32_t token) const {
        plan.types[token] = {Kind::TypeHandle, handle};
        // Reuse the checked full name, enum and value-type flags used by
        // external TypeRefs. Literal operands remain in their separate set.
        if (const auto element = registered_element(handle))
            plan.literal_type_names.try_emplace(element, name, false, true);
        plan.literal_type_names.try_emplace(handle, full_name(), false, !registered_rank(handle));
    }

    bool matches(const Plan& plan, Type type) const {
        if (!handle || type != Type{Kind::TypeHandle, handle}) return false;
        const auto record = plan.literal_type_names.find(handle);
        if (record == plan.literal_type_names.end() ||
            record->second != std::make_tuple(full_name(), false, !registered_rank(handle))) return false;
        const auto element = registered_element(handle);
        if (!element) return true;
        const auto item = plan.literal_type_names.find(element);
        return item != plan.literal_type_names.end() && item->second == std::make_tuple(name, false, true);
    }
};

inline RegisteredType registered_spec(const Module& module, const Plan& plan, uint32_t token) {
    if (!plan.dependencies) return {};
    uint32_t rank = 0;
    auto reference = token;
    const auto& tables = module.tables;
    if ((token >> 24) == 27) {
        Shape head(module, tables.blob(tables.get(27, token & 0xffffffu, 0)));
        if (!head.take({0x14, 0x11}) || !head.type_ref(reference)) return {};
        const auto spec = metadata::read_type_spec(module.pe, tables, token);
        rank = spec.type.rank;
        if (rank > 32) throw metadata::ParseError{5, spec.type.file_offset, "unsupported external matrix rank"};
        reference = spec.type.children.at(0).type_token;
    }
    if ((reference >> 24) != 1) return {};
    const auto row = reference & 0xffffffu;
    // Platform references retain the established runtime projection.
    if (bcl::net10::is_runtime_ref(tables, row, module.image.bytes, tables.string(tables.get(1, row, 2)),
                                  tables.string(tables.get(1, row, 1)))) return {};
    const auto value = plan.dependencies->registered_struct(module, reference);
    if (!value.first) return {};
    return {registered_tag + (rank << 24) + value.first, value.second};
}

}  // namespace novaclr::vm::typed

#endif
