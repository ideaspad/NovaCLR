// Included by list_value.cpp. Check the open MemberRef (!0) separately
// from the closed owner. Factory methods and ConvertAll use !!0 instead.
bool immutable_shape(Shape& shape, Kind expected, uint8_t parameter) {
    uint32_t open = 0;
    return shape.take({0x15, 0x12}) && shape.type_ref(open) &&
           immutable_list_kind(shape.module(), open) == expected && shape.take({1, parameter, 0});
}

bool immutable_factory(const BindingRequest& request, Call& result) {
    const auto& module = request.module;
    if (!request.instantiated || request.method_arity != 1 || request.method_argument_tag != 8 ||
        !assembly_type_ref(module, request.parent >> 3, "ImmutableList", "System.Collections.Immutable",
                           immutable_assembly)) return false;
    const bool builder = request.name == "CreateBuilder";
    // Extension searches accept the concrete list as the closed
    // IImmutableList<int> operand. No arbitrary implementation is projected.
    if (request.name == "IndexOf" || request.name == "LastIndexOf") {
        for (uint8_t count = 2; count <= 4; ++count) {
            auto shape = request.shape;
            uint32_t open = 0;
            if (!shape.take({0x10, 1, count, 8, 0x15, 0x12}) || !shape.type_ref(open) ||
                !assembly_type_ref(module, open & 0xffffffu, "IImmutableList`1", "System.Collections.Immutable",
                                   immutable_assembly) || !shape.take({1, 0x1e, 0, 0x1e, 0})) continue;
            Signature sig{{Kind::I32}, {{Kind::IntImmutableList}, {Kind::I32}}, false};
            auto probe = shape;
            if (count == 3 && probe.take({0x15, 0x12}) &&
                probe.runtime("IEqualityComparer`1", "System.Collections.Generic") && probe.take({1, 0x1e, 0})) {
                shape.commit(probe);
                sig.parameters.push_back(equality_comparer);
            } else {
                for (uint8_t i = 2; i < count && shape.take({8}); ++i) sig.parameters.push_back({Kind::I32});
            }
            if (sig.parameters.size() != count || !shape.end()) continue;
            const auto op = request.name == "IndexOf" ? Op::IndexOf : Op::LastIndexOf;
            result = {std::move(sig), {Kind::IntImmutableList}, request.token, Builtin::IntList,
                      static_cast<uint32_t>(op)};
            return true;
        }
        return false;
    }
    const Type returned{builder ? Kind::IntImmutableBuilder : Kind::IntImmutableList};
    for (uint8_t count = 0; count < 2; ++count) {
        auto shape = request.shape;
        if (!shape.take({0x10, 1, count}) || !immutable_shape(shape, returned.kind, 0x1e)) continue;
        Signature sig{returned, {}, false};
        auto op = Op::Construct;
        if (!count) {
            if ((!builder && request.name != "Create") || !shape.end()) continue;
        } else if (request.name == "Create" && shape.end({0x1e, 0})) {
            op = Op::SingleItem;
            sig.parameters.push_back({Kind::I32});
        } else if (request.name == "Create" && shape.end({0x1d, 0x1e, 0})) {
            op = Op::SourceCtor;
            sig.parameters.push_back({Kind::Array});
        } else if (request.name == "Create" && shape.take({0x15, 0x11}) && shape.runtime("ReadOnlySpan`1") &&
                   shape.end({1, 0x1e, 0})) {
            op = Op::SourceCtor;
            sig.parameters.push_back({Kind::ReadOnlySpan});
        } else if (request.name == "CreateRange" || request.name == "ToImmutableList") {
            auto probe = shape;
            Type source;
            if (terminal_part(module, probe, 'S', source) && probe.end()) {
                sig.parameters.push_back(source);
                op = Op::SourceCtor;
            } else if (request.name == "ToImmutableList" &&
                       immutable_shape(shape, Kind::IntImmutableBuilder, 0x1e) && shape.end()) {
                sig.parameters.push_back({Kind::IntImmutableBuilder});
                op = Op::Snapshot;
            } else {
                continue;
            }
        } else {
            continue;
        }
        result = {std::move(sig), returned, request.token, Builtin::IntList, static_cast<uint32_t>(op)};
        return true;
    }
    return false;
}

bool immutable_member_part(Shape& shape, char tag, Type& type) {
    const auto& module = shape.module();
    if (tag == 'L' || tag == 'W') {
        type = {tag == 'L' ? Kind::IntImmutableList : Kind::IntImmutableBuilder};
        return immutable_shape(shape, type.kind, 0x13);
    }
    if (tag == 'P' || tag == 'F' || tag == 'Z') {
        const auto family = tag == 'P' ? "Predicate`1" : tag == 'F' ? "Action`1" : "Comparison`1";
        if (!shape.take({0x15, 0x12}) || !shape.runtime(family) || !shape.take({1, 0x13, 0})) return false;
        type = int_delegate_spec(module, family);
        if (type.kind == Kind::Void) type = {Kind::Null};
        return true;
    }
    return match(module, shape, tag, type);
}

bool bind_immutable_list(const BindingRequest& request, Call& result) {
    if ((request.parent & 7u) == 1) return immutable_factory(request, result);
    if ((request.parent & 7u) != 4) return false;
    const auto& t = request.module.tables;
    const auto row = request.parent >> 3;
    if (!row || row > t.count(27)) return false;
    Shape spec(request.module, t.blob(t.get(27, row, 0)));
    uint32_t open = 0;
    if (!spec.take({0x15, 0x12}) || !spec.type_ref(open) || !spec.end({1, 8})) return false;
    const auto kind = immutable_list_kind(request.module, open);
    if (!immutable_kind(kind)) return false;
    if (request.instantiated || request.method_arity) {
        auto s = request.shape;
        if (request.name != "ConvertAll" || !request.instantiated || request.method_arity != 1 ||
            request.method_argument_tag != 8 || !s.take({0x30, 1, 1}) ||
            !immutable_shape(s, Kind::IntImmutableList, 0x1e) || !s.take({0x15, 0x12}) ||
            !s.runtime("Func`2") || !s.end({2, 0x13, 0, 0x1e, 0})) return false;
        result = {{{Kind::IntImmutableList}, {function_type(request.module, false, false)}, true}, {kind},
                  request.token, Builtin::IntList, static_cast<uint32_t>(Op::ConvertAll)};
        return true;
    }

    // X is a mutation: the list returns a new list, the builder returns void.
    // Y and R are the corresponding Boolean and count forms on a builder.
    constexpr Entry common[] = {
        {"get_Count", Op::Count, 'I', ""}, {"get_Item", Op::Item, 'T', "I"},
        {"Add", Op::Add, 'X', "T"}, {"AddRange", Op::AddRange, 'X', "S"},
        {"Insert", Op::Insert, 'X', "IT"}, {"InsertRange", Op::InsertRange, 'X', "IS"},
        {"Clear", Op::Clear, 'X', ""}, {"Contains", Op::Contains, 'B', "T"},
        {"GetRange", Op::GetRange, 'L', "II"}, {"IndexOf", Op::IndexOf, 'I', "T"},
        {"IndexOf", Op::IndexOf, 'I', "TIIQ"}, {"LastIndexOf", Op::LastIndexOf, 'I', "TIIQ"},
        {"CopyTo", Op::CopyTo, 'V', "A"}, {"CopyTo", Op::CopyTo, 'V', "AI"},
        {"CopyTo", Op::CopyTo, 'V', "IAII"},
        {"Remove", Op::Remove, 'Y', "T"}, {"Remove", Op::Remove, 'Y', "TQ"},
        {"RemoveAt", Op::RemoveAt, 'X', "I"}, {"RemoveRange", Op::RemoveRange, 'X', "II"},
        {"RemoveRange", Op::RemoveSequence, 'X', "S"}, {"RemoveRange", Op::RemoveSequence, 'X', "SQ"},
        {"Replace", Op::Replace, 'X', "TT"}, {"Replace", Op::Replace, 'X', "TTQ"},
        {"Reverse", Op::Reverse, 'X', ""}, {"Reverse", Op::Reverse, 'X', "II"},
        {"Sort", Op::Sort, 'X', ""}, {"Sort", Op::Sort, 'X', "D"}, {"Sort", Op::Sort, 'X', "IID"},
        {"Sort", Op::CompareSort, 'X', "Z"}, {"BinarySearch", Op::BinarySearch, 'I', "T"},
        {"BinarySearch", Op::BinarySearch, 'I', "TD"}, {"BinarySearch", Op::BinarySearch, 'I', "IITD"},
        {"Exists", Op::Exists, 'B', "P"}, {"Find", Op::Find, 'T', "P"},
        {"FindAll", Op::FindAll, 'L', "P"}, {"FindLast", Op::FindLast, 'T', "P"},
        {"FindIndex", Op::FindIndex, 'I', "P"}, {"FindIndex", Op::FindIndex, 'I', "IP"},
        {"FindIndex", Op::FindIndex, 'I', "IIP"}, {"FindLastIndex", Op::FindLastIndex, 'I', "P"},
        {"FindLastIndex", Op::FindLastIndex, 'I', "IP"}, {"FindLastIndex", Op::FindLastIndex, 'I', "IIP"},
        {"TrueForAll", Op::TrueForAll, 'B', "P"}, {"ForEach", Op::ForEach, 'V', "F"},
        {"RemoveAll", Op::RemoveAll, 'R', "P"}
    };
    constexpr Entry immutable[] = {
        {"get_IsEmpty", Op::IsEmpty, 'B', ""}, {"ToBuilder", Op::ToBuilder, 'W', ""},
        {"SetItem", Op::SetItem, 'L', "IT"}
    };
    constexpr Entry mutable_members[] = {
        {"set_Item", Op::SetItem, 'V', "IT"}, {"ToImmutable", Op::Snapshot, 'L', ""},
        {"IndexOf", Op::IndexOf, 'I', "TI"}, {"IndexOf", Op::IndexOf, 'I', "TII"},
        {"LastIndexOf", Op::LastIndexOf, 'I', "T"}, {"LastIndexOf", Op::LastIndexOf, 'I', "TI"},
        {"LastIndexOf", Op::LastIndexOf, 'I', "TII"}
    };
    const bool builder = kind == Kind::IntImmutableBuilder;
    const auto bind = [&](const auto& candidates) {
        for (const auto& entry : candidates) {
            if (entry.name != request.name) continue;
            auto shape = request.shape;
            Signature sig{{}, {}, true};
            char tag = entry.result;
            if (tag == 'X') tag = builder ? 'V' : 'L';
            if (tag == 'Y') tag = builder ? 'B' : 'L';
            if (tag == 'R') tag = builder ? 'I' : 'L';
            if (!shape.take({0x20, static_cast<uint8_t>(entry.arguments.size())}) ||
                !immutable_member_part(shape, tag, sig.result)) continue;
            for (const auto arg : entry.arguments) {
                Type type;
                if (!immutable_member_part(shape, arg, type)) break;
                sig.parameters.push_back(type);
            }
            if (sig.parameters.size() != entry.arguments.size() || !shape.end()) continue;
            result = {std::move(sig), {kind}, request.token, Builtin::IntList, static_cast<uint32_t>(entry.op)};
            return true;
        }
        return false;
    };
    return bind(common) || (builder ? bind(mutable_members) : bind(immutable));
}
