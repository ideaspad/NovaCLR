// Linked through the same pinned System.Linq and CoreLib pair as ElementAt.
// The only constructs here are Queue<!!0> in Enumerable and Queue<!0> in
// its own implementation. Both arguments are proven to be System.Int32.
namespace {
bool queue_signature(const Module& core, const Method& method, uint32_t flags,
                     std::initializer_list<uint8_t> signature) {
    return method.flags == flags && !method.impl_flags && method.rva && method.il_size &&
           method.signature_size == signature.size() &&
           !std::memcmp(core.image.bytes.data() + method.signature_offset, signature.begin(), signature.size());
}

bool queue_variable(const TypeNode& node) {
    return node.kind == E::Var && !node.variable;
}

bool queue_array(const TypeNode& node) {
    return node.kind == E::SzArray && node.children.size() == 1 && queue_variable(node.children.front());
}
}  // namespace

void LinkedSequence::Graph::bind_queue(Body& body, size_t index) {
    const auto& ins = body.fn.code[index];
    const auto& caller = *body.fn.method;
    auto& edge = body.edges[index];
    const auto& method = *edge.method;
    const auto reject = [&] { throw ParseError{5, caller.il_offset + ins.il, "wrong sequence queue receiver"}; };
    if (!body.element_output || element_type != E::I4 || ins.operand >> 24 != 10 ||
        (method.name == ".ctor" ? ins.op != 0x73 : ins.op != 0x6f)) reject();
    const auto parent = linq.tables.get(10, ins.operand & 0xffffffu, 0);
    if ((parent & 7u) != 4) reject();
    const auto spec = metadata::read_type_spec(linq.pe, linq.tables, 0x1b000000u | (parent >> 3),
                                               source.method_scope(caller.token));
    const auto& parts = spec.type.children;
    if (spec.type.kind != E::GenericInst || parts.size() != 2 || parts[0].kind != E::Class ||
        !named(parts[0].type_token, method.type) || parts[1].kind != E::MethodVar || parts[1].variable) reject();
    const auto owner = core.owners.at(method.token);
    if (!tail) {
        if (ins.op != 0x73 || target.type_arity(owner) != 1 || core.classes.at(owner).enclosing) reject();
        TypeNode element;
        element.kind = E::I4;
        metadata::validate_generic_constraints(core.pe, core.tables, owner, {element});
        tail = std::make_unique<TailQueue>();
        tail->owner = owner;
    }
    if (tail->owner != owner) reject();
    edge.op = ins.op == 0x73 ? Op::QueueNew : Op::QueueCall;
    edge.local = &queue_body(method);
}

const Body& LinkedSequence::Graph::queue_body(const Method& method) {
    if (core.owners.at(method.token) != tail->owner || method.type != "System.Collections.Generic.Queue`1" ||
        method.has_sections || method.max_stack > 8 || method.il_size > 512 || method.local_count > 3)
        throw ParseError{5, method.signature_offset, "invalid queue body"};
    for (const auto& body : tail->methods) {
        if (body.fn.method != &method) continue;
        if (body.complete) return body;
        throw ParseError{5, method.il_offset, "recursive queue body"};
    }
    const auto matches = [&](uint32_t flags, std::initializer_list<uint8_t> sig) {
        return queue_signature(core, method, flags, sig);
    };
    const auto& name = method.name;
    if (!((name == ".ctor" && matches(0x1886, {0x20, 0, 1})) ||
          (name == "Enqueue" && matches(0x86, {0x20, 1, 1, 0x13, 0})) ||
          (name == "Dequeue" && matches(0x86, {0x20, 0, 0x13, 0})) ||
          (name == "get_Count" && matches(0x9e6, {0x20, 0, 8})) ||
          (name == "MoveNext" && matches(0x81, {0x20, 1, 1, 0x10, 8})) ||
          ((name == "Grow" || name == "SetCapacity") && matches(0x81, {0x20, 1, 1, 8})) ||
          (name == "ThrowForEmptyQueue" && matches(0x81, {0x20, 0, 1}))))
        throw ParseError{5, method.signature_offset, "unexpected queue signature"};
    const auto& t = core.tables;
    const auto count = name == "Dequeue" ? 3u :
        (name == "Grow" || name == "MoveNext" || name == "SetCapacity") ? 1u : 0u;
    if (count != method.local_count || (count ? (method.local_signature >> 24) != 17 : method.local_signature != 0))
        throw ParseError{5, method.il_offset, "invalid queue local count"};
    if (count) {
        const auto sig = t.blob(t.get(17, method.local_signature & 0xffffffu, 0));
        const auto locals = metadata::decode_local_signature_tree(core.image.bytes.data() + sig.offset,
            sig.size, sig.offset, {t.count(2), t.count(1), 1, 0});
        if (locals.size() != count || (name == "SetCapacity" ? !queue_array(locals[0]) : locals[0].kind != E::I4) ||
            (count == 3 && (!queue_array(locals[1]) || !queue_variable(locals[2]))))
            throw ParseError{5, method.il_offset, "wrong queue local type"};
    }
    if (tail->methods.size() >= 8) throw ParseError{7, method.il_offset, "queue body limit"};
    auto& body = tail->methods.emplace_back();
    auto& fn = body.fn;
    fn.origin = &core.image;
    fn.method = &method;
    fn.owner = tail->owner;
    body.arguments.declaring = {tag()};
    decode(core, fn);
    cost += method.il_size;
    body.edges.resize(fn.code.size());
    for (size_t i = 0; i < fn.code.size(); ++i) {
        const auto& ins = fn.code[i];
        auto& edge = body.edges[i];
        const auto reject = [&] { throw ParseError{5, method.il_offset + ins.il, "invalid queue instruction"}; };
        if (ins.read_only || ins.is_volatile || ins.tail || ins.constraint || ins.alignment || ins.implementation)
            reject();
        switch (ins.op) {
        case 0x28: case 0x73:
            queue_dependency(body, i);
            break;
        case 0x7b: case 0x7c: case 0x7d: {
            const auto field = projection_member(core, method, ins.operand, true);
            const auto row = field & 0xffffffu;
            const auto id = t.string(t.get(4, row, 1));
            const auto type = target.read_field(field).type;
            if (core.owners.at(field) != fn.owner || t.get(4, row, 0) != 1) reject();
            if (id == "_array" && queue_array(type)) edge.tag = 0;
            else if (type.kind != E::I4) reject();
            else if (id == "_head") edge.tag = 1;
            else if (id == "_tail") edge.tag = 2;
            else if (id == "_size") edge.tag = 3;
            else if (id == "_version") edge.tag = 4;
            else reject();
            if (ins.op == 0x7c && edge.tag != 1 && edge.tag != 2) reject();
            edge.op = Op::QueueMemory;
            break;
        }
        case 0x8d: case 0xa3: case 0xa4: case 0xfe15:
            if (!queue_variable(metadata::read_type_spec(core.pe, t, ins.operand, {1, 0}).type)) reject();
            edge.op = Op::QueueMemory;
            break;
        case 0x4a: case 0x54:
            if (name != "MoveNext") reject();
            edge.op = Op::QueueMemory;
            break;
        case 0x8e: case 0x69:
            edge.op = Op::QueueMemory;
            break;
        case 0x7a:
            if (name != "ThrowForEmptyQueue") reject();
            break;
        case 0x02: case 0x03: case 0x06: case 0x07: case 0x08: case 0x0a: case 0x0b: case 0x12:
        case 0x16: case 0x17: case 0x18: case 0x1a: case 0x20: case 0x2a: case 0x2b: case 0x2c:
        case 0x2d: case 0x2e: case 0x2f: case 0x31: case 0x33: case 0x58: case 0x59: case 0x5a:
        case 0x6a: case 0x6e: break;
        default: reject();
        }
    }
    body.complete = true;
    return body;
}

void LinkedSequence::Graph::queue_dependency(Body& body, size_t index) {
    const auto& caller = *body.fn.method;
    const auto& ins = body.fn.code[index];
    auto& edge = body.edges[index];
    const auto reject = [&] { throw ParseError{5, caller.il_offset + ins.il, "invalid queue dependency"}; };
    auto token = ins.operand;
    if (token >> 24 == 10) {
        if (ins.op != 0x28) reject();
        token = projection_member(core, caller, token, false);
    } else if (token >> 24 == 43) {
        const auto spec = metadata::read_method_spec(core.pe, core.tables, token, {1, 0});
        if (ins.op != 0x28 || spec.arguments.size() != 1 || !queue_variable(spec.arguments.front())) reject();
        token = spec.method_token;
        TypeNode element;
        element.kind = E::I4;
        metadata::validate_generic_method_constraints(core.pe, core.tables, token, {}, {element});
    }
    const auto rid = token & 0xffffffu;
    if (token >> 24 != 6 || !rid || rid > core.image.methods.size()) reject();
    const auto& callee = core.image.methods.at(rid - 1);
    if (callee.token != token) reject();
    edge.method = &callee;
    edge.op = Op::QueueCall;
    const auto& name = callee.name;
    const auto& type = callee.type;
    const auto matches = [&](uint32_t flags, std::initializer_list<uint8_t> bytes) {
        return queue_signature(core, callee, flags, bytes);
    };
    if (ins.operand >> 24 == 10) {
        if (core.owners.at(token) != tail->owner || (callee.flags & 7u) != 1) reject();
        edge.local = &queue_body(callee);
    } else if (ins.operand >> 24 == 43) {
        if (type == "System.Array" && name == "Empty" && matches(0x96, {0x10, 1, 0, 0x1d, 0x1e, 0})) {
            edge.local = &build_projection(core, callee, 2);
        } else if (type == "System.Runtime.CompilerServices.RuntimeHelpers" &&
                   name == "IsReferenceOrContainsReferences" && matches(0x96, {0x10, 1, 0, 2})) {
            TypeNode element;
            element.kind = E::I4;
            bool references = false;
            if (!query_reference_layout(core, element, references) || references) reject();
            edge.op = Op::QueueLayout;
            edge.tag = references;
        } else reject();
    } else if (ins.op == 0x73) {
        if (caller.name != "ThrowForEmptyQueue" || type != "System.InvalidOperationException" ||
            name != ".ctor" || !matches(0x1886, {0x20, 1, 1, 14})) reject();
        edge.op = Op::NewInvalidOperation;
    } else if ((type == "System.Object" && name == ".ctor" && matches(0x1886, {0x20, 0, 1})) ||
               (type == "System.SR" && name == "get_InvalidOperation_EmptyQueue" && matches(0x893, {0, 0, 14}))) {
        edge.local = &build_projection(core, callee, 2);
    } else if (type == "System.Math" && name == "Max" && matches(0x96, {0, 2, 8, 8, 8})) {
        auto it = scalars.find(token);
        if (it == scalars.end()) {
            it = scalars.emplace(token, ir::compile(core.image, callee)).first;
            auto& origin = scalar_origins[token];
            origin.method = &callee;
            origin.origin = &core.image;
            cost += callee.il_size;
        }
        edge.op = Op::Scalar;
        edge.scalar = &it->second;
    } else if (caller.name == "SetCapacity" && type == "System.Array" && name == "Copy") {
        const auto sig = target.read(token);
        const auto& args = sig.signature.children;
        const auto owner = core.owners.at(token);
        if (sig.generic_arity || sig.signature.calling_convention || args.size() != 6 ||
            args[0].kind != E::Void || args[1].kind != E::Class || args[1].type_token != owner ||
            args[3].kind != E::Class || args[3].type_token != owner || args[2].kind != E::I4 ||
            args[4].kind != E::I4 || args[5].kind != E::I4 || !linked_static_body(callee)) reject();
        if (!tail->copy) {
            tail->move.bind_segment(core, caller, ins, callee);
            tail->copy = &callee;
            cost += tail->move.bytes();
        } else if (tail->copy != &callee) reject();
        edge.op = Op::QueueCopy;
    } else reject();
}
