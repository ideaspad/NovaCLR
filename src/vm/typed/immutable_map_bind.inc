inline bool bind_persistent_empty(const Module& module, uint32_t token, Call& result) {
    const auto& t = module.tables;
    const auto row = token & 0xffffffu;
    if (token >> 24 != 10 || !row || row > t.count(10) || t.string(t.get(10, row, 1)) != "Empty")
        return false;
    const auto parent = t.get(10, row, 0);
    if ((parent & 7u) != 4) return false;
    const auto owner = int_map_spec(module, parent >> 3);
    if (owner.kind != Kind::IntMap || (owner.token != map_immutable && owner.token != map_immutable_sorted))
        return false;
    Shape sig(module, t.blob(t.get(10, row, 2)));
    uint32_t open = 0;
    if (!sig.take({6, 0x15, 0x12}) || !sig.type_ref(open) || persistent_named(module, open) != owner ||
        !sig.end({2, 0x13, 0, 0x13, 1})) return false;
    result = {{owner, {}, false}, owner, token, Builtin::IntMap, static_cast<uint32_t>(MapOp::Empty)};
    return true;
}

inline bool bind_persistent_map(const BindingRequest& request, Call& result) {
    using Op = MapOp;
    const auto& module = request.module;
    const auto rid = request.parent >> 3;
    Type owner;
    const bool factory = (request.parent & 7) == 1;
    if (factory) {
        if (!request.instantiated || request.int_comparer || request.method_argument_tag != 8) return false;
        if (assembly_type_ref(module, rid, "ImmutableDictionary", persistent_namespace, frozen_identity))
            owner = {Kind::IntMap, map_immutable};
        else if (assembly_type_ref(module, rid, "ImmutableSortedDictionary", persistent_namespace, frozen_identity))
            owner = {Kind::IntMap, map_immutable_sorted};
        else return false;
    } else {
        if (request.instantiated || (request.parent & 7) != 4) return false;
        owner = int_map_spec(module, rid);
        if (owner.token < map_immutable || owner.token > map_immutable_interface) return false;
    }
    // F/G factories, H/S dictionaries, B/C builders, I interface, E cursors.
    const bool sorted = owner.token == map_immutable_sorted || owner.token == map_sorted_builder;
    const auto base = sorted ? map_immutable_sorted : map_immutable;
    const char family = owner.kind == Kind::MapCursor ? 'E' :
        factory ? (sorted ? 'G' : 'F') : "HSBCI"[owner.token - map_immutable];
    struct Rule {
        std::string_view group;
        std::string_view name;
        Op op;
        char result;
        std::string_view args;
    };
    constexpr Rule rules[] = {
        {"FG", "Create", Op::Empty, 'm', ""}, {"FG", "Create", Op::Empty, 'm', "c"},
        {"FG", "Create", Op::Empty, 'm', "cd"}, {"FG", "CreateBuilder", Op::CreateBuilder, 'b', ""},
        {"FG", "CreateBuilder", Op::CreateBuilder, 'b', "c"}, {"FG", "CreateBuilder", Op::CreateBuilder, 'b', "cd"},
        {"FG", "CreateRange", Op::CreateRange, 'm', "p"}, {"FG", "CreateRange", Op::CreateRange, 'm', "cp"},
        {"FG", "CreateRange", Op::CreateRange, 'm', "cdp"},
        {"F", "Contains", Op::ContainsPair, 'B', "Ikv"},
        {"F", "GetValueOrDefault", Op::GetDefault, 'v', "Ik"},
        {"F", "GetValueOrDefault", Op::GetDefault, 'v', "Ikv"},
        {"F", "ToImmutableDictionary", Op::ToImmutable, 'm', "b"},
        {"F", "ToImmutableDictionary", Op::CreateRange, 'm', "p"},
        {"F", "ToImmutableDictionary", Op::CreateRange, 'm', "pc"},
        {"F", "ToImmutableDictionary", Op::CreateRange, 'm', "pcd"},
        {"F", "ToImmutableDictionary", Op::FreezeSelect, 'u', "ea"},
        {"F", "ToImmutableDictionary", Op::FreezeSelect, 'u', "eax"},
        {"F", "ToImmutableDictionary", Op::FreezeSelect, 'w', "eaf"},
        {"F", "ToImmutableDictionary", Op::FreezeSelect, 'w', "eafx"},
        {"F", "ToImmutableDictionary", Op::FreezeSelect, 'w', "eafxy"},
        {"G", "ToImmutableSortedDictionary", Op::ToImmutable, 'm', "b"},
        {"G", "ToImmutableSortedDictionary", Op::CreateRange, 'm', "p"},
        {"G", "ToImmutableSortedDictionary", Op::CreateRange, 'm', "pc"},
        {"G", "ToImmutableSortedDictionary", Op::CreateRange, 'm', "pcd"},
        {"G", "ToImmutableSortedDictionary", Op::FreezeSelect, 'w', "eaf"},
        {"G", "ToImmutableSortedDictionary", Op::FreezeSelect, 'w', "eafx"},
        {"G", "ToImmutableSortedDictionary", Op::FreezeSelect, 'w', "eafxy"},
        {"HSI", "Add", Op::Add, 'm', "kv"}, {"HSI", "AddRange", Op::AddRange, 'm', "p"},
        {"HSI", "SetItem", Op::Assign, 'm', "kv"}, {"HSI", "SetItems", Op::SetItems, 'm', "p"},
        {"HSI", "Remove", Op::Remove, 'm', "k"}, {"HSI", "RemoveRange", Op::RemoveRange, 'm', "e"},
        {"HSI", "Clear", Op::Clear, 'm', ""}, {"HS", "get_IsEmpty", Op::IsEmpty, 'B', ""},
        {"HS", "ToBuilder", Op::ToBuilder, 'b', ""}, {"HS", "WithComparers", Op::WithComparers, 'm', "c"},
        {"HS", "WithComparers", Op::WithComparers, 'm', "cd"},
        {"BC", "Add", Op::Add, 'V', "kv"}, {"BC", "Add", Op::Add, 'V', "q"},
        {"BC", "AddRange", Op::AddRange, 'V', "p"}, {"BC", "set_Item", Op::Assign, 'V', "kv"},
        {"BC", "Remove", Op::Remove, 'B', "k"}, {"BC", "Remove", Op::RemovePair, 'B', "q"},
        {"BC", "RemoveRange", Op::RemoveRange, 'V', "e"}, {"BC", "Clear", Op::Clear, 'V', ""},
        {"BC", "ToImmutable", Op::ToImmutable, 'm', ""}, {"BC", "GetValueOrDefault", Op::GetDefault, 'v', "k"},
        {"BC", "GetValueOrDefault", Op::GetDefault, 'v', "kv"},
        {"BC", "set_KeyComparer", Op::SetComparer, 'V', "c"}, {"BC", "set_ValueComparer", Op::SetComparer, 'V', "d"},
        {"HSBCI", "TryGetKey", Op::TryGetKey, 'B', "kK"}, {"HSBCI", "Contains", Op::ContainsPair, 'B', "q"},
        {"HSBC", "TryGetValue", Op::TryGet, 'B', "kL"}, {"HSBC", "ContainsKey", Op::ContainsKey, 'B', "k"},
        {"HSBC", "ContainsValue", Op::ContainsValue, 'B', "v"}, {"HSBC", "get_Item", Op::Lookup, 'v', "k"},
        {"HSBC", "get_Count", Op::Count, 'i', ""}, {"HSBC", "get_KeyComparer", Op::Comparer, 'c', ""},
        {"HSBC", "get_ValueComparer", Op::ValueComparer, 'd', ""}, {"HSBC", "get_Keys", Op::Keys, 'j', ""},
        {"HSBC", "get_Values", Op::Values, 'l', ""}, {"HSBC", "GetEnumerator", Op::Cursor, 't', ""},
        {"SC", "ValueRef", Op::ItemRef, 'R', "k"},
        {"E", "MoveNext", Op::Advance, 'B', ""}, {"E", "get_Current", Op::Current, 'q', ""},
        {"E", "Dispose", Op::Dispose, 'V', ""}, {"E", "Reset", Op::Reset, 'V', ""}
    };
    const auto var = static_cast<uint8_t>(factory ? 0x1e : 0x13);
    const auto part = [&](Shape& s, Type& type, char tag) {
        type = {Kind::I32};
        uint32_t ref = 0;
        switch (tag) {
        case 'B': return s.take({2});
        case 'V': type = {}; return s.take({1});
        case 'i': return s.take({8});
        case 'k': return s.take({var, 0});
        case 'v': return s.take({var, 1});
        case 'K': case 'L':
            type = {Kind::ByRef};
            return s.take({0x10, var, static_cast<uint8_t>(tag == 'L')});
        case 'R':
            type = {Kind::ByRef};
            return s.take({0x1f}) && s.runtime("InAttribute", "System.Runtime.InteropServices") && s.take({0x10, var, 1});
        case 'q': type = {Kind::IntPair}; return int_pair_shape(module, s, var);
        case 'a': case 'f':
            type = map_delegate_type(module, false);
            return s.take({0x15, 0x12}) && s.runtime("Func`2") &&
                s.take({2, var, 0, var, static_cast<uint8_t>(tag == 'a' ? 1 : 2)});
        case 'c': case 'd': case 'x': case 'y': {
            const bool compare = sorted && (tag == 'c' || tag == 'x');
            type = {Kind::IntComparer, compare ? 0u : 1u};
            return s.take({0x15, 0x12}) && s.runtime(compare ? "IComparer`1" : "IEqualityComparer`1", map_namespace) &&
                s.take({1, var, static_cast<uint8_t>(tag == 'c' ? 0 : tag == 'y' ? 2 : 1)});
        }
        case 'e': case 'p': case 'j': case 'l':
            type = tag == 'e' ? Type{Kind::IntEnumerable} :
                Type{Kind::IntMap, tag == 'p' ? map_sequence : map_generic_sequence};
            if (!s.take({0x15, 0x12}) || !s.runtime("IEnumerable`1", map_namespace) || !s.take({1})) return false;
            return tag == 'p' ? int_pair_shape(module, s, var) : s.take({var, static_cast<uint8_t>(tag == 'l')});
        case 'm': case 'b': case 'I': case 'u': case 'w': case 't':
            type = {tag == 't' ? Kind::MapCursor : Kind::IntMap, tag == 'b' ? base + 2 :
                tag == 'I' || family == 'I' ? map_immutable_interface : base};
            if (!s.take({0x15, static_cast<uint8_t>(tag == 't' ? 0x11 : 0x12)}) || !s.type_ref(ref) ||
                persistent_named(module, ref) != type) return false;
            if (tag == 'u') return s.take({2, var, 1, var, 0});
            if (tag == 'w') return s.take({2, var, 1, var, 2});
            return s.take({2, var, 0, var, 1});
        default: return false;
        }
    };
    for (const auto& rule : rules) {
        if (rule.name != request.name || rule.group.find(family) == std::string_view::npos) continue;
        auto s = request.shape;
        Signature sig{{}, {}, !factory};
        if (factory) {
            const auto arity = static_cast<uint8_t>(rule.result == 'w' ? 3 : 2);
            if (request.method_arity != arity || !s.take({0x10, arity})) continue;
        } else if (!s.take({0x20})) continue;
        if (!s.take({static_cast<uint8_t>(rule.args.size())}) || !part(s, sig.result, rule.result)) continue;
        for (const auto c : rule.args) {
            Type type;
            if (!part(s, type, c)) break;
            sig.parameters.push_back(type);
        }
        if (sig.parameters.size() != rule.args.size() || !s.end()) continue;
        result = {std::move(sig), owner, request.token, Builtin::IntMap, static_cast<uint32_t>(rule.op)};
        return true;
    }
    return false;
}
