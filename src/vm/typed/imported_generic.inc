// Resolve the original source MethodSpec in both environments of the
// current foreign frame. It can reorder, repeat or omit caller arguments.
ImportedHelper imported_helper(const Module& source, const Function& caller, uint32_t operand) {
    if ((operand >> 24) != 43 || !caller.owner_instance || caller.declaring_arguments.empty() ||
        caller.declaring_arguments.size() > 2 ||
        caller.method_arguments.size() > imported_method_arity_limit) return {};
    const auto& types = caller.declaring_arguments;
    const auto closed = metadata::close_method_spec(source.pe, source.tables, operand,
        instance_argument_nodes(source, types), instance_argument_nodes(source, caller.method_arguments));
    if (closed.declaring_type != caller.owner || !same_instantiation(source, closed.declaring_arguments, types) ||
        closed.arguments.empty() || closed.arguments.size() > imported_method_arity_limit ||
        (closed.method_token >> 24) != 6 || source.owners.at(closed.method_token) != caller.owner ||
        !internal_access(source, caller.owner, closed.method_token)) return {};
    const auto& method = source.image.methods.at((closed.method_token & rid_mask) - 1);
    if (method.token != closed.method_token || method.calling_convention != 0x30 ||
        (!source.classes.at(caller.owner).sealed && (method.flags & ~0x80u) != 0x146u)) return {};
    ImportedHelper helper{&method, {}};
    for (const auto& node : closed.arguments) {
        const auto argument = generic_argument_type(source, node);
        if ((types.size() != 1 || argument != types.front()) && argument != Type{Kind::I32} &&
            argument != Type{Kind::String}) return {};
        helper.arguments.push_back(argument);
    }
    return helper;
}

// Preserve unary keys, including the sealed U == T case. A virtual
// delegate keeps its full closure across independent entry plans.
uint32_t InstanceImports::bind_closed_generic(Foreign& foreign, const Method& method,
                                              const std::vector<Type>& arguments) {
    const auto& source = *foreign.module;
    const auto owner = foreign.closed_owner;
    Signature signature{};
    if (!imported_instance_signature(source, method, foreign.declaring, signature, arguments))
        invalid("unsupported imported generic instance");
    uint32_t key = 0;
    if (arguments.size() == 1) {
        const auto kind = arguments.front().kind;
        const auto prefix = kind == Kind::I32 ? constructed_i4_method :
                            kind == Kind::String ? constructed_string_method :
                            arguments.front() == Type{Kind::Object} ? constructed_object_method : 0xe7000000u;
        key = imported_member_id(prefix, foreign.scope_id, method.token);
    } else {
        const auto code = method_argument_code(arguments);
        const auto rid = method.token & rid_mask;
        if (!foreign.scope_id || foreign.scope_id > multi_instance_mask || !rid || rid > multi_instance_mask)
            invalid("imported multi-argument RID limit", 7);
        if (code < 4) invalid("invalid projected method arguments", 3);
        key = multi_instance_tag | (code << 18) | (foreign.scope_id << 9) | rid;
    }
    if (!foreign.methods.count(key)) {
        if (bindings_.methods_.size() >= 1024) invalid("imported method limit", 7);
        profile(source, method.token);
        if (contracts_ && contracts_->linked_owners.count(&foreign)) {
            metadata::generic_detail::PendingCall pending{};
            pending.call.method_token = method.token;
            pending.call.declaring_arguments = instance_argument_nodes(source, foreign.declaring);
            pending.call.arguments = instance_argument_nodes(source, arguments);
            metadata::generic_detail::validate_target(source.pe, source.tables, pending,
                                                      &contracts_->linked_owners.at(&foreign));
        } else {
            metadata::validate_generic_method_constraints(source.pe, source.tables, method.token,
                instance_argument_nodes(source, foreign.declaring), instance_argument_nodes(source, arguments));
        }
        const bool abstract = (method.flags & 0x400u) != 0;
        if (abstract ? ((method.flags & 0x20u) || method.rva || method.il_size ||
                        !source.classes.at(owner).abstract) : !method.il_size)
            invalid("invalid imported generic virtual body", 3);
        if (!bindings_.methods_.emplace(key, InstanceBindings::Definition{&method, &source.image}).second)
            invalid("conflicting imported generic instance", 3);
        auto& body = foreign.scope.methods[key];
        body.owner = owner;
        body.method = &method;
        body.signature = signature;
        body.owner_instance = 1;
        body.declaring_arguments = foreign.declaring;
        body.method_arguments = arguments;
        foreign.methods.emplace(key, key);
        if (abstract) {
            bindings_.abstract_.emplace(key, Call{signature, {Kind::Object, foreign.types.at(owner)}, key});
        } else {
            queue_.emplace_back(&foreign, key);
        }
    } else {
        const auto& body = foreign.scope.methods.at(key);
        if (body.method != &method || body.method != bindings_.method(key) || body.owner != owner ||
            body.declaring_arguments != foreign.declaring ||
            body.method_arguments != arguments)
            invalid("inconsistent imported generic instance", 3);
    }
    return key;
}

namespace {

bool scalar_virtual_slot(const Signature& signature) {
    const auto scalar = [](Type type) { return single_imported_method_argument(type); };
    return (signature.result == Type{} || scalar(signature.result)) &&
           std::all_of(signature.parameters.begin(), signature.parameters.end(), scalar);
}

bool valid_constructed_override(const Method& method) {
    return (method.flags & ~0x1a0u) == 0x46u && method.calling_convention == 0x30 &&
           !(method.impl_flags & 0x27u) && method.il_size && !method.has_sections;
}

// Walk the original local edges. Only a single projected root can terminate
// a supported chain, including when a delegate is restored in a later plan.
uint32_t constructed_chain(const Module& module, uint32_t receiver, size_t& budget,
                           std::vector<uint32_t>& chain) {
    while ((receiver >> 24) == 2 && chain.size() < 64) {
        charge_members(budget, 0, 1);
        const auto& type = module.classes.at(receiver);
        if (!type.instance_supported || !ordinary(type) || type.abstract || type.initializer ||
            (!chain.empty() && type.sealed)) return 0;
        if (!type.interfaces.empty()) {
            // Inherited, projected contracts do not introduce a local slot.
            // A direct InterfaceImpl on a concrete descendant is separate.
            charge_members(budget, 0, module.tables.count(9));
            for (uint32_t row = 1; row <= module.tables.count(9); ++row) {
                if (module.tables.get(9, row, 0) == (receiver & rid_mask)) return 0;
            }
        }
        chain.push_back(receiver);
        receiver = type.base;
    }
    return (receiver & 0xff000000u) == imported_instance_tag ? receiver : 0;
}

}  // namespace

// A virtual address and an ordinary virtual call share the same receiver
// table. ldftn also binds public nonvirtual methods to the declaration
// itself, with no override lookup on the receiver.
bool InstanceImports::closed_generic_call(Plan& plan, const Instruction& ins, Foreign& foreign,
                                          const Method& method, const std::vector<Type>& arguments,
                                          uint32_t original_spec) {
    const bool address = ins.op == 0xfe06 || ins.op == 0xfe07;
    if ((!address && ins.op != 0x6f && ins.op != 0x28) ||
        (ins.op == 0xfe07 && !(method.flags & 0x40u)))
        invalid("unsupported imported generic method address");
    const auto& source = *foreign.module;
    const auto owner = foreign.closed_owner;
    if (!owner || source.owners.at(method.token) != owner || !foreign.types.count(owner) ||
        (source.classes.at(owner).sealed && (method.flags & 0x40u)))
        invalid("invalid imported generic owner", 3);
    if ((method.flags & 7u) != 6) invalid("inaccessible imported generic method", 3);
    if ((method.flags & 0x400u) && (ins.op == 0x28 || ins.op == 0xfe06))
        invalid("direct imported generic abstract call", 3);
    const auto key = bind_closed_generic(foreign, method, arguments);
    auto signature = foreign.scope.methods.at(key).signature;
    if (address && !scalar_virtual_slot(signature)) invalid("unsupported constructed delegate signature");
    if (const auto argument = foreign.single_argument(); argument.token) {
        if (signature.result == argument) signature.result = foreign.projected_argument;
        for (auto& type : signature.parameters) {
            if (type == argument) type = foreign.projected_argument;
        }
    }
    Call site{std::move(signature), {Kind::Object, foreign.types.at(owner)}, key};
    site.id = original_spec ? original_spec : ins.operand;
    bindings_.specifications_.emplace(ins.operand, site);
    plan.calls.emplace(ins.operand, std::move(site));
    if ((ins.op == 0x6f || ins.op == 0xfe07) && plan.overrides.try_emplace(ins.operand).second &&
        (method.flags & 0x40u))
        closed_overrides(plan, ins.operand, foreign, key, method, arguments);
    return true;
}

// Compare against the open method after substituting only !0. In particular,
// an overload containing !!n must remain distinct even when arguments agree.
uint32_t InstanceImports::constructed_target(Foreign& foreign, const Method& method, const std::vector<Type>& arguments,
                                            const std::vector<uint32_t>& chain, Signature& signature) {
    const auto& source = *foreign.module;
    Contracts::View view{&source, foreign.closed_owner, &source, {}};
    view.type.children.emplace_back();
    for (auto type : foreign.declaring) view.type.children.push_back(generic_argument_node(source, type));
    std::vector<uint8_t> raw;
    Contracts::substitute_arguments(method, view, raw, arguments);

    const auto& tables = module_.tables;
    uint32_t selected = 0;
    for (auto layer = chain.rbegin(); layer != chain.rend(); ++layer) {
        const auto type = *layer;
        const auto first = tables.get(2, type & rid_mask, 5);
        const auto end = end_row(module_, type, 6);
        charge_members(member_budget_, first, end);
        charge_members(member_budget_, 0, tables.count(25));

        // A covariant override is a new CLR slot with a MethodImpl for the
        // nearest declaration. An unrelated newslot hides the old slot.
        uint32_t mapped = 0;
        for (uint32_t row = 1; row <= tables.count(25); ++row) {
            if (tables.get(25, row, 0) != (type & rid_mask)) continue;
            const auto body = tables.get(25, row, 1);
            const auto decl = tables.get(25, row, 2);
            if ((body & 1u) || (body >> 1) < first || (body >> 1) >= end)
                invalid("invalid imported MethodImpl body", 3);
            if (decl & 1u) {
                const auto member = 0x0a000000u | (decl >> 1);
                const auto* root = owner(member);
                if (!root || root->foreign != &foreign || root->definition != foreign.closed_owner)
                    invalid("wrong imported MethodImpl owner", 3);
                const auto name = tables.string(tables.get(10, decl >> 1, 1));
                if (name != module_.image.methods.at((body >> 1) - 1).name)
                    invalid("wrong imported MethodImpl declaration", 3);
                if (name != method.name) continue;
                if (selected || !same_signature(module_, member, source, method.token & rid_mask, 6))
                    invalid("wrong imported MethodImpl declaration", 3);
            } else if (!selected || (0x06000000u | (decl >> 1)) != selected) {
                invalid("wrong imported MethodImpl predecessor", 3);
            }
            if (mapped) invalid("duplicate imported MethodImpl", 3);
            mapped = 0x06000000u | (body >> 1);
        }
        if (mapped) {
            const auto& replacement = module_.image.methods.at((mapped & rid_mask) - 1);
            if (replacement.name != method.name || !(replacement.flags & 0x100u) ||
                !valid_constructed_override(replacement)) invalid("invalid imported covariant override", 3);
            charge_members(member_budget_, 0, tables.count(12));
            signature.result = imported_covariant_result(module_, mapped, selected, signature.result, raw);
            const auto* first_byte = module_.image.bytes.data() + replacement.signature_offset;
            raw.assign(first_byte, first_byte + replacement.signature_size);
        }

        const Method* candidate = nullptr;
        for (auto row = first; row < end; ++row) {
            const auto& current = module_.image.methods.at(row - 1);
            if (current.name != method.name || !(current.flags & 0x40u) ||
                current.signature_size != raw.size() ||
                !std::equal(raw.begin(), raw.end(), module_.image.bytes.data() + current.signature_offset))
                continue;
            if (candidate) invalid("ambiguous imported generic override", 3);
            candidate = &current;
        }
        if (mapped && (!candidate || candidate->token != mapped || !(candidate->flags & 0x100u)))
            invalid("invalid imported covariant override", 3);
        if (!candidate) continue;
        if (!mapped && (candidate->flags & 0x100u)) break;
        if (selected && (module_.image.methods.at((selected & rid_mask) - 1).flags & 0x20u))
            invalid("override of final imported slot", 3);
        if (!valid_constructed_override(*candidate) ||
            profile(module_, candidate->token) != profile(source, method.token))
            invalid("invalid imported generic override", 3);
        metadata::validate_generic_constraints(module_.pe, tables, candidate->token,
                                               instance_argument_nodes(module_, arguments));
        selected = candidate->token;
    }
    return selected;
}

// A retained local target must still be the selected implementation of
// a unique open declaration under its original, fully closed base.
void InstanceImports::retain_constructed(uint32_t key) {
    const auto prefix = key & 0xff000000u;
    const bool multi = multi_instance_method(key);
    const bool local_multi = prefix == multi_override_tag;
    const auto single = single_method_argument(key);
    const auto code = multi ? (key >> 18) & multi_instance_mask :
                      local_multi ? (key >> 15) & multi_instance_mask : 0u;
    const auto arguments = single != Type{} ? std::vector<Type>{single} : unpack_method_arguments(code);
    if (constructed_instance_method(key)) {
        const auto scope = multi ? (key >> 9) & multi_instance_mask : (key >> 12) & imported_member_mask;
        auto& foreign = instance_scope(scope);
        const auto& source = *foreign.module;
        const auto row = key & (multi ? multi_instance_mask : imported_member_mask);
        const auto& method = source.image.methods.at(row - 1);
        if (scope != foreign.scope_id || source.owners.at(method.token) != foreign.closed_owner ||
            !public_generic_instance(method, source.classes.at(foreign.closed_owner).sealed, false) ||
            bind_closed_generic(foreign, method, arguments) != key || bindings_.abstract_.count(key) ||
            !scalar_virtual_slot(foreign.scope.methods.at(key).signature))
            invalid("invalid retained constructed declaration", 3);
        return;
    }
    const auto& body = module_.image.methods.at((key & (local_multi ? multi_override_mask : rid_mask)) - 1);
    if (constructed_override_key(body.token, arguments) != key) invalid("invalid retained override key", 3);
    const auto receiver = module_.owners.at(body.token);
    if (!valid_constructed_override(body)) invalid("invalid retained constructed override", 3);
    std::vector<uint32_t> chain;
    const auto base = constructed_chain(module_, receiver, member_budget_, chain);
    if (base) {
        auto& foreign = instances_.at(base);
        const auto& source = *foreign.module;
        const auto first = source.tables.get(2, foreign.closed_owner & rid_mask, 5);
        const auto end = end_row(source, foreign.closed_owner, 6);
        charge_members(member_budget_, first, end);
        const Method* declaration = nullptr;
        Signature signature{};
        for (auto row = first; row < end; ++row) {
            const auto& candidate = source.image.methods.at(row - 1);
            if (candidate.name != body.name || (candidate.flags & ~0x480u) != 0x146u) continue;
            Signature shape{};
            if (!imported_instance_signature(source, candidate, foreign.declaring, shape, arguments) ||
                !scalar_virtual_slot(shape)) continue;
            if (constructed_target(foreign, candidate, arguments, chain, shape) != body.token) continue;
            if (declaration) invalid("ambiguous retained constructed slot", 3);
            declaration = &candidate;
            signature = std::move(shape);
        }
        if (!declaration) invalid("unbound retained constructed override", 3);
        bind_closed_generic(foreign, *declaration, arguments);
        generic_overrides_.push_back({0, receiver, body.token, arguments, std::move(signature)});
        return;
    }
    if (arguments.size() != 1) invalid("invalid retained constructed override", 3);
    const auto argument = arguments.front();
    // Replay a caller-side override of a non-generic imported base class.
    std::vector<uint32_t> local_chain;
    auto cursor = receiver;
    while ((cursor >> 24) == 2 && local_chain.size() < 64) {
        charge_members(member_budget_, 0, 1);
        const auto& info = module_.classes.at(cursor);
        if (!info.instance_supported || !ordinary(info) || info.abstract || info.initializer) break;
        local_chain.push_back(cursor);
        cursor = info.base;
    }
    const auto owner_it = instance_projection(cursor) ? owners_.find(cursor) : owners_.end();
    if (owner_it != owners_.end() && !owner_it->second.foreign->closed_owner) {
        auto& foreign = *owner_it->second.foreign;
        const auto& source = *foreign.module;
        std::map<uint32_t, uint32_t> definitions;
        for (const auto& entry : foreign.types) definitions.emplace(entry.second, entry.first);
        std::vector<uint32_t> imported_chain;
        for (auto anc = cursor; anc && instance_projection(anc) && definitions.count(anc) && imported_chain.size() < 64;
             anc = module_.classes.at(anc).base) {
            imported_chain.push_back(definitions.at(anc));
        }
        const Method* declaration = nullptr;
        Signature signature{};
        for (auto anc : imported_chain) {
            const auto first = source.tables.get(2, anc & rid_mask, 5);
            const auto end = end_row(source, anc, 6);
            charge_members(member_budget_, first, end);
            for (auto row = first; row < end; ++row) {
                const auto& candidate = source.image.methods.at(row - 1);
                if (candidate.name != body.name || candidate.calling_convention != 0x30 ||
                    (candidate.flags & 0x57u) != 0x46u) continue;
                InstanceSlot slot{};
                for (auto it = imported_chain.rbegin(); it != imported_chain.rend(); ++it)
                    advance_instance_slot(source, *it, source.image, candidate, slot);
                for (auto it = local_chain.rbegin(); it != local_chain.rend(); ++it)
                    advance_instance_slot(module_, *it, source.image, candidate, slot);
                if (slot.target != &body) continue;
                if (declaration) invalid("ambiguous retained constructed slot", 3);
                if (profile(module_, body.token) != profile(source, candidate.token))
                    invalid("generic class override constraint mismatch", 3);
                metadata::validate_generic_constraints(module_.pe, module_.tables, body.token,
                                                       {generic_argument_node(module_, argument)});
                const auto bound = bind_generic(foreign, candidate.token, argument);
                const auto& shape = foreign.scope.methods.at(bound).signature;
                if (!scalar_virtual_slot(shape)) invalid("invalid retained constructed signature", 3);
                declaration = &candidate;
                signature = shape;
            }
        }
        if (declaration) {
            generic_overrides_.push_back({0, receiver, body.token, arguments, std::move(signature)});
            return;
        }
    }
    // Replay a caller-side generic implementation of an imported generic interface.
    if (contracts_) {
        Signature matched{};
        bool found = false;
        for (const auto& need : contracts_->requested) {
            const auto rec_it = contracts_->receivers.find(need.first);
            if (rec_it == contracts_->receivers.end()) continue;
            const auto choice_it = rec_it->second.find(receiver);
            if (choice_it == rec_it->second.end()) continue;
            const auto& iface_source = *need.second->source;
            const auto first = iface_source.tables.get(2, need.second->definition & rid_mask, 5);
            const auto end = end_row(iface_source, need.second->definition, 6);
            charge_members(member_budget_, first, end);
            for (auto row = first; row < end; ++row) {
                const auto& decl = iface_source.image.methods.at(row - 1);
                if (decl.name != body.name || decl.calling_convention != 0x30 ||
                    (decl.flags & 0x2177u) != 0x146u) continue;
                Signature concrete{};
                const auto chosen = contracts_->select(*this, decl, receiver, choice_it->second, concrete, argument);
                if (chosen.source != &module_ || chosen.token != body.token) continue;
                metadata::validate_generic_constraints(module_.pe, module_.tables, body.token,
                                                       {generic_argument_node(module_, argument)});
                if (!scalar_virtual_slot(concrete)) invalid("invalid retained constructed signature", 3);
                if (found && (matched.result != concrete.result || matched.parameters != concrete.parameters))
                    invalid("ambiguous retained constructed slot", 3);
                matched = std::move(concrete);
                found = true;
            }
        }
        if (found) {
            generic_overrides_.push_back({0, receiver, body.token, arguments, std::move(matched)});
            return;
        }
    }
    invalid("unbound retained constructed override", 3);
}

void InstanceImports::closed_overrides(Plan& plan, uint32_t operand, Foreign& foreign, uint32_t implementation,
                                       const Method& method, const std::vector<Type>& arguments) {
    const auto projected = foreign.types.at(foreign.closed_owner);
    // A delegate's MethodInfo may have been retained across entry plans.
    // Rebind its concrete declaration even without a caller MethodSpec.
    const auto* site = operand == implementation ? nullptr : &plan.calls.at(operand);
    // A variant view can widen the caller result or narrow its parameters.
    // Overrides still implement the concrete receiver's original class slot.
    const auto& requested = site && site->owner.token >> 24 != 27
        ? site->signature : foreign.scope.methods.at(implementation).signature;
    auto& targets = plan.overrides.at(operand);
    // Interface and abstract declarations have no instantiable root body.
    if (!foreign.module->classes.at(foreign.closed_owner).abstract) {
        if (!targets.emplace(projected, implementation).second) invalid("duplicate constructed receiver", 3);
    }
    for (const auto& item : module_.classes) {
        charge_members(member_budget_, 0, 1);
        const auto receiver = item.first;
        if (site && site->owner.token >> 24 == 27 && !contracts_->inherits(receiver, projected)) continue;
        if (derived_definition(receiver)) {
            auto base = receiver;
            for (size_t depth = 0; depth < 64 && derived_definition(base); ++depth)
                base = module_.classes.at(base).base;
            if (base != projected) continue;
            auto selected = derived_target(foreign, method, arguments, receiver);
            if (!selected.token) {
                if (method.flags & 0x400u) invalid("missing imported virtual implementation", 3);
                targets.emplace(receiver, implementation);
            } else {
                generic_overrides_.push_back({operand, receiver, selected.token, arguments, requested,
                                              std::move(selected.declaring)});
            }
            continue;
        }
        if ((receiver >> 24) != 2 || !item.second.instance_supported) continue;
        std::vector<uint32_t> chain;
        if (constructed_chain(module_, receiver, member_budget_, chain) != projected) continue;
        auto signature = requested;
        const auto token = constructed_target(foreign, method, arguments, chain, signature);
        if (!token) {
            if (method.flags & 0x400u) invalid("missing imported virtual implementation", 3);
            targets.emplace(receiver, implementation);
        } else {
            generic_overrides_.push_back({operand, receiver, token, arguments, std::move(signature)});
        }
    }
}

std::vector<InstanceImports::GenericOverride> InstanceImports::take_generic_overrides() {
    return std::exchange(generic_overrides_, {});
}
