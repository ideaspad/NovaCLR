// Included by linked_scalar.cpp. Bind the closed Memory and ArraySegment
// dependencies to the same graphs used for application span calls.
namespace stream_async {
using MemoryOp = StreamMemoryOp;
using ViewOp = SpanTransferRequest::Operation;

bool memory_operation(LinkedEdge& edge, MemoryOp op, Type result, std::initializer_list<Type> args,
                      const Method* target = nullptr) {
    edge.kind = LinkedKind::StreamMemory;
    edge.signature = {result, args, false};
    edge.service = target;
    edge.data = {static_cast<uint32_t>(op)};
    return true;
}

#include "vm/typed/linked_stream_value_ctor.inc"

bool memory_edge(const LinkedFunction& body, const Instruction& ins, LinkedEdge& edge,
                 const LinkedSpanTransfer*& graph, LinkedModules* registry) {
    if (ins.constraint || ins.tail || ins.implementation || ins.alignment || ins.read_only ||
        ins.is_volatile || !body.bindings) return false;
    const auto& m = *body.module;
    const auto& t = m.tables;
    if (ins.op == 0x73) return value_constructor(body, ins, edge);
    if (!body.async_memory()) return false;
    const bool read = body.function.signature.result == value_int;
    if (ins.op == 0xfe15)
        return !read && named(m, ins.operand, tasks, "ValueTask", 0x100101) &&
               memory_operation(edge, MemoryOp::Initialize, {}, {{Kind::ValueTaskAddress, 1}});
    if (ins.op != 0x28) return false;
    const auto row = ins.operand & 0xffffffu;
    if (!row) return false;
    uint32_t owner = 0;
    const Method* method = nullptr;
    ViewOp op;
    bool readonly = false;
    uint8_t arity = 0;
    if (ins.operand >> 24 == 43) {
        if (row > t.count(43) || blob(m, 43, row, 1) != Bytes{10, 1, 5}) return false;
        const auto coded = t.get(43, row, 0);
        if ((coded & 1u) || !(coded >> 1) || (coded >> 1) > m.image.methods.size()) return false;
        method = &definition(m.image, 0x06000000u | (coded >> 1));
        owner = m.owners.at(method->token);
        if (method->name != "TryGetArray" || !named(m, owner, "System.Runtime.InteropServices",
                                                     "MemoryMarshal", 0x100181)) return false;
        metadata::TypeNode byte{};
        byte.kind = metadata::ElementType::U1;
        metadata::validate_generic_method_constraints(m.pe, t, method->token, {}, {byte});
        op = ViewOp::MemorySegment;
        arity = 2;
        memory_operation(edge, MemoryOp::Extract, integer, {{Kind::ReadOnlyByteMemory}, {Kind::ByteSegmentAddress}});
    } else {
        if (ins.operand >> 24 != 10 || row > t.count(10)) return false;
        const auto parent = t.get(10, row, 0);
        if ((parent & 7u) != 4 || !(parent >> 3) || (parent >> 3) > t.count(27)) return false;
        const auto name = t.string(t.get(10, row, 1));
        Shape spec(m, t.blob(t.get(27, parent >> 3, 0)));
        if (byte_window(spec, read) && spec.end()) {
            Shape type(m, t.blob(t.get(27, parent >> 3, 0)));
            if (!type.take({0x15, 0x11}) || !type.type_def(owner)) return false;
            if (read && name == "op_Implicit") {
                op = ViewOp::MemoryReadOnly;
                arity = 1;
                memory_operation(edge, MemoryOp::Convert, {Kind::ReadOnlyByteMemory}, {{Kind::ByteMemory}});
            } else if (name == "get_Span") {
                op = ViewOp::MemorySpan;
                readonly = !read;
                memory_operation(edge, MemoryOp::Span, {read ? Kind::ByteSpan : Kind::ReadOnlyByteSpan},
                                 {{read ? Kind::ByteMemoryAddress : Kind::ReadOnlyByteMemoryAddress}});
            } else return false;
        } else {
            if (!stream_segment_type(Shape(m, t.blob(t.get(27, parent >> 3, 0))), owner)) return false;
            if (name == "get_Array") op = ViewOp::SegmentArray;
            else if (name == "get_Offset") op = ViewOp::SegmentOffset;
            else if (name == "get_Count") op = ViewOp::SegmentCount;
            else return false;
            memory_operation(edge, op == ViewOp::SegmentArray ? MemoryOp::Array :
                op == ViewOp::SegmentOffset ? MemoryOp::Offset : MemoryOp::Count,
                op == ViewOp::SegmentArray ? Type{Kind::ByteArray} : integer, {{Kind::ByteSegmentAddress}});
        }
    }
    const SpanTransferRequest request{ins.operand, {5, {Kind::I32, 5}, Kind::ByteArray}, op, readonly, arity};
    graph = registry ? registry->bind_stream_span(m, owner & 0xffffffu, request)
                     : body.bindings->stream_span(m, ins.operand);
    if (!graph || &graph->image() != &m.image || graph->request().operation != op ||
        graph->request().token != ins.operand || graph->request().readonly != readonly ||
        graph->request().element.tag != 5 || graph->request().arity != arity ||
        m.owners.at(graph->target().token) != owner) return false;
    edge.service = &graph->target();
    return method ? method == edge.service :
        edge.service->name == t.string(t.get(10, row, 1)) &&
        signature(m.image, *edge.service) == blob(m, 10, row, 2);
}
}  // namespace stream_async
