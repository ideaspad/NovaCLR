// Included by linked_scalar.cpp. CoreLib uses a TypeDef in its own signature
// and a closed TypeSpec for the MemberRefs inside the stream implementations.
bool stream_byte_view(Shape shape, bool readonly, uint32_t& owner, bool minimum = false) {
    if (!shape.take({0x15, 0x11}) || !shape.type_def(owner) ||
        !(minimum ? shape.end({1, 5, 8, 2}) : shape.end({1, 5}))) return false;
    const auto& module = shape.module();
    const auto& t = module.tables;
    const auto rid = owner & 0xffffffu;
    const auto& cls = module.classes.at(owner);
    return cls.generic && !cls.enclosing && cls.attributes == 0x100109u &&
        t.string(t.get(2, rid, 2)) == "System" &&
        t.string(t.get(2, rid, 1)) == (readonly ? "ReadOnlySpan`1" : "Span`1");
}

bool stream_segment_type(Shape sig, uint32_t& owner) {
    if (!sig.take({0x15, 0x11}) || !sig.type_def(owner) || !sig.end({1, 5})) return false;
    const auto& module = sig.module();
    const auto& cls = module.classes.at(owner);
    const auto& t = module.tables;
    const auto rid = owner & 0xffffffu;
    return cls.generic && !cls.enclosing && cls.attributes == 0x102109u &&
        t.string(t.get(2, rid, 2)) == "System" && t.string(t.get(2, rid, 1)) == "ArraySegment`1";
}

// The caller's TypeRef, the CoreLib byref parameter, the two TypeSpec
// operands and the constructor must all denote the same closed value type.
bool stream_segment_parameter(const Module& module, const Method& method, uint32_t& owner) {
    const auto& t = module.tables;
    const auto row = method.token & 0xffffffu;
    if (!row || row > t.count(6) || method.local_signature) return false;
    const auto first = t.get(6, row, 5);
    const auto end = row == t.count(6) ? t.count(8) + 1 : t.get(6, row + 1, 5);
    Shape sig(module, t.blob(t.get(6, row, 4)));
    return first && first <= t.count(8) && end == first + 1 && t.get(8, first, 1) == 1 &&
        t.get(8, first, 0) == 2 && sig.take({0x20, 1, 2, 0x10}) && stream_segment_type(sig, owner);
}

bool stream_segment_operand(const LinkedFunction& body, uint32_t token, uint32_t& owner) {
    const auto& module = *body.module;
    const auto& t = module.tables;
    const auto row = token & 0xffffffu;
    uint32_t expected = 0;
    return token >> 24 == 27 && row && row <= t.count(27) &&
        stream_segment_parameter(module, *body.function.method, expected) &&
        stream_segment_type(Shape(module, t.blob(t.get(27, row, 0))), owner) && owner == expected;
}

bool stream_span_signature(const Module& module, const Method& method, LinkedSignature& slots) {
    const bool writing = method.name == "Write";
    if (method.type != "System.IO.MemoryStream" || !linked_core_module(module) ||
        method.flags != 0xc6 || method.impl_flags || method.calling_convention != 0x20 ||
        method.parameter_count != 1 || method.local_count != 2 || method.local_signature >> 24 != 17 ||
        method.has_sections || !method.il_size || (!writing && method.name != "Read")) return false;
    const auto owner = module.owners.at(method.token);
    if (!stream_definition(module, owner, "MemoryStream", 0x100001) ||
        !stream_definition(module, module.classes.at(owner).base, "Stream", 0x100081)) return false;
    const auto& t = module.tables;
    const auto local = method.local_signature & 0xffffffu;
    if (!local || local > t.count(17)) return false;
    Shape sig(module, t.blob(t.get(6, method.token & 0xffffffu, 4)));
    Shape locals(module, t.blob(t.get(17, local, 0)));
    const uint8_t tag = writing ? 1 : 8;
    uint32_t argument = 0, temporary = 0;
    if (!sig.take({0x20, 1, tag}) || !stream_byte_view(sig, writing, argument) || !locals.take({7, 2, 8}) ||
        (writing ? !locals.end({2}) : !stream_byte_view(locals, false, temporary) || temporary != argument))
        return false;
    slots = {{{writing ? Kind::Void : Kind::I32}, {{writing ? Kind::ReadOnlyByteSpan : Kind::ByteSpan}}, true},
             tag, {0x15}};
    return true;
}

// All three public overloads use the same private loop. Only its
// callvirt selects MemoryStream.Read(Span<byte>).
bool stream_read_signature(const Module& module, const Method& method, LinkedSignature& slots) {
    const bool loop = method.name == "ReadAtLeastCore";
    const bool exact = method.name == "ReadExactly";
    if (method.type != "System.IO.Stream" || (!loop && !exact && method.name != "ReadAtLeast") ||
        !linked_core_module(module) || !stream_definition(module, module.owners.at(method.token), "Stream", 0x100081) ||
        method.flags != (loop ? 0x81u : 0x86u) || method.impl_flags || method.calling_convention != 0x20 ||
        !method.il_size || method.has_sections || method.local_count != (loop ? 2u : 0u)) return false;
    if (loop) {
        const auto row = method.local_signature & 0xffffffu;
        if (method.local_signature >> 24 != 17 || !row || row > module.tables.count(17) ||
            blob(module, 17, row, 0) != Bytes{7, 2, 8, 8}) return false;
    } else if (method.local_signature) return false;
    if (exact && method.parameter_count == 3) {
        if (signature(module.image, method) != Bytes{0x20, 3, 1, 0x1d, 5, 8, 8}) return false;
        slots = {{{}, {{Kind::ByteArray}, {Kind::I32}, {Kind::I32}}, true}, 1, {0x1d, 8, 8}};
        return true;
    }
    Shape sig(module, module.tables.blob(module.tables.get(6, method.token & 0xffffffu, 4)));
    uint32_t owner = 0;
    if (method.parameter_count != (exact ? 1u : 3u) ||
        !(exact ? sig.take({0x20, 1, 1}) : sig.take({0x20, 3, 8})) ||
        !stream_byte_view(sig, false, owner, !exact)) return false;
    if (exact) slots = {{{}, {{Kind::ByteSpan}}, true}, 1, {0x15}};
    else slots = {{{Kind::I32}, {{Kind::ByteSpan}, {Kind::I32}, {Kind::I32}}, true}, 8, {0x15, 8, 2}};
    return true;
}

// Resolve a CoreLib MethodSpec in its own metadata tables. A byte span
// and an array of another one-byte primitive are different instantiations.
const Method* stream_byte_method(const LinkedFunction& body, const Instruction& ins) {
    if ((!body.stream_snapshot() && !body.exact_array()) || !body.bindings ||
        !valid_linked_internal(body) || ins.op != 0x28 ||
        ins.operand >> 24 != 43 || ins.constraint || ins.tail || ins.alignment || ins.is_volatile || ins.read_only)
        return nullptr;
    const auto& module = *body.module;
    const auto& t = module.tables;
    const auto row = ins.operand & 0xffffffu;
    if (!row || row > t.count(43) || blob(module, 43, row, 1) != Bytes{10, 1, 5}) return nullptr;
    const auto member = t.get(43, row, 0);
    if ((member & 1u) || !(member >> 1) || (member >> 1) > module.image.methods.size()) return nullptr;
    const auto& method = module.image.methods.at((member >> 1) - 1);
    if (method.token != (0x06000000u | (member >> 1)) || method.flags != 0x96 || method.calling_convention != 0x10 ||
        !method.il_size || method.has_sections) return nullptr;
    metadata::TypeNode element;
    element.kind = metadata::ElementType::U1;
    metadata::validate_generic_method_constraints(module.pe, t, method.token, {}, {element});
    return &method;
}

const LinkedStreamArray* stream_array_edge(const LinkedFunction& body, const Instruction& ins,
                                          LinkedEdge& edge, LinkedModules* registry) {
    if (!body.stream_snapshot()) return nullptr;
    const auto* method = stream_byte_method(body, ins);
    if (!method) return nullptr;
    const auto& module = *body.module;
    const bool empty = method->type == "System.Array" && method->name == "Empty";
    const auto& owner = module.classes.at(module.owners.at(method->token));
    if (owner.generic || owner.enclosing || owner.attributes != (empty ? 0x102081u : 0x100181u)) return nullptr;
    if (empty) {
        if (method->parameter_count || method->impl_flags ||
            signature(module.image, *method) != Bytes{16, 1, 0, 29, 30, 0}) return nullptr;
        edge.signature = {{Kind::ByteArray}, {}, false};
    } else {
        if (method->type != "System.GC" || method->name != "AllocateUninitializedArray" ||
            method->parameter_count != 2 || method->impl_flags != 0x100 ||
            signature(module.image, *method) != Bytes{16, 1, 2, 29, 30, 0, 8, 2}) return nullptr;
        edge.signature = {{Kind::ByteArray}, {{Kind::I32}, {Kind::I32}}, false};
    }
    const auto* graph = registry ? registry->bind_stream_array(module, ins.operand, *method)
                                 : body.bindings->stream_array(module, ins.operand);
    if (!graph || &graph->target() != method || (graph->empty() != nullptr) != empty) return nullptr;
    edge.kind = LinkedKind::StreamArray;
    return graph;
}

// A MemberRef names a specific closed generic owner; the same element width
// or a matching name on another owner grants no right to borrow the buffer.
const LinkedSpanTransfer* stream_span_edge(const LinkedFunction& body, const Instruction& ins,
                                           LinkedEdge& edge, LinkedModules* registry) {
    using Op = SpanTransferRequest::Operation;
    // Snapshot copies the stream into an independent array. ReadExactly
    // borrows its caller's array. Only the closed AsSpan graph is shared.
    if ((body.stream_snapshot() || body.exact_array()) && ins.operand >> 24 == 43) {
        const auto* method = stream_byte_method(body, ins);
        if (!method || method->type != "System.MemoryExtensions" || method->name != "AsSpan" ||
            method->parameter_count != 3 || method->impl_flags != 0x100) return nullptr;
        const auto& module = *body.module;
        const auto owner = module.owners.at(method->token);
        const auto& type = module.classes.at(owner);
        if (type.generic || type.enclosing || type.attributes != 0x100181u) return nullptr;
        const SpanTransferRequest request{ins.operand, {5, {Kind::I32, 5}, Kind::ByteArray}, Op::Array, false, 3};
        const auto* graph = registry ? registry->bind_stream_span(module, owner & 0xffffffu, request)
                                     : body.bindings->stream_span(module, ins.operand);
        if (!graph || &graph->target() != method || &graph->image() != &module.image ||
            graph->request().operation != Op::Array || graph->request().token != ins.operand ||
            graph->request().arity != 3 || graph->request().readonly || graph->request().element.tag != 5)
            return nullptr;
        edge.kind = LinkedKind::StreamSpan;
        edge.signature = {{Kind::ByteSpan}, {{Kind::ByteArray}, {Kind::I32}, {Kind::I32}}, false};
        return graph;
    }
    const bool segment = body.stream_segment();
    if ((!body.stream_span_argument() && !body.stream_snapshot() && !segment) || !body.bindings ||
        !valid_linked_internal(body) ||
        ins.operand >> 24 != 10 || ins.constraint || ins.tail || ins.alignment || ins.is_volatile ||
        ins.read_only || (ins.op != 0x28 && ins.op != 0x73)) return nullptr;
    const auto& module = *body.module;
    const auto& t = module.tables;
    const auto row = ins.operand & 0xffffffu;
    if (!row || row > t.count(10)) return nullptr;
    const auto parent = t.get(10, row, 0);
    if ((parent & 7u) != 4 || !(parent >> 3) || (parent >> 3) > t.count(27)) return nullptr;
    const auto name = t.string(t.get(10, row, 1));
    const bool ctor = ins.op == 0x73;
    const bool length = name == "get_Length";
    const bool implicit = body.stream_snapshot() && name == "op_Implicit";
    const bool slice = body.stream_read_loop();
    if (segment) {
        if (!ctor || name != ".ctor") return nullptr;
    } else if (body.stream_snapshot()) {
        if (ctor || (!implicit && name != "CopyTo")) return nullptr;
    } else if (slice || body.stream_read_entry()) {
        if (ctor || (slice ? name != "Slice" : !length)) return nullptr;
    } else if (ctor ? name != ".ctor" : !length && name != "CopyTo") return nullptr;
    const bool readonly = !ctor && body.stream_writer();
    uint32_t owner = 0;
    if (segment) {
        if (!stream_segment_operand(body, 0x1b000000u | (parent >> 3), owner)) return nullptr;
    } else if (!stream_byte_view(Shape(module, t.blob(t.get(27, parent >> 3, 0))), readonly, owner)) return nullptr;
    const uint8_t arity = ctor ? 3 : length ? 0 : 1;
    const auto op = segment ? Op::SegmentCtor : ctor ? Op::ArrayCtor : length ? Op::Length :
                    implicit ? Op::ImplicitArray : slice ? Op::Slice : Op::Copy;
    const SpanTransferRequest request{ins.operand, {5, {Kind::I32, 5}, Kind::ByteArray}, op, readonly, arity};
    const auto* graph = registry ? registry->bind_stream_span(module, owner & 0xffffffu, request)
                                 : body.bindings->stream_span(module, ins.operand);
    if (!graph || &graph->image() != &module.image || graph->request().token != ins.operand ||
        graph->request().operation != op || graph->request().element.tag != 5 ||
        graph->request().readonly != readonly || graph->request().arity != arity ||
        module.owners.at(graph->target().token) != owner || graph->target().name != name ||
        signature(module.image, graph->target()) != blob(module, 10, row, 2)) return nullptr;
    edge.kind = LinkedKind::StreamSpan;
    const Type receiver{Kind::ByteSpanAddress,
                        static_cast<uint32_t>(readonly ? Kind::ReadOnlyByteSpan : Kind::ByteSpan)};
    if (ctor) edge.signature = {{segment ? Kind::ByteSegment : Kind::ByteSpan},
                                {{Kind::ByteArray}, {Kind::I32}, {Kind::I32}}, false};
    else if (implicit) edge.signature = {{Kind::ByteSpan}, {{Kind::ByteArray}}, false};
    else if (length) edge.signature = {{Kind::I32}, {receiver}, false};
    else if (slice) edge.signature = {{Kind::ByteSpan}, {receiver, {Kind::I32}}, false};
    else edge.signature = {{}, {receiver, {Kind::ByteSpan}}, false};
    return graph;
}
