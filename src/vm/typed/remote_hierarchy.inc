// Included by remote_default.inc. Each interface is keyed by the defining
// image, its TypeDef and the exact closed arguments in the receiver image.
// The receiver's MemberRefParent remains in its own metadata scope.
struct ImportedFace {
    const Module* source = nullptr;
    const metadata::AssemblyCatalog* catalog = nullptr;
    uint32_t owner = 0;
    uint32_t reference = 0;
    uint32_t parent = 0;
    metadata::TypeNode type{};
};

class ImportedHierarchy {
public:
    ImportedHierarchy(const Module& module, const Plan& plan, const RemoteDefault& slot) : plan_(plan) {
        const auto& tables = module.tables;
        const auto receiver = static_owner(module, slot.receiver());
        for (uint32_t row = 1; row <= tables.count(9); ++row) {
            if (tables.get(9, row, 0) != (receiver.owner & rid_mask)) continue;
            const auto at = tables.offset(9, row, 1);
            if (faces_.size() >= 128) throw metadata::ParseError{7, at, "dispatch: imported interface limit"};
            auto face = read(module, tables.get(9, row, 1), receiver.scope(), at);
            receiver.close(face.type);
            for (const auto& previous : faces_) {
                if (same(previous, face, nullptr))
                    throw metadata::ParseError{3, at, "dispatch: duplicate closed imported contract"};
            }
            faces_.push_back(std::move(face));
        }
        find(slot);
        const auto count = faces_.size();
        reachable_.assign(count, std::vector<uint8_t>(count));
        size_t budget = 1u << 20;
        for (size_t i = 0; i < count; ++i) {
            const auto& child = faces_[i];
            const auto& foreign = child.source->tables;
            const auto rid = child.owner & rid_mask;
            const auto at = foreign.offset(2, rid, 0);
            if (foreign.count(9) >= budget) throw metadata::ParseError{7, at, "dispatch: contract search limit"};
            budget -= foreign.count(9) + 1u;
            std::map<uint32_t, size_t> parents;
            for (uint32_t row = 1; row <= foreign.count(9); ++row) {
                if (foreign.get(9, row, 0) != rid) continue;
                const auto pos = foreign.offset(9, row, 1);
                if (budget < count) throw metadata::ParseError{7, pos, "dispatch: inherited contract limit"};
                budget -= count;
                const auto spec = read(*child.source, foreign.get(9, row, 1), {arity(child), 0}, pos);
                const auto parent = projected(child, spec, pos);
                if (reachable_[i][parent])
                    throw metadata::ParseError{3, pos, "dispatch: duplicate imported inheritance edge"};
                reachable_[i][parent] = 1;
                parents.emplace(spec.parent, parent);
            }
            if (parents.empty()) continue;
            if (foreign.count(25) > budget) throw metadata::ParseError{7, at, "dispatch: override search limit"};
            budget -= foreign.count(25);
            for (uint32_t row = 1; row <= foreign.count(25); ++row) {
                if (foreign.get(25, row, 0) != rid) continue;
                if (budget < count) throw metadata::ParseError{7, at, "dispatch: imported mapping limit"};
                budget -= count;
                add_override(i, parents, row);
            }
        }
        for (size_t k = 0; k < count; ++k) {
            for (size_t i = 0; i < count; ++i) {
                if (!reachable_[i][k]) continue;
                for (size_t j = 0; j < count; ++j) reachable_[i][j] |= reachable_[k][j];
            }
        }
        for (size_t i = 0; i < count; ++i)
            if (reachable_[i][i]) throw metadata::ParseError{3, 0, "dispatch: cyclic imported interface"};
    }

    // A MethodImpl belongs to one exact constructed parent. The same open
    // interface may have multiple instantiations on a single receiver.
    uint32_t select(const Module& module, RemoteDefault& slot) const {
        const auto parent = find(slot);
        const auto entry = overrides_.find({parent, slot.method->token});
        if (entry == overrides_.end()) {
            if (slot.method->flags & abstract_method)
                throw metadata::ParseError{3, slot.method->signature_offset, "dispatch: missing imported static MethodImpl"};
            return slot.method->token;
        }
        const auto winner = most_specific(entry->second);
        if (winner == faces_.size()) return ambiguous_target;
        const auto* body = entry->second.at(winner);
        if (body->flags & abstract_method) return missing_target;
        const auto& face = faces_[winner];
        const auto receiver = slot.receiver();
        slot = close(module, face, *body, receiver, body->signature_offset);
        return body->token;
    }

    // A private body is callable only as a validated explicit implementation.
    // Recheck its closed owner when validating a decoded frame in isolation.
    void check_body(const RemoteDefault& slot) const {
        if ((slot.method->flags & access_mask) != 1) {
            static_slot_flags(*slot.source, *slot.method, true);
            return;
        }
        const auto owner = find(slot);
        for (const auto& entry : overrides_) {
            const auto impl = entry.second.find(owner);
            if (impl != entry.second.end() && impl->second == slot.method && most_specific(entry.second) == owner)
                return;
        }
        throw metadata::ParseError{3, slot.method->signature_offset, "dispatch: unbound imported override"};
    }

    static RemoteDefault close(const Module& module, const ImportedFace& face, const Method& method,
                               Type receiver, size_t at) {
        RemoteDefault slot{face.source, &method, face.reference, face.parent, {}};
        for (size_t i = 1; i < face.type.children.size(); ++i) {
            const auto& node = face.type.children[i];
            const auto arg = generic_argument_type(module, node);
            if (!remote_value(module, arg) || !matches_projection(node, generic_argument_node(module, arg), nullptr))
                throw metadata::ParseError{5, at, "dispatch: unsupported imported default argument"};
            slot.arguments.push_back(arg);
        }
        if (slot.owner >> 24 != 1 || slot.arguments.empty() || slot.receiver() != receiver)
            throw metadata::ParseError{5, at, "dispatch: imported forwarding receiver mismatch"};
        return slot;
    }

    const ImportedFace& forward(const RemoteDefault& slot, uint32_t parent, size_t at) const {
        const auto index = find(slot);
        const auto& child = faces_[index];
        const auto expression = read(*child.source, ((parent >> 3) << 2) | 2u, {arity(child), 0}, at);
        if (expression.reference == child.owner) {
            // A direct self-call must preserve the open slot even when two
            // arguments happen to have the same concrete storage type.
            for (size_t i = 1; i < expression.type.children.size(); ++i) {
                const auto& arg = expression.type.children[i];
                if (arg.kind != metadata::ElementType::Var || arg.variable != i - 1)
                    throw metadata::ParseError{5, at, "dispatch: remapped imported forwarding argument"};
            }
            return child;
        }
        const auto target = projected(child, expression, at);
        if (!reachable_[index][target])
            throw metadata::ParseError{3, at, "dispatch: unrelated imported forwarding owner"};
        return faces_[target];
    }

private:
    using Overrides = std::map<size_t, const Method*>;

    size_t most_specific(const Overrides& candidates) const {
        size_t winner = faces_.size();
        for (const auto& entry : candidates) {
            const auto hidden = std::any_of(candidates.begin(), candidates.end(), [&](const auto& other) {
                return reachable_[other.first][entry.first];
            });
            if (hidden) continue;
            if (winner != faces_.size()) return faces_.size();
            winner = entry.first;
        }
        return winner;
    }

    void add_override(size_t index, const std::map<uint32_t, size_t>& parents, uint32_t row) {
        const auto& child = faces_[index];
        const auto& source = *child.source;
        const auto& tables = source.tables;
        const auto at = tables.offset(25, row, 1);
        const auto body_id = tables.get(25, row, 1);
        const auto mapping = tables.get(25, row, 2);
        if ((body_id & 1u) || !(mapping & 1u))
            throw metadata::ParseError{5, at, "dispatch: unsupported imported override"};
        const auto& body = definition(source, method_def | (body_id >> 1));
        const bool reabstract = (body.flags & abstract_method) != 0;
        const auto flags = body.flags & ~(static_slot_options | access_mask);
        if (source.owners.at(body.token) != child.owner || (body.flags & access_mask) != 1 ||
            body.calling_convention || (reabstract
                ? (flags != (static_method | final_method | virtual_method | abstract_method) ||
                   body.rva || body.il_size || body.impl_flags)
                : !static_body(body)))
            throw metadata::ParseError{3, at, "dispatch: invalid imported override body"};

        const auto member = mapping >> 1;
        const auto parent = tables.get(10, member, 0);
        const auto edge = parents.find(parent);
        if ((parent & 7u) != 4 || edge == parents.end())
            throw metadata::ParseError{3, at, "dispatch: undeclared imported override parent"};
        const auto& face = faces_[edge->second];
        const auto& target = *face.source;
        const metadata::GenericScope scope{arity(child), 0};
        const auto token = 0x0a000000u | member;
        const auto bound = metadata::resolve_method_identity(source.pe, tables, token, target.pe, target.tables,
                                                             &target == &source ? nullptr : face.catalog, scope);
        if (bound.referenced_type != face.owner || bound.declaring_type != face.owner)
            throw metadata::ParseError{3, at, "dispatch: wrong imported override owner"};
        const auto& declaration = definition(target, bound.method_token);
        static_slot_flags(target, declaration, true);
        const auto& reader = readers_.at(&source);
        const auto slot = reader.read(token, {arity(face), 0});
        const auto impl = reader.read(body.token);
        const auto spec = metadata::read_type_spec(source.pe, tables, 0x1b000000u | (parent >> 3), scope);
        if (declaration.calling_convention || impl.generic_arity || slot.generic_arity ||
            !matches_closed(impl.signature, slot.signature, spec.type))
            throw metadata::ParseError{3, at, "dispatch: imported override signature mismatch"};
        if (!overrides_[{edge->second, declaration.token}].emplace(index, &body).second)
            throw metadata::ParseError{3, at, "dispatch: duplicate imported override"};
    }

    static uint32_t arity(const ImportedFace& face) {
        return face.type.children.empty() ? 0 : static_cast<uint32_t>(face.type.children.size() - 1);
    }

    ImportedFace read(const Module& scope, uint32_t coded, metadata::GenericScope arguments, size_t at) const {
        using Element = metadata::ElementType;
        ImportedFace face;
        const auto tag = coded & 3u;
        if (tag == 2) {
            face.type = metadata::read_type_spec(scope.pe, scope.tables, 0x1b000000u | (coded >> 2), arguments).type;
            if (face.type.kind != Element::GenericInst || face.type.children.size() < 2 ||
                face.type.children.front().kind != Element::Class)
                throw metadata::ParseError{3, at, "dispatch: invalid imported contract"};
            face.reference = face.type.children.front().type_token;
        } else if (tag < 2) {
            face.reference = (tag ? 0x01000000u : type_def) | (coded >> 2);
        } else {
            throw metadata::ParseError{3, at, "dispatch: invalid imported interface tag"};
        }
        face.parent = ((coded >> 2) << 3) | (tag == 2 ? 4u : tag);
        if (face.reference >> 24 == 1) {
            face.source = plan_.dependencies->static_interface(scope, face.reference, face.owner, face.catalog);
        } else if (face.reference >> 24 == 2) {
            face.source = &scope;
            face.owner = face.reference;
        }
        if (!face.source || !face.source->classes.at(face.owner).is_interface)
            throw metadata::ParseError{5, at, "dispatch: unresolved imported contract"};
        const auto& reader = readers_.try_emplace(face.source, face.source->pe, face.source->tables).first->second;
        if (arity(face) > 64 || arity(face) != reader.type_arity(face.owner))
            throw metadata::ParseError{3, at, "dispatch: imported interface arity mismatch"};
        return face;
    }

    static bool same(const ImportedFace& actual, const ImportedFace& expected, const metadata::TypeNode* child) {
        if (actual.source != expected.source || actual.owner != expected.owner || arity(actual) != arity(expected))
            return false;
        for (size_t i = 1; i < actual.type.children.size(); ++i) {
            if (!matches_projection(actual.type.children[i], expected.type.children[i], child)) return false;
        }
        return true;
    }

    size_t projected(const ImportedFace& child, const ImportedFace& expression, size_t at) const {
        using Element = metadata::ElementType;
        // A variable inherits its original scope through the closed child.
        // Literal primitives have no metadata identity. A foreign named
        // argument cannot be compared by a raw token in the receiver image.
        for (size_t i = 1; i < expression.type.children.size(); ++i) {
            const auto& arg = expression.type.children[i];
            if ((arg.kind != Element::Var || arg.variable >= arity(child)) &&
                arg.kind != Element::I4 && arg.kind != Element::U4 && arg.kind != Element::I8 &&
                arg.kind != Element::U8 && arg.kind != Element::R4 && arg.kind != Element::R8)
                throw metadata::ParseError{5, at, "dispatch: unsupported imported parent argument"};
        }
        for (size_t i = 0; i < faces_.size(); ++i) {
            if (same(faces_[i], expression, &child.type)) return i;
        }
        throw metadata::ParseError{3, at, "dispatch: missing closed imported parent"};
    }

    size_t find(const RemoteDefault& slot) const {
        for (size_t i = 0; i < faces_.size(); ++i) {
            const auto& face = faces_[i];
            if (face.source == slot.source && face.owner == slot.source->owners.at(slot.method->token) &&
                face.reference == slot.owner && face.parent == slot.parent && arity(face) == slot.arguments.size())
                return i;
        }
        throw metadata::ParseError{3, 0, "dispatch: imported default owner mismatch"};
    }

    const Plan& plan_;
    std::vector<ImportedFace> faces_;
    std::vector<std::vector<uint8_t>> reachable_;
    std::map<std::pair<size_t, uint32_t>, Overrides> overrides_;
    mutable std::map<const Module*, metadata::MethodSignatureReader> readers_;
};
