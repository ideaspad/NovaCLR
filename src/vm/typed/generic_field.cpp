#include "vm/typed/generic_field.h"
#include "vm/typed/field_ref.h"
#include "vm/typed/imported_static_value.h"
#include "vm/typed/static_class_graph.h"
#include "vm/typed/thread_static.h"
#include "vm/managed_calls.h"
#include "vm/typed/initializer_handle.h"
#include "vm/typed/member_registry.h"
#include "vm/typed/list_value.h"

#include "bcl/net10/corelib.h"
#include "metadata/generic_constraints.h"
#include "vm/typed/array_identity.h"
#include "vm/typed/generic.h"
#include "vm/typed/imported_derived.h"
#include "vm/typed/imported_nested.h"
#include "vm/typed/remote_static.h"
#include "vm/typed/root_bind.h"

#include <algorithm>
#include <cstddef>
#include <cstring>
#include <optional>
#include <string_view>
#include <utility>

namespace novaclr::vm::typed {
namespace {

using metadata::ElementType;
using metadata::ParseError;
using metadata::TypeNode;

constexpr uint32_t rid_mask = 0x00ffffff;
constexpr uint32_t type_def = 0x02000000;
constexpr uint32_t field_def = 0x04000000;
constexpr uint32_t method_def = 0x06000000;

std::vector<TypeNode> nodes(const Module& module, const std::vector<Type>& types) {
    if (types.size() > 64) {
        throw ParseError{7, 0, "generic field caller arity limit"};
    }
    std::vector<TypeNode> result;
    result.reserve(types.size());
    for (const auto argument : types) {
        result.push_back(generic_argument_node(module, argument));
    }
    return result;
}

uint32_t owner_of(const Module& module, uint32_t member) {
    const auto found = module.owners.find(member);
    if (found == module.owners.end()) {
        throw ParseError{3, 0, "missing generic field or caller owner"};
    }
    return found->second;
}

// Match the open declaration exactly. In particular, !0 and I4 cannot
// identify one another even when this instantiation supplies System.Int32.
uint32_t find_field(const Module& module, uint32_t owner, const Module& caller, uint32_t member,
                    uint32_t class_definition = 0, ElementType kind = ElementType::Class) {
    const auto& t = module.tables;
    const auto name = caller.tables.string(caller.tables.get(10, member, 1));
    const auto sig = caller.tables.blob(caller.tables.get(10, member, 2));
    const auto end = owner == t.count(2) ? t.count(4) + 1 : t.get(2, owner + 1, 4);
    std::size_t budget = 16 * 1024 * 1024;
    uint32_t match = 0;
    for (auto row = t.get(2, owner, 4); row < end; ++row) {
        const auto candidate = t.string(t.get(4, row, 1));
        if (candidate.size() >= budget) {
            throw ParseError{7, sig.offset, "generic field lookup budget"};
        }
        budget -= candidate.size() + 1;
        if (candidate != name) continue;
        const auto blob = t.blob(t.get(4, row, 2));
        if (!class_definition && blob.size != sig.size) continue;
        if (blob.size > budget) {
            throw ParseError{7, sig.offset, "generic field signature budget"};
        }
        budget -= blob.size;
        if (class_definition) {
            // The TypeRef and defining TypeDef have different coded indices.
            // Keep CLASS, VALUETYPE and the open VAR declaration distinct.
            const auto* bytes = module.image.bytes.data() + blob.offset;
            if (blob.size < 3 || bytes[0] != 6 || bytes[1] != static_cast<uint8_t>(kind)) continue;
            const auto shape = metadata::decode_type_spec(bytes + 1, blob.size - 1, blob.offset + 1,
                                                          {t.count(2), t.count(1), 0, 0});
            if (shape.kind != kind || shape.type_token != class_definition) continue;
        } else if (std::memcmp(module.image.bytes.data() + blob.offset,
                               caller.image.bytes.data() + sig.offset, blob.size)) continue;
        if (match) {
            throw ParseError{4, sig.offset, "ambiguous generic field"};
        }
        match = field_def | row;
    }
    return match;
}

uint32_t lookup(const Module& module, uint32_t owner, const Module& caller, uint32_t member,
                uint32_t class_definition = 0, ElementType kind = ElementType::Class) {
    const auto match = find_field(module, owner, caller, member, class_definition, kind);
    if (!match) {
        const auto sig = caller.tables.blob(caller.tables.get(10, member, 2));
        throw ParseError{4, sig.offset, "generic field not found"};
    }
    return match;
}

bool unsigned_app_type_ref(const Module& module, uint32_t token) {
    const auto& t = module.tables;
    uint32_t rid = token & rid_mask;
    if (token >> 24 != 1 || !rid || rid > t.count(1)) return false;
    std::vector<uint32_t> seen;
    for (uint32_t depth = 0; depth < 64; ++depth) {
        if (!rid || rid > t.count(1)) return false;
        if (std::find(seen.begin(), seen.end(), rid) != seen.end())
            throw ParseError{3, t.offset(1, rid, 0), "cyclic nested TypeRef"};
        seen.push_back(rid);
        const auto scope = t.get(1, rid, 0);
        if ((scope & 3u) == 3) {
            if (!t.string(t.get(1, rid, 2)).empty()) return false;
            rid = scope >> 2;
            continue;
        }
        if ((scope & 3u) != 2 || !(scope >> 2)) return false;
        const auto assembly = scope >> 2;
        return !t.get(35, assembly, 4) && !t.blob(t.get(35, assembly, 5)).size;
    }
    return false;
}

enum class DirectOwnerStatus { Valid, Unavailable, Unsupported, Circular };

struct DirectOwnerCheck {
    DirectOwnerStatus status = DirectOwnerStatus::Unsupported;
    const Image* blame_image = nullptr;
    uint32_t blame_token = 0;
};

DirectOwnerCheck check_direct_static_owner(const Module& source, uint32_t owner, ManagedCalls& images) {
    if ((owner & rid_mask) <= 1) return {DirectOwnerStatus::Unsupported, &source.image, 0};
    const auto found = source.classes.find(owner);
    if (found == source.classes.end()) return {DirectOwnerStatus::Unsupported, &source.image, 0};
    const auto& first = found->second;
    if (first.generic || first.value_type || first.is_interface || first.delegate || !first.base)
        return {DirectOwnerStatus::Unsupported, &source.image, first.initializer};
    std::vector<std::pair<const Image*, uint32_t>> visited;
    const Module* cur_mod = &source;
    uint32_t cur_def = owner;
    for (uint32_t depth = 0; depth < 64; ++depth) {
        const auto& cls = cur_mod->classes.at(cur_def);
        visited.emplace_back(&cur_mod->image, cur_def);
        if (depth > 0 && (cls.sealed || cls.generic || cls.value_type || cls.is_interface ||
                          cls.delegate || !cls.base || (cur_def & rid_mask) <= 1))
            return {DirectOwnerStatus::Unsupported, &cur_mod->image, cls.initializer};
        if (cls.extends_object) return {DirectOwnerStatus::Valid, &cur_mod->image, cls.initializer};
        if (cls.base >> 24 == 2) {
            const uint32_t next_def = cls.base;
            if (std::any_of(visited.begin(), visited.end(), [&](const auto& item) {
                    return item.first == &cur_mod->image && item.second == next_def;
                })) return {DirectOwnerStatus::Circular, &cur_mod->image, cls.initializer};
            cur_def = next_def;
            continue;
        }
        if (cls.base >> 24 == 1) {
            if (!unsigned_app_type_ref(*cur_mod, cls.base))
                return {DirectOwnerStatus::Unsupported, &cur_mod->image, cls.initializer};
            uint32_t next_def = 0;
            const auto* next_mod = images.static_field_owner(*cur_mod, cls.base, next_def);
            if (!next_mod)
                return {DirectOwnerStatus::Unavailable, &cur_mod->image, cls.initializer};
            if (std::any_of(visited.begin(), visited.end(), [&](const auto& item) {
                    return item.first == &next_mod->image && item.second == next_def;
                })) return {DirectOwnerStatus::Circular, &cur_mod->image, cls.initializer};
            cur_mod = next_mod;
            cur_def = next_def;
            continue;
        }
        return {DirectOwnerStatus::Unsupported, &cur_mod->image, cls.initializer};
    }
    return {DirectOwnerStatus::Circular, &cur_mod->image, cur_mod->classes.at(cur_def).initializer};
}

Kind primitive_element_kind(uint8_t tag) {
    switch (tag) {
    case 0x02: return Kind::Boolean;
    case 0x03: return Kind::Character;
    case 0x04: return Kind::I8;
    case 0x05: return Kind::U8;
    case 0x06: return Kind::I16;
    case 0x07: return Kind::U16;
    case 0x08: return Kind::I32;
    case 0x09: return Kind::U32;
    case 0x0a: return Kind::I64;
    case 0x0b: return Kind::U64;
    case 0x0c: return Kind::F32;
    case 0x0d: return Kind::F64;
    case 0x0e: return Kind::String;
    default: return Kind::Void;
    }
}

ClosedField close_field(const Module& module, uint32_t token,
                        const std::vector<Type>& method_arguments,
                        const std::vector<Type>& declaring_arguments,
                        uint32_t caller, bool is_static, ManagedCalls* dependencies);

class Access {
public:
    Access(const Module& module, uint32_t caller) : module_(module), caller_(caller) {}

    bool visible(uint32_t type) {
        while (type != caller_) {
            const auto flags = module_.tables.get(2, type & rid_mask, 0) & 7u;
            if (flags < 2) return true;
            type = enclosing(type);
            if (!type) throw ParseError{3, 0, "missing enclosing type"};
            if (flags == 2 || flags == 5 || flags == 7) continue;
            if (!within(type, flags != 3)) return false;
        }
        return true;
    }

    bool field(uint32_t owner, uint32_t access) {
        switch (access) {
        case 1: return within(owner, false);
        case 2: case 4: return within(owner, true);
        case 3: case 5: case 6: return true; // assembly, family-or-assembly or public
        default: return false;
        }
    }

private:
    uint32_t enclosing(uint32_t type) {
        const auto& t = module_.tables;
        if ((t.get(2, type & rid_mask, 0) & 7u) < 2) return 0;
        if (parents_.empty()) {
            parents_.resize(t.count(2) + 1);
            for (uint32_t i = 1; i <= t.count(41); ++i) {
                parents_[t.get(41, i, 0)] = type_def | t.get(41, i, 1);
            }
        }
        spend();
        return parents_[type & rid_mask];
    }

    bool within(uint32_t owner, bool family) {
        for (auto from = caller_; from; from = enclosing(from)) {
            for (auto current = from; (current >> 24) == 2; current = module_.classes.at(current).base) {
                spend();
                if (current == owner) return true;
                if (!family) break;
            }
        }
        return false;
    }

    void spend() {
        if (!remaining_) throw ParseError{7, 0, "generic field visibility limit"};
        --remaining_;
    }

    const Module& module_;
    uint32_t caller_;
    std::vector<uint32_t> parents_;
    uint32_t remaining_ = 4096;
};

void check_owner_kind(const Module& module, uint32_t owner, const TypeNode& head) {
    const auto& t = module.tables;
    const auto base = module.classes.at(owner).base;
    const bool value_type = (base >> 24) == 1 &&
        (bcl::net10::is_runtime_ref(t, base & rid_mask, module.image.bytes, "System", "ValueType") ||
         bcl::net10::is_runtime_ref(t, base & rid_mask, module.image.bytes, "System", "Enum"));
    if (head.kind != (value_type ? ElementType::ValueType : ElementType::Class)) {
        throw ParseError{3, head.file_offset, "incorrect constructed owner kind"};
    }
}

// The evaluation stack combines signed and unsigned values of the same
// width. The field keeps its exact element tag independently of this kind.
Type scalar_field_type(ElementType element) {
    switch (element) {
    case ElementType::Boolean: case ElementType::Char:
    case ElementType::I1: case ElementType::U1:
    case ElementType::I2: case ElementType::U2:
    case ElementType::I4: case ElementType::U4: return {Kind::I32};
    case ElementType::I8: case ElementType::U8: return {Kind::I64};
    case ElementType::R4: return {Kind::F32};
    case ElementType::R8: return {Kind::F64};
    default: return {};
    }
}

// Require the ordinary instance importer to have admitted this exact
// TypeRef. The instance importer then freezes the entire reachable
// layout, including typed edges, before any static slot can be read.
uint32_t static_class(const Module& caller, const Module& source, const TypeNode& node, ManagedCalls& images) {
    uint32_t definition = 0;
    if (node.type_token >> 24 != 1 || !caller.classes.count(node.type_token) ||
        images.static_field_class(caller, node.type_token, definition) != &source)
        throw ParseError{5, node.file_offset, "unavailable imported static class"};
    const auto& type = source.classes.at(definition);
    if (!static_class_graph::supported(type))
        throw ParseError{5, node.file_offset, "unsupported imported static class"};
    const auto owner = definition & rid_mask;
    const auto& tables = source.tables;
    const auto first = tables.get(2, owner, 4);
    const auto end = owner == tables.count(2) ? tables.count(4) + 1 : tables.get(2, owner + 1, 4);
    if (end - first > 64) throw ParseError{7, node.file_offset, "imported static class field limit"};
    for (auto row = first; row < end; ++row) {
        if (tables.get(4, row, 0) & 0x10u) continue;
        const auto sig = tables.blob(tables.get(4, row, 2));
        const auto* bytes = source.image.bytes.data() + sig.offset;
        // The importer resolves the exact element definition and completes
        // the layout before executing a constructor or an initializer.
        if (sig.size >= 3 && bytes[0] == 6 && bytes[1] == 0x12) continue;
        if (sig.size >= 4 && bytes[0] == 6 && bytes[1] == 0x1d && bytes[2] == 0x12) continue;
        if (sig.size != 2 || bytes[0] != 6 || bytes[1] < 8 || bytes[1] > 13)
            throw ParseError{5, node.file_offset, "unsupported imported static class member"};
    }
    return definition;
}

// Close the storage key in the defining image. The value in the caller's
// frame must retain the TypeRef used by the ordinary instance importer.
ClosedField imported_static(const Module& caller, uint32_t row, uint32_t reference, const TypeNode& head,
                            const std::vector<TypeNode>& arguments, ManagedCalls& images) {
    const auto& t = caller.tables;
    const bool direct = (t.get(10, row, 0) & 7u) == 1;
    const auto offset = direct ? t.offset(10, row, 0) : head.file_offset;
    uint32_t owner = 0;
    const auto* source = direct ? images.static_field_owner(caller, reference, owner)
                                : images.static_field_class(caller, reference, owner);
    if (!source || direct != arguments.empty() || arguments.size() > 64)
        throw ParseError{5, offset, "unavailable imported static owner"};
    if (!direct) check_owner_kind(*source, owner, head);
    const auto& type = source->classes.at(owner);
    if (type.generic == direct || type.value_type || type.is_interface)
        throw ParseError{5, offset, "unsupported imported static owner"};
    DirectOwnerCheck base{DirectOwnerStatus::Valid, &source->image, type.initializer};
    if (direct) {
        base = check_direct_static_owner(*source, owner, images);
        if (base.status == DirectOwnerStatus::Circular)
            throw ParseError{3, offset, "circular imported static base"};
        if (base.status == DirectOwnerStatus::Unsupported)
            throw ParseError{5, offset, "unsupported imported static owner"};
    }
    auto canonical = arguments;
    for (auto& argument : canonical) {
        if (argument.kind == ElementType::ValueType) {
            const auto value = imported_static_value::identify(caller, argument.type_token, images);
            if (value.source != source) throw ParseError{5, argument.file_offset, "foreign static value argument"};
            argument.type_token = value.definition;
            continue;
        }
        if (argument.kind == ElementType::Class) {
            argument.type_token = static_class(caller, *source, argument, images);
            continue;
        }
        // These CLI primitives have no module-relative TypeDefOrRef payload.
        if (argument.kind < ElementType::Boolean || argument.kind > ElementType::String)
            throw ParseError{5, argument.file_offset, "unsupported imported static argument"};
    }
    if (!direct) validate_local_type(*source, owner, canonical);
    const auto sig = t.blob(t.get(10, row, 2));
    if (sig.size < 2 || caller.image.bytes[sig.offset] != 6)
        throw ParseError{3, sig.offset, "invalid generic field signature"};
    const auto shape = metadata::decode_type_spec(caller.image.bytes.data() + sig.offset + 1,
        sig.size - 1, sig.offset + 1, {t.count(2), t.count(1), static_cast<uint32_t>(arguments.size()), 0});
    const auto& resolved = shape.kind == ElementType::Var ? arguments.at(shape.variable) : shape;
    const auto tag = resolved.kind;
    uint32_t named = shape.kind == ElementType::Class ? static_class(caller, *source, shape, images) : 0;
    if (tag == ElementType::ValueType) {
        const auto value = imported_static_value::identify(caller, resolved.type_token, images);
        if (direct) throw ParseError{5, sig.offset, "unsupported imported static value owner"};
        if (shape.kind == ElementType::ValueType)
            named = imported_static_value::storage_type(*source, *value.source, value.definition, images);
    }
    const auto storage = tag == ElementType::ValueType ? Type{Kind::Struct, resolved.type_token} :
                         tag == ElementType::Class ? Type{Kind::Object, resolved.type_token} :
                         tag == ElementType::String ? Type{Kind::String} : scalar_field_type(tag);
    if (storage == Type{})
        throw ParseError{5, sig.offset, "unsupported imported static element"};
    const auto definition = find_field(*source, owner & rid_mask, caller, row, named, tag);
    if (!definition) {
        if (direct && base.status == DirectOwnerStatus::Unavailable)
            throw ParseError{5, offset, "unavailable imported static owner"};
        throw ParseError{4, sig.offset, "generic field not found"};
    }
    const auto flags = source->tables.get(4, definition & rid_mask, 0);
    if ((flags & 7u) != 6) throw ParseError{3, sig.offset, "inaccessible imported static field"};
    if (!(flags & 0x10u) || (flags & 0x7140u))
        throw ParseError{5, sig.offset, "unsupported imported static storage"};
    // Validate the definition's attribute signature while binding. Slot
    // selection must wait for the executing thread, which can be different.
    (void)thread_static_fields(source->tables, source->image.bytes);
    ClosedField result{definition, {storage, owner, true, (flags & 0x20u) != 0, static_cast<uint8_t>(tag)},
                       {}, source, reference};
    for (const auto& node : canonical) result.declaring_arguments.push_back(generic_argument_type(*source, node));
    return result;
}

// Resolve the field's own constructed type in the declaring scope. A node
// can point to itself, so project its identity without walking its layout.
Type constructed_field(const Module& module, const TypeNode& shape,
                       const std::vector<TypeNode>& arguments, Access& access, bool vector) {
    if (shape.children.size() != 2) {
        throw ParseError{5, shape.file_offset, "unsupported constructed field arity"};
    }
    const auto& head = shape.children.front();
    const auto owner = head.type_token;
    if (head.kind == ElementType::Class && (owner >> 24) == 1 &&
        runtime_type(module, owner & rid_mask, "WeakReference`1")) {
        // Substitute the declaring argument before identifying the wrapper or
        // its array. Equal evaluation-stack widths do not imply equal targets.
        const auto actual = metadata::generic_detail::substitute_declaring(arguments, {shape.children.back()}, nullptr);
        const auto& item = actual.front();
        const auto token = item.type_token;
        Type wrapper;
        if (item.kind == ElementType::Object) {
            wrapper = root_bind::object_ref;
        } else if (item.kind == ElementType::String) {
            wrapper = root_bind::string_ref;
        } else if (item.kind == ElementType::SzArray && item.children.size() == 1) {
            switch (item.children.front().kind) {
            case ElementType::I4: wrapper = root_bind::array_ref; break;
            case ElementType::Object: wrapper = root_bind::object_array_ref; break;
            case ElementType::U4: wrapper = root_bind::u32_array_ref; break;
            case ElementType::R4: wrapper = root_bind::single_array_ref; break;
            default: break;
            }
        } else if (item.kind == ElementType::Class && (token >> 24) == 1 &&
                   runtime_type(module, token & rid_mask, "WeakReference")) {
            wrapper = root_bind::weak_ref;
        } else if (item.kind == ElementType::Class && (token >> 24) == 2 && access.visible(token)) {
            const auto& info = module.classes.at(token);
            if (info.instance_supported && !info.generic && !(info.abstract && info.sealed) &&
                module.type(token) == Type{Kind::Object, token}) wrapper = {Kind::WeakTarget, token};
        } else if (item.kind == ElementType::GenericInst && item.children.size() == 2 &&
                   (item.children.front().type_token >> 24) == 2) {
            // This recursion always terminates at a local TypeDef. Reuse its
            // ordinary field identity, visibility and constraint checks.
            const auto nested = constructed_field(module, item, {}, access, false);
            const auto flags = module.classes.at(item.children.front().type_token).attributes;
            if (!(flags & 0x1038u) && (flags & 7u) <= 1) wrapper = {Kind::WeakTarget, nested.token};
        }
        if (wrapper == Type{})
            throw ParseError{5, item.file_offset, "unsupported weak target in a closed instance field"};
        return vector ? root_bind::wrapper_vector(wrapper) : wrapper;
    }
    if ((owner & ~rid_mask) != type_def || !access.visible(owner)) {
        throw ParseError{5, head.file_offset, "inaccessible constructed field type"};
    }
    check_owner_kind(module, owner, head);
    const auto actual = metadata::generic_detail::substitute_declaring(arguments, {shape.children.back()}, nullptr);
    const auto& argument = actual.front();
    const auto projection = closed_projection(module, head, argument);
    if (!projection || head.kind != ElementType::Class) {
        throw ParseError{5, head.file_offset, "unsupported constructed reference field"};
    }
    const auto& leaf = argument.kind == ElementType::GenericInst ? argument.children.back() : argument;
    if ((leaf.type_token & ~rid_mask) == type_def && !access.visible(leaf.type_token)) {
        throw ParseError{5, leaf.file_offset, "inaccessible constructed field argument"};
    }
    validate_local_type(module, owner, actual);
    if (vector) return closed_reference_vector(module, {Kind::TypeHandle, projection});
    return {Kind::Object, projection};
}

}  // namespace

namespace imported_static_value {

Identity identify(const Module& caller, uint32_t reference, ManagedCalls& images) {
    if (synthetic_nested(reference)) {
        const auto scope = (reference >> 16) & 0xffu;
        const auto rid = reference & 0xffffu;
        if (!scope || !rid) throw ParseError{3, 0, "invalid synthetic nested value"};
        const auto coded_scope = (scope << 2) | 2u;
        const Module* source = nullptr;
        for (uint32_t row = 1; row <= caller.tables.count(1); ++row) {
            if (caller.tables.get(1, row, 0) != coded_scope) continue;
            uint32_t unused = 0;
            try {
                source = images.static_field_class(caller, 0x01000000u | row, unused);
            } catch (const ParseError& e) {
                if (e.status == 4 || e.status == 5) continue;
                throw;
            }
            if (source) break;
        }
        if (!source) throw ParseError{5, 0, "unavailable imported static value"};
        const auto def = type_def | rid;
        const auto found = source->classes.find(def);
        if (found == source->classes.end()) throw ParseError{3, 0, "invalid synthetic nested value"};
        const auto& type = found->second;
        if (!type.value_type || !type.sealed || type.generic || type.initializer || type.enclosing ||
            source->type(def) != Type{Kind::Struct, def} || source->tables.count(4) > 65535)
            throw ParseError{5, 0, "unsupported imported static value type"};
        return {source, def, field_tag | (scope << 16)};
    }
    uint32_t definition = 0;
    const auto* source = images.static_field_class(caller, reference, definition);
    if (!source) throw ParseError{5, 0, "unavailable imported static value"};
    const auto& type = source->classes.at(definition);
    if (!type.value_type || !type.sealed || type.generic || type.initializer || type.enclosing ||
        source->type(definition) != Type{Kind::Struct, definition})
        throw ParseError{5, 0, "unsupported imported static value type"};
    const auto scope = caller.tables.get(1, reference & rid_mask, 0) >> 2;
    if (!scope || scope > 255 || source->tables.count(4) > 65535)
        throw ParseError{7, 0, "imported value key limit"};
    return {source, definition, field_tag | (scope << 16)};
}

// The declaring image owns the slot and its heap. Its TypeRef to a third
// image need not have the same row or scope as the executing method's view.
uint32_t storage_type(const Module& storage, const Module& source, uint32_t definition, ManagedCalls& images) {
    if (&storage.image == &source.image) return definition;
    if (source.classes.at(type_def | 1u).initializer)
        throw ParseError{5, 0, "third image module initializer"};
    const auto& t = storage.tables;
    const auto& from = source.tables;
    const auto rid = definition & rid_mask;
    const auto name = from.string(from.get(2, rid, 1));
    const auto space = from.string(from.get(2, rid, 2));
    if (t.count(1) > 65536) throw ParseError{7, 0, "static value TypeRef limit"};
    uint32_t match = 0;
    size_t budget = 16 * 1024 * 1024;
    for (uint32_t row = 1; row <= t.count(1); ++row) {
        const auto scope = t.get(1, row, 0);
        if ((scope & 3u) != 2 || !(scope >> 2)) continue;
        const auto candidate = t.string(t.get(1, row, 1));
        const auto ns = t.string(t.get(1, row, 2));
        if (candidate.size() > budget || ns.size() > budget - candidate.size())
            throw ParseError{7, 0, "static value name limit"};
        budget -= candidate.size() + ns.size();
        if (candidate != name || ns != space || t.string(t.get(35, scope >> 2, 6)) != source.image.assembly_name)
            continue;
        const auto token = 0x01000000u | row;
        uint32_t resolved = 0;
        const auto* actual = images.static_field_class(storage, token, resolved);
        if (!actual || &actual->image != &source.image || resolved != definition) continue;
        if (match) throw ParseError{4, 0, "ambiguous storage TypeRef"};
        if ((scope >> 2) > 255 || from.count(4) > 65535)
            throw ParseError{7, 0, "storage projection limit"};
        match = token;
    }
    if (!match) throw ParseError{5, 0, "missing storage TypeRef"};
    return match;
}

namespace {

// Leave framework values and all other field shapes to Module::field.
uint32_t external_child(const Module& source, uint32_t token) {
    const auto row = token & rid_mask;
    const auto& t = source.tables;
    const auto sig = t.blob(t.get(4, row, 2));
    const auto* bytes = source.image.bytes.data() + sig.offset;
    if (sig.size < 3 || bytes[0] != 6 || bytes[1] != 0x11) return 0;
    const auto shape = metadata::decode_type_spec(bytes + 1, sig.size - 1, sig.offset + 1,
                                                  {t.count(2), t.count(1), 0, 0});
    if (shape.kind != ElementType::ValueType || shape.type_token >> 24 != 1) return 0;
    const auto scope = t.get(1, shape.type_token & rid_mask, 0);
    if ((scope & 3u) != 2 || !(scope >> 2) || t.get(35, scope >> 2, 4) ||
        t.blob(t.get(35, scope >> 2, 5)).size) return 0;
    return shape.type_token;
}

ValueLayout physical(const Module& source, uint32_t token, ManagedCalls& images) {
    const auto& t = source.tables;
    const auto rid = token & rid_mask;
    const auto begin = t.get(2, rid, 4);
    const auto end = rid == t.count(2) ? t.count(4) + 1 : t.get(2, rid + 1, 4);
    ValueLayout::Children children;
    for (auto row = begin; row < end; ++row) {
        if (t.get(4, row, 0) & 0x10u) continue;
        const auto ref = external_child(source, field_def | row);
        if (!ref || children.count(ref)) continue;
        if (children.size() >= 64) throw ParseError{7, 0, "external static child limit"};
        const auto child = identify(source, ref, images);
        if (storage_type(source, *child.source, child.definition, images) != ref)
            throw ParseError{3, 0, "incorrect static child definition"};
        children.emplace(ref, std::make_pair(&child.source->image, child.definition));
    }
    return ValueLayout::load_static(source.image, token, children);
}

}  // namespace

uint32_t slot_type(const Module& caller, const Module& storage, const Field& field,
                   const ClosedOwner& closed, ManagedCalls& images) {
    const auto type = identify(caller, field.type.token, images);
    const auto declared = storage_type(storage, *type.source, type.definition, images);
    if (field.definition >> 24 != 4 || owner_of(storage, field.definition) != field.owner ||
        !storage.classes.at(field.owner).generic || closed.identity.size() < 2 || closed.identity.size() > 65 ||
        closed.identity.front() != field.owner || closed.defining_image != &storage.image || closed.generation != &images)
        throw ParseError{3, 0, "incorrect imported static value owner"};
    const auto& t = storage.tables;
    const auto row = field.definition & rid_mask;
    const auto flags = t.get(4, row, 0);
    if ((flags & 0x7157u) != 0x16u || ((flags & 0x20u) != 0) != field.read_only)
        throw ParseError{3, 0, "incorrect imported static value flags"};
    const auto sig = t.blob(t.get(4, row, 2));
    const auto* bytes = storage.image.bytes.data() + sig.offset;
    if (sig.size < 3 || bytes[0] != 6)
        throw ParseError{3, sig.offset, "invalid imported static value signature"};
    const auto arity = static_cast<uint32_t>(closed.identity.size() - 1);
    const auto shape = metadata::decode_type_spec(bytes + 1, sig.size - 1, sig.offset + 1,
                                                  {t.count(2), t.count(1), arity, 0});
    // A concrete declaration can name a third image. Open VAR slots still
    // require the exact supported TypeDef in the declaring image's closure.
    if (shape.kind == ElementType::ValueType && shape.type_token == declared) return declared;
    if (shape.kind == ElementType::Var && declared >> 24 == 2 && shape.variable < arity &&
        closed.identity.at(1 + shape.variable) == ((static_cast<uint64_t>(Kind::Struct) << 32) | declared))
        return declared;
    throw ParseError{3, sig.offset, "incorrect imported static value declaration"};
}

Field declared_member(const Module& source, uint32_t token, ManagedCalls* images) {
    if (images && token >> 24 == 4) {
        const auto flags = source.tables.get(4, token & rid_mask, 0);
        const auto owner = owner_of(source, token);
        const auto& parent = source.classes.at(owner);
        if (!(flags & 0x10u) && parent.value_type && parent.sealed && !parent.generic && !parent.initializer) {
            const auto ref = external_child(source, token);
            if (ref && (!source.classes.count(ref) || !source.classes.at(ref).value_type)) {
                if ((flags & 7u) != 6 || (flags & 0x7140u))
                    throw ParseError{5, 0, "unsupported external value field"};
                const auto child = identify(source, ref, *images);
                if (storage_type(source, *child.source, child.definition, *images) != ref)
                    throw ParseError{3, 0, "incorrect external field definition"};
                return {{Kind::Struct, ref}, owner, false, (flags & 0x20u) != 0};
            }
        }
    }
    return source.field(token);
}

Identity resolve_imported(const Module& caller, const Plan& plan, uint32_t token) {
    if (!plan.dependencies || !imported_value_type(plan, token))
        throw ParseError{3, 0, "invalid imported value type"};
    if (token >> 24 == 1) {
        return identify(caller, token, *plan.dependencies);
    }
    const auto scope = (token >> 16) & 0xffu;
    const auto definition = type_def | (token & 0xffffu);
    if (!scope || !(definition & rid_mask)) throw ParseError{3, 0, "invalid synthetic imported value"};
    const Module* source = nullptr;
    for (const auto& entry : plan.classes) {
        if ((entry.first >> 24) != 1) {
            if (entry.first >> 24 > 1) break;
            continue;
        }
        const auto row = entry.first & rid_mask;
        if (!row || row > caller.tables.count(1)) continue;
        if ((caller.tables.get(1, row, 0) >> 2) != scope) continue;
        uint32_t dummy = 0;
        try {
            source = plan.dependencies->static_field_class(caller, entry.first, dummy);
        } catch (const ParseError& e) {
            if (e.status == 4 || e.status == 5) continue;
            throw;
        }
        if (source) break;
    }
    if (!source || !source->classes.count(definition))
        throw ParseError{5, 0, "unavailable synthetic imported value"};
    const auto& cls = source->classes.at(definition);
    if (!cls.value_type || !cls.sealed || cls.generic || cls.initializer || cls.enclosing ||
        source->tables.count(4) > 65535)
        throw ParseError{5, 0, "unsupported synthetic imported value"};
    return {source, definition, field_tag | (scope << 16)};
}

namespace {

ValueLayout::Resolver imported_resolver(const Module& caller, const Plan& plan, const Module* extra,
                                        std::map<const Image*, std::unique_ptr<Module>>& cache,
                                        bool check_caller_classes) {
    return [&caller, &plan, extra, &cache, check_caller_classes](
        const Image& image, uint32_t ref, bool is_class) -> std::pair<const Image*, uint32_t> {
        if (!plan.dependencies) return {nullptr, 0};
        const Module* mod = nullptr;
        if (&image == &caller.image) {
            mod = &caller;
        } else if (extra && &image == &extra->image) {
            mod = extra;
        } else {
            auto& slot = cache[&image];
            if (!slot) slot = std::make_unique<Module>(image);
            mod = slot.get();
        }
        if (check_caller_classes && &image == &caller.image) {
            const auto found = plan.classes.find(ref);
            if (found == plan.classes.end()) return {nullptr, 0};
            if (is_class && !found->second.instance_supported && !found->second.is_interface &&
                !found->second.delegate)
                return {nullptr, 0};
            if (!is_class && !found->second.value_type) return {nullptr, 0};
        }
        uint32_t def = 0;
        const Module* target = nullptr;
        try {
            target = plan.dependencies->static_field_class(*mod, ref, def);
        } catch (const ParseError& e) {
            if (e.status == 4 || e.status == 5) return {nullptr, 0};
            throw;
        }
        if (!target) return {nullptr, 0};
        const auto& cls = target->classes.at(def);
        if (is_class) {
            if (cls.value_type || cls.generic ||
                (!cls.instance_supported && !cls.is_interface && !cls.delegate))
                return {nullptr, 0};
            return {&target->image, def};
        }
        if (!cls.value_type || !cls.sealed || cls.generic || cls.initializer || cls.enclosing)
            return {nullptr, 0};
        return {&target->image, def};
    };
}

}  // namespace

ValueLayout imported_layout(const Module& caller, const Plan& plan, uint32_t token) {
    const auto id = resolve_imported(caller, plan, token);
    std::map<const Image*, std::unique_ptr<Module>> cache;
    const auto resolver = imported_resolver(caller, plan, id.source, cache, false);
    const auto original = ValueLayout::load_imported(id.source->image, id.definition, resolver);
    if (!original.pool_storage()) throw ParseError{5, 0, "unsupported imported value layout"};
    std::map<uint32_t, uint32_t> nested;
    for (const auto& item : original.descriptor().fields) {
        const auto* slot = original.member(item.token);
        if (!slot) throw ParseError{3, 0, "missing imported value member"};
        if (!slot->nested_type) continue;
        const auto key = id.prefix | (item.token & 0xffffu);
        const auto found = plan.fields.find(key);
        if (found == plan.fields.end()) throw ParseError{3, 0, "missing imported nested field"};
        const auto& view = found->second;
        if (view.owner != token || view.definition != item.token || view.is_static || view.owner_instance ||
            view.type.kind != Kind::Struct || !imported_value_type(plan, view.type.token))
            throw ParseError{3, 0, "invalid imported nested field"};
        if (nested.emplace(slot->nested_type, view.type.token).first->second != view.type.token)
            throw ParseError{3, 0, "invalid imported nested value edge"};
    }
    return original.project(token, id.prefix, nested);
}

ValueLayout local_layout(const Image& image, const Plan& plan, uint32_t token) {
    if (token >> 24 == 2 && plan.reference_statics && plan.image == &image && plan.dependencies) {
        for (const auto& entry : plan.fields) {
            const auto& field = entry.second;
            if (field.is_static && field.owner_instance && field.type == Type{Kind::Struct, token} &&
                !plan.closed_owners.at(field.owner_instance).defining_image)
                return physical(Module(image), token, *plan.dependencies);
        }
    }
    if (token >> 24 == 2 && plan.image == &image && plan.dependencies &&
        !plan.classes.empty() && (plan.classes.begin()->first >> 24) == 1) {
        Module caller(image);
        std::map<const Image*, std::unique_ptr<Module>> cache;
        const auto resolver = imported_resolver(caller, plan, nullptr, cache, true);
        return ValueLayout::load_imported(image, token, resolver);
    }
    return ValueLayout::load(image, token);
}

namespace {

template<class Find>
Field project(const Module& caller, uint32_t reference, Identity value, uint32_t token,
              ManagedCalls& images, Find find) {
    const auto& source = *value.source;
    auto field = declared_member(source, token, &images);
    if (field.owner != value.definition || field.is_static)
        throw ParseError{3, 0, "invalid imported value field"};
    const auto blob = source.tables.blob(source.tables.get(4, token & rid_mask, 2));
    const auto* signature = source.image.bytes.data() + blob.offset;
    const bool nested = field.type.kind == Kind::Struct;
    if (nested && field.type.token >> 24 == 1) {
        const auto child = identify(source, field.type.token, images);
        const auto local = storage_type(caller, *child.source, child.definition, images);
        const auto view = identify(caller, local, images);
        if (view.source != child.source || view.definition != child.definition)
            throw ParseError{3, blob.offset, "incorrect third image value"};
        field.type.token = local;
    } else if ((field.type.kind == Kind::Object || nested) && field.type.token >> 24 == 2) {
        // An embedded value has no class descriptor. Look up its exact
        // TypeRef in the same AssemblyRef scope, including copy-only uses.
        const auto local = find(field.type.token);
        const auto ref_scope = synthetic_nested(reference)
            ? (((reference >> 16) & 0xffu) << 2) | 2u
            : caller.tables.get(1, reference & rid_mask, 0);
        if (nested && synthetic_nested(local)) {
            if (((local >> 16) & 0xffu) != (ref_scope >> 2))
                throw ParseError{3, blob.offset, "foreign imported value edge"};
            const auto child = identify(caller, local, images);
            if (child.source != &source || child.definition != field.type.token)
                throw ParseError{3, blob.offset, "incorrect imported nested value"};
            field.type.token = local;
        } else {
            if (local >> 24 != 1) throw ParseError{5, blob.offset, "unbound imported value edge"};
            if (caller.tables.get(1, local & rid_mask, 0) != ref_scope)
                throw ParseError{3, blob.offset, "foreign imported value edge"};
            if (nested) {
                const auto child = identify(caller, local, images);
                if (child.source != &source || child.definition != field.type.token)
                    throw ParseError{3, blob.offset, "incorrect imported nested value"};
            } else {
                TypeNode node{};
                node.kind = ElementType::Class;
                node.type_token = local;
                if (static_class(caller, source, node, images) != field.type.token)
                    throw ParseError{3, blob.offset, "incorrect imported value edge"};
            }
            field.type.token = local;
        }
    } else if (field.type == Type{Kind::Array} || field.type == Type{Kind::Object} ||
               field.type == Type{Kind::StringArray} || field.type == Type{Kind::ObjectArray}) {
        // Admitted managed reference slots inside cross-assembly value types.
    } else if (blob.size != 2 || signature[0] != 6 || signature[1] < 2 || signature[1] > 14 ||
               (!static_class_graph::scalar(field.type) && field.type != Type{Kind::String} &&
                field.type.kind != Kind::I32 && field.type.kind != Kind::I64)) {
        throw ParseError{5, blob.offset, "unsupported imported value field"};
    }
    field.owner = reference;
    field.definition = token;
    return field;
}

}  // namespace

void materialize(const Module& caller, Plan& plan, Type type,
                 std::set<uint32_t>& imported) {
    if (!plan.dependencies) throw ParseError{3, 0, "missing imported value registry"};
    // Walk declarations once, independently of which nested members are
    // mentioned by IL. The layout builder separately rejects recursive values.
    // Bound the name index once for this graph. A name only proposes a
    // TypeRef, which project then resolves against the admitted assembly.
    using Names = std::map<std::pair<std::string_view, std::string_view>, uint32_t>;
    std::map<uint32_t, Names> scopes;
    size_t budget = 16 * 1024 * 1024;
    const auto find = [&](const metadata::Tables& t, uint32_t scope, uint32_t definition) {
        auto& references = scopes[scope];
        if (references.empty()) {
            const auto& tables = caller.tables;
            if (tables.count(1) > 65536) throw ParseError{7, 0, "imported value TypeRef limit"};
            for (uint32_t row = 1; row <= tables.count(1); ++row) {
                if (tables.get(1, row, 0) != scope) continue;
                const auto name = tables.string(tables.get(1, row, 1));
                const auto space = tables.string(tables.get(1, row, 2));
                if (name.size() > budget || space.size() > budget - name.size())
                    throw ParseError{7, 0, "imported value name limit"};
                budget -= name.size() + space.size();
                const auto result = references.emplace(std::make_pair(space, name), 0x01000000u | row);
                if (!result.second) result.first->second = 0;
            }
        }
        const auto row = definition & rid_mask;
        const auto view = references.find({t.string(t.get(2, row, 2)), t.string(t.get(2, row, 1))});
        if (view == references.end()) return 0u;
        if (!view->second) throw ParseError{4, 0, "ambiguous imported value edge"};
        return view->second;
    };
    std::vector<uint32_t> pending{type.token};
    for (size_t i = 0; i < pending.size(); ++i) {
        if (imported.size() > 256) throw ParseError{7, 0, "imported value type limit"};
        const auto reference = pending[i];
        const auto value = identify(caller, reference, *plan.dependencies);
        const auto& t = value.source->tables;
        const auto scope = synthetic_nested(reference)
            ? (((reference >> 16) & 0xffu) << 2) | 2u
            : caller.tables.get(1, reference & rid_mask, 0);
        const bool allow_synthetic = [&] {
            const auto cls = plan.classes.find(reference);
            return cls != plan.classes.end() && cls->second.value_type && !cls->second.instance_supported;
        }();
        const auto owner = value.definition & rid_mask;
        const auto begin = t.get(2, owner, 4);
        const auto end = owner == t.count(2) ? t.count(4) + 1 : t.get(2, owner + 1, 4);
        if (end - begin > 64) throw ParseError{7, 0, "imported value field limit"};
        for (auto row = begin; row < end; ++row) {
            if (t.get(4, row, 0) & 0x10u) continue;
            const auto field = project(caller, reference, value, field_def | row, *plan.dependencies,
                [&](uint32_t definition) {
                    const auto found = find(t, scope, definition);
                    if (found) return found;
                    const auto rid = definition & rid_mask;
                    const auto scope_id = scope >> 2;
                    if (allow_synthetic && (scope & 3u) == 2 && scope_id && scope_id <= 255 &&
                        rid && rid <= 65535 && value.source->classes.count(definition) &&
                        value.source->classes.at(definition).value_type) {
                        return nested_tag | (scope_id << 16) | rid;
                    }
                    throw ParseError{5, 0, "unbound imported value edge"};
                });
            const auto result = plan.fields.emplace(value.prefix | row, field);
            if (!result.second && result.first->second.owner != reference)
                throw ParseError{3, 0, "ambiguous imported value projection"};
            if (projected(field.type) && imported.insert(field.type.token).second) {
                if (synthetic_nested(field.type.token) && !plan.classes.count(field.type.token)) {
                    auto info = value.source->classes.at(
                        type_def | (field.type.token & 0xffffu));
                    info.base = 0;
                    info.instance_supported = false;
                    info.interfaces.clear();
                    plan.classes.emplace(field.type.token, std::move(info));
                }
                pending.push_back(field.type.token);
            }
        }
    }
}

std::pair<uint32_t, Field> bind(const Module& caller, uint32_t member_ref, ManagedCalls& images) {
    const auto row = member_ref & rid_mask;
    if (member_ref >> 24 != 10 || !row || row > caller.tables.count(10))
        throw ParseError{3, 0, "expected value field MemberRef"};
    const auto parent = caller.tables.get(10, row, 0);
    if ((parent & 7u) != 1) throw ParseError{3, 0, "expected value field TypeRef"};
    const auto reference = 0x01000000u | (parent >> 3);
    const auto value = identify(caller, reference, images);
    const auto& source = *value.source;
    const auto& t = caller.tables;
    const auto sig = t.blob(t.get(10, row, 2));
    if (sig.size < 2 || caller.image.bytes[sig.offset] != 6)
        throw ParseError{3, sig.offset, "invalid imported value field signature"};
    const auto shape = metadata::decode_type_spec(caller.image.bytes.data() + sig.offset + 1,
        sig.size - 1, sig.offset + 1, {t.count(2), t.count(1), 0, 0});
    auto named = shape.kind == ElementType::Class ? static_class(caller, source, shape, images) : 0;
    if (shape.kind == ElementType::ValueType) {
        const auto child = identify(caller, shape.type_token, images);
        if (child.source == &source && child.prefix != value.prefix)
            throw ParseError{3, sig.offset, "foreign imported nested scope"};
        named = storage_type(source, *child.source, child.definition, images);
    }
    const auto token = lookup(source, value.definition & rid_mask, caller, row, named, shape.kind);
    if ((source.tables.get(4, token & rid_mask, 0) & 7u) != 6)
        throw ParseError{3, sig.offset, "inaccessible imported value member"};
    const auto field = project(caller, reference, value, token, images, [&](uint32_t definition) {
        if (!named || named != definition) throw ParseError{3, sig.offset, "mismatched imported value edge"};
        return shape.type_token;
    });
    if (named && field.type.token != shape.type_token)
        throw ParseError{3, sig.offset, "mismatched imported edge signature"};
    return {value.prefix | (token & rid_mask), field};
}

namespace {

// A nested address can be the only live operand. Its TypeRef must still
// originate at an admitted static field in this generation of the image.
void check_scope(const Module& caller, const Plan& plan, uint32_t reference) {
    if (plan.image == &caller.image) {
        const auto cls = plan.classes.find(reference);
        if (cls != plan.classes.end() && cls->second.value_type && !cls->second.instance_supported)
            return;
    }
    if (!plan.reference_statics || plan.image != &caller.image)
        throw ParseError{3, 0, "missing imported value scope"};
    if (const auto found = plan.classes.find(reference);
        found != plan.classes.end() && found->second.value_type) return;
    std::map<uint32_t, std::vector<uint32_t>> children;
    std::set<uint32_t> seen;
    std::vector<uint32_t> pending;
    for (const auto& entry : plan.fields) {
        const auto& field = entry.second;
        if (field.type.kind != Kind::Struct) continue;
        if (field.is_static && field.owner_instance) {
            const auto& owner = plan.closed_owners.at(field.owner_instance);
            if (owner.generation != (owner.defining_image ? plan.dependencies.get() : nullptr) ||
                owner.identity.empty() || owner.identity.front() != field.owner ||
                (owner.defining_image && !projected(field.type)))
                throw ParseError{3, 0, "invalid imported value scope"};
            if (field.type.token == reference) return;
            if (seen.insert(field.type.token).second) pending.push_back(field.type.token);
        } else if (!field.is_static && !field.owner_instance && projected(field.type) &&
                   (member(entry.first) || entry.first >> 24 == 4)) {
            children[field.owner].push_back(field.type.token);
        }
    }
    for (size_t i = 0; i < pending.size(); ++i) {
        if (pending[i] == reference) return;
        const auto found = children.find(pending[i]);
        if (found == children.end()) continue;
        for (const auto child : found->second)
            if (seen.insert(child).second) pending.push_back(child);
    }
    throw ParseError{5, 0, "unbound imported value layout"};
}

ValueLayout projected_layout(const Module& caller, const Plan& plan, uint32_t reference,
                             const Identity& value, bool require_static) {
    const auto original = physical(*value.source, value.definition, *plan.dependencies);
    if (require_static ? !original.static_storage() : !original.pool_storage())
        throw ParseError{5, 0, "unsupported imported value layout"};
    std::map<uint32_t, uint32_t> nested;
    for (const auto& item : original.descriptor().fields) {
        const auto* slot = original.member(item.token);
        if (!slot) throw ParseError{3, 0, "missing imported value member"};
        if (!slot->nested_type) continue;
        const auto& view = plan.fields.at(value.prefix | (item.token & 0xffffu));
        if (view.owner != reference || view.definition != item.token || view.is_static || view.owner_instance ||
            !projected(view.type))
            throw ParseError{3, 0, "invalid imported nested field"};
        const auto child = identify(caller, view.type.token, *plan.dependencies);
        const auto declared = storage_type(*value.source, *child.source, child.definition, *plan.dependencies);
        if ((child.source == value.source && child.prefix != value.prefix) || declared != slot->nested_type ||
            nested.emplace(declared, view.type.token).first->second != view.type.token)
            throw ParseError{3, 0, "invalid imported nested value edge"};
    }
    return original.project(reference, value.prefix, nested);
}

}  // namespace

ValueLayout layout(const Module& caller, const Plan& plan, uint32_t reference) {
    if (!plan.dependencies) throw ParseError{3, 0, "missing imported value scope"};
    const auto value = identify(caller, reference, *plan.dependencies);
    check_scope(caller, plan, reference);
    return projected_layout(caller, plan, reference, value, false);
}

// Field identities are shared by sibling values of the same type, but their
// GC offsets are not. Visit every occurrence and cache only its type layout.
std::map<uint32_t, Type> roots(const Module& caller, const Plan& plan, uint32_t reference) {
    if (!plan.dependencies) throw ParseError{3, 0, "missing imported value scope"};
    const auto value = identify(caller, reference, *plan.dependencies);
    check_scope(caller, plan, reference);
    const auto top = projected_layout(caller, plan, reference, value, true);
    struct Part {
        uint32_t reference, offset, size;
    };
    std::vector<Part> pending{{reference, 0, top.descriptor().size_bytes}};
    std::map<uint32_t, ValueLayout> layouts{{reference, top}};
    std::map<uint32_t, Type> result;
    size_t remaining = 65536;
    for (size_t i = 0; i < pending.size(); ++i) {
        const auto part = pending[i];
        const auto actual = identify(caller, part.reference, *plan.dependencies);
        auto found = layouts.find(part.reference);
        if (found == layouts.end()) {
            const auto child = projected_layout(caller, plan, part.reference, actual, true);
            found = layouts.emplace(part.reference, child).first;
        }
        const auto& shape = found->second;
        if (shape.descriptor().size_bytes != part.size)
            throw ParseError{3, 0, "incorrect imported nested value size"};
        for (const auto& item : shape.descriptor().fields) {
            if (!remaining) throw ParseError{7, 0, "imported nested field limit"};
            --remaining;
            const auto& view = plan.fields.at(item.token);
            if (view.owner != part.reference || view.is_static || view.owner_instance ||
                view.definition != (field_def | (item.token & 0xffffu)))
                throw ParseError{3, 0, "invalid imported value field projection"};
            const auto original = declared_member(*actual.source, view.definition, plan.dependencies.get());
            if (original.owner != actual.definition || original.is_static ||
                original.read_only != view.read_only || original.storage_element != view.storage_element)
                throw ParseError{3, 0, "invalid imported value member"};
            const auto* slot = shape.member(item.token);
            if (!slot || slot->offset > part.size || slot->size > part.size - slot->offset)
                throw ParseError{3, 0, "invalid imported nested field range"};
            const auto offset = part.offset + slot->offset;
            if (slot->nested_type) {
                if (view.type != Type{Kind::Struct, slot->nested_type})
                    throw ParseError{3, 0, "invalid imported nested field"};
                pending.push_back({slot->nested_type, offset, slot->size});
                continue;
            }
            if (view.type.kind == Kind::Object && view.type.token >> 24 == 1) {
                uint32_t child = 0;
                if (plan.dependencies->static_field_class(caller, view.type.token, child) != actual.source ||
                    original.type != Type{Kind::Object, child})
                    throw ParseError{3, 0, "invalid imported value edge"};
            } else {
                if (view.type != original.type) throw ParseError{3, 0, "incorrect imported value member"};
                if (static_class_graph::scalar(view.type) ||
                    view.type.kind == Kind::I32 || view.type.kind == Kind::I64) continue;
                if (view.type != Type{Kind::String} && view.type != Type{Kind::Array} &&
                    view.type != Type{Kind::Object} && view.type != Type{Kind::StringArray} &&
                    view.type != Type{Kind::ObjectArray})
                    throw ParseError{5, 0, "unsupported imported value root"};
            }
            if (!result.emplace(offset, view.type).second)
                throw ParseError{3, 0, "duplicate imported value root"};
        }
    }
    const auto& offsets = top.descriptor().reference_offsets;
    if (result.size() != offsets.size()) throw ParseError{3, 0, "incorrect imported value root map"};
    for (const auto offset : offsets)
        if (!result.count(offset)) throw ParseError{3, 0, "missing imported value root"};
    return result;
}

}  // namespace imported_static_value

Type declared_reference_field(const Module& module, uint32_t owner, const TypeNode& shape) {
    const bool vector = shape.kind == ElementType::SzArray && shape.children.size() == 1;
    const auto& item = vector ? shape.children.front() : shape;
    if (vector && item.kind == ElementType::Class && (item.type_token & ~rid_mask) == type_def) {
        if (!Access(module, owner).visible(item.type_token))
            throw ParseError{5, item.file_offset, "inaccessible vector element type"};
        return local_reference_vector(module.classes, item.type_token);
    }
    if (item.kind != ElementType::GenericInst || item.children.empty() ||
        item.children.front().kind != ElementType::Class ||
        (item.children.front().type_token & ~rid_mask) != type_def) return {};
    Access access(module, owner);
    return constructed_field(module, item, {}, access, vector);
}

InitializerHandle initializer_handle(const Module& module, uint32_t token, uint32_t caller,
                                     const std::vector<Type>& method_arguments,
                                     const std::vector<Type>& declaring_arguments,
                                     ManagedCalls* dependencies) {
    if (method_arguments.size() > 64 || declaring_arguments.size() > 64) {
        throw ParseError{7, 0, "generic handle scope limit"};
    }
    const auto& t = module.tables;
    // Leave unrelated TypeSpecs, including framework and dynamic-site
    // handles, to their original binders without interpreting their scopes.
    Shape shape(module, t.blob(t.get(27, token & rid_mask, 0)));
    const bool array = shape.take({0x1d}) || shape.take({0x14});
    const bool variable = shape.take({0x13}) || shape.take({0x1e});
    if (!variable) {
        if (!shape.take({0x15})) return {};
        uint32_t reference = 0;
        if ((shape.take({0x11}) || shape.take({0x12})) && shape.type_ref(reference)) return {};
    }
    auto spec = metadata::read_type_spec(module.pe, t, token,
        {static_cast<uint32_t>(declaring_arguments.size()), static_cast<uint32_t>(method_arguments.size())});
    const auto substitute = [&](TypeNode& node) {
        if (node.kind != ElementType::Var && node.kind != ElementType::MethodVar) return;
        const auto& scope = node.kind == ElementType::Var ? declaring_arguments : method_arguments;
        node = generic_argument_node(module, scope.at(node.variable));
    };
    if (array && variable) {
        // Preserve vector or matrix shape while substituting the element
        // from the declaring or method scope.
        if (spec.type.children.size() != 1) return {};
        substitute(spec.type.children.front());
    } else if (variable) {
        substitute(spec.type);
        if (spec.type.kind == ElementType::Class || spec.type.kind == ElementType::ValueType) {
            const auto owner = spec.type.type_token;
            if ((owner & ~rid_mask) != type_def || module.classes.at(owner).generic ||
                !Access(module, owner_of(module, caller)).visible(owner)) {
                throw ParseError{5, spec.type.file_offset, "invalid initializer type argument"};
            }
            const auto type = module.type(owner);
            if (type.kind != Kind::Object && type.kind != Kind::Struct) return {};
            check_owner_kind(module, owner, spec.type);
            // A substituted local type uses its TypeDef directly. The TypeSpec
            // operand remains available for validation in both caller scopes.
            return {owner, {}};
        }
    }
    const auto rank = closed_signature_rank(spec.type);
    if (rank && spec.type.children.size() != 1) return {};
    const auto& instance = rank ? spec.type.children.front() : spec.type;
    const auto& parts = instance.children;
    if (instance.kind != ElementType::GenericInst || parts.empty() ||
        (parts.front().type_token & ~rid_mask) != type_def) return {};
    const auto& head = parts.front();
    const auto owner = head.type_token;
    const auto& type = module.classes.at(owner);
    check_owner_kind(module, owner, head);
    Access access(module, owner_of(module, caller));
    if (!type.generic || !access.visible(owner)) {
        throw ParseError{5, head.file_offset, "inaccessible generic handle owner"};
    }
    if (parts.size() <= 1) throw ParseError{3, head.file_offset, "empty generic handle"};
    if (parts.size() > 65) throw ParseError{7, head.file_offset, "generic handle arity limit"};
    std::vector<TypeNode> arguments(parts.begin() + 1, parts.end());
    for (auto& argument : arguments) {
        // A variable may also appear inside T[] or inside a local G<T>.
        if (argument.kind == ElementType::SzArray && argument.children.size() == 1)
            substitute(argument.children.front());
        else if (argument.kind == ElementType::GenericInst && argument.children.size() == 2)
            substitute(argument.children.back());
        else
            substitute(argument);
    }
    if (dependencies && member_query::application_base(module, owner))
        member_query::validate_owner(module, dependencies, head, arguments);
    else
        validate_local_type(module, owner, arguments);
    InitializerHandle result{owner, {}};
    if (arguments.size() == 1) {
        result.projection = closed_projection(module, head, arguments.front());
    }
    // Only the existing compact reflection profile can produce an array's
    // stable element handle. Leave other arrays to their usual binder.
    if (rank && !result.projection) return {};
    result.array_rank = rank;
    result.arguments.reserve(arguments.size());
    for (const auto& node : arguments) {
        const auto argument = generic_argument_type(module, node);
        if ((argument.token & ~rid_mask) == type_def && !access.visible(argument.token)) {
            throw ParseError{5, node.file_offset, "inaccessible generic handle argument"};
        }
        result.arguments.push_back(argument);
    }
    return result;
}

bool bind_imported_literal_access(const Module& module, const Instruction& ins,
                                  ManagedCalls* dependencies, Call& binding) {
    if (!dependencies || ((ins.op < 0x7e || ins.op > 0x80) && ins.op != 0xd0) ||
        ins.is_volatile || ins.alignment || ins.operand >> 24 != 10) return false;
    const auto& t = module.tables;
    const auto row = ins.operand & rid_mask;
    if (!row || row > t.count(10)) return false;
    const auto parent = t.get(10, row, 0);
    if ((parent & 7u) != 1) return false;
    const auto sig = t.blob(t.get(10, row, 2));
    const auto* bytes = module.image.bytes.data() + sig.offset;
    if (sig.size != 2 || bytes[0] != 6 || bytes[1] < 2 || bytes[1] > 14) return false;

    const auto reference = 0x01000000u | (parent >> 3);
    uint32_t owner = 0;
    const auto* source = dependencies->static_field_owner(module, reference, owner);
    if (!source) return false;
    if (check_direct_static_owner(*source, owner, *dependencies).status != DirectOwnerStatus::Valid)
        return false;
    // Use the same open signature match as ordinary static fields. A
    // same-named declaration in another registered image cannot supply it.
    const auto definition = find_field(*source, owner & rid_mask, module, row);
    if (definition) {
        if (!source->tables.count(11)) return false;
        const auto flags = source->tables.get(4, definition & rid_mask, 0);
        if (!(flags & 0x40u) || (flags & 7u) != 6) return false;
        const Type result{primitive_literal_kind(*source, definition)};
        binding = {{result, {}, false}, {Kind::LiteralOwner, reference}, ins.operand, Builtin::LiteralLoad, definition};
        return true;
    }
    // A field removed from its referenced declaring class (including one moved
    // to a base class) throws MissingFieldException without running .cctor.
    const Type result{primitive_element_kind(bytes[1])};
    if (result.kind == Kind::Void) return false;
    binding = {{result, {}, false}, {Kind::LiteralOwner, reference}, ins.operand, Builtin::LiteralLoad, 0};
    return true;
}

void validate_imported_static_base(const Image& source, uint32_t owner, ManagedCalls& images,
                                   uint32_t fallback_token, const Image* fallback_image) {
    try {
        std::optional<Module> owned;
        const Module* view = images.diagnostic_module(source);
        if (!view) {
            owned.emplace(source);
            view = &*owned;
        }
        if (const auto found = view->classes.find(owner);
            found != view->classes.end() && found->second.generic)
            throw ir::Error{3, fallback_token, 0, "imported initializer definition mismatch", fallback_image};
        const auto check = check_direct_static_owner(*view, owner, images);
        if (check.status == DirectOwnerStatus::Valid) return;
        const auto token = check.blame_token ? check.blame_token : fallback_token;
        const auto* image = check.blame_token ? check.blame_image : fallback_image;
        if (check.status == DirectOwnerStatus::Unavailable)
            throw ir::Error{5, token, 0, "unavailable imported static owner", image};
        if (check.status == DirectOwnerStatus::Circular)
            throw ir::Error{3, token, 0, "circular imported static base", image};
        throw ir::Error{5, token, 0, "unsupported imported static owner", image};
    } catch (const ParseError& error) {
        throw ir::Error{error.status, fallback_token, 0, error.reason, fallback_image};
    }
}

ClosedField close_static_field(const Module& module, uint32_t token,
                               const std::vector<Type>& method_arguments,
                               const std::vector<Type>& declaring_arguments,
                               uint32_t caller, ManagedCalls* dependencies) {
    return close_field(module, token, method_arguments, declaring_arguments, caller, true, dependencies);
}

namespace {

bool value_definition(const Module& module, uint32_t owner) {
    const auto base = module.classes.at(owner).base;
    return (base >> 24) == 1 &&
        bcl::net10::is_runtime_ref(module.tables, base & rid_mask, module.image.bytes, "System", "ValueType");
}

void validate_owner_arguments(const Module& module, uint32_t owner, const std::vector<TypeNode>& arguments,
                              ManagedCalls* dependencies) {
    const auto& t = module.tables;
    const auto* imports = ImportedClosure::lookup(module);
    // A projected owner's scalar arguments can still close an interface
    // defined in a third image. Keep its declaration's own resolver.
    const auto definition = module.classes.find(owner);
    const bool pair = imports && arguments.size() == 2 && definition != module.classes.end() &&
        definition->second.extends_object && !definition->second.sealed && !definition->second.is_interface &&
        std::all_of(arguments.begin(), arguments.end(), [](const TypeNode& node) {
            return node.kind == ElementType::I4 || node.kind == ElementType::String;
        });
    if (pair || derived_projection(module, owner, arguments).token) {
        if (!imports) throw ParseError{5, 0, "unresolved derived field owner"};
        metadata::generic_detail::PendingCall pending{};
        pending.head.kind = ElementType::Class;
        pending.head.type_token = owner;
        pending.call.declaring_arguments = arguments;
        metadata::generic_detail::validate_reference(module.pe, t, pending, *imports);
        return;
    }
    try {
        validate_local_type(module, owner, arguments);
    } catch (const ParseError& error) {
        // A generic struct's InterfaceImpl can refer to another registered
        // image. Revalidate the same owner and exact closed arguments.
        const auto refs = t.count(1);
        if (!dependencies || error.status != 5 || !refs ||
            error.offset < t.offset(1, 1, 0) || error.offset > t.offset(1, refs, 0) ||
            !value_definition(module, owner))
            throw;
        TypeNode head{};
        head.kind = ElementType::ValueType;
        head.type_token = owner;
        member_query::validate_linked_owner(module, *dependencies, head, arguments);
    }
}

}  // namespace

Type closed_value_receiver(const Module& module, const ClosedField& field) {
    if ((field.declaring_arguments.size() != 1 && field.declaring_arguments.size() != 2) ||
        !value_definition(module, field.field.owner)) return {};
    TypeNode node{};
    node.kind = ElementType::GenericInst;
    auto& head = node.children.emplace_back();
    head.kind = ElementType::ValueType;
    head.type_token = field.field.owner;
    for (const auto arg : field.declaring_arguments)
        node.children.push_back(generic_argument_node(module, arg));
    return generic_argument_type(module, node);
}

void validate_value_owner(const Module& module, Type value, ManagedCalls* dependencies) {
    const auto node = generic_argument_node(module, value);
    if (node.kind != ElementType::GenericInst || (node.children.size() != 2 && node.children.size() != 3) ||
        node.children.front().kind != ElementType::ValueType)
        throw ParseError{3, 0, "invalid closed value type"};
    std::vector<TypeNode> args(node.children.begin() + 1, node.children.end());
    validate_owner_arguments(module, node.children.front().type_token, args, dependencies);
}

ClosedField close_instance_field(const Module& module, uint32_t token,
                                 const std::vector<Type>& method_arguments,
                                 const std::vector<Type>& declaring_arguments,
                                 uint32_t caller) {
    return close_instance_field(module, token, method_arguments, declaring_arguments, caller, nullptr);
}

ClosedField close_instance_field(const Module& module, uint32_t token,
                                 const std::vector<Type>& method_arguments,
                                 const std::vector<Type>& declaring_arguments,
                                 uint32_t caller, ManagedCalls* dependencies) {
    return close_field(module, token, method_arguments, declaring_arguments, caller, false, dependencies);
}

namespace {

ClosedField close_field(const Module& module, uint32_t token,
                        const std::vector<Type>& method_arguments,
                        const std::vector<Type>& declaring_arguments,
                        uint32_t caller, bool is_static, ManagedCalls* dependencies) {
    if ((caller & ~rid_mask) != method_def) {
        throw ParseError{3, 0, "expected generic field caller MethodDef"};
    }
    const auto from = owner_of(module, caller);
    const auto* nested = is_static ? nullptr : ImportedNested::lookup(module, from, declaring_arguments);
    const auto caller_types = [&] {
        return nested ? std::vector<TypeNode>{nested->actual} : nodes(module, declaring_arguments);
    };
    uint32_t owner = 0;
    std::vector<TypeNode> arguments;
    const auto& t = module.tables;
    const auto table = token >> 24;
    const auto row = token & rid_mask;
    if (table == 10) {
        // prepare resolves the MemberRef parent in both caller scopes. It
        // deliberately leaves member matching to the appropriate binder.
        auto pending = metadata::generic_detail::prepare(module.pe, t, token,
            caller_types(), nodes(module, method_arguments), is_static && dependencies);
        owner = pending.call.declaring_type;
        if (nested) {
            // Only H<!0> can inherit the foreign argument's scope. A literal
            // tree with the same RID would belong to this image instead.
            const auto parent = t.get(10, row, 0);
            uint32_t definition = 0;
            Shape shape(module, t.blob(t.get(27, parent >> 3, 0)));
            if (owner != from || !shape.take({0x15, 0x12}) || !shape.type_def(definition) ||
                definition != owner || !shape.end({1, 0x13, 0}))
                throw ParseError{3, pending.head.file_offset, "wrong external argument field owner"};
        }
        if ((owner & ~rid_mask) != type_def) {
            if (is_static && dependencies && (owner >> 24) == 1)
                return imported_static(module, row, owner, pending.head, pending.call.declaring_arguments,
                                       *dependencies);
            throw ParseError{5, pending.head.file_offset, "external generic field"};
        }
        check_owner_kind(module, owner, pending.head);
        arguments = std::move(pending.call.declaring_arguments);
    } else if (table == 4) {
        owner = owner_of(module, token);
        if (owner != from) {
            throw ParseError{5, t.offset(4, row, 0), "unbound generic FieldDef"};
        }
        arguments = caller_types();
    } else {
        throw ParseError{3, 0, "expected FieldDef or constructed MemberRef"};
    }
    const auto sig = t.blob(t.get(table, row, 2));
    if (!module.classes.at(owner).generic || arguments.empty()) {
        throw ParseError{5, sig.offset, "expected closed generic field owner"};
    }
    if (nested) nested->validate();
    else validate_owner_arguments(module, owner, arguments, dependencies);
    if (sig.size < 2 || module.image.bytes[sig.offset] != 6) {
        throw ParseError{3, sig.offset, "invalid generic field signature"};
    }
    const auto shape = metadata::decode_type_spec(module.image.bytes.data() + sig.offset + 1,
        sig.size - 1, sig.offset + 1, {t.count(2), t.count(1), static_cast<uint32_t>(arguments.size()), 0});
    const auto definition = table == 4 ? token : lookup(module, owner & rid_mask, module, row);
    const auto flags = t.get(4, definition & rid_mask, 0);
    if (bool(flags & 0x10u) != is_static || (flags & 0x7140u)) {
        throw ParseError{5, sig.offset, "expected ordinary generic field with matching storage"};
    }
    Access access(module, from);
    // The ordinary visibility walk sees a TypeSpec boundary here. Use
    // the projected chain only for a family instance access. The verifier
    // additionally checks the type of the actual receiver on the stack.
    const auto family_access = [&] {
        const auto visibility = flags & 7u;
        if (is_static || (visibility != 2 && visibility != 4)) return false;
        const auto source = derived_type(module, from, declaring_arguments);
        if (!source.token) return false;
        const auto target = derived_projection(module, owner, arguments);
        return target.token && module.assignable(target, source);
    };
    if (!access.visible(owner) || (!access.field(owner, flags & 7u) && !family_access())) {
        throw ParseError{5, sig.offset, "inaccessible generic field"};
    }
    ClosedField result{definition, {{}, owner, is_static, (flags & 0x20u) != 0}, {}};
    for (const auto& node : arguments) {
        const auto type = nested ? nested->argument : generic_argument_type(module, node);
        if ((type.token >> 24) == 2 && !access.visible(type.token)) {
            throw ParseError{5, node.file_offset, "inaccessible generic field argument"};
        }
        result.declaring_arguments.push_back(type);
    }
    // Keep the exact storage tag for managed references. Only the evaluation
    // stack shares I8 and U8, and native integers have distinct element tags.
    const auto& resolved = shape.kind == ElementType::Var ? arguments.at(shape.variable) : shape;
    const auto element = resolved.kind;
    switch (element) {
    case ElementType::GenericInst:
        if (nested && shape.kind == ElementType::Var) {
            result.field.type = nested->argument;
            break;
        }
        if (is_static && !resolved.children.empty() && resolved.children.front().kind == ElementType::ValueType) {
            const auto& head = resolved.children.front();
            if ((head.type_token & ~rid_mask) != type_def || !access.visible(head.type_token))
                throw ParseError{5, head.file_offset, "inaccessible static value type"};
            const auto actual = metadata::generic_detail::substitute_declaring(arguments, {resolved}, nullptr);
            const auto value = generic_argument_type(module, actual.front());
            if (!closed_static_receiver(value))
                throw ParseError{5, head.file_offset, "unsupported static value type"};
            validate_value_owner(module, value, dependencies);
            result.field.type = value;
            break;
        }
        if (is_static) {
            result.field.type = constructed_field(module, resolved, arguments, access, false);
            break;
        }
        // A List<!0> field is a barriered list identity, never an object
        // with the holder's layout. Check the open slot before substitution.
        if (shape.kind == ElementType::GenericInst && shape.children.size() == 2 &&
            shape.children.front().kind == ElementType::Class &&
            list_type_ref(module, shape.children.front().type_token, false) &&
            shape.children.back().kind == ElementType::Var && !shape.children.back().variable &&
            arguments.size() == 1 && arguments.front().kind == ElementType::I4 &&
            module.classes.at(owner).sealed && !module.classes.at(owner).value_type) {
            result.field.type = {Kind::IntList};
            break;
        }
        result.field.type = constructed_field(module, resolved, arguments, access, false);
        break;
    case ElementType::ValueType: {
        // A static slot has its own image storage. A non-static embedded
        // value still requires a concrete declaration on a value-type owner.
        const auto child = resolved.type_token;
        if (is_static && shape.kind == ElementType::ValueType && child >> 24 == 1 && dependencies) {
            const auto value = imported_static_value::identify(module, child, *dependencies);
            if (imported_static_value::storage_type(module, *value.source, value.definition, *dependencies) != child)
                throw ParseError{3, resolved.file_offset, "invalid closed static value type"};
            result.field.type = {Kind::Struct, child};
            break;
        }
        if ((!is_static && (shape.kind != ElementType::ValueType || !value_definition(module, owner))) ||
            (child & ~rid_mask) != type_def || !access.visible(child) || module.classes.at(child).generic ||
            module.type(child) != Type{Kind::Struct, child})
            throw ParseError{5, resolved.file_offset, "unsupported nested value in closed field"};
        result.field.type = {Kind::Struct, child};
        break;
    }
    case ElementType::String: result.field.type = {Kind::String}; break;
    case ElementType::Class: {
        if (nested && shape.kind == ElementType::Var) {
            result.field.type = nested->argument;
            break;
        }
        // Keep the local TypeDef: two classes with the same layout are not interchangeable.
        const auto class_token = resolved.type_token;
        if (!is_static && imported_reference_argument(module, class_token)) {
            result.field.type = {Kind::Object, class_token};
            break;
        }
        if ((class_token & ~rid_mask) != type_def || !access.visible(class_token)) {
            throw ParseError{5, resolved.file_offset, "inaccessible closed reference"};
        }
        const auto type = module.type(class_token);
        if (type.kind != Kind::Delegate &&
            (type.kind != Kind::Object || (result.field.is_static && module.classes.at(class_token).is_interface))) {
            throw ParseError{5, resolved.file_offset, "unsupported closed class"};
        }
        result.field.type = type;
        break;
    }
    case ElementType::SzArray: {
        if (resolved.children.size() != 1)
            throw ParseError{3, resolved.file_offset, "invalid closed array shape"};
        // Use the same exact element identity for instance and static slots.
        // A bare !n bound to an array is already closed by its declaring owner.
        const auto& slot = resolved.children.front();
        const auto& item = slot.kind == ElementType::Var ? arguments.at(slot.variable) : slot;
        if (item.kind == ElementType::GenericInst) {
            const auto vector = constructed_field(module, item, arguments, access, true);
            if (!is_static || closed_vector(vector)) result.field.type = vector;
        } else if (item.kind == ElementType::Object) result.field.type = {Kind::ObjectArray};
        else if (item.kind == ElementType::String) result.field.type = {Kind::StringArray};
        else if (item.kind == ElementType::I4) result.field.type = {Kind::Array};
        else if (item.kind == ElementType::Class && (item.type_token & ~rid_mask) == type_def &&
                 access.visible(item.type_token) && local_reference_argument(module.classes.at(item.type_token))) {
            result.field.type = local_reference_vector(module.classes, item.type_token);
        }
        if (result.field.type == Type{}) {
            throw ParseError{5, item.file_offset, is_static ? "unsupported closed array element" :
                                                           "unsupported instance array"};
        }
        break;
    }
    case ElementType::Object:
        // The closed owner identifies the static slot. Object uses the
        // same image heap as an ordinary object field across entry plans.
        result.field.type = {Kind::Object};
        break;
    default:
        result.field.type = scalar_field_type(element);
        if (result.field.type == Type{})
            throw ParseError{5, shape.file_offset, "unsupported closed field type"};
        break;
    }
    result.field.storage_element = static_cast<uint8_t>(element);
    return result;
}

}  // namespace

}  // namespace novaclr::vm::typed
