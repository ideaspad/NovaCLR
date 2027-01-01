#include "dispatch_map.h"

#include "assignability.h"
#include "base/kernel.h"
#include "metadata/cli_image.h"
#include "relation_index.h"
#include "signature_modifiers.h"

#include <cstdint>
#include <map>
#include <set>
#include <vector>

namespace novaclr::types {
namespace {

constexpr std::uint32_t rid_mask = 0x00ffffff;
constexpr std::uint32_t interface_type = 0x20;
constexpr std::uint32_t abstract_type = 0x80;
constexpr std::uint32_t sealed_type = 0x100;
constexpr std::uint32_t access_mask = 0x07;
constexpr std::uint32_t public_method = 0x06;
constexpr std::uint32_t static_method = 0x10;
constexpr std::uint32_t final_method = 0x20;
constexpr std::uint32_t virtual_method = 0x40;
constexpr std::uint32_t new_slot = 0x100;
constexpr std::uint32_t abstract_method = 0x400;

[[noreturn]] void reject(Error code, const char* reason, std::uint32_t token) {
    throw Failure{code, reason, unknown_offset, unknown_offset, token};
}

std::uint32_t type_token(std::uint32_t coded) {
    constexpr std::uint32_t tags[] = {0x02000000, 0x01000000, 0x1b000000};
    if ((coded & 3) == 3 || (coded >> 2) == 0) {
        reject(Error::BadImage, "Invalid dispatch type reference", 0);
    }
    return tags[coded & 3] | (coded >> 2);
}

std::uint32_t method_token(std::uint32_t coded) {
    return ((coded & 1) ? 0x0a000000u : 0x06000000u) | (coded >> 1);
}

bool same_shape(const BindingScope& scope, const MethodInstance& a, const MethodInstance& b) {
    return ((a.flags ^ b.flags) & static_method) == 0 && a.result == b.result &&
           a.parameters == b.parameters && a.arguments == b.arguments &&
           same_modifiers(scope, a.definition, b.definition);
}

// Closed equality cannot distinguish M<T>(T) from M<T>(int) when T is int.
// Type variables have already been substituted in the two owners. Preserve
// method variables at their exact positions, including below refs and arrays.
bool has_method_variable(const metadata::TypeSignature& type) {
    if (type.element == 0x1e) {
        return true;
    }
    for (const auto& child : type.children) {
        if (has_method_variable(child)) {
            return true;
        }
    }
    return false;
}

bool same_variables(const metadata::TypeSignature& a, const metadata::TypeSignature& b) {
    if (a.element == 0x1e || b.element == 0x1e) {
        return a.element == b.element && a.index == b.index;
    }
    if (a.element != b.element || a.children.size() != b.children.size()) {
        return !has_method_variable(a) && !has_method_variable(b);
    }
    for (std::size_t i = 0; i < a.children.size(); ++i) {
        if (!same_variables(a.children[i], b.children[i])) {
            return false;
        }
    }
    return true;
}

bool same_generic_signature(Bytes declaration, Bytes body) {
    const auto a = metadata::parse_signature(declaration, metadata::SignatureKind::MethodDef);
    const auto b = metadata::parse_signature(body, metadata::SignatureKind::MethodDef);
    if (a.generic_count != b.generic_count || a.calling_convention != b.calling_convention ||
        a.parameters.size() != b.parameters.size() || !same_variables(a.return_type, b.return_type)) {
        return false;
    }
    for (std::size_t i = 0; i < a.parameters.size(); ++i) {
        if (!same_variables(a.parameters[i], b.parameters[i])) {
            return false;
        }
    }
    return true;
}

class Lookup {
public:
    Lookup(InstantiationTable& instances, std::uint32_t& limit)
        : instances_(instances), remaining_(limit) {}

    DispatchTarget resolve(MethodId declaration, TypeId receiver, DispatchKind kind) {
        const auto& slot = instances_.method(declaration);
        const bool is_interface = (attributes(slot.owner) & interface_type) != 0;
        const bool is_static = kind == DispatchKind::StaticInterface;
        TypeId first = receiver;
        const bool vector = instances_.type(receiver).element == 0x1d;
        if (vector) {
            // A vector is concrete but does not have its own TypeDef. Walk
            // inherited class slots from System.Array. The original closed
            // receiver remains part of the key and is passed unchanged.
            if (!instances_.scope().core_library() ||
                (kind != DispatchKind::Virtual && kind != DispatchKind::ConstrainedReference) ||
                !(slot.flags & virtual_method) || (slot.flags & static_method)) {
                reject(Error::Unsupported, "Expected an inherited array class slot", slot.definition.token);
            }
            first = instances_.base_type(receiver);
            // System.Array's actual InterfaceImpl rows have ordinary class
            // mappings. Synthetic SZ-array interfaces are assignable without
            // providing such a slot. Map only the five authenticated generic
            // interfaces onto CoreLib System.SZArrayHelper<T> bodies.
            if (is_interface && !interfaces({first}, slot.owner).count(slot.owner)) {
                if (!is_szarray_generic_interface(instances_, slot.owner)) {
                    reject(Error::Unsupported, "Array interface needs an explicit implementation",
                           slot.definition.token);
                }
                return szarray_helper_target(declaration, receiver, kind);
            }
            if (!is_interface && slot.owner != first && slot.owner != instances_.primitive(0x1c)) {
                reject(Error::ResolutionFailed, "Unrelated array class declaration", slot.definition.token);
            }
        }
        const auto receiver_flags = attributes(first);
        if ((receiver_flags & interface_type) || (!vector && !is_static && (receiver_flags & abstract_type)) ||
            ((slot.flags & static_method) != 0) != is_static ||
            (is_static && !is_interface)) {
            reject(Error::BadArgument, "Invalid dispatch receiver or call kind", slot.definition.token);
        }
        if ((is_interface || !slot.arguments.empty()) && !(slot.flags & virtual_method)) {
            reject(Error::Unsupported, "Unsupported dispatch declaration", slot.definition.token);
        }

        // Interface binding belongs to the class that introduces the interface.
        // A descendant that merely hides its method cannot rebind this mapping.
        std::vector<TypeId> derived;
        std::set<TypeId> visited;
        MethodId target = declaration;
        std::map<TypeId, MethodId> class_links;
        bool explicit_implementation = false;
        bool inherited_implementation = false;
        for (TypeId current = first;; current = instances_.base_type(current)) {
            spend(slot.definition.token);
            if (!current) {
                if (is_interface && inherited_implementation) {
                    return default_target(derived, declaration, kind);
                }
                reject(Error::ResolutionFailed, "Receiver does not implement the declaration",
                       slot.definition.token);
            }
            if (!visited.insert(current).second || (attributes(current) & interface_type)) {
                reject(Error::BadImage, "Invalid dispatch inheritance chain", slot.definition.token);
            }
            if (!is_interface && current == slot.owner) {
                break;
            }
            const auto binding = !is_interface || inherited_implementation
                ? declaration : interface_slot(current, declaration, is_static);
            if (binding) {
                declaration = binding;
            }
            const MethodId mapped = explicit_target(current, declaration, is_interface);
            if (mapped && is_static && !interface_slot(current, declaration, true)) {
                reject(Error::BadImage, "Static mapping lacks matching interface", slot.definition.token);
            }
            if (is_interface && binding) {
                target = mapped;
                explicit_implementation = mapped != 0;
                if (!target && !is_static) {
                    target = matching_virtual(current, declaration, true);
                }
                if (target) {
                    break;
                }
                // A local TypeDef base can supply a concrete class method even
                // when the directory carries no framework grant. Selecting
                // a default still needs the complete verified hierarchy.
                const auto source = instances_.type(current).definition;
                const auto base = image(source).tables().column(source.token, 3);
                const bool local_base = base != 0 && (base & 3u) == 0;
                if ((is_static || !local_base) && !instances_.scope().core_library()) {
                    reject(Error::Unsupported, "Default dispatch requires a verified instance hierarchy",
                           slot.definition.token);
                }
                // A class can introduce an interface whose ordinary public
                // implementation is inherited from its base class.
                inherited_implementation = true;
            }
            if (mapped && !is_interface) {
                class_links.emplace(current, mapped);
            } else if (mapped) {
                reject(Error::Unsupported, "Indirect interface remapping is not supported",
                       slot.definition.token);
            }
            derived.push_back(current);
        }

        if (!is_static && (instances_.method(target).flags & virtual_method)) {
            const TypeId owner = instances_.method(target).owner;
            if (is_interface) {
                for (TypeId sub = first; sub; sub = instances_.base_type(sub)) {
                    spend(instances_.method(target).definition.token);
                    if (sub == owner) {
                        if (explicit_target(owner, target, false)) {
                            reject(Error::Unsupported, "Class MethodImpl remaps an interface implementation",
                                   instances_.method(target).definition.token);
                        }
                        break;
                    }
                    if (const MethodId mapped = explicit_target(sub, target, false)) {
                        class_links.emplace(sub, mapped);
                    }
                }
            }
            if (!derived.empty() && !instances_.type(owner).arguments.empty()) {
                // Two distinct open declarations can acquire the same shape
                // after substitution. Do not guess which one a reuse slot overrides.
                matching_virtual(owner, target, false);
            }
            for (auto it = derived.rbegin(); it != derived.rend(); ++it) {
                const MethodId candidate = matching_virtual(*it, target, false);
                // Admit a class link only if the ordinary reuse slot selects
                // that exact local body as well. A name or signature alone
                // does not authorize indirect remapping.
                const auto link = class_links.find(*it);
                if (link != class_links.end()) {
                    if (candidate != link->second || (instances_.method(candidate).flags & new_slot)) {
                        reject(Error::Unsupported, "Class MethodImpl remaps a different slot",
                               instances_.method(link->second).definition.token);
                    }
                    class_links.erase(link);
                    explicit_implementation = true;
                }
                if (!candidate) {
                    continue;
                }
                if (instances_.method(candidate).flags & new_slot) {
                    // Further ordinary overrides belong to the new slot.
                    break;
                }
                if (instances_.method(target).flags & final_method) {
                    reject(Error::BadImage, "Cannot override a final slot",
                           instances_.method(candidate).definition.token);
                }
                target = candidate;
            }
        }
        if (!class_links.empty()) {
            reject(Error::Unsupported, "Class MethodImpl crosses a hidden slot", slot.definition.token);
        }
        const auto& method = instances_.method(target);
        if (method.flags & abstract_method) {
            reject(Error::Unsupported, "Abstract dispatch target requires runtime resolution",
                   method.definition.token);
        }
        return {target, action(kind, method.owner == receiver), explicit_implementation};
    }

private:
    void spend(std::uint32_t token) {
        if (remaining_ == 0) {
            reject(Error::LimitExceeded, "Dispatch metadata budget exceeded", token);
        }
        --remaining_;
    }

    DispatchTarget szarray_helper_target(MethodId declaration, TypeId receiver, DispatchKind kind) {
        const auto& slot = instances_.method(declaration);
        const auto& vector = instances_.type(receiver);
        if (vector.open_definition || vector.arguments.size() != 1) {
            reject(Error::BadImage, "Invalid array dispatch receiver", slot.definition.token);
        }
        if (!slot.arguments.empty()) {
            reject(Error::Unsupported, "Generic array interface method is unsupported",
                   slot.definition.token);
        }
        const auto core = instances_.scope().core_library();
        if (!core || !instances_.scope().is_framework(*core)) {
            reject(Error::Unsupported, "Array interface dispatch requires an authenticated core library",
                   slot.definition.token);
        }
        const TypeId elem_actual = vector.arguments.front();
        const TypeId elem_iface = instances_.type(slot.owner).arguments.front();
        if (is_byref_like(instances_, elem_actual) || is_byref_like(instances_, elem_iface)) {
            reject(Error::BadImage, "Byref-like array interface element", slot.definition.token);
        }
        if (elem_actual != elem_iface) {
            if (!can_cast(instances_, receiver, slot.owner)) {
                reject(Error::ResolutionFailed, "Receiver does not implement the declaration",
                       slot.definition.token);
            }
            if (instances_.is_value_type(elem_actual) || instances_.is_value_type(elem_iface) ||
                !compatible(instances_, elem_actual, elem_iface)) {
                reject(Error::Unsupported, "Array interface covariance requires compatible reference elements",
                       slot.definition.token);
            }
        }
        const TypeId helper_type = instances_.core_type("SZArrayHelper");
        const auto& helper = instances_.type(helper_type);
        const auto helper_flags = attributes(helper_type);
        if (helper.element || helper.open_definition || !helper.arguments.empty() ||
            helper.definition.image != *core || instances_.is_value_type(helper_type) ||
            (helper_flags & (interface_type | abstract_type | sealed_type)) != sealed_type) {
            reject(Error::BadImage, "Invalid System.SZArrayHelper declaration", slot.definition.token);
        }
        const auto& core_image = instances_.scope().image(*core);
        const auto& tables = core_image.tables();
        const auto slot_name = image(slot.definition).method(slot.definition.token).name;
        const auto end = (helper.definition.token & rid_mask) == tables.rows(2)
            ? tables.rows(6) + 1 : tables.column(helper.definition.token + 1, 5);
        MethodId result = 0;
        for (auto i = tables.column(helper.definition.token, 5); i < end; ++i) {
            const auto token = 0x06000000u | i;
            spend(token);
            const auto info = core_image.method(token);
            if ((info.flags & (static_method | virtual_method | abstract_method)) ||
                info.name != slot_name) {
                continue;
            }
            const auto sig = metadata::parse_signature(info.signature, metadata::SignatureKind::MethodDef);
            if (sig.generic_count != 1 || sig.parameters.size() != slot.parameters.size()) {
                continue;
            }
            const auto candidate = instances_.instantiate_method(helper_type, token, {elem_iface});
            const auto& body = instances_.method(candidate);
            if (((body.flags ^ slot.flags) & static_method) == 0 &&
                body.result == slot.result && body.parameters == slot.parameters &&
                same_modifiers(instances_.scope(), body.definition, slot.definition)) {
                if (result) {
                    reject(Error::Unsupported, "Ambiguous array helper method", token);
                }
                result = candidate;
            }
        }
        if (!result) {
            reject(Error::Unsupported, "Array interface method has no helper body", slot.definition.token);
        }
        validate_method_constraints(instances_, result);
        return {result, action(kind, false), true};
    }

    static ReceiverAction action(DispatchKind kind, bool local) {
        switch (kind) {
        case DispatchKind::Virtual: return ReceiverAction::Object;
        case DispatchKind::BoxedValue: return local ? ReceiverAction::Unbox : ReceiverAction::Object;
        case DispatchKind::ConstrainedReference: return ReceiverAction::Dereference;
        case DispatchKind::ConstrainedValue: return local ? ReceiverAction::BorrowValue : ReceiverAction::Box;
        case DispatchKind::StaticInterface: return ReceiverAction::None;
        }
        throw Failure{Error::BadArgument, "Unknown dispatch kind"};
    }

    const metadata::CliImage& image(Definition definition) const {
        return instances_.scope().image(definition.image);
    }

    std::uint32_t attributes(TypeId id) const {
        const auto def = instances_.type(id).definition;
        if (!def.token) {
            reject(Error::Unsupported, "Dispatch requires a nominal type", def.token);
        }
        return image(def).tables().column(def.token, 0);
    }

    // Walk exact closed InterfaceImpl edges. A variance conversion or an
    // equal signature on another interface does not establish precedence.
    std::set<TypeId> interfaces(std::vector<TypeId> pending, TypeId stop = 0,
                                std::vector<TypeId>* ordered = nullptr) {
        std::set<TypeId> seen;
        while (!pending.empty()) {
            const auto owner = pending.back();
            pending.pop_back();
            const auto def = instances_.type(owner).definition;
            const auto& tables = image(def).tables();
            const auto& rows = instances_.relations(def.image).interfaces;
            rows.visit(def.token & rid_mask, [&](std::uint32_t row) {
                spend(row);
                if (stop && seen.count(stop)) {
                    return;
                }
                const auto id = instances_.bind_type_in(owner, type_token(tables.column(row, 1)));
                if (!(attributes(id) & interface_type)) {
                    reject(Error::BadImage, "InterfaceImpl names a non-interface type", row);
                }
                if (seen.insert(id).second) {
                    if (ordered) {
                        ordered->push_back(id);
                    }
                    pending.push_back(id);
                }
            });
            if (stop && seen.count(stop)) {
                break;
            }
        }
        return seen;
    }

    MethodId interface_slot(TypeId owner, MethodId requested, bool is_static) {
        const auto id = instances_.method(requested).owner;
        const bool allow_variant = !is_static && !instances_.type(id).arguments.empty();
        std::vector<TypeId> ordered;
        if (interfaces({owner}, id, allow_variant ? &ordered : nullptr).count(id)) {
            return requested;
        }
        // Match the first compatible map entry at this class level only
        // after excluding an exact entry. TypeId order is allocation order.
        for (const auto candidate : ordered) {
            if (instances_.type(candidate).definition != instances_.type(id).definition) {
                continue;
            }
            spend(instances_.method(requested).definition.token);
            if (const auto slot = variant_interface_slot(instances_, requested, candidate)) {
                return slot;
            }
        }
        return 0;
    }

    DispatchTarget default_target(const std::vector<TypeId>& chain, MethodId declaration,
                                  DispatchKind kind) {
        const auto& slot = instances_.method(declaration);
        std::map<TypeId, MethodId> candidates;
        if (!(slot.flags & abstract_method)) {
            candidates.emplace(slot.owner, declaration);
        }
        for (const auto owner : interfaces(chain)) {
            if (owner == slot.owner) {
                continue;
            }
            const auto body = explicit_target(owner, declaration);
            if (body) {
                candidates.emplace(owner, body);
            }
        }

        // A default only survives if no other provider inherits its owner.
        // Keep abstract overrides during this pass: reabstraction suppresses
        // the inherited body even though it cannot be an executable target.
        std::set<TypeId> hidden;
        for (const auto& candidate : candidates) {
            const auto ancestors = interfaces({candidate.first});
            if (ancestors.count(candidate.first) ||
                (candidate.first != slot.owner && !ancestors.count(slot.owner))) {
                reject(Error::BadImage, "Invalid default interface inheritance", slot.definition.token);
            }
            hidden.insert(ancestors.begin(), ancestors.end());
        }
        MethodId winner = 0;
        for (const auto& candidate : candidates) {
            if (hidden.count(candidate.first)) {
                continue;
            }
            if (winner) {
                reject(Error::Unsupported, "Ambiguous default interface implementation", slot.definition.token);
            }
            winner = candidate.second;
        }
        if (!winner || (instances_.method(winner).flags & abstract_method)) {
            reject(Error::Unsupported, "Missing or reabstracted default interface method", slot.definition.token);
        }
        return {winner, action(kind, false), winner != declaration};
    }

    struct Contract {
        std::vector<std::uint32_t> flags;
        std::vector<std::set<std::pair<TypeId, bool>>> bounds;
    };

    Contract constraints(MethodId id) {
        const auto& method = instances_.method(id);
        const auto def = method.definition;
        const auto& rows = image(def).tables();
        const auto& index = instances_.relations(def.image);
        Contract result;
        index.parameters.visit(((def.token & rid_mask) << 1) | 1u, [&](std::uint32_t param) {
            spend(param);
            const auto mask = rows.column(param, 1);
            if (rows.column(param, 0) != result.flags.size() || (mask & ~0x3cu) || (mask & 12) == 12) {
                reject(Error::BadImage, "Invalid virtual method parameter", param);
            }
            result.flags.push_back(mask);
            auto& bounds = result.bounds.emplace_back();
            index.constraints.visit(param & rid_mask, [&](std::uint32_t row) {
                spend(row);
                const auto token = type_token(rows.column(row, 1));
                TypeId bound = 0;
                bool unmanaged = false;
                if ((token >> 24) == 27) {
                    const auto sig = metadata::parse_signature(rows.blob(rows.column(token, 0)),
                                                                metadata::SignatureKind::TypeSpec);
                    const auto& t = sig.return_type;
                    if (!t.modifiers.empty()) {
                        if (!instances_.unmanaged_constraint(def.image, mask, t)) {
                            reject(Error::Unsupported, "Unknown virtual method constraint modifier", row);
                        }
                        bound = instances_.core_type("ValueType");
                        unmanaged = true;
                    }
                }
                if (!bound) {
                    bound = instances_.bind_type(id, token);
                }
                if (!bounds.emplace(bound, unmanaged).second) {
                    reject(Error::BadImage, "Duplicate virtual method constraint", row);
                }
            });
        });
        if (result.flags.size() != method.arguments.size()) {
            reject(Error::BadImage, "Invalid generic virtual method arity", def.token);
        }
        return result;
    }

    void equal_contracts(MethodId declaration, MethodId body, std::uint32_t row) {
        const auto slot = constraints(declaration);
        const auto target = constraints(body);
        if (slot.flags != target.flags || slot.bounds != target.bounds) {
            reject(Error::BadImage, "Generic virtual method constraint mismatch", row);
        }
    }

    bool is_strict_base(TypeId ancestor, TypeId descendant, std::uint32_t token) {
        std::set<TypeId> seen;
        for (TypeId cur = instances_.base_type(descendant); cur; cur = instances_.base_type(cur)) {
            spend(token);
            if (!seen.insert(cur).second || (attributes(cur) & interface_type)) {
                reject(Error::BadImage, "Invalid dispatch inheritance chain", token);
            }
            if (cur == ancestor) {
                return true;
            }
        }
        return false;
    }

    MethodId explicit_target(TypeId owner, MethodId declaration, bool interface_only = false) {
        const auto def = instances_.type(owner).definition;
        const auto& tables = image(def).tables();
        MethodId result = 0;
        const auto& rows = instances_.relations(def.image).implementations;
        const auto& slot_method = instances_.method(declaration);
        const auto requested = image(slot_method.definition).method(slot_method.definition.token);
        rows.visit(def.token & rid_mask, [&](std::uint32_t row) {
            spend(row);
            const auto reference = method_token(tables.column(row, 2));
            const bool member_ref = (reference >> 24) == 10;
            const auto blob = tables.blob(tables.column(reference, member_ref ? 2 : 4));
            const auto kind = member_ref ? metadata::SignatureKind::MemberRef
                                         : metadata::SignatureKind::MethodDef;
            const auto sig = metadata::parse_signature(blob, kind);
            if (sig.kind == metadata::SignatureKind::Field) {
                reject(Error::BadImage, "MethodImpl declaration is a field", row);
            }
            // Instance and static slots are disjoint. In particular, an
            // instance lookup must not try to close generic static members
            // using the empty method context of a MethodImpl row.
            const bool is_static = (slot_method.flags & static_method) != 0;
            if (((sig.calling_convention & 0x20) != 0) == is_static) {
                return;
            }
            // Arity is part of the slot key. In particular, an unrelated
            // generic instance declaration must not be closed in a
            // non-generic slot's empty method context.
            if (sig.generic_count != slot_method.arguments.size() ||
                sig.parameters.size() != slot_method.parameters.size() ||
                (is_static && tables.string(tables.column(reference, member_ref ? 1 : 3)) != requested.name)) {
                return;
            }
            const auto bind = [&](std::uint32_t token) {
                return slot_method.arguments.empty() ? instances_.bind_method_in(owner, token)
                    : instances_.bind_method_impl(owner, token, declaration);
            };
            const MethodId declared = bind(reference);
            const auto& slot = instances_.method(declared);
            if (!(attributes(slot.owner) & interface_type)) {
                if (interface_only) {
                    // Defer class MethodImpl validation until the interface
                    // call resolves to its concrete implementing class method.
                    return;
                }
                // Distinct new slots on the same closed class cannot alias.
                // A MethodImpl for one of them does not remap the other.
                constexpr auto fresh = virtual_method | new_slot;
                if (slot.owner == slot_method.owner && slot.definition.token != slot_method.definition.token &&
                    (slot.flags & fresh) == fresh && (slot_method.flags & fresh) == fresh) {
                    return;
                }
                // A non-generic virtual newslot introduced strictly below
                // slot.owner occupies a fresh vtable slot disjoint from any
                // slot declared on slot.owner (e.g. ~T() -> Object::Finalize
                // cannot remap a derived class's newslot Dispose/get_Current),
                // provided the MethodImpl body is not the slot itself.
                if (!is_static && slot.arguments.empty() && slot_method.arguments.empty() &&
                    (slot_method.flags & fresh) == fresh &&
                    is_strict_base(slot.owner, slot_method.owner, row)) {
                    const MethodId body = bind(method_token(tables.column(row, 1)));
                    if (body != declaration) {
                        return;
                    }
                }
                if (declared != declaration || is_static || !slot.arguments.empty()) {
                    reject(Error::Unsupported, "Indirect class MethodImpl requires a slot proof", row);
                }
                const auto body = bind(method_token(tables.column(row, 1)));
                const auto& method = instances_.method(body);
                if (result || method.owner != owner || slot.owner == owner ||
                    !(slot.flags & virtual_method) || (slot.flags & final_method) ||
                    !(method.flags & virtual_method) || !same_shape(instances_.scope(), method, slot)) {
                    reject(Error::BadImage, "Invalid or duplicate class MethodImpl", row);
                }
                const auto access = slot.flags & access_mask;
                if ((method.flags & (abstract_method | new_slot)) ||
                    (method.flags & access_mask) != access || (access != 4 && access != public_method)) {
                    reject(Error::Unsupported, "Class MethodImpl requires a direct visible reuse slot", row);
                }
                result = body;
                return;
            }
            if (declared != declaration) {
                return;
            }
            const MethodId body = bind(method_token(tables.column(row, 1)));
            const auto& method = instances_.method(body);
            if (result || method.owner != owner || !same_shape(instances_.scope(), method, slot) ||
                !(method.flags & (virtual_method | static_method))) {
                reject(Error::BadImage, "Invalid or duplicate interface MethodImpl", row);
            }
            if (!slot_method.arguments.empty() && !same_generic_signature(
                    requested.signature, image(method.definition).method(method.definition.token).signature)) {
                reject(Error::BadImage, "MethodImpl generic parameters do not match the slot", row);
            }
            if (!slot_method.arguments.empty() &&
                instances_.type(slot_method.arguments.front()).element == 0x1e) {
                equal_contracts(declaration, body, row);
            }
            result = body;
        });
        return result;
    }

    MethodId matching_virtual(TypeId owner, MethodId declaration, bool implementation) {
        const auto& slot = instances_.method(declaration);
        const auto declaration_info = image(slot.definition).method(slot.definition.token);
        const auto name = declaration_info.name;
        const auto def = instances_.type(owner).definition;
        const auto& module = image(def);
        const auto& tables = module.tables();
        const auto end = (def.token & rid_mask) == tables.rows(2)
            ? tables.rows(6) + 1 : tables.column(def.token + 1, 5);
        MethodId result = 0;
        for (auto i = tables.column(def.token, 5); i < end; ++i) {
            const auto token = 0x06000000u | i;
            spend(token);
            const auto info = module.method(token);
            if (!(info.flags & virtual_method) || (info.flags & static_method) ||
                (implementation && (info.flags & access_mask) != public_method) || info.name != name) {
                continue;
            }
            const auto signature = metadata::parse_signature(info.signature, metadata::SignatureKind::MethodDef);
            if (signature.generic_count != slot.arguments.size() || signature.parameters.size() != slot.parameters.size()) {
                continue;
            }
            // Ordinary C# overloads may become indistinguishable after a
            // concrete substitution (for example M<T>(T) and M<T>(int)).
            if (!slot.arguments.empty() && !same_generic_signature(declaration_info.signature, info.signature)) {
                continue;
            }
            const auto candidate = slot.arguments.empty() ? instances_.declared_method(owner, token)
                                                          : instances_.bind_method_impl(owner, token, declaration);
            if (same_shape(instances_.scope(), instances_.method(candidate), slot)) {
                if (!slot.arguments.empty() && instances_.type(slot.arguments.front()).element == 0x1e) {
                    equal_contracts(declaration, candidate, token);
                }
                if (result) {
                    reject(Error::Unsupported, "Overlapping closed virtual signatures", token);
                }
                result = candidate;
            }
        }
        return result;
    }

    InstantiationTable& instances_;
    std::uint32_t& remaining_;
};

}  // namespace

// A generic virtual slot is chosen before the caller's concrete method
// arguments are applied. Only stable metadata and the receiver action
// escape the scratch scope. No temporary TypeId or MethodId is retained.
class InstanceSlotProof {
public:
    static DispatchTarget resolve(InstantiationTable& instances, MethodId declaration,
                                  TypeId receiver, DispatchKind kind, std::uint32_t& remaining) {
        const auto& slot = instances.method(declaration);
        Definition definition{};
        ReceiverAction action{};
        bool mapped = false;
        {
            const InstantiationTable::FormalSlot proof(instances, slot.owner, slot.definition.token);
            const auto target = Lookup(instances, remaining).resolve(proof.declaration, receiver, kind);
            definition = instances.method(target.method).definition;
            action = target.receiver;
            mapped = target.explicit_implementation;
        }
        const auto target = Lookup(instances, remaining).resolve(declaration, receiver, kind);
        const auto& body = instances.method(target.method);
        if (body.definition != definition || action != target.receiver ||
            mapped != target.explicit_implementation || slot.arguments != body.arguments) {
            reject(Error::Unsupported, "Closed virtual target differs from its formal slot", slot.definition.token);
        }
        return target;
    }
};

DispatchTarget resolve_dispatch(InstantiationTable& instances, MethodId declaration,
                                TypeId receiver, DispatchKind kind, std::uint32_t work_limit) {
    const auto& slot = instances.method(declaration);
    if (!slot.arguments.empty()) {
        if (kind != DispatchKind::StaticInterface) {
            return InstanceSlotProof::resolve(instances, declaration, receiver, kind, work_limit);
        }
        verify_static_witness(instances, slot.owner, slot.definition.token, receiver, work_limit);
    }
    return Lookup(instances, work_limit).resolve(declaration, receiver, kind);
}

void verify_static_witness(InstantiationTable& instances, TypeId contract, std::uint32_t token,
                           TypeId receiver, std::uint32_t& remaining) {
    const InstantiationTable::FormalSlot proof(instances, contract, token);
    Lookup(instances, remaining).resolve(proof.declaration, receiver, DispatchKind::StaticInterface);
}

MethodId resolve_static_slot(InstantiationTable& instances, MethodId declaration,
                             TypeId receiver, std::uint32_t& remaining) {
    return Lookup(instances, remaining).resolve(declaration, receiver, DispatchKind::StaticInterface).method;
}

bool is_szarray_helper_dispatch(const InstantiationTable& table,
                                MethodId declaration, MethodId target) {
    if (!declaration || !target) {
        return false;
    }
    const auto core = table.scope().core_library();
    if (!core || !table.scope().is_framework(*core)) {
        return false;
    }
    const auto& slot = table.method(declaration);
    const auto& body = table.method(target);
    if (!slot.arguments.empty() || body.arguments.size() != 1 ||
        (slot.flags & static_method) || !(slot.flags & virtual_method) ||
        (body.flags & (static_method | virtual_method | abstract_method)) ||
        !is_szarray_generic_interface(table, slot.owner)) {
        return false;
    }
    const auto& iface = table.type(slot.owner);
    if (iface.arguments.size() != 1 || iface.arguments.front() != body.arguments.front()) {
        return false;
    }
    const auto& helper = table.type(body.owner);
    const auto expected = table.scope().find_type(*core, "System", "SZArrayHelper");
    if (helper.element || helper.open_definition || !helper.arguments.empty() ||
        helper.definition != expected || body.definition.image != *core) {
        return false;
    }
    if (body.result != slot.result || body.parameters != slot.parameters ||
        !same_modifiers(table.scope(), body.definition, slot.definition)) {
        return false;
    }
    const auto& core_image = table.scope().image(*core);
    return core_image.method(body.definition.token).name ==
           core_image.method(slot.definition.token).name;
}

}  // namespace novaclr::types
