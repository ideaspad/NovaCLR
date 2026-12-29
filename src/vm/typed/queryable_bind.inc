// Included by list_value.cpp, sharing the original generic parameter grammar
// with Enumerable. The source/result use IQueryable, and only the exact
// Expression<Func<...>> wrapper can occupy a callback slot.
constexpr Terminal query_terminals[] = {
    {"AsQueryable", LinqOp::CheckedEnumerable, 1, 'S', "S"},
    {"First", LinqOp::First, 1, 'T', "S"},
    {"Last", LinqOp::Last, 1, 'T', "S"},
    {"Single", LinqOp::Single, 1, 'T', "S"},
    {"FirstOrDefault", LinqOp::FirstOrDefault, 1, 'T', "S"},
    {"FirstOrDefault", LinqOp::FirstOrDefault, 1, 'T', "ST"},
    {"LastOrDefault", LinqOp::LastOrDefault, 1, 'T', "S"},
    {"LastOrDefault", LinqOp::LastOrDefault, 1, 'T', "ST"},
    {"SingleOrDefault", LinqOp::SingleOrDefault, 1, 'T', "S"},
    {"SingleOrDefault", LinqOp::SingleOrDefault, 1, 'T', "ST"},
    {"Any", LinqOp::Any, 1, 'B', "S"},
    {"Count", LinqOp::Count, 1, 'I', "S"},
    {"LongCount", LinqOp::LongCount, 1, 'W', "S"},
    {"Contains", LinqOp::Contains, 1, 'B', "ST"},
    {"SequenceEqual", LinqOp::SequenceEqual, 1, 'B', "SS"},
    {"ElementAt", LinqOp::ElementAt, 1, 'T', "SI"},
    {"ElementAtOrDefault", LinqOp::ElementAtOrDefault, 1, 'T', "SI"},
    {"Min", LinqOp::Min, 1, 'T', "S"},
    {"Max", LinqOp::Max, 1, 'T', "S"},
    {"MinBy", LinqOp::MinBy, 2, 'T', "SKC"},
    {"MaxBy", LinqOp::MaxBy, 2, 'T', "SKC"},
    {"Take", LinqOp::TakeRange, 1, 'S', "Sx"}
};

bool query_type(const Module& module, Shape& sig, char tag, Type& type) {
    const bool ordered = tag == 'O';
    uint32_t token;
    if (!sig.take({0x15, 0x12}) || !sig.type_ref(token) ||
        !dynamic_detail::named(module, token, ordered ? "IOrderedQueryable`1" : "IQueryable`1", "System.Linq") ||
        !sig.take({1})) return false;
    type = ordered ? queryable::ordered : queryable::sequence;
    if (tag == 'I') return sig.take({8});
    const uint8_t index = tag == 'w' ? 3 : tag == 'M' ? 2 : tag == 'Y' ? 1 : 0;
    return sig.take({0x1e, index});
}

bool bind_queryable(const BindingRequest& request, Call& result) {
    constexpr auto assembly =
        "System.Linq.Queryable, Version=10.0.0.0, Culture=neutral, PublicKeyToken=b03f5f7f11d50a3a, Flags=0";
    const auto& module = request.module;
    if (!request.instantiated && (request.parent & 7u) == 4 && request.name == ".ctor") {
        const auto row = request.parent >> 3;
        if (!row || row > module.tables.count(27)) return false;
        Shape owner(module, module.tables.blob(module.tables.get(27, row, 0)));
        uint32_t token;
        auto sig = request.shape;
        if (!owner.take({0x15, 0x12}) || !owner.type_ref(token) ||
            !assembly_type_ref(module, token & 0xffffffu, "EnumerableQuery`1", "System.Linq", assembly) ||
            !owner.end({1, 8}) || !sig.take({0x20, 1, 1, 0x15, 0x12}) ||
            !sig.runtime("IEnumerable`1", "System.Collections.Generic") || !sig.end({1, 0x13, 0})) return false;
        result = {{{}, {{Kind::IntEnumerable}}, true}, queryable::sequence, request.token,
                  Builtin::LinqArray, queryable::construct};
        return true;
    }
    if (!request.instantiated && (request.parent & 7u) == 1 && request.name == "get_ElementType" &&
        dynamic_detail::named(module, 0x01000000u | (request.parent >> 3), "IQueryable", "System.Linq")) {
        auto sig = request.shape;
        if (!sig.take({0x20, 0, 0x12}) || !sig.runtime("Type") || !sig.end()) return false;
        result = {{{Kind::RuntimeType}, {}, true}, queryable::untyped, request.token,
                  Builtin::LinqArray, queryable::element_type};
        return true;
    }
    if (request.int_comparer || (request.parent & 7) != 1 ||
        !assembly_type_ref(module, request.parent >> 3, "Queryable", "System.Linq", assembly)) return false;
    if (!request.instantiated) {
        if (request.name == "AsQueryable") {
            auto sig = request.shape;
            uint32_t token;
            if (!sig.take({0, 1, 0x12}) || !sig.type_ref(token) ||
                !dynamic_detail::named(module, token, "IQueryable", "System.Linq") ||
                !sig.take({0x12}) || !sig.runtime("IEnumerable", "System.Collections") || !sig.end()) return false;
            result = {{queryable::untyped, {{Kind::IntEnumerable}}, false}, {}, request.token,
                      Builtin::LinqArray, queryable::operation | static_cast<uint32_t>(LinqOp::CheckedEnumerable)};
            return true;
        }
        const bool average = request.name == "Average";
        if (!average && request.name != "Sum") return false;
        auto shape = request.shape;
        Type input;
        if (!shape.take({0, 1, static_cast<uint8_t>(average ? 13 : 8)}) ||
            !query_type(module, shape, 'I', input) || !shape.end()) return false;
        result = {{{average ? Kind::F64 : Kind::I32}, {input}, false}, {}, request.token, Builtin::LinqArray,
                  queryable::operation | static_cast<uint32_t>(average ? LinqOp::Average : LinqOp::Sum)};
        return true;
    }
    if ((request.name == "Cast" || request.name == "OfType") && request.method_arity == 1) {
        auto sig = request.shape;
        Type type;
        uint32_t token;
        if (!sig.take({0x10, 1, 1}) || !query_type(module, sig, 'S', type) ||
            !sig.take({0x12}) || !sig.type_ref(token) ||
            !dynamic_detail::named(module, token, "IQueryable", "System.Linq") || !sig.end()) return false;
        result = {{type, {queryable::untyped}, false}, {}, request.token, Builtin::LinqArray, queryable::cast};
        return true;
    }
    const auto bind = [&](const Terminal& method) {
        if (method.name != request.name || method.arity != request.method_arity ||
            method.parameters.empty() || (method.parameters.front() != 'S' && method.parameters.front() != 'O'))
            return false;
        auto sig = request.shape;
        Signature signature{};
        if (!sig.take({0x10, method.arity, static_cast<uint8_t>(method.parameters.size())})) return false;
        if (std::string_view{"SOYMw"}.find(method.result) != std::string_view::npos) {
            if (!query_type(module, sig, method.result, signature.result)) return false;
        } else if (!terminal_part(module, sig, method.result, signature.result)) return false;
        uint32_t id = queryable::operation | static_cast<uint32_t>(method.op);
        for (const auto tag : method.parameters) {
            Type type;
            const auto index = signature.parameters.size();
            if (!index && method.op != LinqOp::CheckedEnumerable) {
                if (!query_type(module, sig, tag, type)) return false;
            } else if (std::string_view{"PFKZGHAabjgR"}.find(tag) != std::string_view::npos) {
                uint32_t token;
                if (!sig.take({0x15, 0x12}) || !sig.type_ref(token) ||
                    !dynamic_detail::named(module, token, "Expression`1", dynamic_detail::expressions) ||
                    !sig.take({1}) || !terminal_part(module, sig, tag, type)) return false;
                if (std::string_view{"GHAjgR"}.find(tag) != std::string_view::npos)
                    id |= queryable::binary_lambda(index);
                if (tag == 'P' || tag == 'H') id |= queryable::predicate(index);
                type = dynamic_detail::lambda_expr;
            } else if (tag == 'x') {
                if (!sig.take({0x11}) || !sig.runtime("Range")) return false;
                type = {Kind::RangeValue};
            } else if (!terminal_part(module, sig, tag, type)) return false;
            signature.parameters.push_back(type);
        }
        if (!sig.end()) return false;
        result = {std::move(signature), {}, request.token, Builtin::LinqArray, id};
        return true;
    };
    for (const auto& method : query_terminals) if (bind(method)) return true;
    for (const auto& method : terminals) if (bind(method)) return true;
    return false;
}
