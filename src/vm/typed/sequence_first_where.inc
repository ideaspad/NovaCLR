// The public First and Last wrappers have already closed the lookup over
// Int32. Resolve the actual Iterator<T> slot and only the overrides produced by
// a linked Where or Select. Other operators keep their own receiver contracts.
void LinkedSequence::Graph::bind_endpoint_overrides(const Method& method, Edge& edge, const Edge& fallback) {
    const auto owner = linq.owners.at(nodes.front().fn.method->token);
    const auto signature = source.read(method.token);
    const auto& args = signature.signature.children;
    const auto lookup = lookup_helper(nodes.front().fn.method->name);
    if (!value_lookup || endpoint_slot || element_type != E::I4 || method.name != lookup ||
        (lookup != "TryGetFirst" && lookup != "TryGetLast") || size_switch != (lookup == "TryGetFirst") ||
        method.flags != 0x1c6 || method.impl_flags || linq.owners.at(method.token) != nested_iterator(linq, owner,
            "Iterator`1") || signature.generic_arity || signature.signature.calling_convention != 0x20 ||
        args.size() != 2 || args[0].kind != E::Var || args[0].variable || args[1].kind != E::ByRef ||
        args[1].children.size() != 1 || args[1].children[0].kind != E::Boolean)
        throw ParseError{5, method.signature_offset, "wrong endpoint virtual slot"};
    endpoint_slot = &method;
    for (const std::string_view name : {"ArrayWhereIterator`1", "ListWhereIterator`1", "IEnumerableWhereIterator`1",
                                        "ArraySelectIterator`2", "ListSelectIterator`2",
                                        "ArrayWhereSelectIterator`2", "ListWhereSelectIterator`2",
                                        "IEnumerableWhereSelectIterator`2"}) {
        const auto receiver = nested_iterator(linq, owner, name);
        const auto& target_method = iterator_target(linq, method, name);
        auto& entry = iterator.overrides[receiver];
        entry.method = &target_method;
        entry.op = Op::EndpointOverride;
        // Keep the slot when an optional facade is missing. Only the
        // corresponding list receiver requires that implementation.
        const bool filter = name == "ListWhereIterator`1" || name == "ListWhereSelectIterator`2";
        if ((filter || name == "ListSelectIterator`2") && !catalog.has_simple_name("System.Collections"))
            continue;
        if (filter && !catalog.has_simple_name("System.Runtime.InteropServices")) continue;
        entry.local = &endpoint_override(target_method);
    }
    if (lookup == "TryGetLast") bind_inherited_last(method, fallback);
    edge.method = &method;
    edge.op = Op::EndpointDispatch;
}

// The size-optimized IList iterators share Iterator<T>.TryGetLast. Its
// direct MethodSpec forwards the same receiver and out parameter to the
// already linked non-iterator helper. Its finally owns the cursor.
void LinkedSequence::Graph::bind_inherited_last(const Method& slot, const Edge& fallback) {
    if (nodes.size() >= 32 || slot.il_size > 256 || slot.max_stack > 8)
        throw ParseError{7, slot.il_offset, "inherited Last limit"};
    const auto reject = [&] { throw ParseError{5, slot.il_offset, "wrong inherited Last"}; };
    if (!slot.il_size || slot.has_sections || slot.local_count || slot.local_signature ||
        fallback.op != Op::Local || !fallback.local || !fallback.local->complete ||
        fallback.local->fn.method != fallback.method || !fallback.local->found_output ||
        fallback.method->name != non_iterator_lookup(slot.name)) reject();
    auto& body = nodes.emplace_back();
    auto& fn = body.fn;
    fn.method = &slot;
    fn.origin = &linq.image;
    fn.owner = linq.owners.at(slot.token);
    body.arguments.declaring = {tag()};
    body.found_output = true;
    TypeNode item;
    item.kind = element_type;
    metadata::validate_generic_method_constraints(linq.pe, linq.tables, slot.token, {item}, {});
    decode(linq, fn);
    const auto& code = fn.code;
    if (code.size() != 4 || code[0].op != 0x02 || code[1].op != 0x03 ||
        code[2].op != 0x28 || code[2].operand >> 24 != 43 || code[3].op != 0x2a) reject();
    for (const auto& ins : code) {
        if (ins.read_only || ins.is_volatile || ins.tail || ins.alignment || ins.implementation || ins.constraint)
            reject();
    }
    const auto spec = metadata::read_method_spec(linq.pe, linq.tables, code[2].operand, {1, 0});
    const auto closed = metadata::close_method_spec(linq.pe, linq.tables, code[2].operand, {item}, {});
    if (spec.arguments.size() != 1 || spec.arguments[0].kind != E::Var || spec.arguments[0].variable ||
        spec.method_token != fallback.method->token || closed.method_token != fallback.method->token ||
        !closed.declaring_arguments.empty() || closed.arguments.size() != 1 ||
        closed.arguments[0].kind != element_type) reject();
    cost += slot.il_size;
    body.edges.resize(code.size());
    body.edges[2] = fallback;
    body.complete = true;
    const auto owner = linq.owners.at(nodes.front().fn.method->token);
    for (const auto name : {"SizeOptIListWhereIterator`1", "SizeOptIListSelectIterator`2"}) {
        if (&iterator_target(linq, slot, name) != &slot) reject();
        auto& entry = iterator.overrides[nested_iterator(linq, owner, name)];
        entry.op = Op::EndpointOverride;
        entry.method = &slot;
        entry.local = &body;
    }
}

// ListSelect calls List<T> directly. Both accessors must resolve to the
// very same CoreLib methods that the non-iterator helper already bound.
bool LinkedSequence::Graph::select_accessor(Body& body, size_t index) {
    const auto& ins = body.fn.code[index];
    const auto& caller = *body.fn.method;
    const auto reject = [&] { throw ParseError{5, caller.il_offset + ins.il, "invalid Select accessor"}; };
    if (ins.operand >> 24 != 10 || !indexes || !indexes->reader) reject();
    const auto parent = linq.tables.get(10, ins.operand & 0xffffffu, 0);
    if ((parent & 7u) != 4) reject();
    const auto scope = source.method_scope(caller.token);
    const auto spec = metadata::read_type_spec(linq.pe, linq.tables, 0x1b000000u | (parent >> 3), scope);
    const auto& args = spec.type.children;
    if (spec.type.kind != E::GenericInst || args.empty() || args[0].kind != E::Class) reject();
    if (!named(args[0].type_token, "System.Collections.Generic.List`1")) return false;
    if (args.size() != 2 || args[1].kind != E::Var || args[1].variable) reject();
    const auto binding = metadata::resolve_method_identity(source, ins.operand, target, catalog, scope);
    if (binding.target_mvid != core.image.mvid || binding.declaring_module != catalog.find(core.pe, core.tables) ||
        binding.referenced_type != binding.declaring_type ||
        binding.declaring_type != (0x02000000u | indexes->list_rid)) reject();
    for (const auto* accessor : {&indexes->count.list, &indexes->item.list}) {
        if (accessor->method && accessor->method->token == binding.method_token) {
            body.edges[index] = *accessor;
            return true;
        }
    }
    reject();
    return false;
}

const Body& LinkedSequence::Graph::endpoint_override(const Method& method) {
    const auto owner = linq.owners.at(method.token);
    const auto name = projection_type(linq, owner);
    const bool nested = projection_wrapper(name);
    const bool fused = name == "ArrayWhereSelectIterator`2" || name == "ListWhereSelectIterator`2";
    const bool helper = fused && (method.flags & 0x10u);
    const bool last = method.name == "TryGetLast";
    const bool list = name == "ListWhereIterator`1" || name == "ListSelectIterator`2" ||
                      name == "ListWhereSelectIterator`2";
    const bool select = fused || name == "ArraySelectIterator`2" || name == "ListSelectIterator`2" ||
                        name == "IEnumerableWhereSelectIterator`2";
    const auto arity = select ? 2u : 1u;
    if (nodes.size() >= 32 || method.il_size > 4096 || method.max_stack > 16 || method.local_count > 16)
        throw ParseError{7, method.il_offset, "endpoint override limit"};
    if (!endpoint_slot || method.name != endpoint_slot->name || !method.il_size || method.impl_flags ||
        method.flags != (helper ? 0x96 : 0xc6) ||
        method.has_sections != nested || source.type_arity(owner) != arity)
        throw ParseError{5, method.signature_offset, "wrong endpoint override"};
    auto& body = nodes.emplace_back();
    auto& fn = body.fn;
    fn.method = &method;
    fn.origin = &linq.image;
    fn.owner = owner;
    body.arguments.declaring.assign(arity, tag());
    body.found_output = true;
    TypeNode item;
    item.kind = element_type;
    metadata::validate_generic_method_constraints(linq.pe, linq.tables, method.token,
                                                  std::vector<TypeNode>(arity, item), {});
    decode(linq, fn);
    decode_handlers(linq, fn);
    if (nested) {
        if (fn.handlers.size() != 1) throw ParseError{5, method.il_offset, "missing Where cursor cleanup"};
        const auto& h = fn.handlers.front();
        if (h.fault || h.catch_type || h.filter != UINT32_MAX || h.end != h.handler ||
            h.handler_end <= h.handler || h.handler_end >= fn.code.size() || fn.code[h.handler_end - 1].op != 0xdc)
            throw ParseError{5, method.il_offset, "wrong Where cursor cleanup"};
    }
    cost += method.il_size;
    body.edges.resize(fn.code.size());
    for (size_t i = 0; i < fn.code.size(); ++i) {
        const auto& ins = fn.code[i];
        auto& edge = body.edges[i];
        const auto reject = [&] { throw ParseError{5, method.il_offset + ins.il, "invalid endpoint override body"}; };
        if (ins.read_only || ins.is_volatile || ins.tail || ins.alignment || ins.implementation || ins.constraint)
            reject();
        switch (ins.op) {
        case 0x7b:
            if (helper) reject();
            projection_field(linq, body, i, 3);
            if (edge.op != Op::IteratorSource && !(select && edge.op == Op::IteratorSelector) &&
                !((nested || fused || !select) && edge.op == Op::IteratorPredicate)) reject();
            break;
        case 0x6f:
            if (fused && !helper) reject();
            if (list && select && !fused && select_accessor(body, i)) break;
            projection_call(body, i, 3);
            if (edge.op != Op::Invoke && (!nested || (edge.op != Op::GetEnumerator && edge.op != Op::Current &&
                edge.op != Op::MoveNext && edge.op != Op::Dispose))) reject();
            break;
        case 0x28:
            if (!fused && (!list || select)) reject();
            filter_span_call(body, i, list, fused && !helper);
            break;
        case 0xfe15: case 0xa3: case 0x71: {
            const auto spec = metadata::read_type_spec(linq.pe, linq.tables, ins.operand, {arity, 0});
            // A nested Last initializes the candidate (!0) before it
            // searches the upstream cursor, and the result (!1) on miss.
            const bool candidate = last && nested && i && fn.code[i - 1].op == 0x12 &&
                                   fn.code[i - 1].operand == 2;
            const auto variable = ins.op == 0xfe15 && !candidate ? arity - 1 : 0u;
            if (spec.type.kind != E::Var || spec.type.variable != variable ||
                (ins.op == 0xa3 && (nested || list || fused)) || (ins.op == 0x71 && !helper && (!list || select)))
                reject();
            if (ins.op == 0xfe15) edge.op = Op::InitElement;
            if (ins.op == 0x71) edge.tag = tag();
            break;
        }
        case 0x0f:
            if (!last || !helper || ins.operand) reject();
            break;
        case 0x13:
            if (!last || !nested) reject();
            break;
        case 0x25:
            if (!last || name != "ArraySelectIterator`2" || !i || body.edges[i - 1].op != Op::IteratorSource)
                reject();
            edge.op = Op::ArraySource;
            break;
        case 0x2f: case 0x59:
            if (!last || nested) reject();
            break;
        case 0x04: case 0x05:
            if (!helper) reject();
            break;
        case 0xdc: case 0xde:
            if (!nested) reject();
            break;
        case 0x02: case 0x03: case 0x06: case 0x07: case 0x08: case 0x09: case 0x0a: case 0x0b: case 0x0c:
        case 0x0d: case 0x11: case 0x12: case 0x16: case 0x17: case 0x2a: case 0x2b: case 0x2c: case 0x2d:
        case 0x32: case 0x52: case 0x58: case 0x69: case 0x8e: break;
        default: reject();
        }
    }
    body.complete = true;
    return body;
}

// The list override observes one specific backing array across predicate
// callbacks. Resolve CollectionsMarshal.AsSpan<!0> in the iterator's type
// scope and use the same CoreLib IL reader as an ordinary managed call.
void LinkedSequence::Graph::filter_span_call(Body& node, size_t index, bool list, bool convert) {
    const auto& method = *node.fn.method;
    const auto& ins = node.fn.code[index];
    auto& edge = node.edges[index];
    const auto reject = [&] { throw ParseError{5, method.il_offset + ins.il, "invalid filter span call"}; };
    const auto scope = source.method_scope(method.token);
    if (list && ins.operand >> 24 == 43) {
        const auto spec = metadata::read_method_spec(linq.pe, linq.tables, ins.operand, scope);
        if (spec.method_token >> 24 != 10 || spec.arguments.size() != 1 ||
            spec.arguments[0].kind != E::Var || spec.arguments[0].variable) reject();
        const auto closed = linked_method_spec(linq, method, ins.operand, node.arguments, catalog);
        if (closed.target_mvid != core.image.mvid || closed.declaring_module != catalog.find(core.pe, core.tables) ||
            closed.referenced_type != closed.declaring_type || !closed.declaring_arguments.empty() ||
            closed.arguments.size() != 1 || closed.arguments[0].kind != element_type) reject();
        const auto& callee = core.image.methods.at((closed.method_token & 0xffffffu) - 1);
        if (callee.token != closed.method_token) reject();
        if (filter_span) {
            if (filter_span->function().method != &callee) reject();
        } else {
            const LinkedTarget bound{&core.image, &callee, {{}, {tag()}}};
            filter_span = std::make_unique<LinkedListSpan>(core, bound);
            cost += callee.il_size;
        }
        edge.op = Op::FilterSpan;
        edge.method = &callee;
        return;
    }
    if ((list && !filter_span) || ins.operand >> 24 != 10) reject();
    const auto parent = linq.tables.get(10, ins.operand & 0xffffffu, 0);
    if ((parent & 7u) != 4) reject();
    const auto type = metadata::read_type_spec(linq.pe, linq.tables, 0x1b000000u | (parent >> 3), scope);
    const auto& args = type.type.children;
    if (type.type.kind != E::GenericInst || args.empty()) reject();
    if (convert && args[0].kind == E::Class) {
        const auto token = projection_member(linq, method, ins.operand, false);
        const auto& shared = linq.image.methods.at((token & 0xffffffu) - 1);
        if (shared.token != token || !endpoint_span_signature(shared) ||
            (span_endpoint && span_endpoint->fn.method != &shared)) reject();
        if (!span_endpoint) span_endpoint = &endpoint_override(shared);
        edge.op = Op::Local;
        edge.method = &shared;
        edge.local = span_endpoint;
        return;
    }
    // ListWhere.TryGetLast converts AsSpan before the reverse scan.
    // The fused variants pass that converted view to a shared helper.
    const bool reverse = list && !convert && method.name == "TryGetLast";
    const bool read_only = !list || (reverse && named(args[0].type_token, "System.ReadOnlySpan`1"));
    const auto* expected = read_only ? "System.ReadOnlySpan`1" : "System.Span`1";
    if (args.size() != 2 || args[0].kind != E::ValueType || !named(args[0].type_token, expected) ||
        args[1].kind != E::Var || args[1].variable) reject();
    const auto binding = metadata::resolve_method_identity(source, ins.operand, target, catalog, scope);
    const auto& callee = core.image.methods.at((binding.method_token & 0xffffffu) - 1);
    if (binding.target_mvid != core.image.mvid || binding.declaring_module != catalog.find(core.pe, core.tables) ||
        binding.declaring_type != binding.referenced_type || binding.method_token != callee.token ||
        callee.type != expected) reject();
    edge.method = &callee;
    if (convert || (reverse && !read_only)) {
        if (callee.name != "op_Implicit") reject();
        edge.op = Op::SpanConvert;
        edge.local = &span_conversion(callee, list, false);
    } else {
        if (callee.name != "get_Item" && callee.name != "get_Length") reject();
        edge.op = Op::SpanRead;
        edge.local = &span_reader(callee);
    }
}

// Reuse the scalar linker's field and Unsafe.Add validation. The address
// returned by get_Item remains an offset into this invocation's span.
const Body& LinkedSequence::Graph::span_reader(const Method& method) {
    for (const auto& prior : projection_core) {
        if (prior.complete && prior.fn.method == &method) return prior;
    }
    if (projection_core.size() >= 12 || method.il_size > 256 || method.max_stack > 8)
        throw ParseError{7, method.il_offset, "span reader limit"};
    auto check = std::make_unique<LinkedFunction>();
    check->module = &core;
    check->scope.image = &core.image;
    check->scope.entry = method.token;
    check->receiver = {Kind::LinkedU32SpanAddress};
    check->arguments.declaring = {tag()};
    if (!linked_span_signature(core, method, check->slots))
        throw ParseError{5, method.signature_offset, "invalid filter span signature"};
    auto& fn = check->function;
    fn.method = &method;
    fn.origin = &core.image;
    fn.owner = core.owners.at(method.token);
    fn.signature = check->slots.signature;
    decode(core, fn);
    auto& body = projection_core.emplace_back();
    cost += method.il_size;
    body.edges.resize(fn.code.size());
    for (size_t i = 0; i < fn.code.size(); ++i) {
        const auto& ins = fn.code[i];
        auto& edge = body.edges[i];
        LinkedEdge bound;
        const auto reject = [&] { throw ParseError{5, method.il_offset + ins.il, "invalid filter span reader"}; };
        if (ins.read_only || ins.is_volatile || ins.tail || ins.alignment || ins.implementation || ins.constraint)
            reject();
        switch (ins.op) {
        case 0x7b:
            if (!linked_span_field(*check, ins, bound)) reject();
            edge.op = bound.field == LinkedField::SpanLength ? Op::SpanLength : Op::SpanReference;
            break;
        case 0x28:
            if (ins.operand >> 24 == 43) {
                const auto add = local_scalar_spec(core, method, ins.operand, check->arguments);
                const auto blob = core.tables.blob(core.tables.get(43, ins.operand & 0xffffffu, 1));
                const auto* data = core.image.bytes.data() + blob.offset;
                if (!(add.arguments == LinkedArguments{{}, {tag()}}) || !add.method ||
                    !linked_span_service(*check, *add.method, {data, data + blob.size}, bound) ||
                    bound.kind != LinkedKind::AddOffset) reject();
                edge.op = Op::SpanOffset;
                edge.method = add.method;
            } else {
                // The only caller indexes after the signed loop test. Keep
                // the unsigned bounds check in get_Item and fail closed
                // if its unreachable fault arm is ever taken.
                if (ins.operand >> 24 != 6 || !i || fn.code[i - 1].op != 0x37 ||
                    fn.code[i - 1].target != i + 1 || method.name != "get_Item") reject();
                const auto& fault = core.image.methods.at((ins.operand & 0xffffffu) - 1);
                if (fault.token != ins.operand || fault.type != "System.ThrowHelper" ||
                    fault.name != "ThrowIndexOutOfRangeException" || !linked_static_body(fault) ||
                    fault.parameter_count) reject();
                edge.op = Op::Unreachable;
            }
            break;
        case 0x02: case 0x03: case 0x2a: case 0x37: case 0xe0: break;
        default: reject();
        }
    }
    body.fn = std::move(fn);
    body.complete = true;
    return body;
}
