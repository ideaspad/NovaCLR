inline constexpr auto thread_assembly =
    "System.Threading.Thread, Version=10.0.0.0, Culture=neutral, PublicKeyToken=b03f5f7f11d50a3a, Flags=0";

inline bool data_slot_type(const Module& module, uint32_t rid) {
    return assembly_type_ref(module, rid, "LocalDataStoreSlot", "System", thread_assembly);
}

inline bool thread_binding(const BindingRequest& request, Call& result) {
    const auto name = request.name;
    if (name != "AllocateDataSlot" && name != "AllocateNamedDataSlot" && name != "FreeNamedDataSlot" &&
        name != "GetNamedDataSlot" && name != "GetData" && name != "SetData") return false;
    if (!assembly_type_ref(request.module, request.parent >> 3, "Thread", "System.Threading", thread_assembly))
        return false;
    auto shape = request.shape;
    constexpr Type local{Kind::SyncPrimitive, ThreadData}, text{Kind::String}, object{Kind::Object};
    const auto match = [&](Op operation, Type output, std::initializer_list<Type> args) {
        result = {{output, args, false}, {}, request.token, Builtin::SyncPrimitive, static_cast<uint32_t>(operation)};
        return true;
    };
    const auto slot_type = [&] {
        uint32_t token = 0;
        return shape.take({0x12}) && shape.type_ref(token) && data_slot_type(request.module, token & 0xffffffu);
    };
    if (name == "AllocateDataSlot")
        return shape.take({0, 0}) && slot_type() && shape.end() && match(Op::AllocateSlot, local, {});
    if (name == "AllocateNamedDataSlot" || name == "GetNamedDataSlot")
        return shape.take({0, 1}) && slot_type() && shape.end({14}) &&
               match(name == "GetNamedDataSlot" ? Op::FindSlot : Op::NameSlot, local, {text});
    if (name == "FreeNamedDataSlot")
        return shape.end({0, 1, 1, 14}) && match(Op::FreeSlot, {}, {text});
    if (name == "GetData")
        return shape.take({0, 1, 0x1c}) && slot_type() && shape.end() && match(Op::ReadSlot, object, {local});
    return shape.take({0, 2, 1}) && slot_type() && shape.end({0x1c}) && match(Op::StoreSlot, {}, {local, object});
}
