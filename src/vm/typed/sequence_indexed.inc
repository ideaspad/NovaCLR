// The application dispatches only sources with known interface sets.
// Value lookups probe Iterator<T>, while Last(predicate) probes OrderedIterator<T>.
void LinkedSequence::Graph::bind_input_test(Body& body, size_t index) {
    const auto& caller = *body.fn.method;
    const auto& ins = body.fn.code[index];
    if (body.count_input && named(ins.operand, "System.Collections.ICollection")) {
        body.edges[index].op = Op::ExcludedIterator;
        body.edges[index].tag = ins.operand;
        return;
    }
    const auto type = metadata::read_type_spec(linq.pe, linq.tables, ins.operand, source.method_scope(caller.token));
    const auto& args = type.type.children;
    if (type.type.kind != E::GenericInst || args.size() != 2 || args[0].kind != E::Class ||
        args[1].kind != E::MethodVar || args[1].variable)
        throw ParseError{5, caller.il_offset + ins.il, "invalid indexed input type"};
    const auto owner = args[0].type_token;
    auto& edge = body.edges[index];
    const auto name = value_lookup || body.count_input || index_kind != Kind::Void ? "Iterator`1" : "OrderedIterator`1";
    if (body.count_input && named(owner, "System.Collections.Generic.ICollection`1")) {
        edge.op = Op::IndexedInput;
    } else if ((body.count_input || !non_iterator_lookup(caller.name).empty() || index_kind != Kind::Void) &&
               owner == nested_iterator(linq, linq.owners.at(caller.token), name)) {
        edge.op = Op::ExcludedIterator;
    } else if (!body.count_input && named(owner, "System.Collections.Generic.IList`1")) {
        edge.op = Op::IndexedInput;
    } else throw ParseError{5, caller.il_offset + ins.il, "unknown indexed sequence test"};
    edge.tag = ins.operand;
}

bool LinkedSequence::Graph::bind_iterator_guard(Body& body, size_t index) {
    const auto& caller = *body.fn.method;
    const auto& code = body.fn.code;
    const auto& ins = code[index];
    const auto distance = value_lookup ? 10u : 7u;
    if (ins.op != 0x6f || ins.operand >> 24 != 10 || index < distance ||
        body.edges[index - distance].op != Op::ExcludedIterator) return false;
    const auto test = index - distance;
    const auto parent = linq.tables.get(10, ins.operand & 0xffffffu, 0);
    const auto binding = metadata::resolve_method_identity(source, ins.operand, source, catalog,
                                                           source.method_scope(caller.token));
    const auto& method = linq.image.methods.at((binding.method_token & 0xffffffu) - 1);
    const auto name = value_lookup ? "Iterator`1" : "OrderedIterator`1";
    // Validate the virtual call and all incoming branches before either
    // excluding its receiver or dispatching to a verified override.
    const auto reject = [&] { throw ParseError{5, caller.il_offset + ins.il, "invalid sequence iterator guard"}; };
    if ((parent & 7) != 4 || (0x1b000000u | (parent >> 3)) != body.edges[test].tag ||
        binding.target_mvid != linq.image.mvid || method.token != binding.method_token ||
        binding.declaring_type != nested_iterator(linq, linq.owners.at(caller.token), name) ||
        method.name != caller.name || code[test + 1].op != 0x0a || code[test + 2].op != 0x06 ||
        index + 1 >= code.size() || code[index + 1].op != 0x2a) reject();
    const auto& branch = code[test + 3];
    // TryGetFirst can also enter the non-iterator arm directly from
    // get_IsSizeOptimized. Validate that one incoming edge and its target.
    const Instruction* optimized = nullptr;
    if (value_lookup && caller.name == "TryGetFirst") {
        if (test < 3 || !size_switch || code[test - 3].op != 0x28 || code[test - 2].op != 0x2d ||
            code[test - 2].target != test + 4 || code[test - 1].op != 0x02) reject();
        const auto& getter = body.edges[test - 3];
        if (getter.op != Op::Local || !getter.local || getter.method->name != "get_IsSizeOptimized") reject();
        optimized = &code[test - 2];
    }
    if (value_lookup) {
        const auto& next = body.edges[test + 6];
        if (method.parameter_count != 1 || method.flags != 0x1c6 || branch.op != 0x2d ||
            branch.target != index - 2 || code[test + 4].op != 0x02 || code[test + 5].op != 0x03 ||
            code[test + 6].op != 0x28 || next.op != Op::Local || !next.local || !next.local->found_output ||
            next.method->name != non_iterator_lookup(caller.name) || code[test + 7].op != 0x2a ||
            code[index - 2].op != 0x06 || code[index - 1].op != 0x03) reject();
    } else if (method.parameter_count != 2 || method.flags != 0x86 || branch.op != 0x2c ||
               branch.target != index + 2 || code[index - 3].op != 0x06 ||
               code[index - 2].op != 0x03 || code[index - 1].op != 0x04) reject();
    for (const auto& other : code)
        if ((&other != &branch && &other != optimized && other.target > test && other.target <= index + 1) ||
            !other.targets.empty()) reject();
    if (optimized || (value_lookup && caller.name == "TryGetLast")) {
        bind_endpoint_overrides(method, body.edges[index], body.edges[test + 6]);
        body.edges[test].op = Op::EndpointIterator;
    } else body.edges[index].op = Op::Unreachable;
    return true;
}

void LinkedSequence::Graph::bind_index(Body& body, size_t index) {
    auto& edge = body.edges[index];
    const auto& slot = *edge.method;
    const auto& caller = *body.fn.method;
    const auto& ins = body.fn.code[index];
    const auto parent = linq.tables.get(10, ins.operand & 0xffffffu, 0);
    const auto reject = [&] { throw ParseError{5, caller.il_offset + ins.il, "invalid index slot"}; };
    if (ins.op != 0x6f || ins.operand >> 24 != 10 || (parent & 7) != 4) reject();
    const auto scope = source.method_scope(caller.token);
    const auto type = metadata::read_type_spec(linq.pe, linq.tables, 0x1b000000u | (parent >> 3), scope);
    const auto& args = type.type.children;
    const auto expected_var = scope.type_arity ? E::Var : E::MethodVar;
    if (type.type.kind != E::GenericInst || args.size() != 2 || args[0].kind != E::Class ||
        !named(args[0].type_token, slot.type) || args[1].kind != expected_var || args[1].variable) reject();
    const auto signature = target.read(slot.token);
    const auto& parts = signature.signature.children;
    const bool count = slot.type == "System.Collections.Generic.ICollection`1" &&
                       slot.name == "get_Count" && parts.size() == 1 && parts[0].kind == E::I4;
    const bool item = slot.type == "System.Collections.Generic.IList`1" && slot.name == "get_Item" &&
                      parts.size() == 2 && parts[0].kind == E::Var && !parts[0].variable && parts[1].kind == E::I4;
    if ((!count && !item) || signature.generic_arity || signature.signature.calling_convention != 0x20) reject();
    if (!indexes) {
        indexes = std::make_unique<IndexAccess>();
        const auto& tables = core.tables;
        for (uint32_t rid = 1; rid <= tables.count(2); ++rid) {
            if (tables.string(tables.get(2, rid, 1)) != "List`1" ||
                tables.string(tables.get(2, rid, 2)) != "System.Collections.Generic") continue;
            if (indexes->list_rid) reject();
            indexes->list_rid = rid;
        }
        if (!indexes->list_rid || element_type != E::I4) reject();
    }
    auto& slots = item ? indexes->item : indexes->count;
    edge.op = Op::IndexDispatch;
    edge.tag = item ? 1u : 0u;
    // ElementAtOrDefault(Index) reaches Count both in the count probe
    // and in the bounds check. Keep one graph per resolved interface slot.
    if (slots.declaration) {
        if (slots.declaration != &slot) reject();
        return;
    }
    slots.declaration = &slot;
    const auto set = [](Edge& site, const Body& accessor) {
        if (site.local) throw ParseError{5, accessor.fn.method->il_offset, "duplicate indexed sequence slot"};
        site.local = &accessor;
        site.method = accessor.fn.method;
        site.op = Op::IndexedCall;
    };
    set(slots.array, array_accessor(slot));
    set(slots.range, partition_accessor(slot, false));
    set(slots.repeat, partition_accessor(slot, true));

    // The real IList<T> and ICollection<T> declarations belong to the
    // LINQ caller's MemberRefs. Resolve them exactly as for a direct call.
    const auto iface = core.owners.at(slot.token);
    const auto token = list_interface::resolve_slot(linq, ins.operand, core, iface & 0xffffffu, indexes->list_rid);
    const auto& accessor = core.image.methods.at((token & 0xffffffu) - 1);
    if (!item) {
        if (!linked_list_reader(core, accessor)) reject();
        set(slots.list, build_projection(core, accessor, 3));
    } else {
        if (indexes->reader) reject();
        const LinkedTarget closed{&core.image, &accessor, {{tag()}, {}}};
        indexes->reader = std::make_unique<LinkedListItem>(core, closed);
        cost += indexes->reader->bytes();
        slots.list.method = &accessor;
        slots.list.op = Op::ListIndex;
        for (const auto& call : slots.array.local->edges)
            if (call.op == Op::ArrayBounds && call.method != indexes->reader->exception_helper()) reject();
    }
}

// Vector arrays implement the generic collection slots through the
// corresponding instance methods on CoreLib's SZArrayHelper. Resolve the
// definitions in this runtime's own pinned image, including Unsafe.As<T[]>.
const Body& LinkedSequence::Graph::array_accessor(const Method& slot) {
    const auto& tables = core.tables;
    uint32_t helper = 0;
    for (uint32_t rid = 1; rid <= tables.count(2); ++rid) {
        if (tables.string(tables.get(2, rid, 1)) != "SZArrayHelper" ||
            tables.string(tables.get(2, rid, 2)) != "System") continue;
        if (helper || tables.get(2, rid, 0) != 0x100100)
            throw ParseError{5, slot.signature_offset, "invalid array helper owner"};
        helper = 0x02000000u | rid;
    }
    if (!helper) throw ParseError{5, slot.signature_offset, "missing array helper"};
    const auto& method = projection_method(core, helper, slot.name);
    const auto matches = [&](const Method& actual, std::initializer_list<uint8_t> expected) {
        return actual.signature_size == expected.size() &&
               !std::memcmp(core.image.bytes.data() + actual.signature_offset, expected.begin(), expected.size());
    };
    const bool item = slot.name == "get_Item";
    if (method.flags != 0x83 || method.impl_flags || !method.il_size || method.il_size > 256 ||
        method.local_count > 1 || method.max_stack > 8 ||
        !(item ? matches(method, {0x30, 1, 1, 0x1e, 0, 8}) : matches(method, {0x30, 1, 0, 8})))
        throw ParseError{5, method.signature_offset, "unexpected array accessor"};
    TypeNode element;
    element.kind = element_type;
    metadata::validate_generic_method_constraints(core.pe, tables, method.token, {}, {element});
    if (projection_core.size() >= 32) throw ParseError{7, method.il_offset, "array accessor limit"};
    auto& node = projection_core.emplace_back();
    auto& fn = node.fn;
    fn.origin = &core.image;
    fn.method = &method;
    fn.owner = helper;
    node.arguments.method = {tag()};
    decode(core, fn);
    decode_handlers(core, fn);
    if (!fn.handlers.empty()) throw ParseError{5, method.il_offset, "unexpected array handler"};
    const auto scope = target.method_scope(method.token);
    node.edges.resize(fn.code.size());
    for (size_t i = 0; i < fn.code.size(); ++i) {
        const auto& ins = fn.code[i];
        auto& edge = node.edges[i];
        const auto reject = [&] { throw ParseError{5, method.il_offset + ins.il, "invalid array lookup IL"}; };
        if (ins.read_only || ins.is_volatile || ins.tail || ins.alignment || ins.implementation || ins.constraint)
            reject();
        switch (ins.op) {
        case 0x02: case 0x2a: break;
        case 0x03: case 0x06: case 0x0a: case 0x37:
            if (!item) reject();
            break;
        case 0x28: {
            if (ins.operand >> 24 == 43) {
                auto spec = metadata::read_method_spec(core.pe, tables, ins.operand, scope);
                if (spec.method_token >> 24 != 6) reject();
                const auto& cast = core.image.methods.at((spec.method_token & 0xffffffu) - 1);
                auto& args = spec.arguments;
                if (cast.token != spec.method_token || cast.type != "System.Runtime.CompilerServices.Unsafe" ||
                    cast.name != "As" || cast.flags != 0x96 || !linked_static_body(cast) ||
                    !matches(cast, {0x10, 1, 1, 0x1e, 0, 0x1c}) ||
                    args.size() != 1 || args[0].kind != E::SzArray || args[0].children.size() != 1 ||
                    args[0].children[0].kind != E::MethodVar || args[0].children[0].variable) reject();
                args[0].children[0].kind = element_type;
                metadata::validate_generic_method_constraints(core.pe, tables, cast.token, {}, args);
                edge.op = Op::AsArray;
                edge.method = &cast;
            } else {
                // ElementAt can supply any signed index, including a negative
                // offset. The array getter owns the unsigned bounds branch.
                if (!item || ins.operand >> 24 != 6 || !i || fn.code[i - 1].op != 0x37 ||
                    fn.code[i - 1].target != i + 1) reject();
                const auto& fault = core.image.methods.at((ins.operand & 0xffffffu) - 1);
                if (fault.token != ins.operand || fault.type != "System.ThrowHelper" ||
                    fault.name != "ThrowArgumentOutOfRange_IndexMustBeLessException" ||
                    !linked_static_body(fault) || !matches(fault, {0, 0, 1})) reject();
                edge.method = &fault;
                edge.op = Op::ArrayBounds;
            }
            break;
        }
        case 0xa3: {
            const auto type = metadata::read_type_spec(core.pe, tables, ins.operand, scope);
            if (!item || type.type.kind != E::MethodVar || type.type.variable) reject();
            edge.op = Op::ArrayAccess;
            break;
        }
        case 0x8e: case 0x69: edge.op = Op::ArrayAccess; break;
        default: reject();
        }
    }
    node.complete = true;
    cost += method.il_size;
    return node;
}
