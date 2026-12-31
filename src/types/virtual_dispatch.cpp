#include "dispatch_map.h"

#include "assignability.h"
#include "metadata/cli_image.h"
#include "relation_index.h"

#include <map>
#include <numeric>

namespace novaclr::types {
namespace {

using Index = std::uint32_t;
using Order = std::vector<Index>;

// Each entry describes a suffix from one closed owner to the declaration.
// Empty means no path. A pending entry detects an inheritance cycle.
struct Suffix {
    bool pending = true;
    Order order;
};

class OwnerMap {
public:
    OwnerMap(InstantiationTable& table, TypeId contract, Index& remaining)
        : table_(table), contract_(contract), declaration_(table.type(contract).definition),
          arity_(table.type(contract).arguments.size()), remaining_(remaining) {}

    std::optional<Order> find(TypeId owner) {
        if (!declaration_.token || !arity_ || table_.type(owner).arguments.size() != arity_) {
            return {};
        }
        const auto& rows = table_.scope().image(declaration_.image).tables();
        interface_ = (rows.column(declaration_.token, 0) & 0x20) != 0;
        auto& answer = visit(owner, 0);
        if (!proven_ || answer.empty()) {
            return {};
        }
        return std::move(answer);
    }

private:
    void charge(std::size_t amount) {
        if (amount > remaining_) {
            remaining_ = 0;
            throw Failure{Error::LimitExceeded, "Virtual owner mapping work limit"};
        }
        remaining_ -= static_cast<Index>(amount);
    }

    Order& visit(TypeId owner, Index depth) {
        charge(1);
        if (depth >= 64) {
            throw Failure{Error::LimitExceeded, "Virtual owner mapping depth limit"};
        }
        const auto& current = table_.type(owner);
        const auto def = current.definition;
        auto entry = paths_.try_emplace(owner);
        auto& suffix = entry.first->second;
        if (!entry.second) {
            if (suffix.pending) {
                throw Failure{Error::BadImage, "Cyclic virtual owner hierarchy",
                              unknown_offset, unknown_offset, def.token, 0, def.image};
            }
            return suffix.order;
        }

        if (!def.token || current.open_definition) {
            proven_ = false;
        } else if (def == declaration_) {
            // A variant interface match alone cannot identify owner variables.
            if (owner != contract_) {
                proven_ = false;
            } else {
                charge(arity_);
                suffix.order.resize(arity_);
                std::iota(suffix.order.begin(), suffix.order.end(), Index{0});
            }
        } else {
            const auto& rows = table_.scope().image(def.image).tables();
            const auto extend = [&](Index coded) {
                charge(1);
                if (!proven_) return;
                const Index tag = coded & 3;
                if (tag == 3 || !(coded >> 2)) {
                    throw Failure{Error::BadImage, "Invalid virtual owner edge",
                                  unknown_offset, unknown_offset, def.token, 0, def.image};
                }
                constexpr Index tokens[] = {0x02000000, 0x01000000, 0x1b000000};
                const auto token = tokens[tag] | (coded >> 2);
                const auto parent = table_.bind_type_in(owner, token);
                const auto& order = visit(parent, depth + 1);
                if (!proven_ || order.empty()) return;
                if (tag != 2 || current.arguments.size() != arity_) {
                    proven_ = false;
                    return;
                }
                const auto bytes = rows.blob(rows.column(token, 0));
                charge(bytes.size);
                const auto edge = metadata::parse_signature(bytes, metadata::SignatureKind::TypeSpec);
                proven_ = compose(edge.return_type, current, table_.type(parent), order, suffix.order);
            };
            const auto base = rows.column(def.token, 3);
            if (base) extend(base);
            if (interface_ && proven_) {
                table_.relations(def.image).interfaces.visit(def.token & 0x00ffffff, [&](Index row) {
                    extend(rows.column(row, 1));
                });
            }
        }
        suffix.pending = false;
        return suffix.order;
    }

    // A : B<!1,!0> maps B's first parameter to A's second, independently
    // of whether both have closed over the very same type.
    bool compose(const metadata::TypeSignature& edge, const TypeInstance& child, const TypeInstance& parent,
                 const Order& source, Order& result) {
        if (edge.element != 0x15 || edge.generic_kind != 0x12 || !edge.modifiers.empty() ||
            edge.children.size() != arity_ || parent.arguments.size() != arity_ || source.size() != arity_) {
            return false;
        }
        charge(arity_);
        Order order(arity_, unknown_offset);
        for (std::size_t i = 0; i < arity_; ++i) {
            const auto& term = edge.children[i];
            if (term.element != 0x13 || !term.modifiers.empty() || term.index >= arity_ ||
                order[term.index] != unknown_offset || parent.arguments[i] != child.arguments[term.index]) {
                return false;
            }
            order[term.index] = source[i];
        }
        if (!result.empty()) {
            return result == order;
        }
        result = std::move(order);
        return true;
    }

    InstantiationTable& table_;
    TypeId contract_;
    Definition declaration_;
    std::size_t arity_;
    Index& remaining_;
    std::map<TypeId, Suffix> paths_;
    bool interface_ = false;
    bool proven_ = true;
};

}  // namespace

std::optional<std::vector<std::uint32_t>> virtual_owner_map(InstantiationTable& table,
    MethodId declaration, MethodId target, std::uint32_t& remaining_work) {
    const auto& from = table.method(declaration);
    const auto& to = table.method(target);
    if (from.arguments.empty() || from.arguments != to.arguments || ((from.flags | to.flags) & 0x10) ||
        !(from.flags & to.flags & 0x40)) {
        return {};
    }
    return OwnerMap(table, from.owner, remaining_work).find(to.owner);
}

DispatchTarget resolve_virtual(InstantiationTable& instances, MethodId declaration,
                               TypeId actual_receiver, TypeId constraint, std::uint32_t work_limit) {
    const auto token = instances.method(declaration).definition.token;
    if (!instances.scope().core_library()) {
        throw Failure{Error::ResolutionFailed, "Virtual execution needs a verified core library",
                      unknown_offset, unknown_offset, token};
    }
    DispatchKind kind = DispatchKind::Virtual;
    if (constraint && instances.is_value_type(constraint)) {
        if (actual_receiver != constraint) {
            throw Failure{Error::BadImage, "Constrained value receiver type mismatch",
                          unknown_offset, unknown_offset, token};
        }
        kind = DispatchKind::ConstrainedValue;
    } else {
        if (constraint && !can_cast(instances, actual_receiver, constraint)) {
            throw Failure{Error::BadImage, "Constrained object receiver type mismatch",
                          unknown_offset, unknown_offset, token};
        }
        if (instances.is_value_type(actual_receiver)) {
            kind = DispatchKind::BoxedValue;
        } else if (constraint) {
            kind = DispatchKind::ConstrainedReference;
        }
    }
    auto result = resolve_dispatch(instances, declaration, actual_receiver, kind, work_limit);
    if ((result.receiver == ReceiverAction::Box || kind == DispatchKind::BoxedValue) &&
        is_byref_like(instances, actual_receiver)) {
        throw Failure{Error::BadImage, "Cannot box a byref-like receiver",
                      unknown_offset, unknown_offset, token};
    }
    // A constrained reference supplies an address even when the object it
    // contains is a box. A value implementation consumes the payload address
    // (Unbox), but an inherited or default body needs the original object.
    if (constraint && kind == DispatchKind::BoxedValue && result.receiver == ReceiverAction::Object) {
        result.receiver = ReceiverAction::Dereference;
    }
    return result;
}

}  // namespace novaclr::types
