// Keep every layer's TypeDef, closed receiver and parent expression distinct
// when binding an application-defined class above an imported root.
namespace {

uint32_t derived_root(const Module& module, uint32_t receiver) {
    for (size_t depth = 0; depth < 64 && derived_definition(receiver); ++depth)
        receiver = module.classes.at(receiver).base;
    return derived_definition(receiver) ? 0 : receiver;
}

// A parent argument is a variable index (0 or 1) or a literal I4/String
// tag (also Object for interfaces). Keep it open during slot matching since
// different variables can close to the same value at a particular call.
struct DerivedEdge {
    uint32_t parent = 0;
    size_t arity = 0;
    std::vector<uint8_t> arguments;
};

DerivedEdge derived_edge(Shape shape, size_t arity, bool interface_edge = false) {
    DerivedEdge edge{};
    edge.arity = arity;
    if (!arity || arity > 2 || !shape.take({0x15, 0x12}) ||
        (!shape.type_ref(edge.parent) && !shape.type_def(edge.parent))) return {};
    const size_t count = shape.take({1}) ? 1 : shape.take({2}) ? 2 : 0;
    if (!count) return {};
    for (size_t i = 0; i < count; ++i) {
        if (shape.take({0x13, 0})) edge.arguments.push_back(0);
        else if (arity == 2 && shape.take({0x13, 1})) edge.arguments.push_back(1);
        else if (shape.take({8})) edge.arguments.push_back(8);
        else if (shape.take({14})) edge.arguments.push_back(14);
        else if (interface_edge && shape.take({0x1c})) edge.arguments.push_back(0x1c);
        else return {};
    }
    if (!shape.end()) return {};
    return edge;
}

bool closed_derived_spec(Shape shape, uint32_t& definition, std::vector<Type>& types) {
    if (!shape.take({0x15, 0x12}) || !shape.type_def(definition)) return false;
    if (shape.end({1, 8})) types.push_back({Kind::I32});
    else if (shape.end({1, 14})) types.push_back({Kind::String});
    else if (!read_imported_pair(shape, types) || !shape.end()) return false;
    return true;
}

std::vector<Type> derived_arguments(uint32_t receiver) {
    if (!derived_definition(receiver)) return {};
    const auto code = receiver & imported_member_mask;
    if (code < 4) return {{code == 1 ? Kind::I32 : Kind::String}};
    return imported_pair_types(code + 12);
}

uint32_t projected_parent(const DerivedEdge& edge, const std::vector<Type>& declaring) {
    const auto rid = edge.parent & rid_mask;
    if (!rid || rid > imported_member_mask || declaring.size() != edge.arity) return 0;
    std::vector<Type> parent;
    for (auto element : edge.arguments) {
        if (element == 8 || element == 14) parent.push_back({element == 8 ? Kind::I32 : Kind::String});
        else if (element < declaring.size()) parent.push_back(declaring[element]);
        else return 0;
    }
    if ((edge.parent >> 24) == 2) return derived_key(edge.parent, parent);
    if ((edge.parent >> 24) != 1 || parent.empty()) return 0;
    const auto code = parent.size() == 1 ? (parent.front().kind == Kind::I32 ? 8u : 14u)
                                         : imported_pair_code(parent);
    return code ? imported_instance_tag | (rid << 12) | code : 0;
}

std::vector<uint8_t> original_slot(const Module& module, const Method& method) {
    if (method.calling_convention != 0x30 || method.signature_size < 4 || method.signature_size > 67 ||
        method.parameter_count > 8) return {};
    const auto* bytes = module.image.bytes.data() + method.signature_offset;
    if (!bytes[1] || bytes[1] > imported_method_arity_limit || bytes[2] != method.parameter_count) return {};
    return {bytes, bytes + method.signature_size};
}

// Substitute class variables one edge at a time. In particular !!0 must
// remain a method variable regardless of how its declaring type is remapped.
bool remap_slot(const std::vector<uint8_t>& formals, std::vector<uint8_t>& signature) {
    if (signature.size() < 4) return false;
    std::vector<uint8_t> raw(signature.begin(), signature.begin() + 3);
    for (size_t pos = 3; pos < signature.size();) {
        const auto tag = signature[pos++];
        if (tag == 0x13) {
            if (pos == signature.size() || signature[pos] >= formals.size()) return false;
            const auto item = formals[signature[pos++]];
            if (item < 2) raw.push_back(0x13);
            raw.push_back(item);
        } else if (tag == 0x1e) {
            if (pos == signature.size() || signature[pos] >= signature[1]) return false;
            raw.push_back(tag);
            raw.push_back(signature[pos++]);
        } else if (tag == 1 || tag == 8 || tag == 14 || tag == 0x1c || tag == 0x1d) {
            raw.push_back(tag);
        } else return false;
    }
    signature = std::move(raw);
    return true;
}

bool project_slot(const Module& module, uint32_t receiver, std::vector<uint8_t>& signature) {
    const auto definition = derived_definition(receiver);
    const auto spec = module.classes.at(definition).base;
    const auto& tables = module.tables;
    const auto declaring = derived_arguments(receiver);
    const auto edge = derived_edge(Shape(module, tables.blob(tables.get(27, spec & rid_mask, 0))), declaring.size());
    if (!edge.parent || projected_parent(edge, declaring) != module.classes.at(receiver).base)
        invalid("inconsistent derived parent", 3);
    return remap_slot(edge.arguments, signature);
}

bool matches_derived_slot(const Module& module, const Module& source, const Method& method, uint32_t receiver,
                          uint32_t token, size_t& budget) {
    auto signature = original_slot(source, method);
    if (signature.empty()) return false;
    std::vector<uint32_t> chain;
    while (derived_definition(receiver)) {
        if (chain.size() >= 64) invalid("derived inheritance depth", 7);
        charge_members(budget, 0, 1);
        chain.push_back(receiver);
        receiver = module.classes.at(receiver).base;
    }
    for (auto it = chain.rbegin(); it != chain.rend(); ++it) {
        if (!project_slot(module, *it, signature)) return false;
    }
    const auto table = token >> 24;
    const auto blob = module.tables.blob(module.tables.get(table, token & rid_mask, table == 6 ? 4 : 2));
    return blob.size == signature.size() &&
           std::equal(signature.begin(), signature.end(), module.image.bytes.data() + blob.offset);
}

}  // namespace

// Close the InterfaceImpl in the receiver's source module. A single open
// row can represent distinct closed faces for several caller constructions.
void InstanceImports::Contracts::index_closed(InstanceImports& imports) {
    for (const auto& instance : imports.instances_) {
        const auto& foreign = instance.second;
        if (foreign.declaring.size() != 2) continue;
        const auto& source = *foreign.module;
        const auto& tables = source.tables;
        charge_members(budget, 0, tables.count(9));
        for (uint32_t row = 1; row <= tables.count(9); ++row) {
            if (tables.get(9, row, 0) != (foreign.closed_owner & rid_mask)) continue;
            const auto coded = tables.get(9, row, 1);
            if ((coded & 3u) != 2) continue;
            const auto spec = tables.blob(tables.get(27, coded >> 2, 0));
            const auto edge = derived_edge(Shape(source, spec), foreign.declaring.size(), true);
            if (!edge.parent) continue;
            const auto target = resolve(source, edge.parent);
            if (!target.source) continue;
            const auto token = 0x1b000000u | (coded >> 2);
            const View* actual = nullptr;
            for (const auto& need : requested) {
                charge_members(budget, 0, 1);
                const auto& view = *need.second;
                if (target.source != view.source || target.token != view.definition ||
                    view.type.children.size() != edge.arguments.size() + 1) continue;
                if (!actual) {
                    auto type = metadata::read_type_spec(source.pe, tables, token, {2, 0}).type;
                    for (size_t i = 0; i < edge.arguments.size(); ++i) {
                        const auto index = edge.arguments[i];
                        if (index < 2) {
                            type.children.at(i + 1) = generic_argument_node(source, foreign.declaring.at(index));
                        }
                    }
                    const auto item = constructed[instance.first].emplace(
                        token, View{target.source, target.token, &source, std::move(type)});
                    if (!item.second) invalid("duplicate constructed interface row", 3);
                    actual = &item.first->second;
                }
                const auto rank = match(*actual, view);
                if (rank == Match::None) continue;
                auto& choice = projected[need.first][instance.first];
                if (rank == Match::Exact && choice.rank == Match::Exact)
                    invalid("duplicate constructed interface implementation", 3);
                if (!choice.actual || rank == Match::Exact)
                    choice = {actual, edge.arguments, rank};
            }
        }
    }
    if (projected.empty()) return;

    // A new InterfaceImpl on a descendant is a separate mapping. Do not
    // grant it the base's slot simply because the closed signature fits.
    const auto& caller = imports.module_;
    std::set<uint32_t> direct;
    charge_members(budget, 0, caller.tables.count(9));
    for (uint32_t row = 1; row <= caller.tables.count(9); ++row)
        direct.insert(0x02000000u | caller.tables.get(9, row, 0));
    for (const auto& item : caller.classes) {
        charge_members(budget, 0, 1);
        if (!item.second.instance_supported) continue;
        auto root = item.first;
        for (size_t depth = 0; depth < 64; ++depth) {
            const auto definition = derived_definition(root);
            if (!definition && (root >> 24) != 2) break;
            charge_members(budget, 0, 1);
            if (direct.count(definition ? definition : root)) break;
            const auto& info = caller.classes.at(root);
            if (!ordinary(info) || info.abstract || info.initializer) break;
            root = info.base;
        }
        if (imports.instances_.count(root)) roots.emplace(item.first, root);
    }
}

const Method& InstanceImports::Contracts::closed_slot(
        InstanceImports& imports, const View& view, const Method& declaration, Foreign& foreign,
        const std::vector<uint8_t>& formals) {
    auto signature = original_slot(*view.source, declaration);
    if (!remap_slot(formals, signature)) invalid("unsupported constructed interface signature");
    const auto& source = *foreign.module;
    const auto first = source.tables.get(2, foreign.closed_owner & rid_mask, 5);
    const auto end = end_row(source, foreign.closed_owner, 6);
    charge_members(budget, first, end);
    const Method* result = nullptr;
    for (auto row = first; row < end; ++row) {
        const auto& candidate = source.image.methods.at(row - 1);
        if (candidate.name != declaration.name || candidate.signature_size != signature.size() ||
            !std::equal(signature.begin(), signature.end(), source.image.bytes.data() + candidate.signature_offset))
            continue;
        if (result) invalid("ambiguous constructed interface slot", 3);
        if ((candidate.flags & ~0x80u) != 0x146u || !valid_constructed_override(candidate))
            invalid("invalid constructed interface implementation", 3);
        if (imports.profile(source, candidate.token) != imports.profile(*view.source, declaration.token))
            invalid("constructed interface constraint mismatch", 3);
        result = &candidate;
    }
    if (!result) invalid("missing constructed interface implementation", 3);
    return *result;
}

void InstanceImports::project_derived() {
    const auto& tables = module_.tables;
    std::map<uint32_t, DerivedEdge> edges;
    std::map<uint32_t, size_t> arities;
    charge_members(member_budget_, 0, tables.count(42));
    for (uint32_t row = 1; row <= tables.count(42); ++row) {
        const auto owner = tables.get(42, row, 2);
        if (!(owner & 1u)) ++arities[owner >> 1];
    }
    std::set<uint32_t> excluded;
    for (uint32_t row = 1; row <= tables.count(15); ++row) excluded.insert(tables.get(15, row, 2));
    for (uint32_t row = 1; row <= tables.count(16); ++row) {
        const auto owner = module_.owners.at(0x04000000u | tables.get(16, row, 1));
        excluded.insert(owner & rid_mask);
    }
    for (uint32_t row = 1; row <= tables.count(25); ++row) excluded.insert(tables.get(25, row, 0));
    for (const auto& item : module_.classes) {
        const auto& type = item.second;
        const auto rid = item.first & rid_mask;
        if ((item.first >> 24) != 2 || rid > imported_member_mask || !type.generic ||
            (type.base >> 24) != 27 || type.abstract || type.initializer || type.is_interface ||
            type.delegate || type.value_type || !type.interfaces.empty() || type.enclosing ||
            (type.attributes & 0x1038u) || (type.attributes & 7u) > 1 || excluded.count(rid)) continue;
        Shape shape(module_, tables.blob(tables.get(27, type.base & rid_mask, 0)));
        const auto edge = derived_edge(shape, arities[rid]);
        if (!edge.parent) continue;
        const auto end = end_row(module_, item.first, 6);
        const auto start = tables.get(2, rid, 5);
        charge_members(member_budget_, start, end);
        bool allowed = true;
        for (auto row = start; row < end; ++row) {
            const auto& method = module_.image.methods.at(row - 1);
            if (method.name == "Finalize" || (method.flags & 0x400u)) allowed = false;
        }
        if (allowed) edges.emplace(item.first, edge);
    }
    if (edges.empty()) return;
    // A caller that only names Leaf<string> may have no TypeSpec for its
    // imported Base<string,int>. Resolve its concrete chain from the lowest
    // matching local TypeSpec after all explicit projections are known.
    const auto last = std::min(tables.count(27), imported_member_mask);
    charge_members(member_budget_, 0, last);
    for (uint32_t row = 1; row <= last; ++row) {
        Shape shape(module_, tables.blob(tables.get(27, row, 0)));
        uint32_t current = 0;
        std::vector<Type> types;
        if (!closed_derived_spec(shape, current, types)) continue;
        for (size_t depth = 0; depth < 64; ++depth) {
            const auto it = edges.find(current);
            if (it == edges.end()) break;
            charge_members(member_budget_, 0, 1);
            const auto& edge = it->second;
            const auto parent = projected_parent(edge, types);
            if (!parent) break;
            if ((edge.parent >> 24) == 1) {
                if (edge.arguments.size() == 2 && !instances_.count(parent)) {
                    const auto args = imported_pair_types(parent & imported_member_mask);
                    project_instance({edge.parent, parent, args}, row, true);
                }
                break;
            }
            current = edge.parent;
            types = derived_arguments(parent);
        }
    }
    if (instances_.empty()) return;
    // Metadata order does not constrain inheritance order. Publish a
    // child only after its exact parent has been validated and published.
    size_t count = 0;
    for (size_t depth = 0; depth < 64; ++depth) {
        const auto before = count;
        charge_members(member_budget_, 0, static_cast<uint32_t>(edges.size()));
        for (const auto& edge : edges) {
            const auto limit = edge.second.arity == 1 ? 2u : 4u;
            for (uint32_t index = 0; index < limit; ++index) {
                const auto types = limit == 2 ? std::vector<Type>{{index ? Kind::String : Kind::I32}}
                                              : imported_pair_types(16 + index);
                const auto key = derived_key(edge.first, types);
                if (!key || module_.classes.count(key)) continue;
                const auto base = projected_parent(edge.second, types);
                if (!base) continue;
                const auto found = module_.classes.find(base);
                if (found == module_.classes.end() || found->second.sealed || !found->second.instance_supported)
                    continue;
                charge_members(member_budget_, 0, tables.count(42));
                charge_members(member_budget_, 0, tables.count(44));
                try {
                    metadata::generic_detail::PendingCall pending{};
                    pending.head.kind = metadata::ElementType::Class;
                    pending.head.type_token = edge.first;
                    pending.call.declaring_arguments = instance_argument_nodes(module_, types);
                    metadata::generic_detail::validate_reference(module_.pe, tables, pending, constraints());
                } catch (const metadata::ParseError& error) {
                    if (error.status == 3 || error.status == 5) continue;
                    throw;
                }
                auto info = module_.classes.at(edge.first);
                info.base = base;
                info.generic = false;
                info.instance_supported = true;
                if (++count > 256) invalid("derived instance import limit", 7);
                module_.classes.emplace(key, std::move(info));
            }
        }
        if (before == count) break;
    }
}

// Keep the receiver for the selected declaration, not the leaf or root.
// Inherited overrides can have a different arity and argument order.
InstanceImports::DerivedTarget InstanceImports::derived_target(
        Foreign& foreign, const Method& method, const std::vector<Type>& arguments, uint32_t receiver) {
    const auto& source = *foreign.module;
    std::vector<uint32_t> chain;
    while (derived_definition(receiver)) {
        if (chain.size() >= 64) invalid("derived inheritance depth", 7);
        chain.push_back(receiver);
        receiver = module_.classes.at(receiver).base;
    }
    if (receiver != foreign.types.at(foreign.closed_owner)) invalid("wrong derived receiver", 3);
    const auto& tables = module_.tables;
    DerivedTarget target{};
    auto signature = original_slot(source, method);
    for (auto it = chain.rbegin(); it != chain.rend(); ++it) {
        if (!project_slot(module_, *it, signature)) invalid("invalid derived slot signature", 3);
        const auto definition = derived_definition(*it);
        const auto first = tables.get(2, definition & rid_mask, 5);
        const auto end = end_row(module_, definition, 6);
        charge_members(member_budget_, first, end);
        const Method* candidate = nullptr;
        for (auto row = first; row < end; ++row) {
            const auto& current = module_.image.methods.at(row - 1);
            if (!(current.flags & 0x40u) || current.name != method.name ||
                current.signature_size != signature.size() ||
                !std::equal(signature.begin(), signature.end(), module_.image.bytes.data() + current.signature_offset))
                continue;
            if (candidate) invalid("ambiguous derived override", 3);
            candidate = &current;
        }
        if (!candidate) continue;
        if (candidate->flags & 0x100u) break;
        if (target.token && (module_.image.methods.at((target.token & rid_mask) - 1).flags & 0x20u))
            invalid("override of final derived method", 3);
        if (!valid_constructed_override(*candidate) ||
            profile(module_, candidate->token) != profile(source, method.token))
            invalid("invalid derived generic override", 3);
        metadata::generic_detail::PendingCall pending{};
        pending.call.method_token = candidate->token;
        target.declaring = derived_arguments(*it);
        pending.call.declaring_arguments = instance_argument_nodes(module_, target.declaring);
        pending.call.arguments = instance_argument_nodes(module_, arguments);
        const auto linked = constraints();
        metadata::generic_detail::validate_target(module_.pe, tables, pending, &linked);
        target.token = candidate->token;
    }
    return target;
}

void InstanceImports::retain_derived(uint32_t key) {
    const auto prefix = key & 0xff000000u;
    const bool pair = prefix == pair_derived_tag;
    const bool multi = prefix == multi_derived_tag;
    const auto owner = key & (multi ? multi_derived_owner : derived_string_owner);
    const auto types = pair ? imported_pair_types(16 + ((key >> 13) & 3u))
                            : std::vector<Type>{{owner ? Kind::String : Kind::I32}};
    const auto single = single_method_argument(key);
    const auto code = pair || multi ? (key >> 15) & multi_instance_mask : 0u;
    const auto arguments = single != Type{} ? std::vector<Type>{single} : unpack_method_arguments(code);
    const auto method_row = key & (pair ? pair_derived_mask : multi ? multi_derived_mask : derived_method_mask);
    const auto& body = module_.image.methods.at(method_row - 1);
    if (derived_method_key(body.token, types, arguments) != key) invalid("invalid retained derived key", 3);
    const auto receiver = derived_type(module_, module_.owners.at(body.token), types);
    if (!receiver.token || !valid_constructed_override(body)) invalid("invalid retained derived method", 3);
    auto& foreign = instances_.at(derived_root(module_, receiver.token));
    const auto& source = *foreign.module;
    const auto first = source.tables.get(2, foreign.closed_owner & rid_mask, 5);
    const auto end = end_row(source, foreign.closed_owner, 6);
    charge_members(member_budget_, first, end);
    const Method* declaration = nullptr;
    for (auto row = first; row < end; ++row) {
        const auto& candidate = source.image.methods.at(row - 1);
        if ((candidate.flags & ~0x480u) != 0x146u || candidate.name != body.name ||
            !matches_derived_slot(module_, source, candidate, receiver.token, body.token, member_budget_)) continue;
        if (declaration) invalid("ambiguous retained derived method", 3);
        declaration = &candidate;
    }
    if (!declaration) invalid("unbound retained derived override", 3);
    const auto selected = derived_target(foreign, *declaration, arguments, receiver.token);
    if (selected.token != body.token || selected.declaring != types)
        invalid("unbound retained derived override", 3);
    const auto parent = bind_closed_generic(foreign, *declaration, arguments);
    const auto& signature = foreign.scope.methods.at(parent).signature;
    if (!scalar_virtual_slot(signature)) invalid("invalid retained derived signature", 3);
    generic_overrides_.push_back({0, receiver.token, body.token, arguments, signature, types});
}

// A base call in G<T>.M<U...> has an open TypeSpec and often a MethodSpec
// over !!n. One source token is shared by every invocation of that body.
bool InstanceImports::derived_call(Plan& plan, const Function& caller, Instruction& ins) {
    const auto& tables = module_.tables;
    const auto coded = tables.get(43, ins.operand & rid_mask, 0);
    if (!(coded & 1u)) return false;
    const auto member = 0x0a000000u | (coded >> 1);
    const auto parent = tables.get(10, coded >> 1, 0);
    if ((parent & 7u) != 4) return false;

    const auto direct = derived_base(module_, caller, member);
    if (!direct && owner(member)) return false;
    uint32_t receiver = 0;
    if (direct) {
        if (ins.op != 0x28) return false;
        receiver = direct;
    } else {
        Shape spec(module_, tables.blob(tables.get(27, parent >> 3, 0)));
        uint32_t owner_type = 0;
        std::vector<Type> types;
        if (!closed_derived_spec(spec, owner_type, types)) return false;
        receiver = derived_type(module_, owner_type, types).token;
        if (!receiver) return false;
        if (ins.op != 0x6f && ins.op != 0xfe07) invalid("unsupported direct derived call");
    }
    if (ins.tail || ins.constraint) invalid("unsupported derived prefix");
    const auto closure = metadata::read_method_spec(module_.pe, tables, ins.operand,
        {static_cast<uint32_t>(caller.declaring_arguments.size()),
         static_cast<uint32_t>(caller.method_arguments.size())});
    if (closure.method_token != member || closure.arguments.empty() ||
        closure.arguments.size() > imported_method_arity_limit)
        invalid("invalid derived method arity", 3);
    std::vector<Type> arguments;
    for (const auto& node : closure.arguments) {
        if (direct && node.kind == metadata::ElementType::MethodVar && node.variable < caller.method_arguments.size())
            arguments.push_back(caller.method_arguments[node.variable]);
        else if (direct && node.kind == metadata::ElementType::Var &&
                 node.variable < caller.declaring_arguments.size())
            arguments.push_back(caller.declaring_arguments[node.variable]);
        else if (node.kind == metadata::ElementType::I4) arguments.push_back({Kind::I32});
        else if (node.kind == metadata::ElementType::String) arguments.push_back({Kind::String});
        else if (closure.arguments.size() == 1 && node.kind == metadata::ElementType::Object)
            arguments.push_back({Kind::Object});
        else invalid("unsupported derived method argument");
    }

    auto& foreign = instances_.at(derived_root(module_, receiver));
    const auto& source = *foreign.module;
    const auto name = tables.string(tables.get(10, coded >> 1, 1));
    const auto first = source.tables.get(2, foreign.closed_owner & rid_mask, 5);
    const auto end = end_row(source, foreign.closed_owner, 6);
    charge_members(member_budget_, first, end);
    const Method* method = nullptr;
    for (auto row = first; row < end; ++row) {
        const auto& current = source.image.methods.at(row - 1);
        if (current.name != name ||
            !matches_derived_slot(module_, source, current, receiver, member, member_budget_)) continue;
        if (method) invalid("ambiguous projected base method", 4);
        method = &current;
    }
    if (!method || (method->flags & ~0x480u) != 0x146u) invalid("missing projected base method", 4);
    if (derived_definition(receiver)) {
        const auto selected = derived_target(foreign, *method, arguments, receiver);
        if (!selected.token || module_.owners.at(selected.token) != derived_definition(receiver))
            invalid("invalid derived virtual declaration", 3);
        if (direct) {
            // A direct base call must not dispatch back to the caller override.
            const auto key = bind_closed_generic(foreign, *method, arguments);
            const auto& signature = foreign.scope.methods.at(key).signature;
            Call binding{signature, {Kind::Object, receiver}, selected.token};
            binding.specialization = derived_method_key(selected.token, selected.declaring, arguments);
            if (!binding.specialization) invalid("derived MethodDef RID limit", 7);
            binding.id = ins.operand;
            ins.operand = ++next_call_;
            bindings_.specifications_.emplace(ins.operand, binding);
            plan.calls.emplace(ins.operand, std::move(binding));
            generic_overrides_.push_back({0, receiver, selected.token, arguments, signature, selected.declaring});
            return true;
        }
    }
    const auto original = ins.operand;
    if (direct) ins.operand = ++next_call_;
    closed_generic_call(plan, ins, foreign, *method, arguments, original);
    auto& site = plan.calls.at(ins.operand);
    site.owner = {Kind::Object, receiver};
    site.id = original;
    bindings_.specifications_.at(ins.operand) = site;
    return true;
}
