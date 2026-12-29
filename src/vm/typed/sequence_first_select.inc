// ArrayWhereSelect and ListWhereSelect call the same static overload on
// ArrayWhereSelectIterator<TSource, TResult>. Preserve the distinct generic
// positions even when both are closed over Int32.
bool LinkedSequence::Graph::endpoint_span_signature(const Method& method) const {
    const auto parent = linq.owners.at(nodes.front().fn.method->token);
    if (!endpoint_slot || method.name != endpoint_slot->name || method.flags != 0x96 ||
        method.parameter_count != 4 ||
        linq.owners.at(method.token) != nested_iterator(linq, parent, "ArrayWhereSelectIterator`2"))
        return false;
    const auto signature = source.read(method.token);
    const auto& args = signature.signature.children;
    const auto variable = [](const TypeNode& t, uint32_t position) {
        return t.kind == E::Var && t.variable == position;
    };
    const auto generic = [&](const TypeNode& t, bool span_type) {
        const auto& parts = t.children;
        return t.kind == E::GenericInst && parts.size() == (span_type ? 2u : 3u) &&
               parts[0].kind == (span_type ? E::ValueType : E::Class) &&
               named(parts[0].type_token, span_type ? "System.ReadOnlySpan`1" : "System.Func`2") &&
               variable(parts[1], 0);
    };
    return !signature.generic_arity && !signature.signature.calling_convention && args.size() == 5 &&
           variable(args[0], 1) && generic(args[1], true) &&
           generic(args[2], false) && args[2].children[2].kind == E::Boolean &&
           generic(args[3], false) && variable(args[3].children[2], 1) &&
           args[4].kind == E::ByRef && args[4].children.size() == 1 && args[4].children[0].kind == E::Boolean;
}

// Keep both implicit conversions and their constructors as executable
// CoreLib frames. Only GetArrayDataReference crosses the array service.
const Body& LinkedSequence::Graph::span_conversion(const Method& method, bool list, bool ctor) {
    // Both ListWhere and ListWhereSelect use the same implicit conversion.
    for (const auto& prior : projection_core) {
        if (prior.complete && prior.fn.method == &method) return prior;
    }
    if (projection_core.size() >= 12 || method.il_size > 256 || method.max_stack > 8)
        throw ParseError{7, method.il_offset, "span conversion limit"};
    const auto owner = core.owners.at(method.token);
    const auto sig = target.read(method.token);
    const auto& args = sig.signature.children;
    const auto variable = [](const TypeNode& t, E kind) { return t.kind == kind && !t.variable; };
    const auto wrapped = [&](const TypeNode& t, E kind, E value) {
        return t.kind == kind && t.children.size() == 1 && variable(t.children[0], value);
    };
    const auto span_type = [&](const TypeNode& t, std::string_view name) {
        const auto& parts = t.children;
        if (t.kind != E::GenericInst || parts.size() != 2 || parts[0].kind != E::ValueType ||
            parts[0].type_token >> 24 != 2 || !variable(parts[1], E::Var)) return false;
        const auto type = parts[0].type_token;
        return projection_type(core, type) == name && !core.classes.at(type).enclosing &&
               core.tables.string(core.tables.get(2, type & 0xffffffu, 2)) == "System" &&
               target.type_arity(type) == 1;
    };
    const auto bad = [&] { throw ParseError{5, method.signature_offset, "invalid filter span conversion"}; };
    if (!method.il_size || method.has_sections || method.local_count || method.local_signature ||
        target.type_arity(owner) != 1 || sig.generic_arity ||
        method.type != (list && !ctor ? "System.Span`1" : "System.ReadOnlySpan`1")) bad();
    if (ctor) {
        if (method.name != ".ctor" || method.flags != (list ? 0x1883u : 0x1886u) || method.impl_flags != 0x100 ||
            sig.signature.calling_convention != 0x20 || args.size() != (list ? 3u : 2u) ||
            args[0].kind != E::Void || !wrapped(args[1], list ? E::ByRef : E::SzArray, E::Var) ||
            (list && args[2].kind != E::I4)) bad();
    } else if (method.name != "op_Implicit" || method.flags != 0x896 || method.impl_flags ||
               sig.signature.calling_convention || args.size() != 2 || !span_type(args[0], "ReadOnlySpan`1") ||
               !(list ? span_type(args[1], "Span`1") : wrapped(args[1], E::SzArray, E::Var))) bad();

    TypeNode item;
    item.kind = element_type;
    metadata::validate_generic_method_constraints(core.pe, core.tables, method.token, {item}, {});
    auto& body = projection_core.emplace_back();
    auto& fn = body.fn;
    body.arguments.declaring = {tag()};
    fn.method = &method;
    fn.origin = &core.image;
    fn.owner = owner;
    decode(core, fn);
    cost += method.il_size;
    body.edges.resize(fn.code.size());
    for (size_t i = 0; i < fn.code.size(); ++i) {
        const auto& ins = fn.code[i];
        auto& edge = body.edges[i];
        const auto reject = [&] { throw ParseError{5, method.il_offset + ins.il, "invalid filter span body"}; };
        if (ins.read_only || ins.is_volatile || ins.tail || ins.alignment || ins.implementation || ins.constraint)
            reject();
        switch (ins.op) {
        case 0x73: {
            if (ctor) reject();
            const auto token = projection_member(core, method, ins.operand, false);
            const auto& callee = core.image.methods.at((token & 0xffffffu) - 1);
            if (callee.token != token || core.owners.at(token) != args[0].children[0].type_token) reject();
            edge.op = Op::SpanConstruct;
            edge.method = &callee;
            edge.local = &span_conversion(callee, list, true);
            break;
        }
        case 0x7b: case 0x7d: {
            if (ctor != (ins.op == 0x7d) || (!ctor && !list)) reject();
            const auto token = projection_member(core, method, ins.operand, true);
            if (core.owners.at(token) != owner) reject();
            const auto row = token & 0xffffffu;
            const auto name = core.tables.string(core.tables.get(4, row, 1));
            const auto flags = core.tables.get(4, row, 0);
            const auto blob = core.tables.blob(core.tables.get(4, row, 2));
            const auto* bytes = core.image.bytes.data() + blob.offset;
            if (name == "_length" && flags == 0x21 && blob.size == 2 && !std::memcmp(bytes, "\x06\x08", 2))
                edge.op = Op::SpanLength;
            else if (name == "_reference" && flags == 0x23 && blob.size == 4 &&
                     !std::memcmp(bytes, "\x06\x10\x13\x00", 4)) edge.op = Op::SpanReference;
            else reject();
            break;
        }
        case 0x28: {
            if (list || !ctor || ins.operand >> 24 != 43) reject();
            const auto spec = metadata::read_method_spec(core.pe, core.tables, ins.operand, {1, 0});
            if (spec.method_token >> 24 != 6 || spec.arguments.size() != 1 ||
                !variable(spec.arguments[0], E::Var)) reject();
            const auto& ref = core.image.methods.at((spec.method_token & 0xffffffu) - 1);
            const auto definition = target.read(ref.token);
            const auto& shape = definition.signature.children;
            if (ref.token != spec.method_token || !linked_static_body(ref) || ref.flags != 0x96 ||
                ref.type != "System.Runtime.InteropServices.MemoryMarshal" || ref.name != "GetArrayDataReference" ||
                definition.generic_arity != 1 || definition.signature.calling_convention != 0x10 ||
                shape.size() != 2 || !wrapped(shape[0], E::ByRef, E::MethodVar) ||
                !wrapped(shape[1], E::SzArray, E::MethodVar)) reject();
            metadata::validate_generic_method_constraints(core.pe, core.tables, ref.token, {}, {item});
            edge.op = Op::SpanData;
            edge.method = &ref;
            break;
        }
        case 0xfe15: {
            if (!ctor || list) reject();
            const auto type = metadata::read_type_spec(core.pe, core.tables, ins.operand, {1, 0});
            if (!span_type(type.type, "ReadOnlySpan`1") || type.type.children[0].type_token != owner) reject();
            edge.op = Op::SpanInit;
            break;
        }
        case 0x02: case 0x03: case 0x04: case 0x0f: case 0x2a: case 0x2d: case 0x69: case 0x8e: break;
        default: reject();
        }
    }
    body.complete = true;
    return body;
}
