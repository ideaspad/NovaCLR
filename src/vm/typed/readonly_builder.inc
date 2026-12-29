// Shared operations must have exactly the same signature as their List<T>
// counterpart. Reject List-only overloads even if their arguments project to I4.
static bool bind_readonly_builder(const BindingRequest& request, Call& result) {
    if (request.instantiated || (request.parent & 7u) != 4) return false;
    const auto rid = request.parent >> 3;
    const auto& tables = request.module.tables;
    if (!rid || rid > tables.count(27)) return false;
    Shape owner(request.module, tables.blob(tables.get(27, rid, 0)));
    uint32_t token;
    if (!owner.take({0x15, 0x12}) || !owner.type_ref(token) ||
        !readonly_builder_ref(request.module, token) || !owner.end({1, 8})) return false;

    const auto bind = [&](Op op, Signature signature) {
        result = {std::move(signature), {Kind::ReadOnlyBuilder}, request.token,
                  Builtin::IntList, static_cast<uint32_t>(op)};
        return true;
    };
    auto shape = request.shape;
    if (request.name == "ToReadOnlyCollection" && shape.take({0x20, 0, 0x15, 0x12}) &&
        shape.runtime("ReadOnlyCollection`1", "System.Collections.ObjectModel") && shape.end({1, 0x13, 0}))
        return bind(Op::FreezeBuilder, {{Kind::ReadOnlyArray}, {}, true});
    if (request.name == "GetEnumerator" && shape.take({0x20, 0, 0x15, 0x12}) &&
        shape.runtime("IEnumerator`1", "System.Collections.Generic") && shape.end({1, 0x13, 0}))
        return bind(Op::GetEnumerator, {{Kind::IntMap, map_element_iterator}, {}, true});

    for (const auto& entry : entries) {
        if (entry.name != request.name) continue;
        switch (entry.op) {
        case Op::Construct: case Op::CapacityCtor: case Op::SourceCtor:
        case Op::Count: case Op::Capacity: case Op::SetCapacity:
        case Op::Item: case Op::SetItem: case Op::Contains:
        case Op::Add: case Op::Insert: case Op::Remove: case Op::RemoveAt:
        case Op::Clear: case Op::Reverse: case Op::ToArray:
            break;
        case Op::IndexOf:
            if (entry.arguments != "T") continue;
            break;
        case Op::CopyTo:
            if (entry.arguments != "AI") continue;
            break;
        default: continue;
        }
        auto sig = request.shape;
        Signature call{{}, {}, true};
        if (!sig.take({0x20, static_cast<uint8_t>(entry.arguments.size())}) ||
            !match(request.module, sig, entry.result, call.result)) continue;
        for (const auto arg : entry.arguments) {
            Type type;
            if (!match(request.module, sig, arg, type)) break;
            call.parameters.push_back(type);
        }
        if (call.parameters.size() == entry.arguments.size() && sig.end()) return bind(entry.op, std::move(call));
    }
    return false;
}
