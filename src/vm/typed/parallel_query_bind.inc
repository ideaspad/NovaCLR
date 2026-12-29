// ParallelQuery<Int32> has its own exact verifier identity. The existing
// sequence operators supply the VM's single-worker evaluation path.
constexpr Type parallel_source{Kind::IntEnumerable, 3};
constexpr Type parallel_ordered{Kind::IntEnumerable, 4};
constexpr std::string_view parallel_assembly =
    "System.Linq.Parallel, Version=10.0.0.0, Culture=neutral, PublicKeyToken=b03f5f7f11d50a3a, Flags=0";

bool parallel_part(const Module& module, Shape& sig, char tag, Type& type) {
    switch (tag) {
    case 'S': case 'Y': case 'M': case 'w': case 'i': case 'O': {
        const bool ordered = tag == 'O';
        type = ordered ? parallel_ordered : parallel_source;
        uint32_t ref = 0;
        if (!sig.take({0x15, 0x12}) || !sig.type_ref(ref) ||
            !assembly_type_ref(module, ref & 0xffffffu, ordered ? "OrderedParallelQuery`1" : "ParallelQuery`1",
                               "System.Linq", parallel_assembly) || !sig.take({1})) return false;
        if (tag == 'i') return sig.take({8});
        const auto slot = static_cast<uint8_t>(tag == 'S' || ordered ? 0 : tag == 'Y' ? 1 : tag == 'M' ? 2 : 3);
        return sig.take({0x1e, slot});
    }
    case 'c':
        type = {Kind::CancelToken};
        return sig.take({0x11}) && sig.runtime("CancellationToken", "System.Threading");
    case 's': return terminal_part(module, sig, 'S', type);
    case 't':
        type = {Kind::Array};
        return sig.take({0x1d, 0x1e, 0});
    default: return terminal_part(module, sig, tag, type);
    }
}

constexpr Terminal parallel_methods[] = {
    {"AsParallel", LinqOp::ParallelAs, 1, 'S', "s"},
    {"AsOrdered", LinqOp::ParallelOrdered, 1, 'S', "S"},
    {"AsUnordered", LinqOp::ParallelUnordered, 1, 'S', "S"},
    {"AsEnumerable", LinqOp::AsEnumerable, 1, 's', "S"},
    {"AsSequential", LinqOp::AsEnumerable, 1, 's', "S"},
    {"WithDegreeOfParallelism", LinqOp::ParallelDegree, 1, 'S', "SI"},
    {"WithCancellation", LinqOp::ParallelCancel, 1, 'S', "Sc"},
    {"Range", LinqOp::Range, 0, 'i', "II"},
    {"ToArray", LinqOp::ToArray, 1, 't', "S"},
    {"First", LinqOp::First, 1, 'T', "S"},
    {"FirstOrDefault", LinqOp::FirstOrDefault, 1, 'T', "S"},
    {"Last", LinqOp::Last, 1, 'T', "S"},
    {"LastOrDefault", LinqOp::LastOrDefault, 1, 'T', "S"},
    {"Single", LinqOp::Single, 1, 'T', "S"},
    {"SingleOrDefault", LinqOp::SingleOrDefault, 1, 'T', "S"},
    {"Any", LinqOp::Any, 1, 'B', "S"},
    {"Count", LinqOp::Count, 1, 'I', "S"},
    {"LongCount", LinqOp::LongCount, 1, 'W', "S"},
    {"Contains", LinqOp::Contains, 1, 'B', "ST"},
    {"SequenceEqual", LinqOp::SequenceEqual, 1, 'B', "SS"},
    {"ElementAt", LinqOp::ElementAt, 1, 'T', "SI"},
    {"ElementAtOrDefault", LinqOp::ElementAtOrDefault, 1, 'T', "SI"},
    {"Min", LinqOp::Min, 0, 'I', "i"},
    {"Max", LinqOp::Max, 0, 'I', "i"},
    {"Min", LinqOp::Min, 1, 'T', "S"},
    {"Max", LinqOp::Max, 1, 'T', "S"},
    {"Average", LinqOp::Average, 0, 'D', "i"},
    {"Sum", LinqOp::Sum, 0, 'I', "i"}
};

// Share only the Enumerable signatures which also exist in PLINQ.
bool parallel_shared(const Terminal& method) {
    switch (method.op) {
    case LinqOp::Empty: case LinqOp::Repeat: case LinqOp::Concat: case LinqOp::ToList:
    case LinqOp::Join: case LinqOp::Zip:
    case LinqOp::SelectIndexed: case LinqOp::WhereIndexed:
    case LinqOp::SkipWhileIndexed: case LinqOp::TakeWhileIndexed:
    case LinqOp::SkipWhile: case LinqOp::TakeWhile: case LinqOp::DefaultIfEmpty:
    case LinqOp::OrderBy: case LinqOp::OrderByDescending: case LinqOp::ThenBy: case LinqOp::ThenByDescending:
    case LinqOp::Where: case LinqOp::Select: case LinqOp::Take: case LinqOp::Skip:
    case LinqOp::Distinct: case LinqOp::Union: case LinqOp::Intersect: case LinqOp::Except:
    case LinqOp::FirstMatch: case LinqOp::LastMatch: case LinqOp::SingleMatch:
    case LinqOp::AnyMatch: case LinqOp::All: case LinqOp::CountMatch: case LinqOp::LongCountMatch:
    case LinqOp::Contains: case LinqOp::SequenceEqual:
    case LinqOp::MinSelect: case LinqOp::MaxSelect: case LinqOp::SumSelect: case LinqOp::AverageSelect:
    case LinqOp::Aggregate: case LinqOp::AggregateSeed: case LinqOp::AggregateResult:
        return true;
    case LinqOp::FirstMatchOrDefault: case LinqOp::LastMatchOrDefault: case LinqOp::SingleMatchOrDefault:
        return method.parameters == "SP";
    case LinqOp::Reverse: return method.parameters == "S";
    default: return false;
    }
}

bool bind_parallel_query(const BindingRequest& request, Call& result) {
    if ((request.parent & 7) != 1 || !assembly_type_ref(request.module, request.parent >> 3,
        "ParallelEnumerable", "System.Linq", parallel_assembly)) return false;
    const auto match = [&](const Terminal& method) {
        if (request.name != method.name || request.method_arity != method.arity ||
            request.instantiated != (method.arity != 0)) return false;
        auto sig = request.shape;
        const auto count = static_cast<uint8_t>(method.parameters.size());
        if (method.arity ? !sig.take({0x10, method.arity, count}) : !sig.take({0, count})) return false;
        Signature signature{};
        if (!parallel_part(request.module, sig, method.result, signature.result)) return false;
        for (const auto tag : method.parameters) {
            Type parameter;
            if (!parallel_part(request.module, sig, tag, parameter)) return false;
            signature.parameters.push_back(parameter);
        }
        if (!sig.end()) return false;
        result = {std::move(signature), parallel_source, request.token, Builtin::LinqArray,
                  static_cast<uint32_t>(method.op)};
        return true;
    };
    for (const auto& method : parallel_methods) if (match(method)) return true;
    for (const auto& method : terminals) if (parallel_shared(method) && match(method)) return true;
    return false;
}
