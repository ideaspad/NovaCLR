// Additional closed bodies reached by Enumerable.ElementAt and ElementAtOrDefault.
void LinkedSequence::Graph::check_element(Body& body) const {
    const auto& method = *body.fn.method;
    const auto& entry = *nodes.front().fn.method;
    const auto root = source.read(entry.token);
    const auto sig = source.read(method.token);
    const auto& slots = sig.signature.children;
    const auto reject = [&] { throw ParseError{5, method.signature_offset, "invalid element lookup shape"}; };
    if (body.arguments.method != std::vector<uint8_t>{tag()} || !body.arguments.declaring.empty() ||
        sig.signature.calling_convention != 0x10 || sig.generic_arity != 1 || slots.size() < 3 ||
        !projection_signature(root.signature.children[1], slots[1], 0)) reject();
    const auto output = [&](E kind) {
        const auto& last = slots.back();
        return last.kind == E::ByRef && last.children.size() == 1 && last.children[0].kind == kind;
    };
    if (method.name == "TryGetNonEnumeratedCount") {
        if (index_kind != Kind::IndexValue || slots.size() != 3 || slots[0].kind != E::Boolean ||
            !output(E::I4)) reject();
        body.count_output = true;
        return;
    }
    if (method.name == "TryGetElementFromEnd") {
        if (index_kind != Kind::IndexValue || slots.size() != 4 || slots[0].kind != E::Boolean ||
            slots[2].kind != E::I4 || !output(E::MethodVar) || slots.back().children.front().variable) reject();
        body.element_output = true;
        return;
    }
    if (!projection_signature(root.signature.children[0], slots[0], 0)) reject();
    if (method.name == entry.name) {
        if (slots.size() != 3 || (&method != &entry && slots[2].kind != E::I4)) reject();
        return;
    }
    if ((method.name != "TryGetElementAt" && method.name != "TryGetElementAtNonIterator") ||
        slots.size() != 4 || slots[2].kind != E::I4 || !output(E::Boolean)) reject();
    body.found_output = true;
}

// A successful ICollection<Int32> cast must return its count immediately.
// Only a cursor without a count can reach the remaining interface tests.
void LinkedSequence::Graph::check_count_return(const Body& body, size_t end) const {
    const auto& code = body.fn.code;
    const auto reject = [&] { throw ParseError{5, body.fn.method->il_offset, "unproven count lookup"}; };
    const bool probe = body.count_output;
    const auto width = probe ? 10u : body.any_input ? 9u : 7u;
    if (end < width || end + 1 >= code.size() ||
        (!body.fn.handlers.empty() && (probe || body.fn.handlers.front().begin <= end))) reject();
    const auto start = end - width;
    const auto& count = body.edges[end - (probe || body.any_input ? 3 : 1)];
    if (code[start].op != 0x02 || body.edges[start + 1].op != Op::IndexedInput ||
        code[start + 2].op != 0x0a || code[start + 3].op != 0x06 || code[start + 4].op != 0x2c ||
        code[start + 4].target != end + 1 || code[start + (probe ? 6 : 5)].op != 0x06 ||
        count.op != Op::IndexDispatch || count.tag || code[end].op != 0x2a) reject();
    if (body.any_input && (code[end - 2].op != 0x16 || code[end - 1].op != 0xfe03)) reject();
    if (probe && (code[start + 5].op != 0x03 || code[end - 2].op != 0x54 ||
                  code[end - 1].op != 0x17)) reject();
    for (size_t i = 0; i <= end; ++i) {
        if (i != start + 4 && (code[i].target > start || !code[i].targets.empty())) reject();
    }
}

// Only ICollection<int> can match an admitted source. Array, List and
// partition inputs returned from that first arm. A sealed cursor with an
// exhaustively checked interface set cannot implement either later slot.
bool LinkedSequence::Graph::bind_count_guard(Body& body, size_t index) const {
    const auto& fn = body.fn;
    const auto& code = fn.code;
    const auto& ins = code[index];
    // Each method passes a Boolean to Iterator<T>.GetCount. The
    // non-generic ICollection arm loads an address only in the probe.
    const bool probe = body.count_output;
    const auto back = !probe && index >= 6 && body.edges[index - 5].op == Op::ExcludedIterator ? 5u : 6u;
    if (ins.op != 0x6f || index <= back || body.edges[index - back].op != Op::ExcludedIterator) return false;
    const auto test = index - back;
    const auto& cast = code[test];
    const auto& branch = code[test + 3];
    const bool iterator_test = cast.operand >> 24 == 27;
    const auto& module = iterator_test ? linq : core;
    const auto& reader = iterator_test ? source : target;
    const auto reject = [&] { throw ParseError{5, fn.method->il_offset + ins.il, "invalid count guard"}; };
    const auto end = body.any_input ? (iterator_test ? test + 21u : index + 4u) :
                     probe ? test + (iterator_test ? 16u : 10u) : index + 2u;
    if (back != (probe || iterator_test ? 6u : 5u)) reject();
    if (ins.operand >> 24 != 10 || end >= code.size() || code[test - 1].op != 0x02 || cast.op != 0x75 ||
        branch.op != 0x2c || branch.target != end || code[end - 1].op != 0x2a) reject();
    const auto parent = linq.tables.get(10, ins.operand & 0xffffffu, 0);
    const auto binding = metadata::resolve_method_identity(source, ins.operand, reader, catalog,
                                                           source.method_scope(fn.method->token));
    const auto& callee = module.image.methods.at((binding.method_token & 0xffffffu) - 1);
    const auto sig = reader.read(callee.token);
    const auto& parts = sig.signature.children;
    if (binding.target_mvid != module.image.mvid || binding.declaring_module != catalog.find(module.pe, module.tables) ||
        binding.method_token != callee.token || sig.signature.calling_convention != 0x20 || sig.generic_arity ||
        parts.size() != (iterator_test ? 2u : 1u) || parts.front().kind != E::I4) reject();
    if (iterator_test) {
        if ((parent & 7u) != 4 || (0x1b000000u | (parent >> 3)) != cast.operand ||
            binding.declaring_type != nested_iterator(linq, linq.owners.at(fn.method->token), "Iterator`1") ||
            callee.name != "GetCount" || callee.flags != 0x5c6 || parts[1].kind != E::Boolean ||
            code[test + 1].op != 0x0b || code[test + 2].op != 0x07 ||
            code[test + 4].op != 0x07 || code[test + 5].op != (probe || body.any_input ? 0x17u : 0x16u)) reject();
    } else if ((parent & 7u) != 1 || (0x01000000u | (parent >> 3)) != cast.operand ||
               callee.type != "System.Collections.ICollection" || callee.name != "get_Count" ||
               callee.flags != 0xdc6 || code[test + 1].op != 0x0c || code[test + 2].op != 0x08 ||
               (probe && code[test + 4].op != 0x03) || code[index - 1].op != 0x08) reject();
    const Instruction* negative = nullptr;
    if (body.any_input && iterator_test) {
        // Any tests GetCount(true) and calls TryGetFirst(out found) only
        // on a negative result. Check the complete guarded region before
        // excluding these virtual calls on the admitted non-iterator arms.
        if (test < 3 || !size_switch || code[test - 3].op != 0x28 || code[test - 2].op != 0x2d ||
            code[test - 2].target != end || body.edges[test - 3].op != Op::Local ||
            body.edges[test - 3].method->name != "get_IsSizeOptimized" ||
            code[test + 7].op != 0x13 || code[test + 7].operand != 4 ||
            code[test + 8].op != 0x11 || code[test + 8].operand != 4 || code[test + 9].op != 0x16 ||
            code[test + 10].op != 0x32 || code[test + 10].target != test + 15 ||
            code[test + 11].op != 0x11 || code[test + 11].operand != 4 || code[test + 12].op != 0x16 ||
            code[test + 13].op != 0xfe03 || code[test + 14].op != 0x2a ||
            code[test + 15].op != 0x07 || code[test + 16].op != 0x12 || code[test + 16].operand != 5 ||
            code[test + 18].op != 0x26 || code[test + 19].op != 0x11 || code[test + 19].operand != 5) reject();
        const auto& first = code[test + 17];
        if (first.op != 0x6f || first.operand >> 24 != 10 ||
            linq.tables.get(10, first.operand & 0xffffffu, 0) != parent) reject();
        const auto bound = metadata::resolve_method_identity(source, first.operand, source, catalog,
                                                              source.method_scope(fn.method->token));
        const auto& method = linq.image.methods.at((bound.method_token & 0xffffffu) - 1);
        const auto slot = source.read(method.token);
        const auto& args = slot.signature.children;
        if (bound.target_mvid != linq.image.mvid || bound.declaring_module != binding.declaring_module ||
            bound.declaring_type != binding.declaring_type || method.token != bound.method_token ||
            method.name != "TryGetFirst" || method.flags != 0x1c6 || method.impl_flags || slot.generic_arity ||
            slot.signature.calling_convention != 0x20 || args.size() != 2 || args[0].kind != E::Var ||
            args[0].variable || args[1].kind != E::ByRef || args[1].children.size() != 1 ||
            args[1].children[0].kind != E::Boolean) reject();
        negative = &code[test + 10];
        body.edges[test + 17].op = Op::Unreachable;
    } else if (body.any_input && (code[index + 1].op != 0x16 || code[index + 2].op != 0xfe03)) reject();
    for (const auto& other : code)
        if ((&other != negative && other.target > test && other.target < end) || !other.targets.empty()) reject();
    body.edges[index].op = Op::Unreachable;
    return true;
}

// A true count result jumps over the fallback by returning the Int32
// overload's result. Keep its original branch, subtraction and both calls.
void LinkedSequence::Graph::bind_tail_guard(Body& body, size_t index) const {
    const auto& caller = *body.fn.method;
    const auto& code = body.fn.code;
    auto& edge = body.edges[index];
    const auto reject = [&] { throw ParseError{5, caller.il_offset + code[index].il, "unproven tail lookup"}; };
    const auto sig = source.read(edge.method->token);
    const auto& slots = sig.signature.children;
    const auto root = source.read(caller.token);
    if (&caller != nodes.front().fn.method || index_kind != Kind::IndexValue || index < 13 ||
        code[index].op != 0x28 || !body.fn.handlers.empty() || edge.method->type != caller.type ||
        sig.signature.calling_convention != 0x10 || sig.generic_arity != 1 ||
        slots.size() != 4 || slots[0].kind != E::Boolean ||
        !projection_signature(root.signature.children[1], slots[1], 0) || slots[2].kind != E::I4 ||
        slots[3].kind != E::ByRef || slots[3].children.size() != 1 ||
        !projection_signature(root.signature.children[0], slots[3].children[0], 0)) reject();
    const auto branch = index - 12;
    const auto& count = body.edges[branch - 1];
    const auto& nested = body.edges[index - 6];
    if (count.op != Op::Local || !count.local || !count.local->count_output ||
        code[branch].op != 0x2c || code[branch].target != index - 4 ||
        nested.op != Op::Local || nested.method->name != caller.name || code[index - 5].op != 0x2a) reject();
    for (const auto& other : code) {
        if ((&other != &code[branch] && other.target >= index - 4 && other.target <= index) ||
            !other.targets.empty()) reject();
    }
}

bool LinkedSequence::Graph::bind_element_override(Body& body, size_t index) const {
    const auto& caller = *body.fn.method;
    const auto& code = body.fn.code;
    const auto& ins = code[index];
    if (ins.op != 0x6f || ins.operand >> 24 != 10 || index < 12 ||
        body.edges[index - 12].op != Op::ExcludedIterator) return false;
    const auto test = index - 12;
    const auto parent = linq.tables.get(10, ins.operand & 0xffffffu, 0);
    const auto binding = metadata::resolve_method_identity(source, ins.operand, source, catalog,
                                                           source.method_scope(caller.token));
    const auto& method = linq.image.methods.at((binding.method_token & 0xffffffu) - 1);
    const auto reject = [&] { throw ParseError{5, caller.il_offset + ins.il, "invalid element iterator guard"}; };
    const auto& branch = code[test + 3];
    const auto& helper = body.edges[test + 7];
    if ((parent & 7) != 4 || (0x1b000000u | (parent >> 3)) != body.edges[test].tag ||
        binding.target_mvid != linq.image.mvid || method.token != binding.method_token ||
        binding.declaring_type != nested_iterator(linq, linq.owners.at(caller.token), "Iterator`1") ||
        method.name != "TryGetElementAt" || method.parameter_count != 2 || method.flags != 0x1c6 ||
        branch.op != 0x2d || branch.target != index - 3 || code[test + 4].op != 0x02 ||
        code[test + 5].op != 0x03 || helper.op != Op::Local || !helper.local || !helper.local->found_output ||
        helper.method->name != "TryGetElementAtNonIterator" || code[index - 2].op != 0x03 ||
        code[index - 1].op != code[test + 6].op || code[index - 1].operand != code[test + 6].operand) reject();
    if (body.found_output) {
        if (code[test + 1].op != 0x0b || code[test + 2].op != 0x07 || code[test + 6].op != 0x04 ||
            code[index - 4].op != 0x2a || code[index - 3].op != 0x07) reject();
    } else if (code[test + 1].op != 0x0c || code[test + 2].op != 0x08 || code[test + 6].op != 0x12 ||
               code[index - 4].op != 0x2b || code[index - 4].target != index + 1 ||
               code[index - 3].op != 0x08) reject();
    for (const auto& other : code) {
        if ((&other != &branch && other.target > test && other.target <= index) || !other.targets.empty()) reject();
    }
    body.edges[index].op = Op::Unreachable;
    return true;
}

// Index is an immutable value. Its argument address is consumed only by
// these instance methods, whose field access belongs to their own owner.
const Body& LinkedSequence::Graph::index_accessor(const Method& method) {
    const auto owner = core.owners.at(method.token);
    const auto sig = target.read(method.token);
    const auto& result = sig.signature.children;
    const bool direction = method.name == "get_IsFromEnd";
    if (method.type != "System.Index" || (!direction && method.name != "get_Value") ||
        method.flags != 0x886 || method.impl_flags || method.local_count || method.has_sections ||
        !method.il_size || method.il_size > 64 || method.max_stack > 8 || target.type_arity(owner) ||
        sig.generic_arity || sig.signature.calling_convention != 0x20 || result.size() != 1 ||
        result[0].kind != (direction ? E::Boolean : E::I4))
        throw ParseError{5, method.signature_offset, "invalid Index accessor"};
    for (const auto& body : projection_core)
        if (body.complete && body.fn.method == &method) return body;
    if (projection_core.size() >= 32) throw ParseError{7, method.il_offset, "Index accessor limit"};
    auto& body = projection_core.emplace_back();
    auto& fn = body.fn;
    fn.origin = &core.image;
    fn.owner = owner;
    fn.method = &method;
    decode(core, fn);
    body.edges.resize(fn.code.size());
    const auto& t = core.tables;
    for (size_t i = 0; i < fn.code.size(); ++i) {
        const auto& ins = fn.code[i];
        const auto reject = [&] { throw ParseError{5, method.il_offset + ins.il, "invalid Index reader"}; };
        if (ins.read_only || ins.is_volatile || ins.tail || ins.alignment || ins.implementation || ins.constraint)
            reject();
        switch (ins.op) {
        case 0x02: case 0x16: case 0x2a: break;
        case 0xfe04:
            if (!direction) reject();
            break;
        case 0x2f: case 0x66:
            if (direction) reject();
            break;
        case 0x7b: {
            const auto rid = ins.operand & 0xffffffu;
            if (ins.operand >> 24 != 4 || !rid || rid > t.count(4) || core.owners.at(ins.operand) != owner ||
                t.get(4, rid, 0) != 0x21 || t.string(t.get(4, rid, 1)) != "_value" ||
                target.read_field(ins.operand).type.kind != E::I4) reject();
            body.edges[i].op = Op::IndexField;
            break;
        }
        default: reject();
        }
    }
    body.complete = true;
    cost += method.il_size;
    return body;
}
