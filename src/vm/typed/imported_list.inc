namespace {
// Probe the one supported MethodSpec without consuming MethodSpecs intended
// for other binders. The linked metadata resolver checks the original call,
// including the uninstantiated signature and all target constraints.
uint32_t list_spec_member(const Module& module, uint32_t token) {
    const auto row = token & rid_mask;
    const auto& t = module.tables;
    if ((token >> 24) != 43 || !row || row > t.count(43)) return 0;
    const auto method = t.get(43, row, 0);
    if (!(method & 1u) || !(method >> 1) || (method >> 1) > t.count(10) ||
        !Shape(module, t.blob(t.get(43, row, 1))).end({0x0a, 1, 8})) return 0;
    return 0x0a000000u | (method >> 1);
}

ImportedInstance list_owner_spec(const Module& module, uint32_t row) {
    const auto& tables = module.tables;
    if (!row || row > tables.count(27) || row > imported_member_mask) return {};
    Shape shape(module, tables.blob(tables.get(27, row, 0)));
    if (!shape.take({0x15})) return {};
    const auto spec = imported_instance(shape);
    return spec.arguments.size() == 1 && spec.arguments.front() == Type{Kind::I32} && shape.end()
        ? spec : ImportedInstance{};
}

uint32_t list_member_owner(const Module& module, uint32_t member) {
    const auto rid = member & rid_mask;
    if ((member >> 24) != 10 || !rid || rid > module.tables.count(10)) return 0;
    const auto parent = module.tables.get(10, rid, 0);
    return (parent & 7u) == 4 ? list_owner_spec(module, parent >> 3).key : 0;
}
} // namespace

// Compare raw instance slots independently in each image. In particular,
// !0 on a constructed receiver cannot be supplied by !!0 or a literal I4.
bool imported_list_instance(const Module& module, uint32_t token, Type argument, Signature& signature,
                            uint32_t projected) {
    const auto table = token >> 24;
    const auto row = token & rid_mask;
    const auto& t = module.tables;
    if ((table != 6 && table != 10) || !row || row > t.count(table)) return false;
    const bool closed = argument == Type{Kind::I32};
    if (!closed && argument != Type{}) return false;
    if (table == 10) {
        const auto parent = t.get(10, row, 0);
        if (closed) {
            if (!projected || list_member_owner(module, token) != projected) return false;
        } else if ((parent & 7u) != 1 || projected != (0x01000000u | (parent >> 3))) return false;
    }
    const auto blob = t.blob(t.get(table, row, table == 10 ? 2 : 4));
    if (blob.size < 7 || blob.size > 512) return false;
    const auto count = module.image.bytes[blob.offset + 1];
    Shape reader(module, blob);
    if (count > 64 || !reader.take({0x20, count})) return false;
    Signature result{};
    result.instance = true;
    bool list = false;
    for (uint32_t i = 0; i <= count; ++i) {
        Type slot{};
        if (!i && reader.take({1})) continue;
        if (closed ? reader.take({0x13, 0}) : reader.take({8})) {
            slot = {Kind::I32};
        } else {
            uint32_t owner = 0;
            if (!reader.take({0x15, 0x12}) || !reader.type_ref(owner) || !list_type_ref(module, owner, false) ||
                !(closed ? reader.take({1, 0x13, 0}) : reader.take({1, 8}))) return false;
            list = true;
            slot = {Kind::IntList};
        }
        if (i) result.parameters.push_back(slot);
        else result.result = slot;
    }
    if (!list || !reader.end()) return false;
    signature = std::move(result);
    return true;
}

// A method and its reference can use different TypeRef RIDs. Read only
// exact static signatures, comparing the closed shape across the two images.
bool imported_list_signature(const Module& module, uint32_t token, Signature& signature,
                             bool generic_definition, uint32_t projected_list_owner) {
    if (generic_definition && (token >> 24) != 6) return false;
    const bool generic = generic_definition || (token >> 24) == 43;
    if ((token >> 24) == 43) token = list_spec_member(module, token);
    const auto table = token >> 24;
    if (projected_list_owner && table == 10 && list_member_owner(module, token) != projected_list_owner)
        return false;
    const auto rid = token & rid_mask;
    if ((table != 6 && table != 10) || !rid || rid > module.tables.count(table)) return false;
    const auto blob = module.tables.blob(module.tables.get(table, rid, table == 10 ? 2 : 4));
    if (blob.size < 7 || blob.size > 512) return false;
    const auto* bytes = module.image.bytes.data() + blob.offset;
    const auto count = bytes[generic ? 2 : 1];
    Shape reader(module, blob);
    if (count > 64 || !(generic ? reader.take({0x10, 1, count}) : reader.take({0, count}))) return false;
    Signature result{};
    bool list = false;
    for (uint32_t i = 0; i <= count; ++i) {
        if (!reader.remaining()) return false;
        Type slot{};
        const auto tag = bytes[blob.size - reader.remaining()];
        if (tag == 8 || (!i && tag == 1)) {
            if (!reader.take({tag})) return false;
            slot = {tag == 8 ? Kind::I32 : Kind::Void};
        } else if ((generic && reader.take({0x1e, 0})) || (projected_list_owner && reader.take({0x13, 0}))) {
            slot = {Kind::I32};
        } else {
            uint32_t owner = 0;
            if (!reader.take({0x15, 0x12}) || !reader.type_ref(owner) ||
                !list_type_ref(module, owner, false) ||
                !((projected_list_owner && reader.take({1, 0x13, 0})) ||
                  (generic && reader.take({1, 0x1e, 0})) ||
                  (!generic && !projected_list_owner && reader.take({1, 8})))) return false;
            list = true;
            slot = {Kind::IntList};
        }
        if (i) result.parameters.push_back(slot);
        else result.result = slot;
    }
    if (!list || !reader.end()) return false;
    signature = std::move(result);
    return true;
}

namespace {
bool imported_list_body(const Signature& signature) {
    constexpr Type list{Kind::IntList};
    const auto& params = signature.parameters;
    return signature.result == list || std::find(params.begin(), params.end(), list) != params.end();
}

// Verify an imported body against its own metadata before projecting keys
// into the caller. Use the original BCL dependency registry and the same
// per-plan external site and IL budgets as ordinary managed calls.
bool bind_imported_list(const Module& source, const Function& fn, const Instruction& ins,
                        Plan& scope, Plan& plan, size_t& remaining_il, size_t& sites, Call& call) {
    if (!plan.dependencies || (ins.operand >> 24) != 10 || (ins.op != 0x28 && ins.op != 0x6f)) return false;
    const auto token = ins.operand;
    const auto& tables = source.tables;
    if (!(token & rid_mask) || (token & rid_mask) > tables.count(10)) return false;
    const auto parent = tables.get(10, token & rid_mask, 0);
    if ((parent & 7u) != 4 || !(parent >> 3) || (parent >> 3) > tables.count(27)) return false;
    Shape type(source, tables.blob(tables.get(27, parent >> 3, 0)));
    uint32_t owner = 0;
    if (!type.take({0x15, 0x12}) || !type.type_ref(owner) ||
        !list_type_ref(source, owner, false)) return false;
    if (!type.end({1, 8})) {
        const bool declaring = type.end({1, 0x13, 0});
        const auto& args = declaring ? fn.declaring_arguments : fn.method_arguments;
        if ((!declaring && !type.end({1, 0x1e, 0})) || args.size() != 1 || args.front() != Type{Kind::I32})
            return false;
    }
    const auto found = scope.calls.find(token);
    if (found != scope.calls.end()) {
        call = found->second;
        return true;
    }
    if (plan.external.size() + plan.linked_calls.size() + plan.sequences.size() + sites >= 128)
        invalid("external call limit", 7);
    scope.dependencies = plan.dependencies;
    const LinkedListAdd* add = nullptr;
    const LinkedListItem* item = nullptr;
    auto graph = plan.dependencies->bind_instance(source, token, fn, &add, &item);
    size_t bytes = 0;
    if (add || item) {
        if (item && (item->range() || item->predicate())) invalid("unsupported imported list callback");
        const auto op = item ? ListOp::LinkedItem : ListOp::LinkedAdd;
        const auto& signature = item ? item->signature() : add->signature();
        call = {signature, {Kind::IntList}, token, Builtin::IntList, static_cast<uint32_t>(op)};
        bytes = item ? item->bytes() : add->bytes();
    } else if (graph && graph->root().list_receiver()) {
        call = {graph->root().function.signature, {}, token};
        bytes = graph->bytes();
        scope.linked_calls.emplace(token, std::move(graph));
    } else {
        invalid("unbound imported list operation");
    }
    if (bytes > remaining_il) invalid("external IL limit", 7);
    remaining_il -= bytes;
    ++sites;
    return true;
}
} // namespace

// Static calls need a closed declaring type, even for a static class with
// no instance constructor. Reuse the caller's canonical TypeSpec identity,
// without publishing a constructor, instance field or virtual slot.
void InstanceImports::index_list_owners(const std::map<uint32_t, Owner>& templates) {
    const auto last = std::min(module_.tables.count(27), imported_member_mask);
    for (uint32_t row = 1; row <= last; ++row) {
        const auto spec = list_owner_spec(module_, row);
        if (!spec.key || list_owners_.count(spec.key)) continue;
        const auto found = templates.find(spec.owner);
        if (found == templates.end()) continue;
        const auto& owner = found->second;
        const auto& source = *owner.foreign->module;
        const auto& type = source.classes.at(owner.definition);
        if (!type.generic || !type.extends_object || type.is_interface || type.value_type ||
            type.delegate || type.initializer || type.enclosing || (type.attributes & 0x103fu) != 1)
            continue;
        // A non-static class needs the existing constructor/layout projection.
        // Static classes have no instance layout, and remain abstract so that
        // they cannot pass the allocator's concrete-receiver check.
        if (!module_.classes.count(spec.key) && !(type.abstract && type.sealed && type.interfaces.empty()))
            continue;
        if (list_owners_.size() >= 256) invalid("imported list owner limit", 7);
        list_owners_.emplace(spec.key, ListOwner{&source, owner.definition, row, {}});
        // Static entry initialization consults the caller's class table.
        // Keep any existing instance projection and its checked layout.
        if (!module_.classes.count(spec.key)) {
            auto descriptor = type;
            descriptor.base = 0;
            descriptor.generic = false;
            descriptor.instance_supported = true;
            module_.classes.emplace(spec.key, std::move(descriptor));
        }
    }
}

// The accepted construction is exactly Int32 in each occupied position.
// Compare the open !0 and !!0 slots before using their common storage type.
bool InstanceImports::generic_list_call(Plan& plan, const Instruction& ins) {
    if (ins.op != 0x28 || ins.constraint || ins.tail) return false;
    const bool generic = (ins.operand >> 24) == 43;
    const auto member = generic ? list_spec_member(module_, ins.operand) : ins.operand;
    const auto projected = list_member_owner(module_, member);
    if (!member || (!generic && !projected)) return false;
    const auto found = list_owners_.find(projected);
    auto* container = found != list_owners_.end() ? &found->second : nullptr;
    const auto* type = projected ? nullptr : owner(member);
    Signature slots;
    if ((!container && (!type || type->foreign->closed_owner)) ||
        !imported_list_signature(module_, ins.operand, slots, false, projected)) return false;
    const auto& source = container ? *container->module : *type->foreign->module;
    const auto definition = container ? container->definition : type->definition;
    const auto first = source.tables.get(2, definition & rid_mask, 5);
    charge_members(member_budget_, first, end_row(source, definition, 6));
    const auto closed = metadata::close_linked_method_spec(module_.pe, module_.tables, ins.operand,
                                                           source.pe, source.tables);
    const auto token = closed.method_token;
    const auto exact = [](const auto& args, bool expected) {
        return expected ? args.size() == 1 && args.front().kind == metadata::ElementType::I4 : args.empty();
    };
    if (closed.origin.token != ins.operand || closed.origin.mvid != module_.image.mvid ||
        closed.target_mvid != source.image.mvid || closed.target_assembly != source.image.assembly_identity ||
        closed.declaring_type != definition || !exact(closed.declaring_arguments, container != nullptr) ||
        !exact(closed.arguments, generic) || (token >> 24) != 6 || !(token & rid_mask) ||
        (token & rid_mask) > 65535 || source.owners.at(token) != definition)
        invalid("invalid imported list instantiation", 3);
    const auto& method = source.image.methods.at((token & rid_mask) - 1);
    Signature target;
    if (method.token != token || (method.flags & 7u) != 6 || !linked_static_body(method) ||
        method.has_sections || method.calling_convention != (generic ? 0x10 : 0) ||
        method.parameter_count != slots.parameters.size() ||
        !imported_list_signature(source, token, target, generic, projected) ||
        target.result != slots.result || target.parameters != slots.parameters)
        invalid("unsupported generic list import");
    auto& foreign = container ? container->scopes[generic] : *type->foreign;
    if (!foreign.module) {
        foreign.module = &source;
        foreign.scope.image = &source.image;
        foreign.list_owner = definition;
        foreign.scope_id = container->spec;
        foreign.declaring = {{Kind::I32}};
        foreign.types.emplace(definition, projected);
        foreign.scope.closed_owners[1].identity = {definition, static_cast<uint64_t>(Kind::I32) << 32};
    }
    const auto key = register_method(foreign, token, std::move(target));
    auto& fn = foreign.scope.methods.at(token);
    if (generic) fn.method_arguments = {{Kind::I32}};
    const Type owner_type{Kind::Object, foreign.types.at(definition)};
    plan.calls.emplace(ins.operand, Call{std::move(slots), owner_type, key});
    return true;
}
