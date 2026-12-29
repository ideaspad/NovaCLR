#include "vm/typed/generic_virtual.h"
#include "vm/typed/dispatch.h"

#include "metadata/generic_constraints.h"
#include "metadata/linked_generic.h"
#include "metadata/method_identity.h"
#include "metadata/type_spec.h"
#include "vm/typed/bind_extension.h"
#include "vm/typed/generic.h"
#include "vm/typed/instance_imports.h"
#include "vm/typed/indirect.h"
#include "vm/typed/plan.h"
#include "vm/typed/remote_static.h"
#include "vm/managed_calls.h"

#include <algorithm>
#include <cstring>
#include <optional>
#include <set>
#include <string_view>
#include <utility>
#include <vector>

namespace novaclr::vm::typed {
namespace {

constexpr uint32_t type_def = 0x02000000;
constexpr uint32_t method_def = 0x06000000;
constexpr uint32_t rid_mask = 0x00ffffff;
constexpr uint16_t access_mask = 0x0007;
constexpr uint16_t family_access = 0x0004;
constexpr uint16_t public_access = 0x0006;
constexpr uint16_t static_method = 0x0010;
constexpr uint16_t final_method = 0x0020;
constexpr uint16_t virtual_method = 0x0040;
constexpr uint16_t new_slot = 0x0100;
constexpr uint16_t abstract_method = 0x0400;
constexpr uint16_t static_slot_options = 0x0080 | 0x0800; // HideBySig, SpecialName

const Method& definition(const Module& module, uint32_t token) {
    const uint32_t rid = token & rid_mask;
    if ((token & ~rid_mask) != method_def || rid == 0 || rid > module.image.methods.size()) {
        throw metadata::ParseError{3, module.tables.count_offset(6), "dispatch: invalid MethodDef"};
    }
    return module.image.methods[rid - 1];
}

// Compare the original blobs: the scalar ABI spelling alone loses type
// identities, calling convention, custom modifiers and return information.
bool same_signature(const Image& image, const Method& a, const Method& b, const Image* origin = nullptr) {
    const auto& other = origin ? *origin : image;
    return a.signature_size == b.signature_size &&
           std::memcmp(image.bytes.data() + a.signature_offset,
                       other.bytes.data() + b.signature_offset, a.signature_size) == 0;
}

bool matches_closed(const metadata::TypeNode& body, const metadata::TypeNode& slot,
                    const metadata::TypeNode& face);

// Preserve the MemberRef's exact declaring arguments when selecting receivers
// and substituting VAR in the implementation signature.
struct ClosedSlot {
    metadata::ClosedMethodSpec binding;
    metadata::MethodSignatureReader reader;
    metadata::TypeNode face;
    metadata::MethodSignatureTree declaration;

    ClosedSlot(const Module& module, uint32_t member)
        : binding(metadata::close_method_spec(module.pe, module.tables, member)),
          reader(module.pe, module.tables) {
        const auto parent = module.tables.get(10, member & rid_mask, 0);
        if ((parent & 7u) != 4 || !module.classes.at(binding.declaring_type).is_interface) {
            throw metadata::ParseError{5, binding.origin.signature.offset, "dispatch: expected closed interface slot"};
        }
        face = metadata::read_type_spec(module.pe, module.tables, 0x1b000000u | (parent >> 3)).type;
        declaration = reader.read(binding.method_token);
    }

    // A MethodSpec or scoped MemberRef has already substituted the caller's !n
    // and !!n in its owner. Re-reading the open TypeSpec would lose that scope.
    ClosedSlot(const Module& module, const metadata::ClosedMethodSpec& slot)
        : binding(slot), reader(module.pe, module.tables), declaration(reader.read(slot.method_token)) {
        const auto tag = slot.origin.token >> 24;
        if ((tag != 43 && tag != 10) || !module.classes.at(slot.declaring_type).is_interface ||
            slot.declaring_arguments.empty() || slot.arguments.size() != declaration.generic_arity ||
            (tag == 10 && !slot.arguments.empty()) ||
            slot.declaring_arguments.size() != reader.type_arity(slot.declaring_type))
            throw metadata::ParseError{3, slot.origin.signature.offset, "dispatch: invalid closed generic slot"};
        face.kind = metadata::ElementType::GenericInst;
        auto& head = face.children.emplace_back();
        head.kind = metadata::ElementType::Class;
        head.type_token = slot.declaring_type;
        face.children.insert(face.children.end(), slot.declaring_arguments.begin(), slot.declaring_arguments.end());
    }
};

const Method* matching_method(const Module& module, uint32_t type, const Method& declaration,
                              const ClosedSlot* closed = nullptr, const Image* origin = nullptr) {
    const auto& tables = module.tables;
    const uint32_t rid = type & rid_mask;
    const uint32_t end = rid == tables.count(2) ? tables.count(6) + 1 : tables.get(2, rid + 1, 5);
    const Method* match = nullptr;
    for (uint32_t row = tables.get(2, rid, 5); row < end; ++row) {
        const Method& method = definition(module, method_def | row);
        if (method.name != declaration.name) continue;
        if (closed) {
            const auto candidate = closed->reader.read(method.token);
            if (candidate.generic_arity != closed->declaration.generic_arity ||
                !matches_closed(candidate.signature, closed->declaration.signature, closed->face)) continue;
        } else if (!same_signature(module.image, method, declaration, origin)) {
            continue;
        }
        if (match) {
            throw metadata::ParseError{3, tables.offset(6, row, 3), "dispatch: duplicate method"};
        }
        match = &method;
    }
    return match;
}

struct Slot {
    const Method* nearest = nullptr; // Most recent same-signature virtual, including hidden slots.
    const Method* target = nullptr;  // Implementation of the requested slot.
    const Method* narrowed = nullptr; // Active covariant chain behind an interface binding.
    const Method* implicit = nullptr; // Nearest public candidate for an interface binding.
};

void check_virtual(const Module& module, const Method& method, bool interface_override = false,
                   bool generic_method = false) {
    const size_t offset = module.tables.offset(6, method.token & rid_mask, 2);
    const auto flags = method.flags;
    if (!(flags & virtual_method) || (flags & static_method)) {
        throw metadata::ParseError{3, offset, "dispatch: expected instance virtual"};
    }
    if (flags & abstract_method) {
        // An explicit reabstraction in a derived interface is final and abstract.
        if ((!interface_override && (flags & final_method)) || method.rva || method.il_size ||
            !module.classes.at(module.owners.at(method.token)).abstract) {
            throw metadata::ParseError{3, offset, "dispatch: invalid abstract method"};
        }
    } else if (!method.il_size) {
        throw metadata::ParseError{5, offset, "dispatch: missing virtual body"};
    }
    if (method.calling_convention != (generic_method ? 0x30 : 0x20) || (method.impl_flags & 0x27u) || (flags & 0x2000u)) {
        throw metadata::ParseError{5, offset, "dispatch: unsupported virtual method"};
    }
}

void apply_method(const Module& module, const Method& method, const Method& declaration, Slot& slot,
                  bool track_hidden = false) {
    const size_t offset = module.tables.offset(6, method.token & rid_mask, 2);
    const uint16_t flags = method.flags;
    if (!(flags & virtual_method)) {
        if (flags & (abstract_method | final_method | new_slot)) {
            throw metadata::ParseError{3, offset, "dispatch: invalid nonvirtual flags"};
        }
        return;
    }
    check_virtual(module, method, false, declaration.calling_convention == 0x30);
    const auto access = flags & access_mask;
    // A hidden class slot can coexist with a public class or interface
    // slot. Validate its overrides without exposing it for direct calls
    // or replacing the original public target.
    const bool separate = track_hidden && access >= 2 && access < public_access;
    if (!(flags & new_slot)) {
        if (!slot.nearest) {
            throw metadata::ParseError{5, offset, "dispatch: no local virtual slot"};
        }
        if (slot.nearest->flags & final_method) {
            throw metadata::ParseError{3, offset, "dispatch: override of final method"};
        }
        if (access != public_access && (!separate || (slot.nearest->flags & access_mask) != access)) {
            throw metadata::ParseError{3, offset, "dispatch: reduced override visibility"};
        }
        if (slot.target == slot.nearest) {
            slot.target = &method;
        }
    } else if (access != public_access && !separate) {
        throw metadata::ParseError{5, offset, "dispatch: non-public virtual slot"};
    }
    // RIDs repeat between images. Identity of the immutable definition also
    // distinguishes a same-RID newslot from the original declaration.
    if (&method == &declaration) {
        slot.target = &method;
    }
    slot.nearest = &method;
    if (access == public_access) slot.implicit = &method;
}

bool implements(const Module& module, uint32_t type, uint32_t face) {
    if (module.classes.at(face).is_interface) {
        const auto& contracts = module.classes.at(type).interfaces;
        return type == face || std::binary_search(contracts.begin(), contracts.end(), face);
    }
    return module.assignable({Kind::Object, face}, {Kind::Object, type});
}

void check_interface(const Module& module, const Method& declaration, bool constructed = false,
                     bool generic_method = false) {
    const auto& owner = module.classes.at(module.owners.at(declaration.token));
    if (!owner.is_interface || owner.generic != constructed || (declaration.flags & (static_method | final_method)) ||
        !(declaration.flags & new_slot) || (declaration.flags & access_mask) != public_access) {
        throw metadata::ParseError{5, declaration.signature_offset, "dispatch: unsupported interface slot"};
    }
    check_virtual(module, declaration, false, generic_method);
}

// A MethodImpl maps a declaration token, not a name. In particular one
// class may have two explicit bodies and a public method of identical shape.
using Implementations = std::map<std::pair<uint32_t, uint32_t>, const Method*>;

// Substitute a slot VAR exactly once. The replacement may itself be
// a VAR, but that index belongs to the child interface, not to the slot.
// MVARs continue to denote the method's own parameters throughout.
bool matches_projection(const metadata::TypeNode& body, const metadata::TypeNode& slot,
                        const metadata::TypeNode* projection) {
    if (projection && slot.kind == metadata::ElementType::Var) {
        if (projection->children.empty() || slot.variable >= projection->children.size() - 1) return false;
        return matches_projection(body, projection->children[1 + slot.variable], nullptr);
    }
    if (body.kind != slot.kind || body.type_token != slot.type_token ||
        body.variable != slot.variable || body.rank != slot.rank || body.sizes != slot.sizes ||
        body.lower_bounds != slot.lower_bounds || body.calling_convention != slot.calling_convention ||
        body.required_parameter_count != slot.required_parameter_count ||
        body.children.size() != slot.children.size()) {
        return false;
    }
    for (size_t i = 0; i < slot.children.size(); ++i) {
        if (!matches_projection(body.children[i], slot.children[i], projection)) return false;
    }
    return true;
}

bool matches_closed(const metadata::TypeNode& body, const metadata::TypeNode& slot,
                    const metadata::TypeNode& face) {
    return matches_projection(body, slot, &face);
}

void static_slot_flags(const Module& module, const Method& declaration, bool constructed) {
    const auto& contract = module.classes.at(module.owners.at(declaration.token));
    constexpr auto required = static_method | virtual_method;
    const auto access = declaration.flags & access_mask;
    const bool abstract = (declaration.flags & abstract_method) != 0;
    if (!contract.is_interface || contract.generic != constructed || !contract.abstract ||
        (access != public_access && access != family_access) ||
        (declaration.flags & ~(static_slot_options | abstract_method | access_mask)) != required ||
        (declaration.calling_convention != 0 && declaration.calling_convention != 0x10) || declaration.impl_flags ||
        (abstract ? (declaration.rva || declaration.il_size)
                  : (!declaration.rva || !declaration.il_size))) {
        throw metadata::ParseError{5, declaration.signature_offset, "dispatch: unsupported static interface slot"};
    }
}

bool static_body(const Method& body) {
    const auto access = body.flags & access_mask;
    return (body.flags & ~(static_slot_options | access_mask)) == static_method &&
           (access == 1 || access == public_access) && body.il_size &&
           (body.calling_convention == 0 || body.calling_convention == 0x10) &&
           !(body.impl_flags & ~0x148u);
}

// Each receiver InterfaceImpl names a closed TypeSpec or a non-generic
// TypeDef. Keep distinct instantiations separate even when they forward to
// the same closed parent and have the same MethodImpl body token.
struct DefaultFace {
    uint32_t token;
    metadata::TypeNode type;
};
using DefaultFaces = std::multimap<uint32_t, DefaultFace>; // TypeDef RID -> closed nodes
using ForwardedFaces = std::map<std::pair<uint32_t, uint32_t>, uint32_t>; // child, coded parent -> parent

bool same_arguments(const metadata::TypeNode& face, const metadata::ClosedMethodSpec& requested) {
    if (face.children.size() != requested.declaring_arguments.size() + 1) return false;
    for (size_t i = 0; i < requested.declaring_arguments.size(); ++i) {
        if (!matches_projection(face.children[i + 1], requested.declaring_arguments[i], nullptr)) return false;
    }
    return true;
}

// A non-generic interface declaration is a MethodDef, with no owner
// instantiation. Its own method may still have a MethodSpec.
struct DefaultRequest {
    uint32_t method_token;
    uint32_t declaring_type;
    size_t offset;
    const metadata::ClosedMethodSpec* closed;
    bool instance = false;
    const std::vector<metadata::TypeNode>* receiver_arguments = nullptr;

    const std::vector<metadata::TypeNode>& arguments() const {
        static const std::vector<metadata::TypeNode> empty;
        return closed ? closed->arguments : empty;
    }
};

// Graph ids span all images, while TypeDef and TypeSpec references in an
// InterfaceImpl or MethodImpl row are scoped to the row's own metadata.
struct DefaultImages {
    const metadata::generic_detail::LinkedModules& links;
    std::map<const Module*, DefaultFaces> faces;

    const Module& resolve(const Module& source, uint32_t& type, size_t at) const {
        if ((type >> 24) == 2) return source;
        const auto definition = links.resolve(source.pe, source.tables, type, at);
        for (const auto& entry : faces) {
            if (&entry.first->tables == &definition.tables) {
                type = type_def | definition.rid;
                return *entry.first;
            }
        }
        throw metadata::ParseError{3, at, "dispatch: missing imported parent instance"};
    }

    void validate(const Module& source, uint32_t method, const std::vector<metadata::TypeNode>& declaring,
                  const std::vector<metadata::TypeNode>& arguments) const {
        metadata::generic_detail::PendingCall pending{};
        pending.call.method_token = method;
        pending.call.declaring_arguments = declaring;
        pending.call.arguments = arguments;
        metadata::generic_detail::validate_target(source.pe, source.tables, pending, &links);
    }
};

using DefaultBodies = std::map<uint32_t, const Method*>;

// Process each closed child before its parents. Return the selected body
// and the receiver's exact InterfaceImpl token for its declaring context.
struct DefaultSelection {
    uint32_t method;
    uint32_t owner;
};

DefaultSelection most_specific_default(const Module& module, const DefaultRequest& requested,
                                     uint32_t root, const ForwardedFaces& edges,
                                     const DefaultBodies& candidates) {
    struct Node {
        size_t children = 0;
        bool hidden = false;
    };
    std::map<uint32_t, Node> nodes;
    for (const auto& [edge, parent] : edges) {
        nodes.try_emplace(edge.first);
        ++nodes[parent].children;
    }
    std::vector<uint32_t> ready;
    for (const auto& [face, node] : nodes) {
        if (!node.children) ready.push_back(face);
    }
    const auto at = requested.offset;
    DefaultSelection selected{};
    bool ambiguous = false;
    for (size_t i = 0; i < ready.size(); ++i) {
        const auto child = ready[i];
        const auto match = candidates.find(child);
        const bool hidden = nodes.at(child).hidden;
        if (!hidden && match != candidates.end()) {
            ambiguous |= selected.method != 0;
            selected = {match->second->token, child};
        }
        // An intermediate interface can hide an ancestor even when the
        // intermediate itself declares no MethodImpl for this slot.
        auto edge = edges.lower_bound({child, 0});
        for (; edge != edges.end() && edge->first.first == child; ++edge) {
            auto& parent = nodes.at(edge->second);
            parent.hidden |= hidden || match != candidates.end();
            if (!--parent.children) ready.push_back(edge->second);
        }
    }
    if (ready.size() != nodes.size()) throw metadata::ParseError{3, at, "dispatch: cyclic inheritance"};
    // A cycle is malformed even if two unrelated branches already conflict.
    // Only a validated graph may defer an ambiguity until the call executes.
    if (ambiguous) return {ambiguous_target, 0};
    if (selected.method) {
        if (requested.instance && (candidates.at(selected.owner)->flags & abstract_method))
            return {missing_target, 0};
        return selected;
    }
    if (definition(module, requested.method_token).flags & abstract_method) {
        if (requested.instance) throw metadata::ParseError{3, at, "dispatch: missing interface implementation"};
        throw metadata::ParseError{5, at, "dispatch: missing local static MethodImpl"};
    }
    return {requested.method_token, root};
}

// MethodImpl points at an open MemberRef. The caller's MethodSpec supplies
// arguments only after the exact declaration and closed owner have matched.
uint32_t open_default_slot(const Module& module, uint32_t member, uint32_t face, uint32_t arity,
                           bool instance, const Module* target = nullptr) {
    const auto& owner = target ? *target : module;
    const auto slot = metadata::resolve_method_identity(module.pe, module.tables, 0x0a000000u | member,
                                                        owner.pe, owner.tables, nullptr, {arity, 0});
    if (slot.declaring_type != face || slot.referenced_type != face)
        throw metadata::ParseError{3, module.tables.offset(10, member, 0), "dispatch: wrong static slot owner"};
    const auto& definition_slot = definition(owner, slot.method_token);
    if (instance) check_interface(owner, definition_slot, true, definition_slot.calling_convention == 0x30);
    else static_slot_flags(owner, definition_slot, true);
    return slot.method_token;
}

struct DefaultMapping {
    const Method* method;
    uint32_t parent; // TypeDefOrRef coded index from the child's InterfaceImpl
};

DefaultMapping default_mapping(const Module& module, const metadata::MethodSignatureReader& reader,
                               uint32_t child, uint32_t declaration, const Method& body, size_t at, bool instance,
                               const DefaultImages* images) {
    const auto& tables = module.tables;
    if (!(declaration & 1u)) {
        const auto& slot = definition(module, method_def | (declaration >> 1));
        if (instance) check_interface(module, slot, false, slot.calling_convention == 0x30);
        else static_slot_flags(module, slot, false);
        if (!same_signature(module.image, slot, body))
            throw metadata::ParseError{3, at, instance ? "dispatch: invalid default signature"
                                                       : "dispatch: invalid static default signature"};
        return {&slot, (module.owners.at(slot.token) & rid_mask) << 2};
    }
    const auto member = declaration >> 1;
    const auto parent = tables.get(10, member, 0);
    if ((parent & 7u) != 4) throw metadata::ParseError{3, at, "dispatch: undeclared static default parent"};
    const auto arity = reader.type_arity(type_def | child);
    const auto spec = metadata::read_type_spec(module.pe, tables, 0x1b000000u | (parent >> 3), {arity, 0});
    if (spec.type.kind != metadata::ElementType::GenericInst ||
        spec.type.children.front().kind != metadata::ElementType::Class) {
        throw metadata::ParseError{3, at, "dispatch: invalid static default parent"};
    }
    auto face = spec.type.children.front().type_token;
    const auto& owner = images ? images->resolve(module, face, at) : module;
    const auto token = open_default_slot(module, member, face, arity, instance, &owner);
    const auto slot = &owner == &module ? reader.read(token)
        : metadata::MethodSignatureReader(owner.pe, owner.tables).read(token);
    // Simple slots carry only scalar tags and generic variables. Do not
    // compare module-local tokens from two different open signatures.
    if (&owner != &module && std::any_of(slot.signature.children.begin(), slot.signature.children.end(),
            [](const auto& node) { return node.type_token || !node.children.empty(); }))
        throw metadata::ParseError{5, at, "dispatch: unsupported imported default signature"};
    const auto impl = reader.read(body.token);
    if (slot.generic_arity != impl.generic_arity ||
        !matches_closed(impl.signature, slot.signature, spec.type)) {
        throw metadata::ParseError{3, at, instance ? "dispatch: invalid closed interface signature"
                                                  : "dispatch: invalid static default signature"};
    }
    return {&definition(owner, token), ((parent >> 3) << 2) | 2u};
}

bool explicit_slot_flags(const Method& body, bool interface_override);

void collect_default_bodies(const Module& module, const DefaultRequest& requested, const Method& target,
                            uint32_t root, const DefaultFaces& instances, const ForwardedFaces& edges,
                            const Implementations& ordinary, const metadata::MethodSignatureReader& reader,
                            const DefaultImages* images, DefaultBodies& candidates) {
    const auto& tables = module.tables;
    // Non-generic interfaces name their exact closed declaration directly.
    // Their MethodImpl rows were validated by the same path as the struct.
    for (const auto& [key, body] : ordinary) {
        if (key.second != requested.method_token) continue;
        if (requested.instance && (!module.classes.at(key.first).is_interface ||
                                   !instances.count(key.first & rid_mask))) continue;
        if (!requested.arguments().empty() && root == requested.declaring_type) {
            metadata::validate_generic_method_constraints(module.pe, tables, body->token, {}, requested.arguments());
        }
        candidates.emplace(key.first, body);
    }
    for (uint32_t row = 1; row <= tables.count(25); ++row) {
        const auto child = tables.get(25, row, 0);
        const auto range = instances.equal_range(child);
        if (range.first == range.second || (range.first->second.token >> 24) != 0x1b) continue;
        const auto at = tables.offset(25, row, 1);
        const auto body_id = tables.get(25, row, 1);
        const auto declaration = tables.get(25, row, 2);
        if (body_id & 1u) {
            throw metadata::ParseError{5, at, "dispatch: unsupported static default mapping"};
        }
        const auto& body = definition(module, method_def | (body_id >> 1));
        // A generic child can implement both static and instance defaults.
        // Discriminate by the declaration, then check the body's own flags.
        if (declaration & 1u) {
            const auto signature = tables.blob(tables.get(10, declaration >> 1, 2));
            if (!signature.size) throw metadata::ParseError{3, at, "dispatch: missing default signature"};
            const bool instance = (module.image.bytes[signature.offset] & 0x20u) != 0;
            if (instance != requested.instance) continue;
        } else {
            // A constructed child can refine an ordinary interface slot.
            // Its MethodImpl names the exact local MethodDef of that slot.
            const auto& slot = definition(module, method_def | (declaration >> 1));
            if (requested.instance ? &slot != &target : !(slot.flags & static_method)) continue;
        }
        if (requested.instance) {
            if ((declaration & 1u) && tables.string(tables.get(10, declaration >> 1, 1)) != target.name) continue;
            check_virtual(module, body, true, body.calling_convention == 0x30);
            if (module.owners.at(body.token) != (type_def | child) || !explicit_slot_flags(body, true))
                throw metadata::ParseError{3, at, "dispatch: invalid closed interface body"};
        } else if (module.owners.at(body.token) != (type_def | child) ||
                   !static_body(body) || (body.flags & access_mask) != 1) {
            throw metadata::ParseError{3, at, "dispatch: invalid static default body"};
        }
        const auto mapping = default_mapping(module, reader, child, declaration, body, at, requested.instance, images);
        for (auto it = range.first; it != range.second; ++it) {
            const auto& instance = it->second;
            const auto edge = edges.find({instance.token, mapping.parent});
            if (edge == edges.end()) throw metadata::ParseError{3, at, "dispatch: undeclared static default parent"};
            if (mapping.method != &target || edge->second != root) continue;
            const auto& args = instance.type.children;
            const std::vector<metadata::TypeNode> types(args.begin() + 1, args.end());
            if (images) images->validate(module, body.token, types, requested.arguments());
            else metadata::validate_generic_method_constraints(module.pe, tables, body.token, types,
                                                               requested.arguments());
            if (!candidates.emplace(instance.token, &body).second) {
                throw metadata::ParseError{3, at, "dispatch: duplicate static default mapping"};
            }
        }
    }
}

// Closing a MethodSpec already validates the ancestry of its arguments.
// A concrete constrained. TypeDef can instead name a different struct.
// In that case check its local constructed interfaces, including pure
// forwarders with no MethodImpl and hence no body to validate later.
void check_static_receiver(const Module& module, Type receiver, const Function& caller) {
    const auto contains = [&](const std::vector<Type>& arguments) {
        return std::find(arguments.begin(), arguments.end(), receiver) != arguments.end();
    };
    if (contains(caller.method_arguments) || contains(caller.declaring_arguments)) return;

    const auto& tables = module.tables;
    for (uint32_t row = 1; row <= tables.count(9); ++row) {
        if (tables.get(9, row, 0) != (receiver.token & rid_mask)) continue;
        const auto coded = tables.get(9, row, 1);
        if ((coded & 3u) != 2) continue;
        const auto spec = metadata::read_type_spec(module.pe, tables, 0x1b000000u | (coded >> 2));
        if (spec.type.kind != metadata::ElementType::GenericInst) continue;
        const auto& args = spec.type.children;
        const auto owner = args.front().type_token;
        if ((owner & ~rid_mask) != type_def) continue;
        const std::vector<metadata::TypeNode> types(args.begin() + 1, args.end());
        metadata::validate_generic_constraints(module.pe, tables, owner, types);
    }
}

uint32_t resolve_default_graph(const Module& module, const DefaultRequest& requested, uint32_t root,
                               const DefaultFaces& instances, const Implementations& ordinary,
                               const metadata::MethodSignatureReader& reader, std::vector<Type>& declaring_arguments);

// Each inherited InterfaceImpl expression belongs to its child's !n scope.
// Find exactly one concrete node after projection. Using the TypeDef alone
// would merge diamonds through F<int> and F<uint> and lose the body context.
uint32_t closed_default_target(const Module& module, uint32_t receiver,
                               const DefaultRequest& requested,
                               const Implementations& ordinary, std::vector<Type>& declaring_arguments) {
    const auto& tables = module.tables;
    const auto at = requested.offset;
    const metadata::MethodSignatureReader reader(module.pe, tables);
    DefaultFaces instances;
    std::set<uint32_t> hierarchy{receiver & rid_mask};
    for (const auto face : module.classes.at(receiver).interfaces) {
        if (requested.instance && (face >> 24) != 2) continue;
        instances.emplace(face & rid_mask, DefaultFace{face, {}});
        if (requested.instance) hierarchy.insert(face & rid_mask);
    }
    if (requested.instance) {
        // A derived class may introduce a second, more specific interface.
        // A repeated TypeSpec inherited through its base is still one node.
        auto base = module.classes.at(receiver).base;
        while ((base >> 24) == 2 && hierarchy.insert(base & rid_mask).second)
            base = module.classes.at(base).base;
    }
    std::set<uint32_t> seen;
    uint32_t root = module.classes.at(requested.declaring_type).generic ? 0 : requested.declaring_type;
    for (uint32_t row = 1; row <= tables.count(9); ++row) {
        if (!hierarchy.count(tables.get(9, row, 0))) continue;
        const auto coded = tables.get(9, row, 1);
        if (requested.instance && !seen.insert(coded).second) continue;
        if (!(coded & 3u)) {
            const auto parent = coded >> 2;
            if (!instances.count(parent)) instances.emplace(parent, DefaultFace{type_def | parent, {}});
            continue;
        }
        if ((coded & 3u) != 2) throw metadata::ParseError{5, at, "dispatch: external static default"};
        const auto token = 0x1b000000u | (coded >> 2);
        // A generic value type may implement I<!0> directly or through
        // another constructed interface. Substitute only its own edges.
        const auto* parameters = tables.get(9, row, 0) == (receiver & rid_mask)
            ? requested.receiver_arguments : nullptr;
        const auto arity = parameters ? static_cast<uint32_t>(parameters->size()) : 0u;
        auto spec = metadata::read_type_spec(module.pe, tables, token, {arity, 0});
        if (arity) {
            spec.type = metadata::generic_detail::substitute_declaring(*parameters, {spec.type}, nullptr).front();
        }
        const auto& args = spec.type.children;
        if (spec.type.kind != metadata::ElementType::GenericInst ||
            args.front().kind != metadata::ElementType::Class ||
            (args.front().type_token >> 24) != 2 || !module.classes.at(args.front().type_token).is_interface ||
            args.size() != 1 + reader.type_arity(args.front().type_token)) {
            throw metadata::ParseError{5, at, "dispatch: unresolved static default"};
        }
        const auto owner = args.front().type_token;
        if (requested.instance) {
            const std::vector<metadata::TypeNode> arguments(args.begin() + 1, args.end());
            metadata::validate_generic_constraints(module.pe, tables, owner, arguments);
        }
        if (owner == requested.declaring_type && requested.closed && same_arguments(spec.type, *requested.closed)) {
            if (root) throw metadata::ParseError{3, at, "dispatch: duplicate static interface instance"};
            root = token;
        }
        instances.emplace(owner & rid_mask, DefaultFace{token, std::move(spec.type)});
    }
    return resolve_default_graph(module, requested, root, instances, ordinary, reader, declaring_arguments);
}

void collect_default_edges(const Module& module, const DefaultFaces& instances,
                           const metadata::MethodSignatureReader& reader, size_t at,
                           const DefaultImages* images, ForwardedFaces& edges) {
    const auto& tables = module.tables;
    for (uint32_t row = 1; row <= tables.count(9); ++row) {
        const auto child = tables.get(9, row, 0);
        const auto children = instances.equal_range(child);
        if (children.first == children.second) continue;
        const auto coded = tables.get(9, row, 1);
        uint32_t base = coded >> 2;
        std::optional<metadata::TypeSpec> expression;
        const auto* scope = &instances;
        if ((coded & 3u) == 2) {
            expression = metadata::read_type_spec(module.pe, tables, 0x1b000000u | base,
                                                  {reader.type_arity(type_def | child), 0});
            auto& type = expression->type;
            if (type.kind != metadata::ElementType::GenericInst ||
                type.children.front().kind != metadata::ElementType::Class)
                throw metadata::ParseError{5, at, "dispatch: unsupported closed static parent"};
            auto& token = type.children.front().type_token;
            if (images) {
                const auto& owner = images->resolve(module, token, at);
                const auto found = images->faces.find(&owner);
                if (found == images->faces.end())
                    throw metadata::ParseError{3, at, "dispatch: missing imported parent instance"};
                scope = &found->second;
            }
            if ((token >> 24) != 2)
                throw metadata::ParseError{5, at, "dispatch: unsupported closed static parent"};
            base = token & rid_mask;
        } else if (coded & 3u) {
            throw metadata::ParseError{5, at, "dispatch: external inherited static default"};
        }
        const auto parents = scope->equal_range(base);
        for (auto it = children.first; it != children.second; ++it) {
            uint32_t parent = 0;
            for (auto p = parents.first; p != parents.second; ++p) {
                if (expression ? !matches_closed(p->second.type, expression->type, it->second.type)
                               : p->second.token != (type_def | base)) continue;
                if (parent) throw metadata::ParseError{3, at, "dispatch: duplicate closed static parent"};
                parent = p->second.token;
            }
            if (!parent) throw metadata::ParseError{3, at, "dispatch: missing closed static parent"};
            if (!edges.emplace(std::make_pair(it->second.token, coded), parent).second) {
                throw metadata::ParseError{3, at, "dispatch: duplicate static default edge"};
            }
        }
    }
}

uint32_t resolve_default_graph(const Module& module, const DefaultRequest& requested, uint32_t root,
                               const DefaultFaces& instances, const Implementations& ordinary,
                               const metadata::MethodSignatureReader& reader, std::vector<Type>& declaring_arguments) {
    const auto at = requested.offset;
    if (!root) throw metadata::ParseError{3, at, "dispatch: unimplemented static interface instance"};
    ForwardedFaces edges;
    collect_default_edges(module, instances, reader, at, nullptr, edges);
    DefaultBodies candidates;
    collect_default_bodies(module, requested, definition(module, requested.method_token), root, instances, edges,
                           ordinary, reader, nullptr, candidates);
    const auto selected = most_specific_default(module, requested, root, edges, candidates);
    if ((selected.owner >> 24) == 0x1b) {
        const auto owner = std::find_if(instances.begin(), instances.end(), [&](const auto& item) {
            return item.second.token == selected.owner;
        });
        if (owner == instances.end()) throw metadata::ParseError{3, at, "dispatch: unknown default owner"};
        const auto& nodes = owner->second.type.children;
        for (auto it = nodes.begin() + 1; it != nodes.end(); ++it) {
            declaring_arguments.push_back(generic_argument_type(module, *it));
        }
    }
    return selected.method;
}

bool dispose_slot(const Module& module, uint32_t member) {
    const auto& tables = module.tables;
    if (!member || member > tables.count(10)) return false;
    const auto parent = tables.get(10, member, 0);
    return (parent & 7u) == 1 && runtime_type(module, parent >> 3, "IDisposable") &&
           tables.string(tables.get(10, member, 1)) == "Dispose" &&
           Shape(module, tables.blob(tables.get(10, member, 2))).end({0x20, 0, 1});
}

bool dispose_signature(const Module& module, const Method& body) {
    return Shape(module, {body.signature_offset, body.signature_size}).end({0x20, 0, 1});
}

// Keep the TypeDefOrRef tag. A TypeRef and a constructed interface in
// TypeSpec can have the same row number but describe unrelated slots.
using Contracts = std::set<std::pair<uint32_t, uint32_t>>;

// Class implementations introduce a fresh virtual slot. A derived
// interface reuses its ancestor's slot and marks its explicit body private.
bool explicit_slot_flags(const Method& body, bool interface_override) {
    return (body.flags & final_method) && ((body.flags & new_slot) != 0) != interface_override &&
           (!interface_override || (body.flags & access_mask) == 1);
}

bool check_contract(const Module& module, const metadata::MethodSignatureReader& reader,
                    const Contracts& contracts, uint32_t type, const Method& body, uint32_t member,
                    size_t offset, const metadata::ClosedMethodSpec* requested) {
    const auto& tables = module.tables;
    const auto parent = tables.get(10, member, 0);
    const auto spec = parent >> 3;
    if (dispose_slot(module, member)) {
        // A derived class can reimplement IDisposable explicitly. This
        // mapping never replaces the inherited virtual class declaration.
        check_virtual(module, body);
        const auto& owner = module.classes.at(type);
        if (owner.generic || owner.is_interface || !contracts.count({type, (spec << 2) | 1u}) ||
            module.owners.at(body.token) != type || !explicit_slot_flags(body, false) ||
            (body.flags & abstract_method) || !dispose_signature(module, body)) {
            throw metadata::ParseError{3, offset, "dispatch: invalid disposal MethodImpl"};
        }
        return false;
    }
    if ((parent & 7u) != 4 || module.classes.at(type).generic ||
        tables.string(tables.get(10, member, 1)).empty()) {
        throw metadata::ParseError{5, offset, "dispatch: unresolved MethodImpl declaration"};
    }
    const auto face = metadata::read_type_spec(module.pe, tables, 0x1b000000u | spec);
    if (face.type.kind != metadata::ElementType::GenericInst ||
        face.type.children.front().kind != metadata::ElementType::Class) {
        throw metadata::ParseError{5, offset, "dispatch: unsupported MethodImpl parent"};
    }
    const auto head = face.type.children.front().type_token;
    const bool local = (head >> 24) == 2 && module.classes.at(head).is_interface;
    const bool external = (head >> 24) == 1 && (tables.get(1, head & rid_mask, 0) & 3u) == 2;
    if (!local && !external) {
        throw metadata::ParseError{5, offset, "dispatch: unresolved generic interface"};
    }
    const auto arity = static_cast<uint32_t>(face.type.children.size() - 1);
    const auto slot = reader.read(0x0a000000u | member, {arity, 0});
    const auto impl = reader.read(body.token);
    if (!contracts.count({type, (spec << 2) | 2u}) || module.owners.at(body.token) != type ||
        impl.generic_arity != slot.generic_arity || !matches_closed(impl.signature, slot.signature, face.type)) {
        throw metadata::ParseError{3, offset, "dispatch: invalid generic MethodImpl"};
    }
    if (!(body.flags & static_method)) {
        const bool interface_override = module.classes.at(type).is_interface;
        check_virtual(module, body, interface_override, slot.generic_arity != 0);
        if ((!interface_override && (body.flags & abstract_method)) ||
            !explicit_slot_flags(body, interface_override))
            throw metadata::ParseError{3, offset, "dispatch: invalid generic MethodImpl"};
        if (!local || !requested || head != requested->declaring_type ||
            (definition(module, requested->method_token).flags & static_method)) return false;
    } else if (!local || !static_body(body) ||
               (module.classes.at(type).is_interface && (body.flags & access_mask) != 1)) {
        throw metadata::ParseError{5, offset, "dispatch: unsupported generic static MethodImpl"};
    }

    if (slot.generic_arity) {
        // Locate the open method by exact signature before supplying its !!n.
        const auto token = open_default_slot(module, member, head, 0, !(body.flags & static_method));
        if (!requested || token != requested->method_token || !same_arguments(face.type, *requested))
            return false;
        metadata::validate_generic_method_constraints(module.pe, tables, body.token, {}, requested->arguments);
        return true;
    }

    // Lookup also checks the original, unprojected MemberRef against its
    // local definition. Do not choose a slot by name or normalized I4 shape.
    const auto binding = metadata::close_method_spec(module.pe, tables, 0x0a000000u | member);
    if (body.flags & static_method) static_slot_flags(module, definition(module, binding.method_token), true);
    if (!requested || binding.method_token != requested->method_token ||
        binding.declaring_type != requested->declaring_type ||
        binding.declaring_arguments.size() != requested->declaring_arguments.size()) return false;
    for (size_t i = 0; i < binding.declaring_arguments.size(); ++i) {
        if (!matches_closed(binding.declaring_arguments[i], requested->declaring_arguments[i], face.type))
            return false;
    }
    return true;
}

// C# emits a new slot and a MethodImpl when an override narrows its
// return type. Only a genuine PreserveBaseOverrides marker propagates
// later overrides of that new slot back to the original class slot.
void check_preserved_overrides(const Module& module, const std::set<uint32_t>& required) {
    const auto& tables = module.tables;
    std::set<uint32_t> methods;
    for (uint32_t row = 1; row <= tables.count(12); ++row) {
        const auto owner = tables.get(12, row, 0);
        const auto ctor = tables.get(12, row, 1);
        if ((owner & 31u) || (ctor & 7u) != 3 || !required.count(method_def | (owner >> 5))) continue;
        const auto member = ctor >> 3;
        const auto parent = tables.get(10, member, 0);
        if ((parent & 7u) != 1 || !runtime_type(module, parent >> 3, "PreserveBaseOverridesAttribute",
                                               "System.Runtime.CompilerServices")) continue;
        Shape signature(module, tables.blob(tables.get(10, member, 2)));
        Shape value(module, tables.blob(tables.get(12, row, 2)));
        if (tables.string(tables.get(10, member, 1)) != ".ctor" ||
            !signature.take({0x20, 0, 1}) || !signature.end() ||
            !value.take({1, 0, 0, 0}) || !value.end() ||
            !methods.insert(method_def | (owner >> 5)).second) {
            throw metadata::ParseError{3, tables.offset(12, row, 1), "dispatch: invalid preserve marker"};
        }
    }
    for (const auto method : required) {
        if (!methods.count(method))
            throw metadata::ParseError{5, definition(module, method).signature_offset,
                                       "dispatch: unmarked class MethodImpl"};
    }
}

// Compare the original parameter encodings, including modifiers and
// signedness. A covariant MethodImpl can only change the result. Unrelated
// overloads need not support the same return shapes as this call.
bool same_parameters(const Image& image, const metadata::MethodSignatureTree& left,
                     const metadata::MethodSignatureTree& right) {
    const auto& a = left.signature;
    const auto& b = right.signature;
    if (a.calling_convention != b.calling_convention || left.generic_arity != right.generic_arity ||
        a.required_parameter_count != b.required_parameter_count || a.children.size() != b.children.size())
        return false;
    if (a.children.size() == 1) return true;
    const auto first = a.children[1].file_offset;
    const auto second = b.children[1].file_offset;
    const auto length = left.origin.signature.offset + left.origin.signature.size - first;
    return length == right.origin.signature.offset + right.origin.signature.size - second &&
           std::memcmp(image.bytes.data() + first, image.bytes.data() + second, length) == 0;
}

Type override_result(const Module& module, const metadata::TypeNode& result) {
    if (result.kind == metadata::ElementType::Object) return {Kind::Object};
    if (result.kind == metadata::ElementType::Class && (result.type_token >> 24) == 2) {
        const auto& info = module.classes.at(result.type_token);
        if (info.instance_supported || (info.is_interface && !info.generic))
            return {Kind::Object, result.type_token};
    }
    throw metadata::ParseError{5, result.file_offset, "dispatch: unsupported class override return"};
}

void check_class_override(const Module& module, const metadata::MethodSignatureTree& original,
                          const metadata::MethodSignatureTree& replacement, uint32_t type,
                          const Method& decl, const Method& body, size_t offset) {
    check_virtual(module, decl);
    check_virtual(module, body);
    const auto owner = module.owners.at(decl.token);
    if (module.owners.at(body.token) != type || owner == type ||
        !module.assignable({Kind::Object, owner}, {Kind::Object, type}) ||
        (decl.flags & final_method) || (decl.flags & access_mask) != public_access ||
        (body.flags & access_mask) != public_access || !(body.flags & new_slot) ||
        decl.name != body.name) {
        throw metadata::ParseError{3, offset, "dispatch: invalid class MethodImpl"};
    }
    // Only the ordinary C# override chain is modeled. A MethodImpl
    // naming an older declaration across another override can map more
    // than one slot and must not silently fall back to the nearest body.
    for (uint32_t parent = module.classes.at(type).base; parent != owner;
         parent = module.classes.at(parent).base) {
        const auto* intervening = matching_method(module, parent, decl);
        if (intervening && (intervening->flags & virtual_method))
            throw metadata::ParseError{5, offset, "dispatch: non-nearest class MethodImpl"};
    }
    if (matching_method(module, type, decl) || matching_method(module, type, body) != &body)
        throw metadata::ParseError{5, offset, "dispatch: ambiguous class override"};
    const auto from = override_result(module, original.signature.children.front());
    const auto to = override_result(module, replacement.signature.children.front());
    if (from == to) throw metadata::ParseError{5, offset, "dispatch: non-covariant class override"};
    if (!module.assignable(from, to))
        throw metadata::ParseError{3, offset, "dispatch: invalid covariant override"};
    if (!same_parameters(module.image, original, replacement))
        throw metadata::ParseError{3, offset, "dispatch: class MethodImpl parameter mismatch"};
}

struct ImportedSlot {
    const Module& origin;
    const Method& declaration;
    uint32_t face;
};

Implementations index_bodies(const Module& module, uint32_t slot,
                             const std::set<uint32_t>& relevant,
                             const std::set<uint32_t>& interfaces, bool static_slot = false,
                             const metadata::ClosedMethodSpec* requested = nullptr,
                             const ImportedSlot* imported = nullptr) {
    Implementations bodies;
    const auto& tables = module.tables;
    std::optional<metadata::MethodSignatureReader> reader;
    Contracts contracts;
    std::optional<metadata::MethodSignatureTree> requested_signature;
    std::optional<metadata::MethodSignatureReader> class_reader;
    std::set<uint32_t> covariant_bodies;
    for (uint32_t row = 1; row <= tables.count(25); ++row) {
        const uint32_t type = type_def | tables.get(25, row, 0);
        const bool interface_override = interfaces.count(type) != 0;
        if (!relevant.count(type) && !interface_override) {
            continue;
        }
        const auto offset = tables.offset(25, row, 1);
        const auto body_id = tables.get(25, row, 1);
        const auto decl_id = tables.get(25, row, 2);
        if (body_id & 1u) {
            throw metadata::ParseError{5, offset, "dispatch: external MethodImpl"};
        }
        const Method& body = definition(module, method_def | (body_id >> 1));
        if ((decl_id & 1u) && imported) {
            const auto rid = decl_id >> 1;
            if (tables.get(10, rid, 0) != tables.get(10, slot & rid_mask, 0) ||
                tables.string(tables.get(10, rid, 1)) != imported->declaration.name) continue;
            const auto sig = tables.blob(tables.get(10, rid, 2));
            const auto& decl = imported->declaration;
            const auto& image = imported->origin.image;
            check_virtual(module, body);
            if (sig.size != decl.signature_size ||
                std::memcmp(module.image.bytes.data() + sig.offset,
                            image.bytes.data() + decl.signature_offset, sig.size) ||
                !same_signature(module.image, body, decl, &image) ||
                module.owners.at(body.token) != type || !imported_interface_match(module, imported->face, type) ||
                (body.flags & abstract_method) || !explicit_slot_flags(body, false) ||
                !bodies.emplace(std::make_pair(type, slot), &body).second)
                throw metadata::ParseError{3, offset, "dispatch: invalid imported MethodImpl"};
            continue;
        }
        if (decl_id & 1u) {
            if (!reader) {
                reader.emplace(module.pe, tables);
                for (uint32_t edge = 1; edge <= tables.count(9); ++edge) {
                    const auto face = tables.get(9, edge, 1);
                    if ((face & 3u) == 1 || (face & 3u) == 2) {
                        contracts.emplace(type_def | tables.get(9, edge, 0), face);
                    }
                }
            }
            if (check_contract(module, *reader, contracts, type, body, decl_id >> 1, offset, requested) &&
                !bodies.emplace(std::make_pair(type, slot), &body).second) {
                throw metadata::ParseError{3, offset, static_slot ? "dispatch: duplicate generic static MethodImpl"
                                                                  : "dispatch: duplicate generic MethodImpl"};
            }
            if (!bodies.emplace(std::make_pair(type, 0x0a000000u | (decl_id >> 1)), &body).second) {
                throw metadata::ParseError{3, offset, "dispatch: duplicate generic MethodImpl"};
            }
            continue;
        }
        const Method& decl = definition(module, method_def | (decl_id >> 1));
        if (!static_slot && !requested && !interface_override && !module.classes.at(type).value_type &&
            !module.classes.at(module.owners.at(decl.token)).is_interface) {
            if (decl.name != (imported ? imported->declaration : definition(module, slot)).name) continue;
            if (!class_reader) {
                class_reader.emplace(module.pe, tables);
                requested_signature.emplace(class_reader->read(slot));
            }
            const auto original = class_reader->read(decl.token);
            if (!same_parameters(module.image, *requested_signature, original)) continue;
            check_class_override(module, original, class_reader->read(body.token), type, decl, body, offset);
            covariant_bodies.insert(body.token);
            if (!bodies.emplace(std::make_pair(type, decl.token), &body).second)
                throw metadata::ParseError{3, offset, "dispatch: duplicate class MethodImpl"};
            continue;
        }
        // Local MethodDef identity is exact. Another declaration on the
        // same receiver (including a static abstract slot) cannot supply
        // this implementation and has its own binding rules.
        if (decl.token != slot) {
            continue;
        }
        const uint32_t face = module.owners.at(decl.token);
        if (requested) {
            throw metadata::ParseError{3, offset, "dispatch: open generic MethodImpl"};
        }
        if (static_slot) {
            // The caller checked the exact static abstract declaration and
            // closed receiver. C# maps both implicit and explicit bodies.
            if (interface_override && (type == face || !implements(module, type, face) ||
                                       (body.flags & access_mask) != 1)) {
                throw metadata::ParseError{3, offset, "dispatch: invalid static default owner"};
            }
            if (module.owners.at(body.token) != type || !same_signature(module.image, decl, body) ||
                !static_body(body) || !bodies.emplace(std::make_pair(type, decl.token), &body).second) {
                throw metadata::ParseError{3, offset, "dispatch: invalid static MethodImpl"};
            }
            continue;
        }
        const bool generic_method = decl.calling_convention == 0x30;
        check_interface(module, decl, false, generic_method);
        check_virtual(module, body, interface_override, generic_method);
        if (module.owners.at(body.token) != type || type == face || !implements(module, type, face) ||
            (!interface_override && (body.flags & abstract_method)) || !same_signature(module.image, decl, body) ||
            !bodies.emplace(std::make_pair(type, decl.token), &body).second) {
            throw metadata::ParseError{3, offset, "dispatch: invalid or duplicate MethodImpl"};
        }
        if (!explicit_slot_flags(body, interface_override)) {
            throw metadata::ParseError{5, offset, "dispatch: unsupported MethodImpl body"};
        }
    }
    if (!covariant_bodies.empty()) check_preserved_overrides(module, covariant_bodies);
    return bodies;
}

uint32_t default_target(const Module& module, const Method& slot, const Class& receiver,
                        const Implementations& bodies) {
    // A unique most-specific override must derive from every other candidate.
    // Find a possible winner, then verify it. Token order is not specificity.
    const Method* selected = &slot;
    uint32_t owner = module.owners.at(slot.token);
    for (const auto face : receiver.interfaces) {
        const auto match = bodies.find({face, slot.token});
        if (match != bodies.end() && implements(module, face, owner)) {
            selected = match->second;
            owner = face;
        }
    }
    for (const auto face : receiver.interfaces) {
        if (bodies.count({face, slot.token}) && !implements(module, owner, face)) {
            return ambiguous_target;
        }
    }
    if (!receiver.value_type && selected == &slot && (slot.flags & abstract_method)) {
        throw metadata::ParseError{3, slot.signature_offset, "dispatch: missing interface implementation"};
    }
    return selected->flags & abstract_method ? missing_target : selected->token;
}

std::set<uint32_t> declarations(const Module& module, uint32_t face) {
    const auto& tables = module.tables;
    std::set<uint32_t> result;
    for (uint32_t row = 1; row <= tables.count(9); ++row) {
        const auto coded = tables.get(9, row, 1);
        if (!(coded & 3u) && implements(module, type_def | (coded >> 2), face)) {
            result.insert(type_def | tables.get(9, row, 0));
        }
    }
    return result;
}

// TypeRefs are not part of Class::interfaces. Include a local interface
// inheriting this external contract, and its local descendants.
std::set<uint32_t> imported_declarations(const Module& module, uint32_t face) {
    const auto& tables = module.tables;
    std::set<uint32_t> direct;
    for (uint32_t row = 1; row <= tables.count(9); ++row) {
        if (tables.get(9, row, 1) == (((face & rid_mask) << 2) | 1u))
            direct.insert(type_def | tables.get(9, row, 0));
    }
    if (direct.empty()) return {};
    auto result = direct;
    for (uint32_t row = 1; row <= tables.count(9); ++row) {
        const auto coded = tables.get(9, row, 1);
        if (coded & 3u) continue;
        const auto parent = type_def | (coded >> 2);
        const auto& faces = module.classes.at(parent).interfaces;
        if (direct.count(parent) ||
            std::any_of(faces.begin(), faces.end(), [&](uint32_t t) { return direct.count(t); }))
            result.insert(type_def | tables.get(9, row, 0));
    }
    return result;
}

// Instantiated InterfaceImpl edges are not part of Class::interfaces.
// Keep direct declarations separate from the inherited receiver set.
std::set<uint32_t> closed_declarations(const Module& module, const ClosedSlot& slot) {
    const auto& tables = module.tables;
    std::set<uint32_t> result;
    std::map<uint32_t, bool> matches;
    bool has_alias = false;
    for (uint32_t row = 1; row <= tables.count(9); ++row) {
        const auto coded = tables.get(9, row, 1);
        if ((coded & 3u) != 2) continue;
        const auto type = type_def | tables.get(9, row, 0);
        const auto& owner = module.classes.at(type);
        if (owner.generic || owner.value_type) continue;
        auto [entry, inserted] = matches.try_emplace(coded, false);
        if (inserted) {
            const auto face = metadata::read_type_spec(module.pe, tables, 0x1b000000u | (coded >> 2));
            entry->second = matches_closed(face.type, slot.face, slot.face);
        }
        if (!entry->second) continue;
        has_alias |= owner.is_interface;
        if (!result.insert(type).second)
            throw metadata::ParseError{3, tables.offset(9, row, 1), "dispatch: duplicate closed InterfaceImpl"};
    }
    if (!has_alias) return result;

    // A local interface may add the closed contract without providing
    // a body. Only class declarations reaching that interface introduce
    // a binding. An unused derived interface must not suppress other maps.
    std::set<uint32_t> aliases;
    for (const auto& [type, info] : module.classes) {
        if (!info.is_interface || info.generic) continue;
        if (result.count(type) || std::any_of(info.interfaces.begin(), info.interfaces.end(),
                [&](uint32_t face) { return result.count(face) != 0; }))
            aliases.insert(type);
    }
    if (!aliases.empty()) {
        for (uint32_t row = 1; row <= tables.count(9); ++row) {
            const auto coded = tables.get(9, row, 1);
            if ((coded & 3u) || !aliases.count(type_def | (coded >> 2))) continue;
            const auto type = type_def | tables.get(9, row, 0);
            const auto& info = module.classes.at(type);
            if (!info.generic && !info.is_interface && !info.value_type) result.insert(type);
        }
    }
    return result;
}

bool inherits_declaration(const Module& module, uint32_t type, const std::set<uint32_t>& direct) {
    while ((type & ~rid_mask) == type_def) {
        if (direct.count(type)) return true;
        type = module.classes.at(type).base;
    }
    return false;
}

void collect_interfaces(const Module& module, const Class& receiver, uint32_t owner,
                        std::set<uint32_t>& interfaces) {
    for (const auto face : receiver.interfaces) {
        if (implements(module, face, owner)) {
            interfaces.insert(face);
        }
    }
}

// Structs have no local class hierarchy, so a matching public instance
// method on this type suffices after checking explicit implementations.
uint32_t struct_target(const Module& module, const Method& declaration, uint32_t type,
                       const Implementations& bodies) {
    const auto body = bodies.find({type, declaration.token});
    if (body != bodies.end()) {
        return body->second->token;
    }
    Slot slot;
    if (const auto* candidate = matching_method(module, type, declaration)) {
        apply_method(module, *candidate, declaration, slot);
    }
    return slot.nearest ? slot.nearest->token
                        : default_target(module, declaration, module.classes.at(type), bodies);
}

}  // namespace

#include "vm/typed/remote_static.inc"
#include "vm/typed/remote_default.inc"

ClosedMethod static_declaration(const Module& module, uint32_t token, const Function& caller) {
    if ((token >> 24) != 6)
        return close_method(module, token, caller.method_arguments, caller.declaring_arguments);
    const auto& method = definition(module, token);
    static_slot_flags(module, method, false);
    if (method.calling_convention)
        throw metadata::ParseError{3, method.signature_offset, "dispatch: missing static MethodSpec"};
    ClosedMethod result{};
    result.method = token;
    result.signature = module.signature(token);
    return result;
}

uint32_t constrained_static_target(const Module& module, uint32_t method, uint32_t type,
                                   const Function& caller, std::vector<Type>& declaring_arguments) {
    declaring_arguments.clear();
    std::optional<metadata::ClosedMethodSpec> requested;
    if ((method >> 24) == 10 || (method >> 24) == 0x2b) {
        const auto nodes = [&](const std::vector<Type>& arguments) {
            std::vector<metadata::TypeNode> result;
            for (const auto argument : arguments) result.push_back(generic_argument_node(module, argument));
            return result;
        };
        requested = metadata::close_method_spec(module.pe, module.tables, method,
                                               nodes(caller.declaring_arguments), nodes(caller.method_arguments));
        method = requested->method_token;
    }
    const auto& declaration = definition(module, method);
    const auto face = module.owners.at(method);
    const auto offset = declaration.signature_offset;
    const bool constructed = requested && !requested->declaring_arguments.empty();
    static_slot_flags(module, declaration, constructed);
    // MethodImpl lookup must recognize protected hooks even when resolving
    // a public slot. Only the actual call site requests access. Default IL
    // on a generic interface can call a hook on another closure of that
    // same interface, e.g. a conversion in the opposite direction.
    if ((declaration.flags & access_mask) == family_access &&
        (!caller.method || caller.owner != face || module.owners.at(caller.method->token) != face)) {
        throw metadata::ParseError{5, offset, "dispatch: inaccessible protected static interface slot"};
    }
    if ((type & ~rid_mask) != type_def || !module.classes.count(type) ||
        module.type(type).kind != Kind::Struct || module.classes.at(type).generic ||
        (!constructed && !implements(module, type, face))) {
        throw metadata::ParseError{3, offset, "dispatch: invalid static constrained type"};
    }

    if (!requested && declaration.calling_convention == 0x10)
        throw metadata::ParseError{3, offset, "dispatch: missing static MethodSpec"};
    if (requested) check_static_receiver(module, module.type(type), caller);

    // A name match cannot disambiguate another interface with the same slot.
    const auto bodies = index_bodies(module, method, {type}, {}, true, constructed ? &*requested : nullptr);
    const auto target = bodies.find({type, method});
    if (target == bodies.end()) {
        if (!requested) check_static_receiver(module, module.type(type), caller);
        // A concrete MethodImpl wins before any interface candidate,
        // including an otherwise ambiguous pair of inherited defaults.
        const auto& faces = module.classes.at(type).interfaces;
        Implementations ordinary;
        if (!faces.empty()) {
            const std::set<uint32_t> interfaces(faces.begin(), faces.end());
            ordinary = index_bodies(module, method, {}, interfaces, true, constructed ? &*requested : nullptr);
        }
        const auto at = requested ? requested->origin.signature.offset : offset;
        const DefaultRequest slot{method, face, at, requested ? &*requested : nullptr};
        return closed_default_target(module, type, slot, ordinary, declaring_arguments);
    }
    if (requested && !constructed)
        metadata::validate_generic_method_constraints(module.pe, module.tables, target->second->token, {},
                                                       requested->arguments);
    return target->second->token;
}

uint32_t constrained_target(const Module& module, uint32_t method, uint32_t type) {
    const auto& declaration = definition(module, method);
    check_interface(module, declaration);
    const auto owner = module.owners.at(method);
    // A sealed reference has exactly one runtime class. Resolve its interface
    // slot through ordinary virtual dispatch, including explicit MethodImpl.
    if (module.type(type).kind == Kind::Object && module.classes.count(type) &&
        module.classes.at(type).sealed && !module.classes.at(type).abstract &&
        implements(module, type, owner)) {
        const auto targets = virtual_targets(module, method);
        const auto found = targets.find(type);
        if (found != targets.end() && module.owners.count(found->second) &&
            module.owners.at(found->second) == type) return found->second;
        throw metadata::ParseError{5, declaration.signature_offset, "dispatch: inherited constrained slot"};
    }
    if (module.type(type).kind != Kind::Struct || !module.classes.count(type) ||
        !implements(module, type, owner)) {
        throw metadata::ParseError{3, declaration.signature_offset, "dispatch: invalid constrained receiver"};
    }
    std::set<uint32_t> interfaces;
    collect_interfaces(module, module.classes.at(type), owner, interfaces);
    // An unresolved default is observable only when control reaches this
    // call. Preserve the same fault as dispatch through an existing box.
    return struct_target(module, declaration, type, index_bodies(module, method, {type}, interfaces));
}

std::map<uint32_t, uint32_t> boxed_targets(const Module& module, uint32_t method) {
    const auto& declaration = definition(module, method);
    const auto owner = module.owners.at(method);
    if (!(declaration.flags & virtual_method) || !module.classes.at(owner).is_interface) {
        return {};
    }
    check_interface(module, declaration);
    std::set<uint32_t> structs;
    std::set<uint32_t> interfaces;
    for (const auto& [type, info] : module.classes) {
        if (info.value_type && implements(module, type, owner)) {
            structs.insert(type);
            collect_interfaces(module, info, owner, interfaces);
        }
    }
    std::map<uint32_t, uint32_t> targets;
    const auto bodies = index_bodies(module, method, structs, interfaces);
    for (const auto type : structs) {
        targets.emplace(type, struct_target(module, declaration, type, bodies));
    }
    return targets;
}

namespace {

// Keep exact interface matching independent of the class method's
// narrower return type. A new slot hides that class method, whereas an
// explicit or implicit reimplementation can replace the binding entirely.
void advance_interface_override(const Module& module, uint32_t type, const Method& declaration,
                                const Implementations& bodies, Slot& slot) {
    if (slot.narrowed != slot.target) slot.narrowed = nullptr;
    if (!slot.target) return;
    const auto next = bodies.find({type, slot.target->token});
    if (next != bodies.end()) {
        slot.target = slot.narrowed = next->second;
    } else if (slot.narrowed) {
        if (const auto* candidate = matching_method(module, type, *slot.narrowed)) {
            Slot chain;
            chain.target = chain.nearest = slot.narrowed;
            apply_method(module, *candidate, declaration, chain, true);
            slot.target = chain.target;
            if (candidate->flags & virtual_method)
                slot.narrowed = chain.nearest == chain.target ? chain.target : nullptr;
        }
    }
}

// An implicit implementation can override a class slot and implement
// an interface slot simultaneously. Keep both constraints on that body.
using GenericEdges = std::vector<std::pair<uint32_t, uint32_t>>;

bool has_imported_class_base(const Module& module, uint32_t type) {
    for (size_t depth = 0; depth < 64 && (type & ~rid_mask) == type_def && module.classes.count(type); ++depth) {
        const auto& info = module.classes.at(type);
        if (info.extends_object || !info.base) return false;
        const auto base = info.base;
        if ((base >> 24) == 1 || (base >> 24) == 0xe1 || (base & 0xff000000u) == imported_instance_tag)
            return module.classes.count(base) && module.classes.at(base).instance_supported;
        type = base;
    }
    return false;
}

std::map<uint32_t, uint32_t> build_virtual_targets(const Module& module, uint32_t method,
                                                   uint32_t required_receiver,
                                                   GenericEdges* generic_parents = nullptr,
                                                   std::map<uint32_t, std::vector<Type>>* scopes = nullptr,
                                                   const ImportedSlot* imported = nullptr,
                                                   const metadata::ClosedMethodSpec* binding = nullptr) {
    std::optional<ClosedSlot> closed;
    if (binding) {
        if (binding->method_token != method || imported ||
            ((binding->origin.token >> 24) == 43 && !generic_parents))
            throw metadata::ParseError{3, binding->origin.signature.offset, "dispatch: inconsistent generic slot"};
        closed.emplace(module, *binding);
    } else if (!imported && (method >> 24) == 10) {
        closed.emplace(module, method);
        method = closed->binding.method_token;
    }
    const auto& origin = imported ? imported->origin : module;
    const auto& declaration = imported ? imported->declaration : definition(module, method);
    if (!(declaration.flags & virtual_method)) {
        return {};
    }
    const auto owner = origin.owners.find(declaration.token);
    if (owner == origin.owners.end() || !origin.classes.count(owner->second)) {
        throw metadata::ParseError{3, declaration.signature_offset, "dispatch: missing declaring class"};
    }
    const auto& tables = module.tables;
    const auto& declaring = origin.classes.at(owner->second);
    if (generic_parents) {
        if (declaring.generic != closed.has_value() || declaring.value_type ||
            (!declaring.is_interface && !declaring.instance_supported) ||
            (declaration.flags & access_mask) != public_access)
            throw metadata::ParseError{5, declaration.signature_offset, "unsupported generic virtual owner"};
        if (!declaring.is_interface) check_virtual(module, declaration, false, true);
    } else if (declaration.calling_convention == 0x30) {
        throw metadata::ParseError{5, declaration.signature_offset, "open generic virtual method"};
    }
    const bool interface_call = declaring.is_interface;
    std::set<uint32_t> declared_here;
    if (interface_call) {
        check_interface(origin, declaration, closed.has_value(), generic_parents != nullptr);
        declared_here = imported ? imported_declarations(module, imported->face) :
            closed ? closed_declarations(module, *closed) : declarations(module, owner->second);
    }

    // A class may inherit its implicit implementation from a base that
    // never named the interface. Include those ancestors but only publish
    // mappings for concrete receivers assignable to this declaration.
    std::set<uint32_t> relevant;
    std::set<uint32_t> receivers;
    std::set<uint32_t> interfaces;
    for (const auto& [token, info] : module.classes) {
        if (info.is_interface || info.value_type ||
            (info.generic && (info.base >> 24) == 1 && runtime_type(module, info.base & rid_mask, "ValueType")))
            continue;
        if (closed || imported ? !inherits_declaration(module, token, declared_here)
                               : !implements(module, token, owner->second)) continue;
        if (closed) {
            for (const auto face : info.interfaces)
                if (declared_here.count(face)) interfaces.insert(face);
        } else if (interface_call && !imported) {
            collect_interfaces(module, info, owner->second, interfaces);
        }
        receivers.insert(token);
        for (uint32_t type = token; (type & ~rid_mask) == type_def && relevant.insert(type).second;) {
            type = module.classes.at(type).base;
        }
    }
    // The static receiver may be abstract. Require the exact contract
    // on that type or its ancestors, independently of concrete targets.
    if (required_receiver && !receivers.count(required_receiver)) return {};
    const auto bodies = index_bodies(module, method, relevant, interfaces, false,
                                     closed ? &closed->binding : nullptr, imported);
    if (generic_parents && interface_call) {
        for (const auto& entry : bodies) {
            if (entry.first.second == method) generic_parents->emplace_back(entry.second->token, method);
        }
    }
    std::map<uint32_t, std::vector<uint32_t>> derived;
    std::vector<std::pair<uint32_t, Slot>> pending;
    for (const auto type : relevant) {
        const auto base = module.classes.at(type).base;
        if (relevant.count(base)) {
            derived[base].push_back(type);
        } else {
            pending.emplace_back(type, Slot{});
        }
    }
    // Module construction has already checked cycles, depth and sealed bases.
    std::map<uint32_t, uint32_t> targets;
    while (!pending.empty()) {
        auto [type, current] = pending.back();
        pending.pop_back();
        const auto& info = module.classes.at(type);
        const auto offset = tables.offset(2, type & rid_mask, 0);
        if (!info.instance_supported) {
            throw metadata::ParseError{5, offset, "dispatch: unsupported class"};
        }
        // Follow a covariant MethodImpl from the actual predecessor, even
        // when the original call names a more distant base declaration.
        const auto bridge = !interface_call && current.target && current.nearest
            ? bodies.find({type, current.nearest->token}) : bodies.end();
        if (bridge != bodies.end()) {
            if (current.target == current.nearest) current.target = bridge->second;
            current.nearest = bridge->second;
        } else {
            const auto& signature = !interface_call && current.target ? *current.nearest : declaration;
            if (const auto* candidate = matching_method(module, type, signature, closed ? &*closed : nullptr,
                                                        imported ? &origin.image : nullptr)) {
                if (!interface_call && !current.nearest && !current.target &&
                    (candidate->flags & virtual_method) && !(candidate->flags & new_slot) &&
                    has_imported_class_base(module, type)) {
                    check_virtual(module, *candidate, false, declaration.calling_convention == 0x30);
                    current.nearest = candidate;
                    if (candidate->token == method) current.target = candidate;
                } else {
                    if (generic_parents && current.nearest && (candidate->flags & virtual_method) &&
                        !(candidate->flags & new_slot)) {
                        generic_parents->emplace_back(candidate->token, current.nearest->token);
                    }
                    apply_method(module, *candidate, declaration, current,
                                 (declaration.flags & access_mask) == public_access);
                }
            }
        }
        if (interface_call) {
            const auto body = bodies.find({type, method});
            if (body != bodies.end()) {
                current.target = body->second;
            } else if (declared_here.count(type) && current.implicit &&
                       (!current.target || module.owners.at(current.implicit->token) == type)) {
                // Repeating an interface (even via another branch) preserves
                // its inherited class mapping unless this type supplies a
                // matching virtual. A first binding can use a base method.
                current.target = current.implicit;
                if (generic_parents) generic_parents->emplace_back(current.target->token, method);
            }
            if (!closed) advance_interface_override(module, type, declaration, bodies, current);
        }
        if (!info.abstract && receivers.count(type)) {
            // Class bindings propagate down the hierarchy. Re-evaluate a
            // default for each actual receiver as a child may add interfaces.
            if (!current.target && closed) {
                const DefaultRequest slot{method, owner->second, offset, &closed->binding, true};
                std::vector<Type> arguments;
                const auto selected = closed_default_target(module, type, slot, bodies, arguments);
                targets.emplace(type, selected);
                if (generic_parents && !dispatch_fault(selected) && selected != method)
                    generic_parents->emplace_back(selected, method);
                if (scopes && !arguments.empty()) scopes->emplace(type, std::move(arguments));
            } else if (!current.target && interface_call && !imported) {
                targets.emplace(type, default_target(module, declaration, info, bodies));
            } else if (!current.target || (current.target->flags & abstract_method)) {
                throw metadata::ParseError{3, offset, "dispatch: missing concrete implementation"};
            } else {
                targets.emplace(type, current.target->token);
            }
        }
        const auto children = derived.find(type);
        if (children != derived.end()) {
            for (uint32_t child : children->second) {
                pending.emplace_back(child, current);
            }
        }
    }
    return targets;
}

}  // namespace

ImportedDefaultBody imported_default_target(const metadata::generic_detail::LinkedModules& links,
                                            const Module& module, uint32_t method,
                                            const std::vector<ImportedDefaultFace>& faces,
                                            const std::vector<Type>& arguments, std::vector<Type>& declaring) {
    const auto& declaration = definition(module, method);
    const auto at = declaration.signature_offset;
    const auto owner = module.owners.at(method);
    check_interface(module, declaration, true, !arguments.empty());
    if (faces.empty() || &faces.front().source != &module || faces.front().definition != owner)
        throw metadata::ParseError{3, at, "dispatch: missing imported interface root"};

    // The first face is the exact InterfaceImpl chosen by variance matching.
    // Source TypeSpec RIDs are not unique across assemblies. Use local graph
    // ids and merge only repeated instances of the same fully closed type.
    DefaultImages images{links, {}};
    // Multimap insertions preserve these nodes. Graph ids are dense and
    // carry no metadata identity outside this lookup.
    std::vector<std::pair<const Module*, const DefaultFace*>> origins;
    constexpr uint32_t first = 0x1b000001u;
    for (const auto& entry : faces) {
        const auto& source = entry.source;
        const metadata::MethodSignatureReader reader(source.pe, source.tables);
        auto face = entry.type;
        const auto& nodes = face.children;
        if (face.kind != metadata::ElementType::GenericInst || nodes.size() < 2 ||
            nodes.front().kind != metadata::ElementType::Class)
            throw metadata::ParseError{3, at, "dispatch: invalid imported interface instance"};
        const auto type = entry.definition;
        if ((type >> 24) != 2 || !source.classes.count(type) || !source.classes.at(type).is_interface ||
            nodes.size() != 1 + reader.type_arity(type))
            throw metadata::ParseError{3, at, "dispatch: invalid imported interface owner"};
        face.children.front().type_token = type;
        auto& instances = images.faces[&source];
        const auto range = instances.equal_range(type & rid_mask);
        if (std::any_of(range.first, range.second, [&](const auto& item) {
                return matches_projection(item.second.type, face, nullptr);
            })) continue;
        // Re-check the normalized face in its own image. Its bases and
        // constraints still use their original, image-relative TypeRefs.
        const metadata::generic_detail::LinkedModules scope{source.pe, source.tables, links.resolve, {}};
        if (metadata::generic_detail::match_interface(source.pe, source.tables, face, scope, face) !=
            metadata::generic_detail::InterfaceMatch::Exact)
            throw metadata::ParseError{3, at, "dispatch: invalid imported default closure"};
        const auto id = first + static_cast<uint32_t>(origins.size());
        const auto node = instances.emplace(type & rid_mask, DefaultFace{id, std::move(face)});
        origins.emplace_back(&source, &node->second);
    }
    metadata::ClosedMethodSpec closed{};
    closed.method_token = method;
    closed.declaring_type = owner;
    const auto& root = faces.front().type.children;
    closed.declaring_arguments.assign(root.begin() + 1, root.end());
    for (const auto arg : arguments) closed.arguments.push_back(generic_argument_node(module, arg));
    images.validate(module, method, closed.declaring_arguments, closed.arguments);
    const DefaultRequest slot{method, owner, at, &closed, true};
    ForwardedFaces edges;
    DefaultBodies candidates;
    for (const auto& [source, instances] : images.faces) {
        const metadata::MethodSignatureReader reader(source->pe, source->tables);
        collect_default_edges(*source, instances, reader, at, &images, edges);
        collect_default_bodies(*source, slot, declaration, first, instances, edges, {}, reader, &images, candidates);
    }
    const auto selected = most_specific_default(module, slot, first, edges, candidates);
    if (dispatch_fault(selected.method)) return {nullptr, selected.method};
    const auto& [source, selected_face] = origins.at(selected.owner - first);
    const auto& nodes = selected_face->type.children;
    for (auto it = nodes.begin() + 1; it != nodes.end(); ++it)
        declaring.push_back(generic_argument_type(*source, *it));
    return {source, selected.method};
}

bool imported_interface_match(const Module& source, uint32_t face, uint32_t receiver) {
    if ((face >> 24) != 1 || !source.classes.count(receiver)) return false;
    return inherits_declaration(source, receiver, imported_declarations(source, face));
}

std::map<uint32_t, uint32_t> imported_interface_targets(const Module& source, uint32_t member,
                                                       const Module& origin, uint32_t declaration) {
    const auto parent = source.tables.get(10, member & rid_mask, 0);
    const ImportedSlot slot{origin, definition(origin, declaration), 0x01000000u | (parent >> 3)};
    if ((member >> 24) != 10 || (parent & 7u) != 1 || !(slot.declaration.flags & abstract_method))
        throw metadata::ParseError{5, 0, "dispatch: expected imported abstract slot"};
    check_interface(origin, slot.declaration);
    return build_virtual_targets(source, member, 0, nullptr, nullptr, &slot);
}

uint32_t direct_interface_target(const Module& origin, uint32_t declaration, uint32_t receiver) {
    const auto& decl = definition(origin, declaration);
    check_interface(origin, decl);
    const auto face = origin.owners.at(declaration);
    if (!implements(origin, receiver, face) || !declarations(origin, face).count(receiver))
        throw metadata::ParseError{5, 0, "dispatch: missing direct contract"};
    // Direct core implementations must have a single public slot. Do not
    // substitute a name match for an explicit MethodImpl.
    for (uint32_t row = 1; row <= origin.tables.count(25); ++row) {
        if ((type_def | origin.tables.get(25, row, 0)) == receiver &&
            origin.tables.get(25, row, 2) == ((declaration & rid_mask) << 1))
            throw metadata::ParseError{5, 0, "dispatch: indirect core slot"};
    }
    const auto* candidate = matching_method(origin, receiver, decl);
    if (!candidate || (candidate->flags & access_mask) != public_access || (candidate->flags & abstract_method))
        throw metadata::ParseError{5, 0, "dispatch: missing public core implementation"};
    check_virtual(origin, *candidate);
    return candidate->token;
}

// The first declaration is cross-image. Its normalized signature has only
// primitive types and !!0 after expanding !0. Later declarations are local,
// so the ordinary MethodImpl parameter and assignability checks apply.
Type imported_covariant_result(const Module& module, uint32_t body, uint32_t previous,
                               Type inherited, const std::vector<uint8_t>& expected) {
    check_preserved_overrides(module, {body});
    const auto& method = definition(module, body);
    const auto offset = method.signature_offset;
    metadata::MethodSignatureReader reader(module.pe, module.tables);
    const auto current = reader.read(body);
    const auto& parts = current.signature.children;
    const auto* bytes = module.image.bytes.data();
    if (parts.empty() || expected.size() < 4 || method.signature_size < 4 ||
        !std::equal(expected.begin(), expected.begin() + 3, bytes + offset) ||
        parts.front().file_offset != offset + 3)
        throw metadata::ParseError{3, offset, "dispatch: invalid imported override signature"};
    if (previous) {
        if (!same_parameters(module.image, reader.read(previous), current))
            throw metadata::ParseError{3, offset, "dispatch: class MethodImpl parameter mismatch"};
    } else {
        const auto end = offset + method.signature_size;
        const auto first = parts.size() == 1 ? end : parts[1].file_offset;
        if (expected[3] != 0x1c || first > end || end - first != expected.size() - 4 ||
            !std::equal(expected.begin() + 4, expected.end(), bytes + first))
            throw metadata::ParseError{3, offset, "dispatch: imported MethodImpl parameter mismatch"};
    }
    const auto& result = parts.front();
    const auto type = result.kind == metadata::ElementType::String ? Type{Kind::String}
                                                                   : override_result(module, result);
    if (inherited == type || !module.assignable(inherited, type))
        throw metadata::ParseError{3, offset, "dispatch: invalid imported covariant result"};
    return type;
}

void advance_instance_slot(const Module& module, uint32_t type, const Image& image,
                           const Method& declaration, InstanceSlot& current) {
    // The import binder admits only signatures without image-relative tokens.
    const auto* candidate = matching_method(module, type, declaration, nullptr, &image);
    if (!candidate) return;
    Slot slot;
    slot.nearest = current.nearest;
    slot.target = current.target;
    apply_method(module, *candidate, declaration, slot);
    current = {slot.nearest, slot.target};
}

std::map<uint32_t, uint32_t> virtual_targets(const Module& module, uint32_t method) {
    return build_virtual_targets(module, method, 0);
}

std::map<uint32_t, uint32_t> closed_virtual_targets(const Module& module, uint32_t member,
                                                    std::map<uint32_t, std::vector<Type>>& scopes) {
    return build_virtual_targets(module, member, 0, nullptr, &scopes);
}

std::map<uint32_t, uint32_t> closed_virtual_targets(const Module& module, const metadata::ClosedMethodSpec& slot,
                                                    std::map<uint32_t, std::vector<Type>>& scopes) {
    return build_virtual_targets(module, slot.method_token, 0, nullptr, &scopes, nullptr, &slot);
}

bool interface_implies(const Module& module, uint32_t caller_owner, const std::vector<Type>& caller_args,
                       uint32_t target_owner, const std::vector<Type>& target_args) {
    if (!module.classes.at(caller_owner).is_interface || !module.classes.at(target_owner).is_interface)
        return false;
    if (target_args.empty() && implements(module, caller_owner, target_owner)) return true;
    const auto& tables = module.tables;
    using Node = std::pair<uint32_t, std::vector<Type>>;
    std::set<std::vector<uint64_t>> seen;
    std::vector<Node> queue;
    const auto enqueue = [&](uint32_t owner, std::vector<Type> args) {
        std::vector<uint64_t> key;
        key.reserve(args.size() + 1);
        key.push_back(owner);
        for (const auto type : args) key.push_back((static_cast<uint64_t>(type.kind) << 32) | type.token);
        if (seen.size() < 256 && seen.insert(std::move(key)).second) {
            queue.emplace_back(owner, std::move(args));
        }
    };
    enqueue(caller_owner, caller_args);
    for (size_t i = 0; i < queue.size(); ++i) {
        const auto [owner, args] = queue[i];
        if (owner == target_owner && args == target_args) return true;
        const auto rid = owner & rid_mask;
        std::vector<metadata::TypeNode> nodes;
        if (!args.empty()) nodes = remote_arguments(module, args);
        for (uint32_t row = 1; row <= tables.count(9); ++row) {
            if (tables.get(9, row, 0) != rid) continue;
            const auto coded = tables.get(9, row, 1);
            if (!(coded & 3u)) {
                enqueue(type_def | (coded >> 2), {});
            } else if ((coded & 3u) == 2) {
                const metadata::GenericScope scope{static_cast<uint32_t>(args.size()), 0};
                auto spec = metadata::read_type_spec(module.pe, tables, 0x1b000000u | (coded >> 2), scope);
                if (!nodes.empty()) {
                    spec.type = metadata::generic_detail::substitute_declaring(nodes, {spec.type}, nullptr).front();
                }
                const auto& children = spec.type.children;
                if (spec.type.kind != metadata::ElementType::GenericInst || children.empty() ||
                    children.front().kind != metadata::ElementType::Class ||
                    (children.front().type_token >> 24) != 2) continue;
                const auto parent = children.front().type_token;
                if (!module.classes.at(parent).is_interface) continue;
                std::vector<Type> next;
                next.reserve(children.size() - 1);
                for (size_t j = 1; j < children.size(); ++j) {
                    next.push_back(generic_argument_type(module, children[j]));
                }
                enqueue(parent, std::move(next));
            }
        }
    }
    return false;
}

static bool interface_ancestor(const Module& module, uint32_t caller_owner, uint32_t target_owner) {
    if (!module.classes.at(caller_owner).is_interface || !module.classes.at(target_owner).is_interface)
        return false;
    const auto& tables = module.tables;
    std::set<uint32_t> seen{caller_owner};
    std::vector<uint32_t> queue{caller_owner};
    for (size_t i = 0; i < queue.size(); ++i) {
        const auto owner = queue[i];
        if (owner == target_owner) return true;
        const auto rid = owner & rid_mask;
        for (uint32_t row = 1; row <= tables.count(9); ++row) {
            if (tables.get(9, row, 0) != rid) continue;
            const auto coded = tables.get(9, row, 1);
            uint32_t parent = 0;
            if (!(coded & 3u)) {
                parent = type_def | (coded >> 2);
            } else if ((coded & 3u) == 2) {
                const auto arity = metadata::MethodSignatureReader(module.pe, tables).type_arity(owner);
                const auto spec = metadata::read_type_spec(module.pe, tables, 0x1b000000u | (coded >> 2), {arity, 0});
                if (spec.type.kind == metadata::ElementType::GenericInst && !spec.type.children.empty() &&
                    spec.type.children.front().kind == metadata::ElementType::Class &&
                    (spec.type.children.front().type_token >> 24) == 2) {
                    parent = spec.type.children.front().type_token;
                }
            }
            if (parent && module.classes.at(parent).is_interface && seen.size() < 256 && seen.insert(parent).second) {
                queue.push_back(parent);
            }
        }
    }
    return false;
}

static bool has_boxed_calls(const Plan& plan, const Function& body) {
    for (const auto& site : body.code) {
        if (site.op != 0x6f || site.constraint) continue;
        const auto binding = plan.calls.find(site.operand);
        if (binding != plan.calls.end() && binding->second.owner.kind == Kind::BoxedStruct) return true;
    }
    return false;
}

static bool valid_scope(const Plan& plan, const Function& body, const std::vector<Type>* expected) {
    const auto& types = body.declaring_arguments;
    if (!expected) return !body.owner_instance && types.empty();
    const auto owner = plan.closed_owners.find(body.owner_instance);
    if (!body.owner_instance || owner == plan.closed_owners.end() || types.empty() || types != *expected)
        return false;
    const auto& identity = owner->second.identity;
    if (identity.size() != types.size() + 1 || identity.front() != body.owner) return false;
    for (size_t i = 0; i < types.size(); ++i) {
        const auto arg = types[i];
        if (identity[i + 1] != ((static_cast<uint64_t>(arg.kind) << 32) | arg.token)) return false;
    }
    return true;
}

#include "vm/typed/constrained_instance.inc"

bool valid_closed_dispatch(const Module& module, const Plan& plan, uint32_t member, uint32_t receiver) {
    if ((member >> 24) != 10 || (receiver >> 24) != 2) return false;
    const auto site = plan.calls.find(member);
    const auto slots = plan.overrides.find(member);
    if (site == plan.calls.end() || slots == plan.overrides.end() || slots->second.empty()) return false;
    std::map<uint32_t, std::vector<Type>> scopes;
    const auto expected = build_virtual_targets(module, member, receiver, nullptr, &scopes);
    if (expected.size() != slots->second.size()) return false;
    const auto& call = site->second;
    const auto slot = metadata::close_method_spec(module.pe, module.tables, member);
    if (call.method != slot.method_token || call.owner != Type{Kind::Object, slot.declaring_type} ||
        !call.signature.instance || call.specialization) return false;
    std::optional<ClosedMethod> declaration;
    if (!scopes.empty() || std::all_of(expected.begin(), expected.end(),
                                     [](const auto& row) { return dispatch_fault(row.second) != nullptr; })) {
        declaration = close_interface_slot(module, member);
        if (!indirect::equal(call.signature, declaration->signature)) return false;
    }
    for (const auto& [type, method] : expected) {
        const auto actual = slots->second.find(type);
        if (actual == slots->second.end()) return false;
        const auto context = scopes.find(type);
        if (context == scopes.end()) {
            if (method != actual->second) return false;
            if (!dispatch_fault(method) && !indirect::equal(call.signature, module.signature(method))) return false;
            continue;
        }
        if ((actual->second >> 24) != 0xff) return false;
        const auto code = plan.methods.find(actual->second);
        if (code == plan.methods.end()) return false;
        const auto& body = code->second;
        if (body.origin || body.method != &definition(module, method) || body.owner != module.owners.at(method) ||
            !valid_scope(plan, body, &context->second) || !body.method_arguments.empty() ||
            !indirect::equal(body.signature, call.signature) || body.storage != declaration->storage ||
            body.locals != closed_locals(module, *body.method, {}, context->second) ||
            has_boxed_calls(plan, body)) return false;
    }
    return true;
}

bool valid_closed_dispatch(const Module& module, const Plan& plan, const Function& caller,
                           const Instruction& ins, const Call& call, uint32_t receiver, bool interface_self) {
    const bool synthetic = (ins.operand >> 24) == 0xfd;
    const uint32_t member = synthetic ? call.id : ins.operand;
    if (!caller.method || (member >> 24) != 10 || ins.op != 0x6f || ins.constraint || ins.tail ||
        ins.implementation || call.specialization || !call.signature.instance ||
        ins.il > caller.method->il_size || caller.method->il_size - ins.il < 5) return false;
    const metadata::ByteReader source(module.image.bytes, {caller.method->il_offset, caller.method->il_size});
    const auto at = caller.method->il_offset + ins.il;
    if (source.read8(at) != 0x6f || source.read32(at + 1) != member) return false;
    if (!synthetic && !interface_self) return valid_closed_dispatch(module, plan, member, receiver);
    const auto site = plan.calls.find(ins.operand);
    const auto slots = plan.overrides.find(ins.operand);
    if (site == plan.calls.end() || &site->second != &call || slots == plan.overrides.end() || slots->second.empty())
        return false;
    metadata::ClosedMethodSpec slot{};
    const auto declaration = synthetic
        ? close_interface_slot(module, member, caller.method_arguments, caller.declaring_arguments, &slot)
        : close_interface_slot(module, member, {}, {}, &slot);
    if (call.method != slot.method_token || call.owner != Type{Kind::Object, slot.declaring_type}) return false;
    if (interface_self) {
        if (!caller.signature.instance || caller.origin || !module.classes.at(caller.owner).is_interface ||
            !interface_implies(module, caller.owner, caller.declaring_arguments, slot.declaring_type,
                               declaration.declaring_arguments))
            return false;
    } else if ((receiver >> 24) != 2 || module.classes.at(receiver).is_interface) {
        return false;
    }
    std::map<uint32_t, std::vector<Type>> scopes;
    const uint32_t required = interface_self ? 0u : receiver;
    const auto expected = build_virtual_targets(module, slot.method_token, required, nullptr, &scopes, nullptr, &slot);
    if (expected.size() != slots->second.size()) return false;
    if (!scopes.empty() || std::all_of(expected.begin(), expected.end(),
                                       [](const auto& row) { return dispatch_fault(row.second) != nullptr; })) {
        if (!indirect::equal(call.signature, declaration.signature)) return false;
    }
    for (const auto& [type, method] : expected) {
        const auto actual = slots->second.find(type);
        if (actual == slots->second.end()) return false;
        const auto context = scopes.find(type);
        if (context == scopes.end()) {
            if (method != actual->second) return false;
            if (!dispatch_fault(method) && !indirect::equal(call.signature, module.signature(method))) return false;
            continue;
        }
        if ((actual->second >> 24) != 0xff) return false;
        const auto code = plan.methods.find(actual->second);
        if (code == plan.methods.end()) return false;
        const auto& body = code->second;
        if (body.origin || body.method != &definition(module, method) || body.owner != module.owners.at(method) ||
            !valid_scope(plan, body, &context->second) || !body.method_arguments.empty() ||
            !indirect::equal(body.signature, call.signature) || body.storage != declaration.storage ||
            body.locals != closed_locals(module, *body.method, {}, context->second) ||
            has_boxed_calls(plan, body)) return false;
    }
    return true;
}

std::map<uint32_t, uint32_t> generic_virtual_targets(const Module& module, uint32_t method,
                                                     const metadata::ClosedMethodSpec* binding,
                                                     VirtualScopes* scopes, uint32_t receiver) {
    // Check every override edge, including reabstractions. A hidden
    // newslot is free to introduce its own independent constraints.
    GenericEdges parents;
    const auto targets = build_virtual_targets(module, method, receiver, &parents, scopes, nullptr, binding);
    using Parameter = std::pair<uint32_t, std::multiset<uint32_t>>;
    using Profile = std::map<uint32_t, Parameter>;
    std::map<uint32_t, Profile> profiles;
    profiles.try_emplace(method);
    for (const auto& entry : parents) {
        profiles.try_emplace(entry.first);
        profiles.try_emplace(entry.second);
    }
    const auto& tables = module.tables;
    std::map<uint32_t, Parameter*> relevant;
    for (uint32_t row = 1; row <= tables.count(42); ++row) {
        const auto owner = tables.get(42, row, 2);
        if (!(owner & 1u)) continue;
        auto profile = profiles.find(method_def | (owner >> 1));
        if (profile == profiles.end()) continue;
        auto parameter = profile->second.try_emplace(tables.get(42, row, 0));
        if (!parameter.second)
            throw metadata::ParseError{3, tables.offset(42, row, 0), "duplicate generic virtual parameter"};
        parameter.first->second.first = tables.get(42, row, 1);
        relevant.emplace(row, &parameter.first->second);
    }
    for (uint32_t row = 1; row <= tables.count(44); ++row) {
        const auto entry = relevant.find(tables.get(44, row, 0));
        if (entry != relevant.end()) entry->second->second.insert(tables.get(44, row, 1));
    }
    if (profiles.at(method).empty())
        throw metadata::ParseError{3, definition(module, method).signature_offset, "missing generic virtual parameter"};
    for (const auto& entry : parents) {
        if (profiles.at(entry.first).empty() || profiles.at(entry.first) != profiles.at(entry.second))
            throw metadata::ParseError{3, definition(module, entry.first).signature_offset,
                                       "generic virtual constraint mismatch"};
    }
    return targets;
}

bool valid_virtual_instantiation(const Module& module, const Plan& plan, const Function& caller,
                                 const Instruction& ins, const Call& call, uint32_t receiver) {
    return valid_virtual_instantiation(module, plan, caller, ins, call, receiver, false);
}

bool valid_virtual_instantiation(const Module& module, const Plan& plan, const Function& caller,
                                 const Instruction& ins, const Call& call, uint32_t receiver,
                                 bool interface_self) {
    if (!caller.method || (call.id >> 24) != 43 || ins.constraint || ins.implementation || !call.signature.instance ||
        (ins.op != 0x6f && ins.op != 0x28) || ins.il > caller.method->il_size ||
        caller.method->il_size - ins.il < 5) return false;
    const metadata::ByteReader source(module.image.bytes, {caller.method->il_offset, caller.method->il_size});
    const auto at = caller.method->il_offset + ins.il;
    if (source.read8(at) != ins.op || source.read32(at + 1) != call.id) return false;
    metadata::ClosedMethodSpec slot{};
    const auto closed = close_virtual_method(module, call.id, caller.method_arguments,
                                              caller.declaring_arguments, &slot);
    const auto owner = module.owners.at(closed.method);
    const bool constructed = !closed.declaring_arguments.empty();
    if (constructed) {
        if (interface_self) {
            if (!caller.signature.instance || caller.origin || !module.classes.at(caller.owner).is_interface ||
                !interface_implies(module, caller.owner, caller.declaring_arguments, owner,
                                   closed.declaring_arguments))
                return false;
        } else if ((receiver >> 24) != 2 || module.classes.at(receiver).is_interface) {
            return false;
        }
    }
    if (call.method != closed.method || call.owner != (constructed ? Type{Kind::Object, owner} : module.type(owner)) ||
        call.signature.result != closed.signature.result ||
        call.signature.parameters != closed.signature.parameters) return false;
    VirtualScopes scopes;
    const auto valid_body = [&](uint32_t key, uint32_t token, uint32_t type) {
        const auto found = plan.methods.find(key);
        if ((key >> 24) != 0xff || found == plan.methods.end()) return false;
        const auto& body = found->second;
        const auto scope = scopes.find(type);
        if (!valid_scope(plan, body, scope == scopes.end() ? nullptr : &scope->second)) return false;
        return !body.origin && body.method == &definition(module, token) && body.owner == module.owners.at(token) &&
               body.method_arguments == closed.arguments &&
               (!constructed || body.locals == closed_locals(module, *body.method, closed.arguments,
                                                             body.declaring_arguments)) &&
               body.signature.instance && body.signature.result == closed.signature.result &&
               body.signature.parameters == closed.signature.parameters && body.storage == closed.storage &&
               !has_boxed_calls(plan, body);
    };
    if (ins.op == 0x28)
        return !module.classes.at(module.owners.at(closed.method)).is_interface &&
               !plan.overrides.count(ins.operand) && valid_body(call.specialization, closed.method, 0);
    const auto found = plan.overrides.find(ins.operand);
    if (call.specialization || found == plan.overrides.end() || found->second.empty()) return false;
    const uint32_t required = interface_self ? 0u : receiver;
    const auto expected = generic_virtual_targets(module, closed.method, constructed ? &slot : nullptr,
                                                   &scopes, required);
    if (expected.size() != found->second.size()) return false;
    for (const auto& entry : expected) {
        const auto target = found->second.find(entry.first);
        if (target == found->second.end()) return false;
        if (dispatch_fault(entry.second)) {
            if (target->second != entry.second) return false;
        } else if (!valid_body(target->second, entry.second, entry.first)) return false;
    }
    return true;
}

bool valid_closed_dispatch(const Module& module, uint32_t member, uint32_t receiver,
                           const std::map<uint32_t, uint32_t>& targets) {
    return (member >> 24) == 10 && receiver && !targets.empty() &&
           targets == build_virtual_targets(module, member, receiver);
}

}  // namespace novaclr::vm::typed
