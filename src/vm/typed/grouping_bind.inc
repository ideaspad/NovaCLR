// Included in list_value.cpp to share the exact delegate and terminal signatures.
bool bind_grouping(const BindingRequest& request, Call& result) {
    const auto& m = request.module;
    const auto& tables = m.tables;
    const auto name = request.name;
    auto sig = request.shape;
    const auto row = request.parent >> 3;
    const Type integer{Kind::I32};
    if ((request.parent & 7u) == 4 && !request.instantiated && row && row <= tables.count(27)) {
        if (name != "get_Key" && name != "get_Count" && name != "Contains" && name != "get_Item") return false;
        Shape parent(m, tables.blob(tables.get(27, row, 0)));
        const auto owner = grouping::shape(m, parent);
        if (!parent.end()) return false;
        if (owner == grouping::group && name == "get_Key" && sig.end({0x20, 0, 0x13, 0}))
            result = {{integer, {}, true}, owner, request.token, Builtin::LinqArray, grouping::Key};
        else if (owner == grouping::lookup && name == "get_Count" && sig.end({0x20, 0, 8}))
            result = {{integer, {}, true}, owner, request.token, Builtin::LinqArray, grouping::Count};
        else if (owner == grouping::lookup && name == "Contains" && sig.end({0x20, 1, 2, 0x13, 0}))
            result = {{integer, {integer}, true}, owner, request.token, Builtin::LinqArray, grouping::Contains};
        else if (owner == grouping::lookup && name == "get_Item" && sig.take({0x20, 1, 0x15, 0x12}) &&
                 sig.runtime("IEnumerable`1", "System.Collections.Generic") && sig.end({1, 0x13, 1, 0x13, 0}))
            result = {{{Kind::IntEnumerable}, {integer}, true}, owner, request.token, Builtin::LinqArray, grouping::Item};
        else return false;
        return true;
    }
    if (!request.instantiated || request.int_comparer || (request.parent & 7u) != 1 ||
        !assembly_type_ref(m, row, "Enumerable", "System.Linq", grouping::assembly)) return false;
    if (request.method_arity == 1 && request.method_argument_tag == 0x15) {
        const auto method = request.method_argument_token;
        const auto rid = method & 0xffffffu;
        if (method >> 24 != 43 || !rid || rid > tables.count(43) ||
            tables.get(43, rid, 0) != (((request.token & 0xffffffu) << 1) | 1u)) return false;
        Shape spec(m, tables.blob(tables.get(43, rid, 1)));
        if (!spec.take({0x0a, 1}) || grouping::shape(m, spec) != grouping::group || !spec.end()) return false;
        static constexpr std::pair<std::string_view, grouping::Op> ops[] = {
            {"First", grouping::First}, {"Last", grouping::Last}, {"Single", grouping::Single},
            {"FirstOrDefault", grouping::FirstOrDefault}, {"LastOrDefault", grouping::LastOrDefault},
            {"SingleOrDefault", grouping::SingleOrDefault}, {"ElementAt", grouping::ElementAt},
            {"ElementAtOrDefault", grouping::ElementAtOrDefault}, {"Count", grouping::GroupCount},
            {"Any", grouping::Any}
        };
        for (const auto& item : ops) {
            if (name != item.first) continue;
            const auto op = item.second;
            const bool index = op == grouping::ElementAt || op == grouping::ElementAtOrDefault;
            const bool scalar = op == grouping::GroupCount || op == grouping::Any;
            Type input{};
            if (!sig.take({0x10, 1, static_cast<uint8_t>(1 + index)}) ||
                !(scalar ? sig.take({static_cast<uint8_t>(op == grouping::Any ? 2 : 8)}) : sig.take({0x1e, 0})) ||
                !terminal_part(m, sig, 'S', input) || (index && !sig.take({8})) || !sig.end()) return false;
            Signature signature{scalar ? integer : grouping::group, {grouping::sequence}, false};
            if (index) signature.parameters.push_back(integer);
            result = {std::move(signature), {}, request.token, Builtin::LinqArray, op};
            return true;
        }
        return false;
    }
    if (name == "ToHashSet" && request.method_arity == 1 && request.method_argument_tag == 8) {
        if (!sig.take({0x10, 1})) return false;
        const bool comparer = sig.take({2});
        uint32_t set = 0;
        Type input{}, equality{};
        if ((!comparer && !sig.take({1})) || !sig.take({0x15, 0x12}) || !sig.type_ref(set) ||
            linear_container_kind(m, set) != Kind::IntHashSet || !sig.take({1, 0x1e, 0}) ||
            !terminal_part(m, sig, 'S', input) || (comparer && !terminal_part(m, sig, 'E', equality)) ||
            !sig.end()) return false;
        // ToHashSet and HashSet(IEnumerable) use the same collection-aware copy.
        Signature signature{{Kind::IntHashSet}, {input}, false};
        if (comparer) signature.parameters.push_back(equality);
        result = {std::move(signature), {Kind::IntHashSet}, request.token, Builtin::IntList,
                  static_cast<uint32_t>(ListOp::SourceCtor)};
        return true;
    }
    const bool deferred = name == "GroupBy";
    if (!deferred && name != "ToLookup") return false;
    if (request.method_argument_tag != 8 || (request.method_arity != 2 && request.method_arity != 3)) return false;
    const auto arity = static_cast<uint8_t>(request.method_arity);
    const bool project = arity == 3;
    if (!sig.take({0x10, arity})) return false;
    const bool comparer = sig.take({static_cast<uint8_t>(arity + 1)});
    if (!comparer && !sig.take({arity})) return false;
    if (deferred && (!sig.take({0x15, 0x12}) || !sig.runtime("IEnumerable`1", "System.Collections.Generic") ||
                     !sig.take({1}))) return false;
    Type input{}, key{}, equality{};
    if (!grouping::owner(m, sig, deferred ? "IGrouping`2" : "ILookup`2") ||
        !sig.take({2, 0x1e, 1, 0x1e, static_cast<uint8_t>(project ? 2 : 0)}) ||
        !terminal_part(m, sig, 'S', input) || !terminal_part(m, sig, 'K', key) || key.kind != Kind::Delegate)
        return false;
    Signature signature{deferred ? grouping::sequence : grouping::lookup, {input, key}, false};
    if (project) {
        if (!sig.take({0x15, 0x12}) || !sig.runtime("Func`2") || !sig.take({2, 0x1e, 0, 0x1e, 2})) return false;
        signature.parameters.push_back(key);
    }
    if (comparer) {
        if (!terminal_part(m, sig, 'N', equality)) return false;
        signature.parameters.push_back(equality);
    }
    if (!sig.end()) return false;
    const auto op = deferred ? (project ? grouping::DeferredProjected : grouping::Deferred)
                             : (project ? grouping::CreateProjected : grouping::Create);
    result = {std::move(signature), {}, request.token, Builtin::LinqArray, op};
    return true;
}
