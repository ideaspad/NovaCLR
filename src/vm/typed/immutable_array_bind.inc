namespace {

// The owner determines whether an element is the type parameter (!0) or
// the method parameter (!!0). Keep the distinction for the open MemberRef.
struct ImmutableArrayMember {
    std::string_view name;
    IAOp op;
    char result;
    std::string_view arguments;
};

bool array_member_type(const Module& module, Shape& shape, char tag, uint8_t variable, Type& type) {
    constexpr auto ns = "System.Collections.Generic";
    type = {Kind::I32};
    switch (tag) {
    case 'T': return shape.take({variable, 0});
    case 'G':
        type = {Kind::RangeValue};
        return shape.take({0x11}) && shape.runtime("Range");
    case 'H':
        type = {Kind::ReadOnlyMemory};
        return shape.take({0x15, 0x11}) && shape.runtime("ReadOnlyMemory`1") && shape.take({1, variable, 0});
    case 'F':
        type = {Kind::ByRef};
        return shape.take({0x1f}) && shape.runtime("InAttribute", "System.Runtime.InteropServices") &&
            shape.take({0x10, variable, 0});
    case 'A':
        type = {Kind::Array};
        return shape.take({0x1d, variable, 0});
    case 'R': case 'S':
        type = {tag == 'R' ? Kind::ReadOnlySpan : Kind::Span};
        return shape.take({0x15, 0x11}) && shape.runtime(tag == 'R' ? "ReadOnlySpan`1" : "Span`1") &&
               shape.take({1, variable, 0});
    case 'M': case 'W': case 'E': {
        type = {tag == 'M' ? Kind::IntImmutableArray : tag == 'W' ? Kind::IntArrayBuilder : Kind::IntArrayIterator};
        uint32_t open = 0;
        return shape.take({0x15, static_cast<uint8_t>(tag == 'W' ? 0x12 : 0x11)}) &&
               shape.type_ref(open) && immutable_array_kind(module, open) == type.kind &&
               shape.take({1, variable, 0});
    }
    case 'D': case 'Q': case 'L': {
        type = tag == 'Q' ? equality_comparer : tag == 'D' ? Type{Kind::IntComparer} : Type{Kind::IntEnumerable};
        const auto family = tag == 'Q' ? "IEqualityComparer`1" : tag == 'D' ? "IComparer`1" : "IEnumerable`1";
        return shape.take({0x15, 0x12}) && shape.runtime(family, ns) && shape.take({1, variable, 0});
    }
    case 'P': case 'C': {
        const auto family = tag == 'P' ? "Predicate`1" : "Comparison`1";
        type = int_delegate_spec(module, family);
        if (type.kind == Kind::Void) type = {Kind::Null};
        return shape.take({0x15, 0x12}) && shape.runtime(family) && shape.take({1, variable, 0});
    }
    default: return match(module, shape, tag, type);
    }
}

bool bind_array_projection(const BindingRequest& request, Call& result) {
    const auto arity = request.method_arity;
    if (request.name != "CreateRange" || request.int_comparer || (arity != 2 && arity != 3)) return false;
    const bool binary = arity == 3;
    const auto& module = request.module;
    for (const bool ranged : {false, true}) {
        const auto count = static_cast<uint8_t>(arity + (ranged ? 2 : 0));
        auto shape = request.shape;
        uint32_t open = 0;
        Type source;
        if (!shape.take({0x10, static_cast<uint8_t>(arity), count, 0x15, 0x11}) || !shape.type_ref(open) ||
            immutable_array_kind(module, open) != Kind::IntImmutableArray ||
            !shape.take({1, 0x1e, static_cast<uint8_t>(arity - 1)}) ||
            !array_member_type(module, shape, 'M', 0x1e, source)) continue;
        if (ranged && !shape.take({8, 8})) continue;
        if (!shape.take({0x15, 0x12}) || !shape.runtime(binary ? "Func`3" : "Func`2")) continue;
        if (binary ? !shape.end({3, 0x1e, 0, 0x1e, 1, 0x1e, 2, 0x1e, 1}) :
                     !shape.end({2, 0x1e, 0, 0x1e, 1})) continue;
        Signature sig{source, {source}, false};
        if (ranged) sig.parameters.insert(sig.parameters.end(), 2, Type{Kind::I32});
        sig.parameters.push_back(function_type(module, binary, false));
        if (binary) sig.parameters.push_back({Kind::I32});
        result = {std::move(sig), {}, request.token, Builtin::IntImmutableArray, static_cast<uint32_t>(IAOp::Project)};
        return true;
    }
    return false;
}

bool bind_immutable_array(const BindingRequest& request, Call& result) {
    const auto& module = request.module;
    const auto rid = request.parent >> 3;
    const bool factory = (request.parent & 7u) == 1;
    const bool marshal = factory && assembly_type_ref(module, rid, "ImmutableCollectionsMarshal",
        "System.Runtime.InteropServices", ia_assembly);
    Kind kind = Kind::Void;
    if (factory) {
        if (!request.instantiated || (!marshal && !assembly_type_ref(module, rid, "ImmutableArray",
                "System.Collections.Immutable", ia_assembly))) return false;
        if (marshal && request.method_arity != 1) return false;
        if (request.method_arity > 1) return bind_array_projection(request, result);
        if (request.method_arity != 1 || request.method_argument_tag != 8) return false;
    } else {
        const auto& t = module.tables;
        if ((request.parent & 7u) != 4 || !rid || rid > t.count(27)) return false;
        Shape owner_shape(module, t.blob(t.get(27, rid, 0)));
        uint32_t token = 0;
        auto tag = owner_shape;
        const bool value = tag.take({0x15, 0x11});
        if (!value && !tag.take({0x15, 0x12})) return false;
        if (!tag.type_ref(token) || !tag.end({1, 8})) return false;
        kind = immutable_array_kind(module, token);
        if (kind == Kind::Void || value == (kind == Kind::IntArrayBuilder)) return false;
        if (request.instantiated && (request.method_arity != 1 || request.method_argument_tag != 8 ||
                                     request.name != "AddRange")) return false;
        if (!request.instantiated && request.method_arity) return false;
    }

    using A = IAOp;
    constexpr ImmutableArrayMember aliases[] = {
        {"AsArray", A::GetArray, 'A', "M"}, {"AsImmutableArray", A::WrapArray, 'M', "A"}
    };
    constexpr ImmutableArrayMember factories[] = {
        {"Create", A::Create, 'M', ""}, {"Create", A::Create, 'M', "T"},
        {"Create", A::Create, 'M', "TT"}, {"Create", A::Create, 'M', "TTT"},
        {"Create", A::Create, 'M', "TTTT"}, {"Create", A::CreateSource, 'M', "A"},
        {"Create", A::CreateSource, 'M', "R"}, {"Create", A::CreateSource, 'M', "S"},
        {"Create", A::CreateSource, 'M', "AII"}, {"Create", A::CreateSource, 'M', "MII"},
        {"CreateBuilder", A::CreateBuilder, 'W', ""}, {"CreateBuilder", A::CreateBuilder, 'W', "I"},
        {"CreateRange", A::CreateSource, 'M', "L"},
        {"ToImmutableArray", A::CreateSource, 'M', "L"}, {"ToImmutableArray", A::CreateSource, 'M', "W"},
        {"ToImmutableArray", A::CreateSource, 'M', "S"}, {"ToImmutableArray", A::CreateSource, 'M', "R"},
        {"BinarySearch", A::Search, 'I', "MT"}, {"BinarySearch", A::Search, 'I', "MTD"},
        {"BinarySearch", A::Search, 'I', "MIIT"}, {"BinarySearch", A::Search, 'I', "MIITD"}
    };
    constexpr ImmutableArrayMember array[] = {
        {"AsSpan", A::AsSpan, 'R', ""}, {"AsSpan", A::AsSpan, 'R', "II"},
        {"AsSpan", A::AsSpan, 'R', "G"}, {"AsMemory", A::AsMemory, 'H', ""},
        {"ItemRef", A::ItemRef, 'F', "I"},
        {"get_Length", A::Count, 'I', ""}, {"get_IsDefault", A::IsDefault, 'B', ""},
        {"get_IsDefaultOrEmpty", A::DefaultOrEmpty, 'B', ""}, {"get_IsEmpty", A::IsEmpty, 'B', ""},
        {"op_Equality", A::Equal, 'B', "MM"}, {"op_Inequality", A::NotEqual, 'B', "MM"},
        {"Equals", A::Equal, 'B', "M"}, {"GetEnumerator", A::GetEnumerator, 'E', ""},
        {"Slice", A::Slice, 'M', "II"}, {"ToBuilder", A::ToBuilder, 'W', ""},
        {"Contains", A::Contains, 'B', "TQ"}, {"SetItem", A::SetItem, 'M', "IT"},
        {"InsertRange", A::InsertRange, 'M', "IA"}, {"InsertRange", A::InsertRange, 'M', "IR"},
        {"RemoveRange", A::RemoveSequence, 'M', "M"}, {"RemoveRange", A::RemoveSequence, 'M', "MQ"},
        {"RemoveRange", A::RemoveSequence, 'M', "AQ"}, {"RemoveRange", A::RemoveSequence, 'M', "RQ"}
    };
    constexpr ImmutableArrayMember builder[] = {
        {"get_Count", A::Count, 'I', ""}, {"set_Count", A::Resize, 'V', "I"},
        {"get_Capacity", A::Capacity, 'I', ""}, {"set_Capacity", A::Reserve, 'V', "I"},
        {"set_Item", A::SetItem, 'V', "IT"}, {"AddRange", A::AddRange, 'V', "W"},
        {"ToImmutable", A::Snapshot, 'M', ""}, {"MoveToImmutable", A::Move, 'M', ""},
        {"DrainToImmutable", A::Drain, 'M', ""}, {"ToArray", A::ToArray, 'A', ""},
        {"Reverse", A::Reverse, 'V', ""}
    };
    constexpr ImmutableArrayMember iterator[] = {
        {"MoveNext", A::MoveNext, 'B', ""}, {"get_Current", A::Current, 'T', ""}
    };
    // X is a persistent update or a void builder method. Y returns Boolean on a builder.
    constexpr ImmutableArrayMember common[] = {
        {"get_Item", A::Item, 'T', "I"}, {"Add", A::Add, 'X', "T"}, {"Insert", A::Insert, 'X', "IT"},
        {"Clear", A::Clear, 'X', ""}, {"Contains", A::Contains, 'B', "T"},
        {"AddRange", A::AddRange, 'X', "A"}, {"AddRange", A::AddRange, 'X', "AI"},
        {"AddRange", A::AddRange, 'X', "M"}, {"AddRange", A::AddRange, 'X', "MI"},
        {"AddRange", A::AddRange, 'X', "L"}, {"AddRange", A::AddRange, 'X', "R"},
        {"InsertRange", A::InsertRange, 'X', "IM"}, {"InsertRange", A::InsertRange, 'X', "IL"},
        {"IndexOf", A::IndexOf, 'I', "T"}, {"IndexOf", A::IndexOf, 'I', "TI"},
        {"IndexOf", A::IndexOf, 'I', "TII"}, {"IndexOf", A::IndexOf, 'I', "TIQ"},
        {"IndexOf", A::IndexOf, 'I', "TIIQ"}, {"LastIndexOf", A::LastIndexOf, 'I', "T"},
        {"LastIndexOf", A::LastIndexOf, 'I', "TI"}, {"LastIndexOf", A::LastIndexOf, 'I', "TII"},
        {"LastIndexOf", A::LastIndexOf, 'I', "TIIQ"}, {"Remove", A::Remove, 'Y', "T"},
        {"Remove", A::Remove, 'Y', "TQ"}, {"RemoveAt", A::RemoveAt, 'X', "I"},
        {"RemoveAll", A::RemoveAll, 'X', "P"}, {"RemoveRange", A::RemoveRange, 'X', "II"},
        {"RemoveRange", A::RemoveSequence, 'X', "L"}, {"RemoveRange", A::RemoveSequence, 'X', "LQ"},
        {"Replace", A::Replace, 'X', "TT"}, {"Replace", A::Replace, 'X', "TTQ"},
        {"CopyTo", A::CopyTo, 'V', "A"}, {"CopyTo", A::CopyTo, 'V', "AI"},
        {"CopyTo", A::CopyTo, 'V', "IAII"}, {"CopyTo", A::CopyTo, 'V', "S"},
        {"Sort", A::Sort, 'X', ""}, {"Sort", A::Sort, 'X', "D"}, {"Sort", A::Sort, 'X', "IID"},
        {"Sort", A::CompareSort, 'X', "C"}
    };
    const bool mutating = kind == Kind::IntArrayBuilder;
    const auto bind = [&](const auto& candidates) {
        for (const auto& entry : candidates) {
            if (request.name != entry.name) continue;
            const bool instance = !factory && entry.name.substr(0, 3) != "op_";
            const bool generic = request.instantiated;
            if (generic && instance && (entry.arguments.size() != 1 || entry.arguments == "L" ||
                (!mutating && entry.arguments == "R"))) continue;
            auto shape = request.shape;
            Signature sig{{}, {}, instance};
            const auto flags = static_cast<uint8_t>((instance ? 0x20 : 0) | (generic ? 0x10 : 0));
            if (!shape.take({flags}) || (generic && !shape.take({1})) ||
                !shape.take({static_cast<uint8_t>(entry.arguments.size())})) continue;
            auto output = entry.result;
            if (output == 'X') output = mutating ? 'V' : 'M';
            if (output == 'Y') output = mutating ? 'B' : 'M';
            if (!array_member_type(module, shape, output, factory ? 0x1e : 0x13, sig.result)) continue;
            for (auto arg : entry.arguments) {
                Type type;
                if (!array_member_type(module, shape, arg, generic ? 0x1e : 0x13, type)) break;
                sig.parameters.push_back(type);
            }
            if (sig.parameters.size() != entry.arguments.size() || !shape.end()) continue;
            result = {std::move(sig), {kind}, request.token, Builtin::IntImmutableArray,
                      static_cast<uint32_t>(entry.op)};
            return true;
        }
        return false;
    };
    if (marshal) return bind(aliases);
    if (factory) return bind(factories);
    if (kind == Kind::IntArrayIterator) return bind(iterator);
    return bind(common) || (mutating ? bind(builder) : bind(array));
}

}  // namespace
