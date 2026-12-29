// Included in span_transfer_detail. The caller's MemberRef has a closed
// declaring type, but its signature still names the declaring variable !0.
inline bool memory_type(Shape& sig, bool core, bool readonly) {
    return sig.take({0x15, 0x11}) && system(sig, core, readonly ? "ReadOnlyMemory`1" : "Memory`1") &&
           sig.take({1, 0x13, 0});
}

inline bool memory_signature(Shape sig, std::string_view name, bool core, bool readonly, Op op, uint8_t arity) {
    switch (op) {
    case Op::MemoryCtor:
        return name == ".ctor" && sig.take({0x20, arity, 1, 0x1d, 0x13, 0}) &&
               (arity == 1 ? sig.end() : arity == 3 && sig.end({8, 8}));
    case Op::MemoryToArray:
        return name == "ToArray" && !arity && sig.end({0x20, 0, 0x1d, 0x13, 0});
    case Op::MemorySlice:
        return name == "Slice" && sig.take({0x20, arity}) && memory_type(sig, core, readonly) &&
               (arity == 1 ? sig.end({8}) : arity == 2 && sig.end({8, 8}));
    case Op::MemorySpan:
        return name == "get_Span" && !arity && sig.take({0x20, 0}) && span(sig, core, readonly, 0x13) && sig.end();
    case Op::MemoryLength:
        return name == "get_Length" && !arity && sig.end({0x20, 0, 8});
    case Op::MemoryIsEmpty:
        return name == "get_IsEmpty" && !arity && sig.end({0x20, 0, 2});
    case Op::MemoryEmpty:
        return name == "get_Empty" && !arity && sig.take({0, 0}) && memory_type(sig, core, readonly) && sig.end();
    case Op::MemoryArray:
        return name == "op_Implicit" && arity == 1 && sig.take({0, 1}) &&
               memory_type(sig, core, readonly) && sig.end({0x1d, 0x13, 0});
    case Op::MemoryReadOnly:
        return !readonly && name == "op_Implicit" && arity == 1 && sig.take({0, 1}) &&
               memory_type(sig, core, true) && memory_type(sig, core, false) && sig.end();
    default: return false;
    }
}

inline bool memory_request(const Module& source, uint32_t token, std::string_view name, uint32_t row,
                           const std::vector<Type>& method, const std::vector<Type>& declaring,
                           SpanTransferRequest& request) {
    const auto& t = source.tables;
    const auto parent = t.get(10, row, 0);
    if ((parent & 7u) != 4 || !(parent >> 3) || (parent >> 3) > t.count(27)) return false;
    Shape owner(source, t.blob(t.get(27, parent >> 3, 0)));
    if (!owner.take({0x15, 0x11})) return false;
    const bool readonly = owner.runtime("ReadOnlyMemory`1");
    if ((!readonly && !owner.runtime("Memory`1")) || !owner.take({1})) return false;
    auto arg = element(owner, method, declaring, true);
    if (owner.end({3})) arg = &string_element;
    if (!arg || (arg->tag != 3 && arg->tag != 5 && arg->tag != 8)) return false;
    Shape sig(source, t.blob(t.get(10, row, 2)));
    for (auto op : {Op::MemoryCtor, Op::MemorySlice, Op::MemorySpan, Op::MemoryLength, Op::MemoryIsEmpty,
                    Op::MemoryEmpty, Op::MemoryArray, Op::MemoryReadOnly, Op::MemoryToArray}) {
        for (uint8_t arity = 0; arity <= 3; ++arity) {
            if (!memory_signature(sig, name, false, readonly, op, arity)) continue;
            request = {token, *arg, op, readonly, arity};
            return true;
        }
    }
    return false;
}

inline Type memory_value(uint8_t tag, bool readonly) {
    if (tag == 3) return {readonly ? Kind::ReadOnlyCharMemory : Kind::CharMemory};
    if (tag == 5) return {readonly ? Kind::ReadOnlyByteMemory : Kind::ByteMemory};
    if (tag == 8) return {readonly ? Kind::ReadOnlyMemory : Kind::Memory};
    throw metadata::ParseError{5, 0, "invalid memory element"};
}

inline Call memory_binding(const SpanTransferRequest& request) {
    const auto op = request.operation;
    const auto element = request.element;
    const auto type = memory_value(element.tag, request.readonly);
    Call call{};
    call.builtin = Builtin::LinkedSpanTransfer;
    call.id = element.tag;
    call.method = request.token;
    auto& sig = call.signature;
    sig.instance = op != Op::MemoryEmpty && op != Op::MemoryArray && op != Op::MemoryReadOnly;
    if (sig.instance) call.owner = type;
    if (op == Op::MemorySpan) {
        sig.result = request.span_type(request.readonly);
    } else if (op == Op::MemoryToArray) {
        sig.result = {element.array};
    } else if (op == Op::MemoryLength || op == Op::MemoryIsEmpty) {
        sig.result = {Kind::I32};
    } else if (op != Op::MemoryCtor) {
        sig.result = op == Op::MemoryReadOnly ? memory_value(element.tag, true) : type;
    }
    if (request.from_array()) sig.parameters.push_back({element.array});
    if (op == Op::MemoryReadOnly) sig.parameters.push_back(type);
    while (sig.parameters.size() < request.arity) sig.parameters.push_back({Kind::I32});
    return call;
}
