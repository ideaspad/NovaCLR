#ifndef NOVACLR_VM_TYPED_ARRAY_IDENTITY_H
#define NOVACLR_VM_TYPED_ARRAY_IDENTITY_H

#include "metadata/generic_constraints.h"
#include "vm/typed/array_bind.h"
#include "vm/typed/bind_extension.h"
#include "vm/typed/generic.h"
#include "vm/typed/imported_closure.h"

#include <algorithm>

namespace novaclr::vm::typed {

// Exact array identities only. TypeHandle marks a reflection-only projection,
// not a new storage kind. Erased System.Array cannot supply element identity.
struct ArrayIdentity {
    uint8_t element;
    Kind kind;
    Kind element_kind;
    std::string_view name;
};

inline constexpr ArrayIdentity array_identities[] = {
    {0x02, Kind::BooleanArray, Kind::Boolean, "System.Boolean[]"},
    {0x03, Kind::CharArray, Kind::Character, "System.Char[]"},
    {0x04, Kind::I8Array, Kind::I8, "System.SByte[]"},
    {0x05, Kind::ByteArray, Kind::U8, "System.Byte[]"},
    {0x06, Kind::I16Array, Kind::I16, "System.Int16[]"},
    {0x07, Kind::U16Array, Kind::U16, "System.UInt16[]"},
    {0x08, Kind::Array, Kind::I32, "System.Int32[]"},
    {0x09, Kind::U32Array, Kind::U32, "System.UInt32[]"},
    {0x0a, Kind::LongArray, Kind::I64, "System.Int64[]"},
    {0x0b, Kind::ULongArray, Kind::U64, "System.UInt64[]"},
    {0x0c, Kind::SingleArray, Kind::F32, "System.Single[]"},
    {0x0d, Kind::TypeHandle, Kind::F64, "System.Double[]"},
    {0x0e, Kind::StringArray, Kind::String, "System.String[]"},
    {0x1c, Kind::ObjectArray, Kind::Object, "System.Object[]"},
};

// Rank zero is reserved for SZARRAYs without a dedicated storage kind.
inline constexpr uint32_t array_vector_id(const ArrayIdentity& item) {
    return item.kind == Kind::TypeHandle ? matrix_id(item.element, 0) : static_cast<uint32_t>(item.kind);
}

inline uint32_t variable_rank(uint32_t id) {
    if (!projected_kind_id(id) || !(id & matrix_tag)) return 0;
    const auto rank = id & 0xffu;
    return rank <= 32 ? rank : 0;
}

inline const ArrayIdentity* array_identity(uint32_t id) {
    const auto rank = variable_rank(id);
    for (const auto& item : array_identities) {
        const auto handle = rank ? matrix_id(item.element, rank) : array_vector_id(item);
        if (id == handle) return &item;
    }
    return nullptr;
}

inline uint32_t matrix_handle(Type type) {
    if (reference_matrix(type)) return type.token;
    // Int32 matrices can also be cast or constructed in the same plan, so
    // keep the existing SystemArray rank projection for their TypeSpec.
    if (type.kind == Kind::SystemArray && type.token >= 2 && type.token <= 32) {
        return matrix_id(0x08, type.token);
    }
    if (matrix_element(type) == Kind::I64) return matrix_id(0x0a, type.token & 0xffu);
    if (matrix_element(type) == Kind::U64) return matrix_id(0x0b, type.token & 0xffu);
    // Other element types only inhabit a reflected type handle, never live storage.
    if (type.kind == Kind::TypeHandle && (type.token & matrix_tag) && array_identity(type.token)) {
        return type.token;
    }
    return 0;
}

// Local value-type arrays keep their full TypeDef RID. Reuse the matrix
// rank tag and reserve 0x81 for the vector projection in RuntimeType only.
// These handles never serve as TypeDef tokens or ValuePool storage IDs.
inline uint32_t struct_array_handle(Type type) {
    if (type.kind != Kind::StructArray) return 0;
    if (struct_matrix_rank(type)) {
        if ((struct_element_token(type) >> 24) == 1) return 0;
        return type.token;
    }
    if ((type.token >> 24) == 2) return 0x81000000u | (type.token & 0xffffffu);
    if ((type.token >> 24) == 0xc0 && (type.token & 0xffffffu)) return type.token + (1u << 24);
    return 0;
}

inline uint32_t struct_array_rank(uint32_t handle) {
    if (handle >> 24 == 0x81) return 1;
    if (handle >> 24 == 0xc1) return 1;
    return struct_matrix_rank({Kind::StructArray, handle});
}

inline uint32_t struct_array_element(const Plan& plan, uint32_t handle) {
    if (!struct_array_rank(handle)) return 0;
    const auto element = 0x02000000u | (handle & 0xffffffu);
    const auto found = plan.classes.find(element);
    return found != plan.classes.end() && found->second.value_type && !found->second.generic ? element : 0;
}

// Closed local T<P> and T<P>[,...] share an exact identity. The tag stores the
// rank (0 is the element, 1 a vector). The payload records the definition
// and its exact argument. Reject identities outside the checked RID limits.
inline constexpr uint32_t closed_tag = 0xc0000000u;
inline constexpr uint32_t closed_rid_mask = 0x7ffffu;

inline bool closed_argument(uint32_t tag) {
    return (tag >= 0x02 && tag <= 0x0e) || tag == 0x1c;
}

// A local reference argument needs its own exact TypeDef. Payload prefix
// 10 is unused by primitive projections. Reserve the remaining 22 bits for
// two checked RIDs so separately planned methods agree without interning.
inline constexpr uint32_t class_pair_tag = 0x800000u;
inline constexpr uint32_t class_pair_mask = 0x7ffu;

inline bool local_reference_argument(const Class& info) {
    return !info.generic && (info.is_interface ||
        (info.instance_supported && info.extends_object && info.sealed && !info.abstract && !info.delegate));
}

inline bool class_pair(uint32_t id) {
    return (id & 0xc00000u) == class_pair_tag;
}

// Prefix 0000 has no primitive storage tag. Both RIDs belong to the
// caller: its TypeDef for the owner and its resolved TypeRef for T. A
// TypeDef from the other PE would alias another assembly's same-numbered row.
inline constexpr uint32_t imported_mask = 0x3ffu;
inline constexpr uint32_t imported_field_tag = 0x10000000u;

inline bool imported_pair(uint32_t id) {
    return !(id & 0xf00000u);
}

inline uint32_t imported_reference(uint32_t id) {
    return 0x01000000u | ((id >> 10) & imported_mask);
}

inline bool imported_reference_argument(const Module& module, uint32_t token) {
    const auto found = module.classes.find(token);
    return token >> 24 == 1 && (token & 0xffffffu) && (token & 0xffffffu) <= imported_mask &&
           found != module.classes.end() && local_reference_argument(found->second);
}

// Storage-only tags for the three image-owned vector arguments. They are
// never compared to a raw metadata element without first decoding SZARRAY.
inline bool closed_slot_tag(uint32_t tag) {
    return closed_argument(tag) || (tag >= 29 && tag <= 31);
}

inline uint32_t closed_leaf(const Module& module, uint32_t owner, const metadata::TypeNode& argument) {
    const auto rid = owner & 0xffffffu;
    const auto tag = static_cast<uint32_t>(argument.kind);
    if ((owner >> 24) != 2 || !rid || rid > closed_rid_mask) return 0;
    if (closed_argument(tag)) return (tag << 19) | rid;
    if (argument.kind == metadata::ElementType::SzArray && argument.children.size() == 1) {
        switch (argument.children.front().kind) {
        case metadata::ElementType::I4: return (29u << 19) | rid;
        case metadata::ElementType::String: return (30u << 19) | rid;
        case metadata::ElementType::Object: return (31u << 19) | rid;
        default: return 0;
        }
    }
    const auto arg = argument.type_token;
    if (imported_argument(argument) && rid <= imported_mask && imported_reference_argument(module, arg))
        return ((arg & imported_mask) << 10) | rid;
    if (argument.kind != metadata::ElementType::Class || (arg >> 24) != 2 ||
        rid > class_pair_mask || (arg & 0xffffffu) > class_pair_mask) return 0;
    const auto found = module.classes.find(arg);
    if (found == module.classes.end() || !local_reference_argument(found->second)) return 0;
    return class_pair_tag | ((arg & class_pair_mask) << 11) | rid;
}

// H<G<P>> uses the unassigned payload prefix 110. Each TypeDef RID
// has seven bits. The leaf is either an existing slot tag or a local
// reference RID biased above those tags. Reject overflow before packing.
inline constexpr uint32_t nested_tag = 0xc00000u;
inline constexpr uint32_t nested_mask = 0x7fu;
inline constexpr uint32_t nested_field_tag = 0x20000000u;

inline bool nested_projection(uint32_t id) {
    return (id & 0xe00000u) == nested_tag;
}

inline uint32_t nested_argument(uint32_t id) {
    const auto inner = (id >> 7) & nested_mask;
    const auto leaf = (id >> 14) & nested_mask;
    if (!inner) return 0;
    if (leaf > 32) return closed_tag | class_pair_tag | ((leaf - 32) << 11) | inner;
    return closed_slot_tag(leaf) ? closed_tag | (leaf << 19) | inner : 0;
}

inline uint32_t closed_payload(const Module& module, uint32_t owner, const metadata::TypeNode& argument) {
    using E = metadata::ElementType;
    if (argument.kind != E::GenericInst) return closed_leaf(module, owner, argument);
    const auto rid = owner & 0xffffffu;
    if ((owner >> 24) != 2 || !rid || rid > nested_mask || argument.children.size() != 2) return 0;
    const auto& head = argument.children.front();
    if (head.kind != E::Class || (head.type_token >> 24) != 2) return 0;
    const auto inner = head.type_token & 0xffffffu;
    if (!inner || inner > nested_mask) return 0;
    const auto found = module.classes.find(head.type_token);
    if (found == module.classes.end()) return 0;
    const auto& info = found->second;
    if (!info.generic || !info.extends_object || info.is_interface || info.abstract ||
        !info.sealed || (info.attributes & 7u) > 1) return 0;
    const auto child = closed_leaf(module, head.type_token, argument.children.back());
    if (!child || imported_pair(child)) return 0;
    const auto leaf = class_pair(child) ? 32 + ((child >> 11) & class_pair_mask) : child >> 19;
    if (leaf > nested_mask) return 0;
    return nested_tag | (leaf << 14) | (inner << 7) | rid;
}

// Two-argument closed local value types (e.g. Pair<T1, T2>) use the
// unassigned payload prefix 01111 (tag 15, 0x780000) within 0xc0..0xe0:
// 4-bit code0 (1..15) | 4-bit code1 (1..15) | 11-bit TypeDef RID (1..2047).
inline constexpr uint32_t closed_pair_tag = 0x780000u;
inline constexpr uint32_t closed_pair_rid_mask = 0x7ffu;
inline constexpr uint32_t closed_pair_field_tag = 0x30000000u;

inline bool closed_pair_value(uint32_t id) {
    return id >= closed_tag && (id >> 24) <= 0xe0u && (id & 0xf80000u) == closed_pair_tag;
}

inline uint32_t closed_pair_arg0(uint32_t id) { return (id >> 15) & 0xfu; }
inline uint32_t closed_pair_arg1(uint32_t id) { return (id >> 11) & 0xfu; }

inline uint32_t closed_pair_arg_code(const metadata::TypeNode& node) {
    using E = metadata::ElementType;
    if (node.kind == E::SzArray && node.children.size() == 1 &&
        node.children.front().kind == E::I4 && node.children.front().children.empty()) return 15u;
    if (!node.children.empty()) return 0u;
    const auto tag = static_cast<uint32_t>(node.kind);
    if (tag >= 0x02u && tag <= 0x0eu) return tag - 1u;
    if (tag == 0x1cu) return 14u;
    return 0u;
}

inline uint8_t closed_pair_arg_tag(uint32_t code) {
    if (code >= 1u && code <= 13u) return static_cast<uint8_t>(code + 1u);
    if (code == 14u) return 0x1cu;
    if (code == 15u) return 29u;
    return 0u;
}

inline metadata::TypeNode closed_pair_arg_node(uint32_t code) {
    using E = metadata::ElementType;
    metadata::TypeNode node{};
    const auto tag = closed_pair_arg_tag(code);
    if (tag == 29u) {
        node.kind = E::SzArray;
        node.children.emplace_back().kind = E::I4;
    } else if (tag) {
        node.kind = static_cast<E>(tag);
    }
    return node;
}

inline uint32_t closed_pair_payload(const Module& module, uint32_t owner,
                                    const metadata::TypeNode& a0, const metadata::TypeNode& a1) {
    const auto rid = owner & 0xffffffu;
    if ((owner >> 24) != 2 || !rid || rid > closed_pair_rid_mask) return 0;
    const auto c0 = closed_pair_arg_code(a0);
    const auto c1 = closed_pair_arg_code(a1);
    if (!c0 || !c1) return 0;
    const auto found = module.classes.find(owner);
    if (found == module.classes.end()) return 0;
    const auto& info = found->second;
    if (!info.generic || !info.sealed || info.is_interface || info.abstract || info.enclosing ||
        (info.attributes & 0x1000u) || (info.base >> 24) != 1 ||
        !runtime_type(module, info.base & 0xffffffu, "ValueType")) return 0;
    return closed_pair_tag | (c0 << 15) | (c1 << 11) | rid;
}

inline bool closed_identity(uint32_t id) {
    if (id < closed_tag || (id >> 24) > 0xe0) return false;
    if (closed_pair_value(id)) return closed_pair_arg0(id) && closed_pair_arg1(id) && (id & closed_pair_rid_mask);
    if (imported_pair(id)) return (id & imported_mask) && ((id >> 10) & imported_mask);
    if (nested_projection(id)) return (id & nested_mask) && nested_argument(id);
    if (class_pair(id)) return (id & class_pair_mask) && ((id >> 11) & class_pair_mask);
    return closed_slot_tag((id >> 19) & 31u) && (id & closed_rid_mask);
}

inline uint32_t closed_definition(uint32_t id) {
    if (closed_pair_value(id)) return 0x02000000u | (id & closed_pair_rid_mask);
    if (imported_pair(id)) return 0x02000000u | (id & imported_mask);
    if (nested_projection(id)) return 0x02000000u | (id & nested_mask);
    return 0x02000000u | (id & (class_pair(id) ? class_pair_mask : closed_rid_mask));
}

inline uint32_t closed_rank(uint32_t id) {
    return closed_identity(id) ? (id - closed_tag) >> 24 : 0;
}

inline uint32_t closed_element(uint32_t id) {
    return closed_rank(id) ? closed_tag | (id & 0xffffffu) : 0;
}

inline uint32_t closed_signature_rank(const metadata::TypeNode& type) {
    using E = metadata::ElementType;
    if (type.kind == E::SzArray) return 1;
    if (type.kind != E::Array || type.rank < 2 || type.rank > 32 || !type.sizes.empty() ||
        type.lower_bounds.size() != type.rank) return 0;
    for (const auto bound : type.lower_bounds) if (bound) return 0;
    return type.rank;
}

inline uint32_t closed_projection(const Module& module, const metadata::TypeNode& head,
                                  const metadata::TypeNode& argument) {
    using E = metadata::ElementType;
    const auto payload = closed_payload(module, head.type_token, argument);
    if (!payload || (head.kind != E::Class && !closed_argument(static_cast<uint32_t>(argument.kind)))) return {};
    const auto& info = module.classes.at(head.type_token);
    if (!info.generic || info.is_interface || info.abstract || !info.sealed) return {};
    // Generic TypeDefs do not carry value storage eligibility in Class.
    // Verify the definition's actual base and the signature's kind separately.
    if (head.kind == E::ValueType) {
        if ((info.base >> 24) != 1 || !runtime_type(module, info.base & 0xffffffu, "ValueType")) return {};
    } else if (head.kind != E::Class || !info.extends_object) {
        return {};
    }
    return closed_tag | payload;
}

inline Type closed_identity_spec(const Module& module, uint32_t token, Shape shape) {
    using E = metadata::ElementType;
    const bool vector = shape.take({0x1d});
    const bool matrix = !vector && shape.take({0x14});
    if (!shape.take({0x15, 0x11}) && !shape.take({0x15, 0x12})) return {};
    // Foreign TypeRefs retain their existing binding path, e.g. Nullable<int>.
    uint32_t ref = 0;
    if (shape.type_ref(ref)) return {};
    const auto spec = metadata::read_type_spec(module.pe, module.tables, token);
    const auto& outer = spec.type;
    const auto rank = closed_signature_rank(outer);
    if ((matrix || vector) && !rank) return {};
    const auto& instance = vector || matrix ? outer.children.at(0) : outer;
    if (instance.kind != E::GenericInst) return {};
    if (instance.children.size() == 3 && instance.children.front().kind == E::ValueType) {
        const auto& head = instance.children[0];
        const auto payload = closed_pair_payload(module, head.type_token, instance.children[1], instance.children[2]);
        if (!payload) return {};
        validate_local_type(module, head.type_token, {instance.children[1], instance.children[2]});
        return {Kind::TypeHandle, (closed_tag | payload) + (rank << 24)};
    }
    if (instance.children.size() != 2) return {};
    const auto& head = instance.children.front();
    const auto& argument = instance.children.back();
    const auto projection = closed_projection(module, head, argument);
    if (!projection) return {};
    validate_local_type(module, head.type_token, {argument});
    return {Kind::TypeHandle, projection + (rank << 24)};
}

inline bool closed_vector(Type type) {
    return type.kind == Kind::ObjectArray && closed_rank(type.token) == 1;
}

// Only a concrete class can use the traced reference slots of ObjectArray.
// Its token stays distinct from Object[] and from the array TypeHandle.
inline Type closed_reference_vector(const Module& module, Type element) {
    if (element.kind != Kind::TypeHandle || !closed_identity(element.token) || closed_rank(element.token)) return {};
    const auto def = module.classes.find(closed_definition(element.token));
    if (def == module.classes.end() || !def->second.generic || !def->second.extends_object ||
        def->second.is_interface || def->second.abstract || !def->second.sealed) return {};
    return {Kind::ObjectArray, element.token + (1u << 24)};
}

// A local reference vector carries the exact non-generic TypeDef. This
// includes interface views as well as concrete element types.
inline uint32_t local_vector_identity(uint32_t element) {
    return 0xa1000000u | (element & 0xffffffu);
}

inline uint32_t local_vector_element(uint32_t id) {
    return (id >> 24) == 0xa1 && (id & 0xffffffu) ? 0x02000000u | (id & 0xffffffu) : 0;
}

// Array covariance needs the verified inheritance chain, not the sealed
// argument restriction used to pack generic instance and field identities.
// Keep foreign bases and special framework layouts out of this projection.
inline bool vector_reference_argument(const std::map<uint32_t, Class>& classes, uint32_t token) {
    const auto found = classes.find(token);
    if (found == classes.end()) return false;
    const auto& info = found->second;
    if (info.generic || info.value_type || info.delegate) return false;
    if (info.is_interface) return true;
    if (!info.instance_supported) return false;
    const auto* current = &info;
    for (size_t depth = 0; depth < 64; ++depth) {
        if (current->extends_object) return true;
        const auto next = classes.find(current->base);
        if (next == classes.end() || !next->second.instance_supported) return false;
        current = &next->second;
    }
    return false;
}

inline Type local_reference_vector(const std::map<uint32_t, Class>& classes, uint32_t token) {
    if ((token >> 24) != 2 || !vector_reference_argument(classes, token)) return {};
    return {Kind::ObjectArray, local_vector_identity(token)};
}

// An imported vector is a caller-local TypeRef, never a TypeDef from a
// foreign image. Its static storage is indexed separately by the resolved
// definition. Keep all 24 RID bits and a distinct tag from local vectors.
inline Type imported_vector(uint32_t token) {
    if ((token >> 24) != 1 || !(token & 0xffffffu)) return {};
    return {Kind::ObjectArray, 0xa2000000u | (token & 0xffffffu)};
}

inline uint32_t named_vector_element(uint32_t id) {
    if ((id >> 24) == 0xa2 && (id & 0xffffffu)) return 0x01000000u | (id & 0xffffffu);
    return local_vector_element(id);
}

inline bool typed_reference_vector(Type type) {
    return closed_vector(type) || (type.kind == Kind::ObjectArray && named_vector_element(type.token));
}

inline uint32_t reference_element(uint32_t id) {
    if (const auto element = named_vector_element(id)) return element;
    return closed_rank(id) == 1 ? closed_element(id) : 0;
}

// Compare only definitions of one image. The module has already rejected
// inheritance cycles and computed each definition's full interface closure.
template <class Lookup>
inline bool vector_element_match(uint32_t target, uint32_t source, Lookup lookup) {
    if (!target || !source) return false;
    if (closed_identity(source) && !closed_rank(source)) source = closed_definition(source);
    for (size_t depth = 0; depth < 64 && source; ++depth) {
        if (source == target) return true;
        const auto* info = lookup(source);
        if (!info) return false;
        if (std::binary_search(info->interfaces.begin(), info->interfaces.end(), target)) return true;
        source = info->base;
    }
    return false;
}

inline bool vector_assignable(const Module& module, uint32_t target, uint32_t source) {
    if (module.classes.count(target) && module.classes.count(source)) {
        return vector_element_match(target, source, [&](uint32_t key) -> const Class* {
            const auto found = module.classes.find(key);
            return found == module.classes.end() ? nullptr : &found->second;
        });
    }
    const auto* image = &module;
    if ((target >> 24) == 1) {
        const auto* to = ImportedClosure::array_element(module, target);
        const auto* from = ImportedClosure::array_element(module, source);
        if (!to || !from || to->module != from->module) return false;
        image = to->module;
        target = to->definition;
        source = from->definition;
    }
    return vector_element_match(target, source, [&](uint32_t key) -> const Class* {
        const auto found = image->classes.find(key);
        return found == image->classes.end() ? nullptr : &found->second;
    });
}

inline bool local_interface_match(const std::map<uint32_t, Class>& classes,
                                  uint32_t target, uint32_t source) {
    if (target == source) return true;
    if (closed_identity(source) && !closed_rank(source)) source = closed_definition(source);
    const auto found = classes.find(source);
    if (found == classes.end()) return false;
    const auto& interfaces = found->second.interfaces;
    return std::binary_search(interfaces.begin(), interfaces.end(), target);
}

// The same TypeDef and closed argument must identify a constructor, field,
// value slot and array element even if they came from distinct TypeSpecs.
inline Type closed_instance_type(const Module& module, uint32_t owner, Type argument) {
    const auto payload = closed_payload(module, owner, generic_argument_node(module, argument));
    if (!payload) return {};
    const auto id = closed_tag | payload;
    if (closed_reference_vector(module, {Kind::TypeHandle, id}) == Type{}) return {};
    return {Kind::Object, id};
}

inline Type closed_instance_type(const Module& module, const ClosedOwner& instance) {
    if (instance.identity.size() != 2) return {};
    const auto argument = instance.identity.back();
    return closed_instance_type(module, static_cast<uint32_t>(instance.identity.front()),
                                {static_cast<Kind>(argument >> 32), static_cast<uint32_t>(argument)});
}

// FieldDef plus the exact argument identifies the same instance field across
// entry plans. The definition fixes its declaring type. A local class argument
// uses the separate 0x60000000 range for 18 field bits and 11 TypeDef bits.
inline uint32_t closed_instance_field(uint32_t element, uint32_t field) {
    if (closed_pair_value(element)) {
        if ((field & 0xffffffu) > 0xfffffu) throw metadata::ParseError{7, 0, "closed pair field RID limit"};
        return closed_pair_field_tag | ((field & 0xfffffu) << 8) |
               (closed_pair_arg0(element) << 4) | closed_pair_arg1(element);
    }
    if (imported_pair(element)) {
        if ((field & 0xffffffu) > 0x3ffffu) throw metadata::ParseError{7, 0, "imported argument field RID limit"};
        return imported_field_tag | ((field & 0x3ffffu) << 10) | (imported_reference(element) & imported_mask);
    }
    if (nested_projection(element)) {
        // Keep both inner IDs. The outer definition is fixed by FieldDef.
        if ((field & 0xffffffu) > 0x7fffu) throw metadata::ParseError{7, 0, "nested field RID limit"};
        return nested_field_tag | ((field & 0x7fffu) << 14) | ((element >> 7) & 0x3fffu);
    }
    if (class_pair(element)) {
        if ((field & 0xffffffu) > 0x3ffffu) throw metadata::ParseError{7, 0, "closed field RID limit"};
        return 0x60000000u | ((field & 0x3ffffu) << 11) | ((element >> 11) & class_pair_mask);
    }
    return 0x40000000u | ((field & 0xffffffu) << 5) | ((element >> 19) & 31u);
}

inline Type array_type_spec(const Module& module, uint32_t token) {
    const auto row = token & 0xffffffu;
    const auto& tables = module.tables;
    if (token >> 24 != 27 || !row || row > tables.count(27)) return {};
    const Shape shape(module, tables.blob(tables.get(27, row, 0)));
    if (const auto closed = closed_identity_spec(module, token, shape); closed != Type{}) return closed;
    auto local = shape;
    if (local.take({0x1d, 0x12})) {
        const auto spec = metadata::read_type_spec(module.pe, module.tables, token);
        const auto element = spec.type.children.at(0).type_token;
        if (const auto* ref = ImportedClosure::array_element(module, element))
            return imported_vector(ref->canonical);
        if ((element >> 24) == 1 && module.classes.count(element) &&
            vector_reference_argument(module.classes, element))
            return imported_vector(element);
        if ((element >> 24) != 2) return {};
        return local_reference_vector(module.classes, element);
    }
    if (local.take({0x14, 0x12})) {
        const auto type = module.type(token);
        return reference_matrix(type) ? type : Type{};
    }
    if (local.take({0x14, 0x11}) || local.take({0x1d, 0x11})) {
        // Use the same checked TypeDef/TypeRef and dimension decoder as allocation,
        // including canonical compressed tokens and layout restrictions.
        const auto type = module.type(token);
        if (struct_array_handle(type) ||
            (struct_matrix_rank(type) && (struct_element_token(type) >> 24) == 1)) return type;
        return {};
    }
    for (const auto& item : array_identities) {
        if (shape.end({0x1d, item.element})) {
            return item.kind == Kind::TypeHandle ? Type{Kind::TypeHandle, array_vector_id(item)} : Type{item.kind};
        }
        auto matrix = shape;
        if (!matrix.take({0x14, item.element})) continue;
        // Dimensions and lower bounds are not part of runtime type identity.
        // Use the bounded metadata grammar, including its signed integer checks.
        const auto rank = metadata::read_type_spec(module.pe, tables, token).type.rank;
        if (rank > 32) return {};
        if (item.element_kind == Kind::Object) return object_matrix_type(rank);
        if (rank > 1 && (item.element_kind == Kind::I32 || item.element_kind == Kind::I64 ||
                         item.element_kind == Kind::U64)) {
            return matrix_type(item.element_kind, rank);
        }
        return {Kind::TypeHandle, matrix_id(item.element, rank)};
    }
    return {};
}

}  // namespace novaclr::vm::typed

#endif
