inline bool bind_frozen(const BindingRequest& request, Call& result) {
    using Op = MapOp;
    const auto& module = request.module;
    const auto rid = request.parent >> 3;
    Type owner;
    const bool factory = (request.parent & 7) == 1;
    if (factory) {
        if (!request.instantiated || request.int_comparer || request.method_argument_tag != 8) return false;
        if (request.method_arity == 1 && assembly_type_ref(module, rid, "FrozenSet", frozen_namespace, frozen_identity))
            owner = {Kind::IntMap, map_frozen_set};
        else if ((request.method_arity == 2 || request.method_arity == 3) &&
                 assembly_type_ref(module, rid, "FrozenDictionary", frozen_namespace, frozen_identity))
            owner = {Kind::IntMap, map_frozen_dict};
        else return false;
    } else {
        if (request.instantiated || (request.parent & 7) != 4) return false;
        owner = int_map_spec(module, rid);
        if (owner.token != map_frozen_set && owner.token != map_frozen_dict) return false;
    }
    const bool set = owner.token == map_frozen_set;
    const char family = owner.kind == Kind::MapCursor ? (set ? 's' : 'd') :
        factory ? (set ? 'F' : 'T') : (set ? 'S' : 'D');
    struct Rule {
        std::string_view group;
        std::string_view name;
        Op op;
        char result;
        std::string_view args;
    };
    constexpr Rule rules[] = {
        {"F", "Create", Op::Freeze, 'f', "r"}, {"F", "Create", Op::Freeze, 'f', "cr"},
        {"F", "ToFrozenSet", Op::Freeze, 'f', "ec"}, {"T", "ToFrozenDictionary", Op::Freeze, 'f', "pc"},
        {"T", "ToFrozenDictionary", Op::FreezeSelect, 'u', "eab"},
        {"T", "ToFrozenDictionary", Op::FreezeSelect, 'v', "eaxb"},
        {"SD", "get_Empty", Op::Empty, 'f', ""}, {"SD", "get_Comparer", Op::Comparer, 'c', ""},
        {"SD", "get_Count", Op::Count, 'i', ""}, {"SD", "GetEnumerator", Op::Cursor, 't', ""},
        {"SD", "TryGetValue", Op::TryGet, 'B', "kL"},
        {"S", "Contains", Op::ContainsKey, 'B', "k"}, {"S", "CopyTo", Op::Copy, 'V', "Ai"},
        {"S", "CopyTo", Op::Copy, 'V', "w"}, {"S", "IsProperSubsetOf", Op::ProperSubset, 'B', "e"},
        {"S", "IsProperSupersetOf", Op::ProperSuperset, 'B', "e"}, {"S", "IsSubsetOf", Op::Subset, 'B', "e"},
        {"S", "IsSupersetOf", Op::Superset, 'B', "e"}, {"S", "Overlaps", Op::Overlaps, 'B', "e"},
        {"S", "SetEquals", Op::SetEqual, 'B', "e"}, {"D", "ContainsKey", Op::ContainsKey, 'B', "k"},
        {"D", "CopyTo", Op::Copy, 'V', "Pi"}, {"D", "get_Item", Op::ItemRef, 'R', "k"},
        {"sd", "MoveNext", Op::Advance, 'B', ""}, {"s", "get_Current", Op::Current, 'k', ""},
        {"d", "get_Current", Op::Current, 'q', ""}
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
        case 'L': type = {Kind::ByRef}; return s.take({0x10, var, static_cast<uint8_t>(!set)});
        case 'R':
            type = {Kind::ByRef};
            return s.take({0x1f}) && s.runtime("InAttribute", "System.Runtime.InteropServices") && s.take({0x10, var, 1});
        case 'q': type = {Kind::IntPair}; return int_pair_shape(module, s, var);
        case 'P': type = {Kind::IntPairArray}; return s.take({0x1d}) && int_pair_shape(module, s, var);
        case 'A': type = {Kind::Array}; return s.take({0x1d, var, 0});
        case 'a': case 'x':
            type = map_delegate_type(module, false);
            return s.take({0x15, 0x12}) && s.runtime("Func`2") &&
                s.take({2, var, 0, var, static_cast<uint8_t>(tag == 'a' ? 1 : 2)});
        case 'r': case 'w':
            type = {tag == 'r' ? Kind::ReadOnlySpan : Kind::Span};
            return s.take({0x15, 0x11}) && s.runtime(tag == 'r' ? "ReadOnlySpan`1" : "Span`1") && s.take({1, var, 0});
        case 'c': case 'b':
            type = {Kind::IntComparer, 1};
            return s.take({0x15, 0x12}) && s.runtime("IEqualityComparer`1", map_namespace) &&
                s.take({1, var, static_cast<uint8_t>(tag == 'b')});
        case 'e': case 'p':
            type = tag == 'e' ? Type{Kind::IntEnumerable} : Type{Kind::IntMap, map_sequence};
            if (!s.take({0x15, 0x12}) || !s.runtime("IEnumerable`1", map_namespace) || !s.take({1})) return false;
            return tag == 'e' ? s.take({var, 0}) : int_pair_shape(module, s, var);
        case 'f': case 'u': case 'v': case 't':
            type = {tag == 't' ? Kind::MapCursor : Kind::IntMap, owner.token};
            if (!s.take({0x15, static_cast<uint8_t>(tag == 't' ? 0x11 : 0x12)}) || !s.type_ref(ref) ||
                frozen_named(module, ref) != type) return false;
            if (set) return s.take({1, var, 0});
            if (tag == 'u') return s.take({2, var, 1, var, 0});
            if (tag == 'v') return s.take({2, var, 1, var, 2});
            return s.take({2, var, 0, var, 1});
        default: return false;
        }
    };
    for (const auto& rule : rules) {
        if (rule.name != request.name || rule.group.find(family) == std::string_view::npos) continue;
        auto s = request.shape;
        Signature sig{{}, {}, !factory && rule.op != Op::Empty};
        if (factory) {
            const auto arity = static_cast<uint8_t>(set ? 1 : rule.result == 'v' ? 3 : 2);
            if (request.method_arity != arity || !s.take({0x10, arity})) continue;
        } else if (!s.take({static_cast<uint8_t>(sig.instance ? 0x20 : 0)})) continue;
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
