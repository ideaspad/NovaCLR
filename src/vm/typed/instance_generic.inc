// Included after the checked application-interface projection helpers.
// Compare constraints on every participating slot, even when two different
// declarations would both accept the particular argument at this call site.
uint32_t InstanceImports::profile(const Module& source, uint32_t method) {
    const auto& target = source.image.methods.at((method & rid_mask) - 1);
    const auto cached = profiles_.find(&target);
    if (cached != profiles_.end()) return cached->second;
    const auto& tables = source.tables;
    const auto owner = ((method & rid_mask) << 1) | 1u;
    if (target.signature_size < 2 || (target.calling_convention != 0x30 && target.calling_convention != 0x10))
        invalid("invalid imported generic signature", 3);
    const auto count = source.image.bytes.at(target.signature_offset + 1);
    if (!count || count > imported_method_arity_limit) invalid("unsupported imported method arity");
    // Match constraints by GenericParam.Number, not by physical row order.
    // Keep zero for the ordinary unconstrained iterator factory.
    uint32_t flags = 0;
    std::vector<uint32_t> parameters(count);
    charge_members(member_budget_, 0, tables.count(42));
    for (uint32_t row = 1; row <= tables.count(42); ++row) {
        if (tables.get(42, row, 2) != owner) continue;
        const auto index = tables.get(42, row, 0);
        if (index >= count || parameters[index]) invalid("invalid imported generic parameter", 3);
        parameters[index] = row;
        const auto kind = tables.get(42, row, 1);
        if (kind && kind != 4) invalid("unsupported imported generic parameter");
        if (kind) flags |= 1u << index;
    }
    if (std::find(parameters.begin(), parameters.end(), 0u) != parameters.end()) {
        invalid("missing imported generic parameter", 3);
    }
    charge_members(member_budget_, 0, tables.count(44));
    for (uint32_t row = 1; row <= tables.count(44); ++row) {
        if (std::find(parameters.begin(), parameters.end(), tables.get(44, row, 0)) != parameters.end())
            invalid("unsupported imported generic bound");
    }
    profiles_.emplace(&target, flags);
    return flags;
}

namespace {

// Static ldftn has no receiver. Keep this projection to exact primitive
// slots, since the stack representation alone loses signedness and width.
Signature static_generic_address(const Module& source, const Method& method, Type argument) {
    Shape shape(source, {method.signature_offset, method.signature_size});
    if (method.parameter_count > 32 || !shape.take({0x10, 1, static_cast<uint8_t>(method.parameter_count)}))
        invalid("unsupported static generic address");
    Signature result{};
    for (uint32_t i = 0; i <= method.parameter_count; ++i) {
        Type slot{};
        if (shape.take({0x1e, 0})) slot = argument;
        else if (shape.take({8})) slot = {Kind::I32};
        else if (shape.take({14})) slot = {Kind::String};
        else if (i || !shape.take({1})) invalid("unsupported static generic address slot");
        if (i) result.parameters.push_back(slot);
        else result.result = slot;
    }
    if (!shape.end()) invalid("invalid static generic address signature", 3);
    return result;
}

}  // namespace

uint32_t InstanceImports::bind_generic(Foreign& foreign, uint32_t token, Type argument) {
    const auto& source = *foreign.module;
    const auto rid = token & rid_mask;
    if ((token >> 24) != 6 || !rid || rid > 65535 || rid > source.image.methods.size() ||
        !foreign.scope_id || foreign.scope_id > 255 || !single_imported_method_argument(argument))
        invalid("invalid imported generic identity", 3);
    const auto prefix = argument.kind == Kind::I32 ? imported_i4_method :
                        argument.kind == Kind::String ? imported_string_method : imported_object_method;
    const auto key = prefix | (foreign.scope_id << 16) | rid;
    if (foreign.methods.count(key)) {
        const auto& previous = foreign.scope.methods.at(key);
        if (previous.method != bindings_.method(key) || previous.method->token != token ||
            previous.method_arguments.size() != 1 || previous.method_arguments[0] != argument)
            invalid("inconsistent imported generic method", 3);
        return key;
    }
    const auto& method = source.image.methods.at(rid - 1);
    const auto declaring = source.owners.at(token);
    const bool is_static = method.calling_convention == 0x10;
    const bool supported = is_static ? (method.flags & 7u) == 6 && linked_static_body(method) :
        method.calling_convention == 0x30 &&
        ((method.flags & 0x57u) == 0x46u || (method.flags & ~0x80u) == 6u);
    if (method.token != token || !foreign.types.count(declaring) || !supported ||
        (is_static && source.classes.at(0x02000001u).initializer) ||
        method.name == ".ctor" || method.name == ".cctor" || method.has_sections ||
        (method.impl_flags & 0x27u) || (method.flags & 0x2000u))
        invalid("unsupported imported generic body");
    const bool abstract = (method.flags & 0x400u) != 0;
    if (abstract ? ((method.flags & 0x20u) || method.rva || method.il_size ||
                    !source.classes.at(declaring).abstract) : !method.il_size)
        invalid("invalid imported generic virtual body", 3);
    if (bindings_.methods_.size() >= 1024) invalid("imported method limit", 7);
    profile(source, token);
    metadata::validate_generic_constraints(source.pe, source.tables, token, {generic_argument_node(source, argument)});
    // A supported concrete owner is non-generic. Its empty declaring scope
    // rejects !n while preserving !!0 until substitution of this MethodSpec.
    const Contracts::View view{&source, declaring, &source, {}};
    std::vector<uint8_t> raw;
    auto& body = foreign.scope.methods[key];
    body.signature = is_static ? static_generic_address(source, method, argument)
                               : Contracts::substitute(method, view, raw, argument);
    body.owner = declaring;
    body.method = &method;
    body.method_arguments.push_back(argument);
    foreign.methods.emplace(key, key);
    if (!bindings_.methods_.emplace(key, InstanceBindings::Definition{&method, &source.image}).second)
        invalid("conflicting imported generic method", 3);
    if (abstract) {
        const Type owner{Kind::Object, foreign.types.at(declaring)};
        bindings_.abstract_.emplace(key, Call{body.signature, owner, key});
    } else {
        queue_.emplace_back(&foreign, key);
    }
    return key;
}

Type imported_virtual_argument(const Module& module, const Function& caller, uint32_t token, uint32_t owner) {
    const auto& types = caller.declaring_arguments;
    const auto& methods = caller.method_arguments;
    if ((owner >> 24) != 1 || (token >> 24) != 43 || caller.origin || (types.empty() && methods.empty()) ||
        types.size() > 64 || methods.size() > 64) return {};
    const metadata::GenericScope scope{static_cast<uint32_t>(types.size()), static_cast<uint32_t>(methods.size())};
    const auto spec = metadata::read_method_spec(module.pe, module.tables, token, scope);
    if ((spec.method_token >> 24) != 10 || spec.arguments.size() != 1 ||
        module.tables.get(10, spec.method_token & rid_mask, 0) != (((owner & rid_mask) << 3) | 1u)) return {};
    const auto& node = spec.arguments.front();
    if (node.kind == metadata::ElementType::I4) return {Kind::I32};
    if (node.kind == metadata::ElementType::String) return {Kind::String};
    if (node.kind == metadata::ElementType::Object) return {Kind::Object};
    if (node.kind != metadata::ElementType::Var && node.kind != metadata::ElementType::MethodVar) return {};
    const auto& args = node.kind == metadata::ElementType::Var ? types : methods;
    const auto value = args.at(node.variable);
    if (!single_imported_method_argument(value)) invalid("unsupported imported method argument");
    return value;
}

std::vector<Type> imported_virtual_arguments(const Module& module, const Function& caller,
                                             uint32_t token, uint32_t parent) {
    const auto& types = caller.declaring_arguments;
    const auto& methods = caller.method_arguments;
    if (((parent >> 24) != 1 && (parent >> 24) != 27) || (token >> 24) != 43 || caller.origin ||
        (types.empty() && methods.empty()) || types.size() > 64 || methods.size() > 64) return {};
    const metadata::GenericScope scope{static_cast<uint32_t>(types.size()), static_cast<uint32_t>(methods.size())};
    const auto spec = metadata::read_method_spec(module.pe, module.tables, token, scope);
    const auto expected_parent = ((parent & rid_mask) << 3) | ((parent >> 24) == 1 ? 1u : 4u);
    if ((spec.method_token >> 24) != 10 || spec.arguments.empty() ||
        spec.arguments.size() > imported_method_arity_limit ||
        module.tables.get(10, spec.method_token & rid_mask, 0) != expected_parent) return {};
    std::vector<Type> result;
    result.reserve(spec.arguments.size());
    bool has_variable = false;
    for (const auto& node : spec.arguments) {
        Type value{};
        if (node.kind == metadata::ElementType::I4) value = {Kind::I32};
        else if (node.kind == metadata::ElementType::String) value = {Kind::String};
        else if (node.kind == metadata::ElementType::Object) value = {Kind::Object};
        else if (node.kind == metadata::ElementType::Var || node.kind == metadata::ElementType::MethodVar) {
            has_variable = true;
            const auto& args = node.kind == metadata::ElementType::Var ? types : methods;
            value = args.at(node.variable);
        } else return {};
        if (spec.arguments.size() == 1 ? !single_imported_method_argument(value)
                                       : (value != Type{Kind::I32} && value != Type{Kind::String}))
            invalid("unsupported imported method argument");
        result.push_back(value);
    }
    return has_variable ? result : std::vector<Type>{};
}

bool InstanceImports::generic_call(Plan& plan, Instruction& ins, const Function* caller) {
    const auto reference = module_.tables.get(43, ins.operand & rid_mask, 0);
    if (!(reference & 1u)) return false;
    const auto member = 0x0a000000u | (reference >> 1);
    const auto* type = owner(member);
    const auto parent = module_.tables.get(10, reference >> 1, 0);
    // The TypeSpec owner must be the projection selected for this caller.
    if (type && (parent & 7u) != (type->foreign->closed_owner ? 4u : 1u)) return false;
    if (!type) {
        const auto face = 0x1b000000u | (parent >> 3);
        if (!contracts_ || (parent & 7u) != 4 ||
            (!contracts_->requested.count(face) && !contracts_->faults.count(face))) return false;
    }
    const auto blob = module_.tables.blob(module_.tables.get(10, reference >> 1, 2));
    if (!blob.size) return false;
    const auto convention = module_.image.bytes[blob.offset];
    const bool static_address = ins.op == 0xfe06 && convention == 0x10 && type && !type->foreign->closed_owner;
    if (caller && type && !type->foreign->closed_owner && convention == 0x10 && ins.op == 0x28)
        return reference_call(plan, *caller, ins, *type);
    if (!static_address && convention != 0x30) return false;
    const bool dispatch = ins.op == 0x6f || ins.op == 0xfe07;
    if (ins.tail || ins.constraint || (!dispatch && ins.op != 0x28 && ins.op != 0xfe06))
        invalid("unsupported imported generic call");
    const uint32_t parent_token = (parent & 7u) == 1u ? (0x01000000u | (parent >> 3)) :
                                  (parent & 7u) == 4u ? (0x1b000000u | (parent >> 3)) : 0u;
    const auto scoped_args = caller && !static_address && parent_token
        ? imported_virtual_arguments(module_, *caller, ins.operand, parent_token)
        : std::vector<Type>{};
    const bool scoped = !scoped_args.empty();
    std::vector<Type> arguments;
    if (scoped) {
        if (scoped_args.size() != 1 && type && !type->foreign->closed_owner)
            invalid("unsupported imported method argument");
        arguments = scoped_args;
    } else {
        const auto spec = metadata::read_method_spec(module_.pe, module_.tables, ins.operand);
        if (spec.method_token != member || spec.arguments.empty() ||
            spec.arguments.size() > imported_method_arity_limit ||
            (spec.arguments.size() != 1 && type && !type->foreign->closed_owner))
            invalid("unsupported imported method argument");
        for (const auto& node : spec.arguments) {
            if (node.kind != metadata::ElementType::I4 && node.kind != metadata::ElementType::String &&
                !(spec.arguments.size() == 1 && node.kind == metadata::ElementType::Object))
                invalid("unsupported imported method argument");
            arguments.push_back(Contracts::slot(node.kind));
        }
    }
    const auto argument = arguments.front();
    const uint32_t original_spec = ins.operand;
    if (!type) {
        if (scoped) ins.operand = ++next_call_;
        return interface_call(plan, ins, member, arguments, original_spec);
    }
    if (!static_address && !scoped && argument == Type{Kind::I32} && !type->foreign->closed_owner &&
        iterator_call(plan, ins, member, *type))
        return true;

    auto& foreign = *type->foreign;
    const auto& source = *foreign.module;
    const auto name = module_.tables.string(module_.tables.get(10, reference >> 1, 1));
    const auto first = source.tables.get(2, type->definition & rid_mask, 5);
    const auto end = end_row(source, type->definition, 6);
    charge_members(member_budget_, first, end);
    uint32_t token = 0;
    for (auto row = first; row < end; ++row) {
        const auto& method = source.image.methods.at(row - 1);
        if (method.name != name || !same_signature(module_, member, source, row, 6)) continue;
        if (token) invalid("ambiguous imported generic method", 4);
        token = method.token;
    }
    if (!token) invalid("missing imported generic method", 4);
    if (foreign.closed_owner) {
        if (scoped) ins.operand = ++next_call_;
        return closed_generic_call(plan, ins, foreign, source.image.methods.at((token & rid_mask) - 1),
                                   arguments, original_spec);
    }
    const auto key = bind_generic(foreign, token, argument);
    const auto& body = foreign.scope.methods.at(key);
    if (!dispatch && (body.method->flags & 0x0400u)) invalid("direct imported generic abstract call", 3);
    if (static_address == body.signature.instance || (ins.op == 0xfe07 && !(body.method->flags & 0x40u)))
        invalid("invalid imported generic address", 3);
    Call site{body.signature, {Kind::Object, foreign.types.at(type->definition)}, key};
    site.id = original_spec;
    // An address must not take over a direct scalar call's MethodSpec.
    // A virtual slot can close differently at the same IL offset.
    // Retain the original id for source replay in either case.
    if (static_address || scoped) ins.operand = ++next_call_;
    bindings_.specifications_.emplace(ins.operand, site);
    plan.calls.emplace(ins.operand, std::move(site));
    if (dispatch) virtual_call(plan, foreign, token, ins.operand, false, argument);
    return true;
}
