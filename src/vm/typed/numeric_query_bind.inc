// Included in bind.cpp inside the anonymous namespace.
constexpr std::string_view numeric_parallel_assembly =
    "System.Linq.Parallel, Version=10.0.0.0, Culture=neutral, PublicKeyToken=b03f5f7f11d50a3a, Flags=0";

bool numeric_enumerable(const Module& module, Shape& shape, bool parallel) {
    if (parallel) {
        uint32_t ref = 0;
        return shape.take({0x15, 0x12}) && shape.type_ref(ref) &&
               assembly_type_ref(module, ref & 0xffffffu, "ParallelQuery`1", "System.Linq", numeric_parallel_assembly) &&
               shape.take({1});
    }
    return shape.take({0x15, 0x12}) && shape.runtime("IEnumerable`1", "System.Collections.Generic") &&
           shape.take({1});
}

Type query_selector(const Module& module, uint32_t tag) {
    for (uint32_t row = 1; row <= module.tables.count(27); ++row) {
        if (numeric_query::selector(module, row) == tag) return {Kind::Delegate, 0x1b000000u | row};
    }
    return {};
}

bool numeric_owner(const Module& module, uint32_t parent) {
    constexpr std::string_view assembly =
        "System.Linq, Version=10.0.0.0, Culture=neutral, PublicKeyToken=b03f5f7f11d50a3a, Flags=0";
    return (parent & 7) == 1 && assembly_type_ref(module, parent >> 3, "Enumerable", "System.Linq", assembly);
}

bool numeric_parallel_owner(const Module& module, uint32_t parent) {
    return (parent & 7) == 1 &&
           assembly_type_ref(module, parent >> 3, "ParallelEnumerable", "System.Linq", numeric_parallel_assembly);
}

// Select accepts only a concrete Int32 source and a closed, exact numeric
// result. Inspect both generic arguments before the generic Int32 binder.
bool numeric_select(const Module& module, uint32_t method, uint32_t substitution, Call& result) {
    const auto row = method & 0xffffffu;
    const auto spec = substitution & 0xffffffu;
    const auto& t = module.tables;
    if (!row || row > t.count(10) || !spec || spec > t.count(43) ||
        t.string(t.get(10, row, 1)) != "Select") return false;
    const auto parent = t.get(10, row, 0);
    const bool parallel = numeric_parallel_owner(module, parent);
    if (!parallel && !numeric_owner(module, parent)) return false;
    Shape args(module, t.blob(t.get(43, spec, 1)));
    if (!args.take({0x0a, 2, 8})) return false;
    const auto tag = numeric_query::read_tag(args);
    if (!args.end() || !tag || tag == 8) return false;

    Shape shape(module, t.blob(t.get(10, row, 2)));
    if (!shape.take({0x10, 2, 2}) || !numeric_enumerable(module, shape, parallel) || !shape.take({0x1e, 1}) ||
        !numeric_enumerable(module, shape, parallel) || !shape.take({0x1e, 0, 0x15, 0x12}) || !shape.runtime("Func`2") ||
        !shape.end({2, 0x1e, 0, 0x1e, 1})) return false;
    const auto listener = query_selector(module, tag);
    if (listener.kind == Kind::Void) return false;
    const Type sequence{Kind::QueryNumbers, tag | (parallel ? numeric_query::parallel : 0u)};
    result = {{sequence, {{Kind::IntEnumerable, parallel ? 3u : 0u}, listener}, false}, sequence, method, Builtin::LinqArray,
              static_cast<uint32_t>(LinqOp::NumericSelect)};
    return true;
}

bool numeric_terminal(const BindingRequest& request, Call& result) {
    const auto name = request.name;
    if (name != "Sum" && name != "Min" && name != "Max" && name != "Average") return false;
    const bool parallel = numeric_parallel_owner(request.module, request.parent);
    if (!parallel && !numeric_owner(request.module, request.parent)) return false;
    auto shape = request.shape;
    const bool projected = request.instantiated;
    if (projected ? request.method_arity != 1 || request.method_argument_tag != 8 ||
                    !shape.take({0x10, 1, 2}) : !shape.take({0, 1})) return false;
    const auto output = numeric_query::read_tag(shape);
    if (!output || !numeric_enumerable(request.module, shape, parallel)) return false;
    if (projected && (!shape.take({0x1e, 0, 0x15, 0x12}) || !shape.runtime("Func`2") ||
                      !shape.take({2, 0x1e, 0}))) return false;
    const auto tag = numeric_query::read_tag(shape);
    if (!tag || tag == 8 || (tag == 10 && !projected && !parallel) || !shape.end()) return false;
    const auto scalar = tag & ~numeric_query::optional;
    const auto expected = name == "Average" && (scalar == 8 || scalar == 10)
        ? (tag & numeric_query::optional) | 13u : tag;
    if (expected != output) return false;

    const auto op = name == "Sum" ? LinqOp::NumericSum : name == "Min" ? LinqOp::NumericMin :
        name == "Max" ? LinqOp::NumericMax : LinqOp::NumericAverage;
    const Type sequence{Kind::QueryNumbers, tag | (parallel ? numeric_query::parallel : 0u)};
    std::vector<Type> parameters;
    if (projected) {
        auto listener = query_selector(request.module, tag);
        if (listener.kind == Kind::Void) {
            // A literal null can leave the module without a closed Func TypeSpec.
            // The exact MemberRef was checked above. Only ldnull may satisfy
            // this slot, and the verifier requires the linked implementation.
            const bool average = op == LinqOp::NumericAverage &&
                (tag == (numeric_query::optional | 8u) || tag == (numeric_query::optional | 10u));
            const bool extremum = (op == LinqOp::NumericMin || op == LinqOp::NumericMax) &&
                                  (tag == 12 || tag == 13);
            if (parallel || (!average && !extremum)) return false;
            listener = {Kind::Null};
        }
        parameters = {{Kind::IntEnumerable, parallel ? 3u : 0u}, listener};
    } else {
        parameters.push_back(sequence);
    }
    result = {{numeric_query::value_type(output), std::move(parameters), false}, sequence, request.token,
              Builtin::LinqArray, static_cast<uint32_t>(op)};
    return true;
}
