// Included beside the existing LINQ terminal parser. Use exact sequence
// identities for synchronous, asynchronous and ordered-asynchronous sources.
// For now all asynchronous producers have synchronously completing pulls.
constexpr Type async_source{Kind::IntEnumerable, 1};
constexpr Type async_ordered{Kind::IntEnumerable, 2};
constexpr std::string_view async_assembly =
    "System.Linq.AsyncEnumerable, Version=10.0.0.0, Culture=neutral, PublicKeyToken=b03f5f7f11d50a3a, Flags=0";

bool async_part(const Module& module, Shape& sig, char tag, Type& type) {
    switch (tag) {
    case 'S': case 'Y': case 'M': case 'w': case 'i': {
        type = async_source;
        if (!sig.take({0x15, 0x12}) || !sig.runtime("IAsyncEnumerable`1", "System.Collections.Generic") ||
            !sig.take({1})) return false;
        if (tag == 'i') return sig.take({8});
        const auto slot = static_cast<uint8_t>(tag == 'S' ? 0 : tag == 'Y' ? 1 : tag == 'M' ? 2 : 3);
        return sig.take({0x1e, slot});
    }
    case 'O': {
        type = async_ordered;
        uint32_t token = 0;
        return sig.take({0x15, 0x12}) && sig.type_ref(token) &&
            assembly_type_ref(module, token & 0xffffffu, "IOrderedAsyncEnumerable`1", "System.Linq", async_assembly) &&
            sig.take({1, 0x1e, 0});
    }
    case 'r':
        type = {Kind::RangeValue};
        return sig.take({0x11}) && sig.runtime("Range");
    case 's': return terminal_part(module, sig, 'S', type);
    default: return terminal_part(module, sig, tag, type);
    }
}

// A scalar result is a ValueTask<T> and always adds a final CancellationToken.
// The remaining letter codes use the same literal/variable distinction as
// Enumerable. Comparer arguments are restricted to the default (null) path.
constexpr Terminal async_methods[] = {
    {"AnyAsync", LinqOp::Any, 1, 'B', "S"},
    {"AnyAsync", LinqOp::AnyMatch, 1, 'B', "SP"},
    {"AllAsync", LinqOp::All, 1, 'B', "SP"},
    {"ContainsAsync", LinqOp::Contains, 1, 'B', "STE"},
    {"SequenceEqualAsync", LinqOp::SequenceEqual, 1, 'B', "SSE"},
    {"ToAsyncEnumerable", LinqOp::AsEnumerable, 1, 'S', "s"},
    {"Empty", LinqOp::Empty, 1, 'S', ""},
    {"Range", LinqOp::Range, 0, 'i', "II"},
    {"Repeat", LinqOp::Repeat, 1, 'S', "TI"},
    {"Sequence", LinqOp::Sequence, 1, 'S', "TTT"},
    {"InfiniteSequence", LinqOp::InfiniteSequence, 1, 'S', "TT"},
    {"Append", LinqOp::Append, 1, 'S', "ST"},
    {"Prepend", LinqOp::Prepend, 1, 'S', "ST"},
    {"DefaultIfEmpty", LinqOp::DefaultIfEmpty, 1, 'S', "S"},
    {"DefaultIfEmpty", LinqOp::DefaultIfEmpty, 1, 'S', "ST"},
    {"Concat", LinqOp::Concat, 1, 'S', "SS"},
    {"Reverse", LinqOp::Reverse, 1, 'S', "S"},
    {"Take", LinqOp::Take, 1, 'S', "SI"},
    {"Take", LinqOp::TakeRange, 1, 'S', "Sr"},
    {"TakeLast", LinqOp::TakeLast, 1, 'S', "SI"},
    {"Skip", LinqOp::Skip, 1, 'S', "SI"},
    {"SkipLast", LinqOp::SkipLast, 1, 'S', "SI"},
    {"Where", LinqOp::Where, 1, 'S', "SP"},
    {"Where", LinqOp::WhereIndexed, 1, 'S', "SH"},
    {"Select", LinqOp::Select, 2, 'Y', "SK"},
    {"Select", LinqOp::SelectIndexed, 2, 'Y', "SG"},
    {"TakeWhile", LinqOp::TakeWhile, 1, 'S', "SP"},
    {"TakeWhile", LinqOp::TakeWhileIndexed, 1, 'S', "SH"},
    {"SkipWhile", LinqOp::SkipWhile, 1, 'S', "SP"},
    {"SkipWhile", LinqOp::SkipWhileIndexed, 1, 'S', "SH"},
    {"Zip", LinqOp::Zip, 3, 'M', "SYg"},
    {"Join", LinqOp::Join, 4, 'w', "SYabje"},
    {"LeftJoin", LinqOp::LeftJoin, 4, 'w', "SYabje"},
    {"RightJoin", LinqOp::RightJoin, 4, 'w', "SYabje"},
    {"Distinct", LinqOp::Distinct, 1, 'S', "SE"},
    {"DistinctBy", LinqOp::DistinctBy, 2, 'S', "SKN"},
    {"Union", LinqOp::Union, 1, 'S', "SSE"},
    {"UnionBy", LinqOp::UnionBy, 2, 'S', "SSKN"},
    {"Intersect", LinqOp::Intersect, 1, 'S', "SSE"},
    {"IntersectBy", LinqOp::IntersectBy, 2, 'S', "SYKN"},
    {"Except", LinqOp::Except, 1, 'S', "SSE"},
    {"ExceptBy", LinqOp::ExceptBy, 2, 'S', "SYKN"},
    {"Order", LinqOp::Order, 1, 'O', "SC"},
    {"OrderDescending", LinqOp::OrderDescending, 1, 'O', "SC"},
    {"OrderBy", LinqOp::OrderBy, 2, 'O', "SKQ"},
    {"OrderByDescending", LinqOp::OrderByDescending, 2, 'O', "SKQ"},
    {"ThenBy", LinqOp::ThenBy, 2, 'O', "OKQ"},
    {"ThenByDescending", LinqOp::ThenByDescending, 2, 'O', "OKQ"},
    {"MinAsync", LinqOp::Min, 1, 'T', "SC"},
    {"MaxAsync", LinqOp::Max, 1, 'T', "SC"},
    {"MinByAsync", LinqOp::MinBy, 2, 'T', "SKQ"},
    {"MaxByAsync", LinqOp::MaxBy, 2, 'T', "SKQ"},
    {"SumAsync", LinqOp::Sum, 0, 'I', "i"},
    {"CountAsync", LinqOp::Count, 1, 'I', "S"},
    {"CountAsync", LinqOp::CountMatch, 1, 'I', "SP"},
    {"FirstAsync", LinqOp::First, 1, 'T', "S"},
    {"FirstAsync", LinqOp::FirstMatch, 1, 'T', "SP"},
    {"LastAsync", LinqOp::Last, 1, 'T', "S"},
    {"LastAsync", LinqOp::LastMatch, 1, 'T', "SP"},
    {"SingleAsync", LinqOp::Single, 1, 'T', "S"},
    {"SingleAsync", LinqOp::SingleMatch, 1, 'T', "SP"},
    {"FirstOrDefaultAsync", LinqOp::FirstOrDefault, 1, 'T', "S"},
    {"FirstOrDefaultAsync", LinqOp::FirstOrDefault, 1, 'T', "ST"},
    {"FirstOrDefaultAsync", LinqOp::FirstMatchOrDefault, 1, 'T', "SP"},
    {"FirstOrDefaultAsync", LinqOp::FirstMatchOrDefault, 1, 'T', "SPT"},
    {"LastOrDefaultAsync", LinqOp::LastOrDefault, 1, 'T', "S"},
    {"LastOrDefaultAsync", LinqOp::LastOrDefault, 1, 'T', "ST"},
    {"LastOrDefaultAsync", LinqOp::LastMatchOrDefault, 1, 'T', "SP"},
    {"LastOrDefaultAsync", LinqOp::LastMatchOrDefault, 1, 'T', "SPT"},
    {"SingleOrDefaultAsync", LinqOp::SingleOrDefault, 1, 'T', "S"},
    {"SingleOrDefaultAsync", LinqOp::SingleOrDefault, 1, 'T', "ST"},
    {"SingleOrDefaultAsync", LinqOp::SingleMatchOrDefault, 1, 'T', "SP"},
    {"SingleOrDefaultAsync", LinqOp::SingleMatchOrDefault, 1, 'T', "SPT"},
    {"ElementAtAsync", LinqOp::ElementAt, 1, 'T', "SI"},
    {"ElementAtAsync", LinqOp::ElementAt, 1, 'T', "SX"},
    {"ElementAtOrDefaultAsync", LinqOp::ElementAtOrDefault, 1, 'T', "SI"},
    {"ElementAtOrDefaultAsync", LinqOp::ElementAtOrDefault, 1, 'T', "SX"},
    {"AggregateAsync", LinqOp::Aggregate, 1, 'T', "SA"},
    {"AggregateAsync", LinqOp::AggregateSeed, 2, 'U', "SUR"},
    {"AggregateAsync", LinqOp::AggregateResult, 3, 'V', "SURZ"}
};

bool bind_async_cursor(const BindingRequest& request, Call& result) {
    if (request.instantiated || request.method_arity) return false;
    constexpr Type cursor{Kind::AsyncCursor};
    const auto bind = [&](LinqOp op, Type owner, Type output, std::vector<Type> args = {}) {
        result = {{output, std::move(args), true}, owner, request.token, Builtin::LinqArray,
                  static_cast<uint32_t>(op)};
        return true;
    };
    auto sig = request.shape;
    if (request.name == "DisposeAsync" && request.runtime_owner("IAsyncDisposable")) {
        return sig.take({0x20, 0, 0x11}) && sig.runtime("ValueTask", "System.Threading.Tasks") &&
            sig.end() && bind(LinqOp::AsyncDispose, cursor, {Kind::ValueTaskInt, 1});
    }
    const auto row = request.parent >> 3;
    const auto& tables = request.module.tables;
    if ((request.parent & 7u) != 4 || !row || row > tables.count(27)) return false;
    Shape owner(request.module, tables.blob(tables.get(27, row, 0)));
    constexpr auto ns = "System.Collections.Generic";
    if (!owner.take({0x15, 0x12})) return false;
    if (request.name == "GetAsyncEnumerator") {
        return owner.runtime("IAsyncEnumerable`1", ns) && owner.end({1, 8}) &&
            sig.take({0x20, 1, 0x15, 0x12}) && sig.runtime("IAsyncEnumerator`1", ns) &&
            sig.take({1, 0x13, 0, 0x11}) && sig.runtime("CancellationToken", "System.Threading") &&
            sig.end() && bind(LinqOp::AsyncOpen, async_source, cursor, {{Kind::CancelToken}});
    }
    if (!owner.runtime("IAsyncEnumerator`1", ns) || !owner.end({1, 8})) return false;
    if (request.name == "get_Current")
        return sig.end({0x20, 0, 0x13, 0}) && bind(LinqOp::AsyncCurrent, cursor, {Kind::I32});
    return request.name == "MoveNextAsync" && sig.take({0x20, 0, 0x15, 0x11}) &&
        sig.runtime("ValueTask`1", "System.Threading.Tasks") && sig.end({1, 2}) &&
        bind(LinqOp::AsyncMove, cursor, {Kind::ValueTaskInt, 2});
}

bool bind_async_query(const BindingRequest& request, Call& result) {
    if (bind_async_cursor(request, result)) return true;
    if ((request.parent & 7) != 1 || !assembly_type_ref(request.module, request.parent >> 3,
        "AsyncEnumerable", "System.Linq", async_assembly)) return false;
    for (const auto& method : async_methods) {
        if (method.name != request.name || method.arity != request.method_arity ||
            request.instantiated != (method.arity != 0)) continue;
        const bool scalar = method.result == 'I' || method.result == 'B' ||
                            (method.result >= 'T' && method.result <= 'V');
        const auto count = static_cast<uint8_t>(method.parameters.size() + scalar);
        auto sig = request.shape;
        if (method.arity ? !sig.take({0x10, method.arity, count}) : !sig.take({0, count})) continue;
        Signature signature{};
        if (scalar && (!sig.take({0x15, 0x11}) || !sig.runtime("ValueTask`1", "System.Threading.Tasks") ||
                       !sig.take({1}))) continue;
        if (!async_part(request.module, sig, method.result, signature.result)) continue;
        for (const auto tag : method.parameters) {
            Type argument;
            if (!async_part(request.module, sig, tag, argument)) break;
            signature.parameters.push_back(argument);
        }
        if (signature.parameters.size() != method.parameters.size()) continue;
        if (scalar) {
            if (!sig.take({0x11}) || !sig.runtime("CancellationToken", "System.Threading")) continue;
            signature.result = {Kind::ValueTaskInt, method.result == 'B' ? 2u : 0u};
            signature.parameters.push_back({Kind::CancelToken});
        }
        if (!sig.end()) continue;
        result = {std::move(signature), async_source, request.token, Builtin::LinqArray,
                  static_cast<uint32_t>(method.op)};
        return true;
    }
    return false;
}
