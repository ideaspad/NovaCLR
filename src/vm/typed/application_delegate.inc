// Included in delegate_bind.cpp. Application declarations must come from
// this caller's explicit dependency closure, including during DynamicInvoke.
bool application_delegate(const Module& caller, uint32_t owner, metadata::FileRange arguments,
                          Signature& result, DelegateFamily* family, uint32_t member, ManagedCalls* images) {
    const Module* source = nullptr;
    uint32_t definition = 0;
    if (images) {
        source = images->instance_class(caller, owner, definition);
    } else if (const auto* ref = ImportedClosure::delegate(caller, owner)) {
        source = ref->module;
        definition = ref->definition;
    }
    if (!source || definition >> 24 != 2 || !arguments.size || arguments.size > 16 ||
        arguments.offset > caller.image.bytes.size() ||
        arguments.size > caller.image.bytes.size() - arguments.offset) return false;

    const auto& cls = source->classes.at(definition);
    if (!cls.delegate || !cls.generic || !cls.sealed || cls.abstract || cls.is_interface || cls.enclosing ||
        cls.initializer || !cls.interfaces.empty() || (cls.attributes & 7u) != 1 ||
        cls.base >> 24 != 1 || !runtime_type(*source, cls.base & 0xffffffu, "MulticastDelegate")) return false;
    const auto& tables = source->tables;
    const auto row = definition & 0xffffffu;
    const auto end_row = [&](uint32_t table, uint32_t column) {
        return row < tables.count(2) ? tables.get(2, row + 1, column) : tables.count(table) + 1;
    };
    const auto first = tables.get(2, row, 5);
    const auto end = end_row(6, 5);
    if (tables.get(2, row, 4) != end_row(4, 4) || !first || end > tables.count(6) + 1 ||
        end <= first || end - first > 4) return false;
    const Method* ctor = nullptr;
    const Method* invoke = nullptr;
    bool begin = false, finish = false;
    for (auto rid = first; rid < end; ++rid) {
        const auto& method = source->image.methods.at(rid - 1);
        if (method.token != (0x06000000u | rid) || source->owners.at(method.token) != definition ||
            method.impl_flags != 3 || method.rva || method.calling_convention != 0x20) return false;
        if (method.name == ".ctor") {
            Shape shape(*source, {method.signature_offset, method.signature_size});
            if (ctor || method.flags != 0x1886 || !shape.end({0x20, 2, 1, 0x1c, 0x18})) return false;
            ctor = &method;
        } else if (method.flags != 0x1c6) return false;
        else if (method.name == "Invoke") {
            if (invoke || method.parameter_count > 32) return false;
            invoke = &method;
        } else if (method.name == "BeginInvoke" && !begin) begin = true;
        else if (method.name == "EndInvoke" && !finish) finish = true;
        else return false;
    }
    if (!ctor || !invoke || begin != finish) return false;

    // Only literal slots can cross modules here. Named TypeRefs, modifiers,
    // pointers and open arguments need a separately resolved identity.
    using E = metadata::ElementType;
    std::vector<metadata::TypeNode> types(arguments.size);
    for (size_t i = 0; i < types.size(); ++i) {
        auto& node = types[i];
        node.file_offset = arguments.offset + i;
        node.kind = static_cast<E>(caller.image.bytes[node.file_offset]);
        if (node.kind != E::I4 && node.kind != E::String && node.kind != E::Object &&
            node.kind != E::Boolean) return false;
    }
    metadata::validate_generic_constraints(source->pe, tables, definition, types);
    const auto tree = metadata::read_method_signature(source->pe, tables, invoke->token);
    const auto& slots = tree.signature.children;
    if (tree.generic_arity || slots.size() != invoke->parameter_count + 1u) return false;
    bool predicate = false;
    Signature closed{{}, {}, true};
    for (size_t i = 0; i < slots.size(); ++i) {
        const auto& slot = slots[i];
        auto kind = slot.kind;
        if (kind == E::Var) {
            if (slot.variable >= types.size()) return false;
            kind = types[slot.variable].kind;
        }
        Type type;
        if (kind == E::I4) type = {Kind::I32};
        else if (kind == E::String) type = {Kind::String};
        else if (kind == E::Object) type = {Kind::Object};
        else if (!i && kind == E::Void) type = {Kind::Void};
        else if (!i && kind == E::Boolean) {
            type = {Kind::I32};
            predicate = true;
        } else return false;
        if (i) closed.parameters.push_back(type);
        else closed.result = type;
    }

    // Match the original MemberRef before erasing !n. Swapping !0 and !1
    // is observable even for a call whose arguments happen to be identical.
    if (member) {
        const auto rid = member & 0xffffffu;
        if (member >> 24 != 10 || !rid || rid > caller.tables.count(10)) return false;
        const auto parent = caller.tables.get(10, rid, 0);
        if ((parent & 7u) != 4 || !(parent >> 3) || parent >> 3 > caller.tables.count(27)) return false;
        const auto spec = caller.tables.blob(caller.tables.get(27, parent >> 3, 0));
        if (spec.offset + spec.size != arguments.offset + arguments.size) return false;
        const auto name = caller.tables.string(caller.tables.get(10, rid, 1));
        const auto* method = name == "Invoke" ? invoke : name == ".ctor" ? ctor : nullptr;
        if (!method) return false;
        const auto sig = caller.tables.blob(caller.tables.get(10, rid, 2));
        if (sig.size != method->signature_size ||
            std::memcmp(caller.image.bytes.data() + sig.offset,
                        source->image.bytes.data() + method->signature_offset, sig.size)) return false;
    }
    if (family) *family = predicate ? DelegateFamily::ApplicationPredicate : DelegateFamily::Application;
    result = std::move(closed);
    return true;
}
