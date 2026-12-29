// Indexers of the integer generators are not interface services. Keep
// their own LINQ bodies, field owners and constrained integer operations.
void LinkedSequence::Graph::bind_truncation(Edge& edge, const Method& method, size_t at) {
    if (!truncation) {
        truncation = std::make_unique<LinkedIntegerConversion>(
            core, element_type, element_type, IntegerConversionMode::Truncating);
        cost += truncation->bytes();
    }
    if (&truncation->method() != &method)
        throw ParseError{5, at, "incorrect truncating conversion target"};
    edge.method = &method;
    edge.op = Operation::Truncate;
}

const Body& LinkedSequence::Graph::partition_accessor(const Method& slot, bool repeat) {
    const auto enumerable = linq.owners.at(nodes.front().fn.method->token);
    const auto owner = nested_iterator(linq, enumerable, repeat ? "RepeatIterator`1" : "RangeIterator`1");
    const auto& tables = linq.tables;
    const auto& method = projection_method(linq, owner, slot.name);
    const auto signature = source.read(method.token);
    const auto requested = target.read(slot.token);
    const auto& parts = signature.signature.children;
    if (method.flags != 0x9e6 || method.impl_flags || !method.il_size || method.il_size > 256 ||
        method.local_count || method.max_stack > 8 || signature.generic_arity ||
        signature.signature.calling_convention != 0x20 || parts.size() != requested.signature.children.size())
        throw ParseError{5, method.signature_offset, "invalid partition getter"};
    for (size_t i = 0; i < parts.size(); ++i) {
        if (!projection_signature(requested.signature.children[i], parts[i], 0))
            throw ParseError{5, method.signature_offset, "wrong partition interface signature"};
    }
    const auto scope = source.method_scope(method.token);
    bool implements = false;
    for (uint32_t i = 1; i <= tables.count(9); ++i) {
        if (tables.get(9, i, 0) != (owner & 0xffffffu)) continue;
        const auto face = tables.get(9, i, 1);
        if ((face & 3) != 2) continue;
        const auto type = metadata::read_type_spec(linq.pe, tables, 0x1b000000u | (face >> 2), scope);
        const auto& args = type.type.children;
        if (type.type.kind == E::GenericInst && args.size() == 2 && args[0].kind == E::Class &&
            named(args[0].type_token, slot.type) && args[1].kind == E::Var && !args[1].variable)
            implements = true;
    }
    if (!implements) throw ParseError{5, method.signature_offset, "missing partition interface"};
    return partition_body(method, repeat);
}

const Body& LinkedSequence::Graph::partition_body(const Method& method, bool repeat) {
    for (const auto& prior : nodes)
        if (prior.complete && prior.fn.method == &method) return prior;
    const auto owner = linq.owners.at(method.token);
    const auto& tables = linq.tables;
    const auto enumerable = linq.owners.at(nodes.front().fn.method->token);
    const auto iterator_type = nested_iterator(linq, enumerable, "Iterator`1");
    if (nodes.size() >= 32) throw ParseError{7, method.il_offset, "partition getter limit"};
    auto& node = nodes.emplace_back();
    auto& fn = node.fn;
    fn.origin = &linq.image;
    fn.method = &method;
    fn.owner = owner;
    node.arguments.declaring = {tag()};
    decode(linq, fn);
    decode_handlers(linq, fn);
    if (!fn.handlers.empty()) throw ParseError{5, method.il_offset, "unexpected partition handler"};
    const bool item = method.parameter_count != 0;
    node.edges.resize(fn.code.size());
    for (size_t i = 0; i < fn.code.size(); ++i) {
        const auto& ins = fn.code[i];
        const auto at = method.il_offset + ins.il;
        const auto reject = [&] { throw ParseError{5, at, "invalid generated partition operation"}; };
        auto& edge = node.edges[i];
        if (ins.read_only || ins.is_volatile || ins.tail || ins.alignment || ins.implementation ||
            (ins.constraint && (ins.op != 0x28 || repeat))) reject();
        switch (ins.op) {
        case 0x02: case 0x2a: break;
        case 0x03: case 0x37: case 0x1c:
            if (!item) reject();
            break;
        case 0x7b: {
            const auto field = projection_member(linq, method, ins.operand, true);
            const auto row = field & 0xffffffu;
            const auto name = tables.string(tables.get(4, row, 1));
            const auto type = source.read_field(field).type;
            const auto var = type.kind == E::Var && !type.variable;
            const auto parent = linq.owners.at(field);
            if (tables.get(4, row, 0) & 0x10u) reject();
            if (parent == owner && !repeat && var && name == "_start")
                edge.op = Op::FirstField;
            else if (parent == owner && !repeat && var && name == "_endExclusive")
                edge.op = Op::LimitField;
            else if (parent == owner && repeat && type.kind == E::I4 && name == "_count")
                edge.op = Op::LimitField;
            else if (parent == iterator_type && repeat && var && name == "_current")
                edge.op = Op::FirstField;
            else reject();
            break;
        }
        case 0x28: {
            if (ins.constraint) {
                bind(node, i, 3);
                if (edge.op != Op::Scalar && edge.op != Op::Truncate) reject();
            } else if (ins.operand >> 24 == 43 && !repeat && !item) {
                const auto call = linked_method_spec(linq, method, ins.operand, node.arguments, catalog);
                if (call.target_mvid != core.image.mvid || !call.declaring_arguments.empty() ||
                    call.arguments.size() != 1 || call.arguments[0].kind != element_type) reject();
                const auto& cast = core.image.methods.at((call.method_token & 0xffffffu) - 1);
                bind_truncation(edge, cast, at);
            } else if (ins.operand >> 24 == 10 && !repeat && item) {
                const auto token = projection_member(linq, method, ins.operand, false);
                // ElementAt(Int32) reaches the indexer before any collection
                // count slot. Resolve its own get_Count call from this owner.
                const auto& count = projection_method(linq, owner, "get_Count");
                const auto sig = source.read(count.token);
                if (token != count.token || count.flags != 0x9e6 || count.impl_flags || !count.il_size ||
                    count.il_size > 256 || count.local_count || count.max_stack > 8 ||
                    sig.generic_arity || sig.signature.calling_convention != 0x20 ||
                    sig.signature.children.size() != 1 || sig.signature.children[0].kind != E::I4) reject();
                edge.method = &count;
                edge.local = &partition_body(count, false);
                edge.op = Op::IndexedCall;
            } else if (ins.operand >> 24 == 6 && item) {
                // The partition checks its own bounds before returning a value.
                if (i < 2 || fn.code[i - 1].op != 0x1c || fn.code[i - 2].op != 0x37 ||
                    fn.code[i - 2].target != i + 1) reject();
                const auto& fault = linq.image.methods.at((ins.operand & 0xffffffu) - 1);
                if (fault.token != ins.operand || fault.type != "System.Linq.ThrowHelper" ||
                    fault.name != "ThrowArgumentOutOfRangeException" || !linked_static_body(fault) ||
                    fault.parameter_count != 1) reject();
                if (index_kind != Kind::Void) bind(node, i, 3);
                else edge.op = Op::Unreachable;
            } else reject();
            break;
        }
        default: reject();
        }
    }
    node.complete = true;
    cost += method.il_size;
    return node;
}
