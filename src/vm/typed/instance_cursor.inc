namespace {

local_cursor::Targets imported_cursor_slots(const Module& source, uint32_t definition, uint32_t iterator) {
    if (iterator == definition) return local_cursor::resolve(source, definition);
    auto source_slots = local_cursor::resolve(source, definition, 8, local_cursor::Role::Source);
    auto cursor_slots = local_cursor::resolve(source, iterator, 8, local_cursor::Role::Iterator);
    if (source_slots.size() != 1 || cursor_slots.size() != 3 || !local_cursor::range_interfaces(source, iterator)) return {};
    source_slots.merge(cursor_slots);
    return source_slots;
}

// A private iterator has no TypeRef in the consuming image. Find its type
// from actual newobj operands, then verify every reachable ret against
// that single sealed result. Do not infer an identity from a class name.
uint32_t constructed_cursor(const Module& source, uint32_t definition, size_t& remaining, size_t& discovery) {
    const auto slots = local_cursor::resolve(source, definition, 8, local_cursor::Role::Source);
    if (slots.empty()) return 0;
    const auto token = slots.at(local_cursor::Open);
    const auto& method = source.image.methods.at((token & rid_mask) - 1);
    if (method.has_sections || !method.il_size || method.impl_flags || method.token != token) return 0;
    if (method.il_size > discovery) invalid("imported cursor discovery limit", 7);
    discovery -= method.il_size;
    Function function;
    function.method = &method;
    function.owner = definition;
    decode(source, function);
    uint32_t type = 0;
    for (const auto& ins : function.code) {
        if (ins.op != 0x73 || ins.operand >> 24 != 6) continue;
        const auto owner = source.owners.find(ins.operand);
        if (owner == source.owners.end() || (type && owner->second != type)) return 0;
        type = owner->second;
    }
    if (!type || type == definition) return 0;
    const auto& candidate = source.classes.at(type);
    // Internal top-level classes and private classes nested in the source
    // remain inaccessible to the caller. Only this assembly may construct them.
    const auto visibility = candidate.attributes & 7u;
    if (candidate.enclosing ? candidate.enclosing != definition || (visibility != 2 && visibility != 3)
                            : visibility > 1) return 0;
    if (!candidate.instance_supported || !ordinary(candidate) || !candidate.extends_object ||
        candidate.initializer || !candidate.sealed || candidate.abstract) return 0;
    const auto first = source.tables.get(2, type & rid_mask, 5);
    const auto end = end_row(source, type, 6);
    charge_members(remaining, first, end);
    for (auto row = first; row < end; ++row) {
        const auto& member = source.image.methods.at(row - 1);
        if (member.name == "Finalize" && (member.flags & 0x40u)) return 0;
    }
    return type;
}

}  // namespace

// Keep the four MethodDefs in the declaring module until frame verification.
// The application plan sees only projected keys, never a foreign definition RID.
void InstanceImports::bind_cursors(Plan& plan) {
    bool ranges = false;
    std::set<uint32_t> constructed;
    for (const auto& site : plan.calls) {
        const auto& call = site.second;
        if (call.builtin == Builtin::IntList && call.id == static_cast<uint32_t>(ListOp::LinkedItem) &&
            !call.signature.parameters.empty() && call.signature.parameters.back() == Type{Kind::IntEnumerable}) {
            const auto* operation = plan.dependencies->list_item(module_.image, site.first);
            if (operation && operation->range()) ranges = true;
        }
        if (call.builtin == Builtin::IntMap && call.owner == Type{Kind::IntMap, map_generic_sequence} &&
            call.id == static_cast<uint32_t>(MapOp::BoxCursor)) ranges = true;
        if (plan.sequences.count(site.first) && local_cursor::consumer(call) &&
            call.id == static_cast<uint32_t>(LinqOp::Sum)) ranges = true;
        if (call.builtin != Builtin::None || call.owner.kind != Kind::Object || call.owner.token >> 24 != 1)
            continue;
        const auto* method = bindings_.method(call.method);
        if (method && method->name == ".ctor") constructed.insert(call.owner.token);
    }
    if (ranges) register_cursors(plan, constructed);
}

void InstanceImports::register_cursors(Plan& plan, const std::set<uint32_t>& constructed) {
    for (const auto owner : constructed) {
        const auto resolved = owners_.find(owner);
        if (resolved == owners_.end() || bindings_.cursors_.count(owner)) continue;
        auto& foreign = *resolved->second.foreign;
        const auto& source = *foreign.module;
        const auto definition = resolved->second.definition;
        if (!local_cursor::range_interfaces(source, definition)) continue;
        auto iterator = definition;
        auto slots = local_cursor::resolve(source, definition);
        if (slots.empty()) {
            iterator = constructed_cursor(source, definition, member_budget_, discovery_budget_);
            if (!iterator) continue;
            slots = imported_cursor_slots(source, definition, iterator);
            if (slots.empty()) continue;
            project_class(foreign, iterator);
            const auto projected = foreign.types.at(iterator);
            auto& type = module_.classes.at(projected);
            if (type.enclosing) type.enclosing = owner;
            plan.classes.try_emplace(projected, type);
            auto methods = slots;
            methods.erase(local_cursor::Open);
            const auto stored = foreign.scope.overrides.emplace(iterator, methods);
            if (!stored.second && stored.first->second != methods)
                invalid("conflicting imported iterator slots", 3);
        }
        local_cursor::Targets projected;
        for (const auto& slot : slots) {
            const auto token = slot.second;
            const auto row = token & rid_mask;
            if (token >> 24 != 6 || !row || row > 65535 || row > source.image.methods.size())
                invalid("invalid imported enumerator method");
            const auto& method = source.image.methods.at(row - 1);
            const auto declaring = slot.first == local_cursor::Open ? definition : iterator;
            const bool cleanup = iterator != definition &&
                (slot.first == local_cursor::Move || slot.first == local_cursor::Dispose);
            if (source.owners.at(token) != declaring || method.token != token || (method.has_sections && !cleanup) ||
                method.impl_flags || !method.il_size || method.parameter_count || method.calling_convention != 0x20)
                invalid("unsupported imported enumerator method");
            const auto signature = slot.first == local_cursor::Open ?
                Signature{{Kind::Object, iterator}, {}, true} : source.signature(token);
            const auto key = register_method(foreign, token, signature);
            projected.emplace(slot.first, key);
        }
        if (iterator != definition) {
            auto methods = projected;
            methods.erase(local_cursor::Open);
            const auto stored = plan.overrides.emplace(foreign.types.at(iterator), methods);
            if (!stored.second && stored.first->second != methods)
                invalid("conflicting projected iterator methods", 3);
        }
        if (!foreign.scope.overrides.emplace(definition, slots).second ||
            !plan.overrides.emplace(owner, std::move(projected)).second)
            invalid("ambiguous imported enumerator");
        bindings_.cursors_.emplace(owner, InstanceBindings::Cursor{
            &source, definition, iterator, foreign.types.at(iterator)});
    }
}


// The CLI IEnumerator<Int32> contract shares its existing local signature
// with framework collection cursors. Only an imported object with a matching
// verified implementation may dispatch through these slots.
uint32_t local_cursor::imported_target(const Plan& plan, const Call& call, uint32_t receiver) {
    if (!call.signature.instance || !call.signature.parameters.empty()) return 0;
    Slot slot;
    if (call.builtin == Builtin::IntMap && call.id == static_cast<uint32_t>(MapOp::BoxCursor) &&
        call.owner == Type{Kind::IntMap, map_generic_sequence} &&
        call.signature.result == Type{Kind::IntMap, map_element_iterator}) slot = Open;
    else if (call.builtin == Builtin::IntMap && call.id == static_cast<uint32_t>(MapOp::Current) &&
             call.owner == Type{Kind::IntMap, map_element_iterator}) slot = Current;
    else if (call.builtin == Builtin::ArrayView && call.id == static_cast<uint32_t>(ArrayOp::MoveNext) &&
             call.owner == Type{Kind::ArrayEnumerator}) slot = Move;
    else if (call.builtin == Builtin::Observer && call.owner == subscription &&
             call.signature.result == Type{}) slot = Dispose;
    else return 0;
    const auto slots = plan.overrides.find(receiver);
    if (slots == plan.overrides.end()) return 0;
    const auto found = slots->second.find(slot);
    if (found == slots->second.end()) return 0;
    const auto target = plan.methods.find(found->second);
    if (target == plan.methods.end()) return 0;
    const auto& fn = target->second;
    if (!fn.origin || !fn.frame_map || fn.owner != receiver || !fn.signature.instance ||
        !fn.signature.parameters.empty() ||
        (slot == Open ? fn.signature.result.kind != Kind::Object : fn.signature.result != call.signature.result))
        return 0;
    return found->second;
}

bool InstanceBindings::cursor_result(const Plan& plan, uint32_t owner, bool sequence) const {
    const auto iterator = cursors_.find(owner);
    if (iterator != cursors_.end() && iterator->second.factory)
        return (!sequence || iterator->second.open) && verified_iterator(plan, owner, iterator->second);
    if (sequence) return false;
    for (const auto& item : cursors_) {
        if (item.second.projection == owner && range_source(plan, item.first)) return true;
    }
    return false;
}

// The outer verifier runs after all imported bodies have been checked in
// their original modules and projected into the active plan.
bool InstanceBindings::range_source(const Plan& plan, uint32_t owner) const {
    const auto cursor = cursors_.find(owner);
    const auto* projected = local_cursor::find(plan, owner);
    if (cursor == cursors_.end() || !projected || projected->size() != 4) return false;
    const auto& source = *cursor->second.module;
    const auto definition = cursor->second.definition;
    const auto iterator = cursor->second.projection;
    const auto targets = imported_cursor_slots(source, definition, cursor->second.iterator);
    if (targets.size() != 4 || !local_cursor::range_interfaces(source, definition)) return false;
    for (const auto& slot : targets) {
        const auto it = projected->find(slot.first);
        if (it == projected->end()) return false;
        const auto key = it->second;
        const auto fn = plan.methods.find(key);
        const auto* target = method(key);
        const auto declaring = slot.first == local_cursor::Open ? owner : iterator;
        if (!target || target != &source.image.methods.at((slot.second & rid_mask) - 1) ||
            &image(key) != &source.image || fn == plan.methods.end() || fn->second.owner != declaring ||
            fn->second.method != target || fn->second.origin != &source.image || !fn->second.frame_map)
            return false;
        const auto& sig = fn->second.signature;
        const auto result = slot.first == local_cursor::Open ?
            Type{Kind::Object, iterator} : source.signature(slot.second).result;
        if (!sig.instance || !sig.parameters.empty() || sig.result != result) return false;
    }
    return true;
}
