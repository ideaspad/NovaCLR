// Resolve Func<T> against a closed TypeSpec. Its declaring T is !0 on Lazy
// and !!0 on LazyInitializer. The bound delegate must retain the exact type.
inline Type lazy_factory(const Module& module, uint8_t tag) {
    const auto& tables = module.tables;
    for (uint32_t row = 1; row <= tables.count(27); ++row) {
        Shape spec(module, tables.blob(tables.get(27, row, 0)));
        if (spec.take({0x15, 0x12}) && spec.runtime("Func`1") && spec.end({1, tag}))
            return {Kind::Delegate, 0x1b000000u | row};
    }
    // A literal null needs no delegate TypeSpec in metadata. In that case
    // accept only an actual null operand, never an unrelated delegate.
    return {Kind::Null};
}

inline bool lazy_binding(const BindingRequest& request, Call& result) {
    const auto row = request.parent >> 3;
    const auto& tables = request.module.tables;
    if (request.instantiated || request.method_arity || request.forwarding_exception ||
        request.int_comparer || !row || row > tables.count(27)) return false;
    Shape owner(request.module, tables.blob(tables.get(27, row, 0)));
    if (!owner.take({0x15, 0x12})) return false;
    auto primary = owner;
    const bool base = primary.runtime("Lazy`1") && primary.end({1, 8});
    if (!base && (!owner.runtime("Lazy`2") || !owner.end({2, 8, 8}))) return false;
    const Type type{Kind::SyncPrimitive, base ? LazyInt : LazyMetadata};
    const auto name = request.name;
    auto sig = request.shape;
    constexpr Type integer{Kind::I32};
    Signature signature{{}, {}, true};
    const auto match = [&](Op op, Type output = {}) {
        signature.result = output;
        result = {signature, type, request.token, Builtin::SyncPrimitive, static_cast<uint32_t>(op)};
        return true;
    };
    if (base && name == "get_Value" && sig.end({0x20, 0, 0x13, 0})) return match(Op::LazyValue, integer);
    if (base && name == "get_IsValueCreated" && sig.end({0x20, 0, 2})) return match(Op::LazyCreated, integer);
    if (base && name == "ToString" && sig.end({0x20, 0, 0x0e})) return match(Op::LazyString, {Kind::String});
    if (!base && name == "get_Metadata" && sig.end({0x20, 0, 0x13, 1})) return match(Op::LazyTag, integer);
    if (name != ".ctor") return false;
    if (base && sig.end({0x20, 1, 1, 0x13, 0})) {
        signature.parameters.push_back(integer);
        return match(Op::LazyImmediate);
    }
    uint8_t count = 0;
    while (count <= 3 && !sig.take({0x20, count, 1})) ++count;
    if (count > 3) return false;
    if (sig.take({0x15, 0x12})) {
        if (!sig.runtime("Func`1") || !sig.take({1, 0x13, 0})) return false;
        const auto factory = lazy_factory(request.module, 8);
        signature.parameters.push_back(factory);
    }
    if (!base) {
        if (!sig.take({0x13, 1})) return false;
        signature.parameters.push_back(integer);
    }
    if (signature.parameters.size() == count && sig.end()) return match(Op::LazyDefault);
    signature.parameters.push_back(integer);
    if (signature.parameters.size() != count) return false;
    if (sig.end({2})) return match(Op::LazyBoolean);
    return sig.take({0x11}) && sig.runtime("LazyThreadSafetyMode", "System.Threading") &&
           sig.end() && match(Op::LazyMode);
}
