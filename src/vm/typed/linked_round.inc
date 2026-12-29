// CoreLib floating-point graphs. The public value, digits and mode slots are
// distinct CLI declarations. The mode and the closed helper share one TypeDef.
namespace rounding {

bool midpoint(const Module& module, uint32_t token) {
    const auto& tables = module.tables;
    const auto rid = token & 0xffffffu;
    return enum_tag(module, token) == 8 && tables.string(tables.get(2, rid, 1)) == "MidpointRounding" &&
           tables.string(tables.get(2, rid, 2)) == "System";
}

bool enum_helper(const Method& method) {
    return method.type == "System.ThrowHelper" && method.name == "ThrowArgumentException_InvalidEnumValue";
}

bool known_constant(const Module& module, const Method& method, uint8_t tag, LinkedSignature& result) {
    if ((tag != 8 && tag != 12 && tag != 13) || method.flags != 0x93 || method.impl_flags ||
        method.calling_convention != 0x10 || !method.il_size || method.has_sections || method.local_count ||
        method.parameter_count != 1 || !linked_core_module(module) ||
        signature(module.image, method) != Bytes{0x10, 1, 1, 2, 0x1e, 0}) return false;
    metadata::TypeNode word{};
    word.kind = static_cast<metadata::ElementType>(tag);
    metadata::validate_generic_method_constraints(module.pe, module.tables, method.token, {}, {word});
    return linked_signature(signature(module.image, method), tag, true, result);
}

bool project(const Module& module, const Method& method, LinkedSignature& slots) {
    const auto& name = method.name;
    const auto& type = method.type;
    if (!method.il_size || method.has_sections) return false;
    if (enum_helper(method)) {
        const auto& owner = module.classes.at(module.owners.at(method.token));
        if (owner.generic || owner.enclosing || owner.attributes != 0x100180u) return false;
        if (method.flags != 0x93 || method.impl_flags || method.calling_convention != 0x10 ||
            method.local_count || method.parameter_count != 2 ||
            signature(module.image, method) != Bytes{0x10, 1, 2, 1, 0x1e, 0, 14}) return false;
        // The named slot is retained in enum_slots, including for ldtoken !!0.
        slots = {{{Kind::Void}, {{Kind::I32}, {Kind::String}}, false}, 1, {8, 14}};
        return true;
    }
    if (type == "System.Type" && name == "GetTypeFromHandle") {
        const auto shape = metadata::read_method_signature(module.pe, module.tables, method.token);
        const auto& nodes = shape.signature.children;
        if (method.flags != 0x96 || method.impl_flags || method.calling_convention ||
            method.local_count || method.parameter_count != 1 || shape.generic_arity || nodes.size() != 2 ||
            nodes[0].kind != metadata::ElementType::Class || nodes[1].kind != metadata::ElementType::ValueType ||
            nodes[0].type_token != module.owners.at(method.token) ||
            !core_slot(module, nodes[0], "Type", 0x100081) ||
            !core_slot(module, nodes[1], "RuntimeTypeHandle", 0x100109)) return false;
        slots = {{{Kind::RuntimeType}, {{Kind::TypeHandle}}, false}, 0x12, {0x11}};
        return true;
    }
    if ((name != "Round" && name != "Truncate") || method.flags != 0x96 || method.calling_convention)
        return false;
    const bool single = type == "System.MathF" || type == "System.Single";
    const bool math = type == "System.MathF" || type == "System.Math";
    if (!math && type != "System.Single" && type != "System.Double") return false;
    const auto& owner = module.classes.at(module.owners.at(method.token));
    if (owner.generic || owner.enclosing || owner.attributes != (math ? 0x100181u : 0x102109u)) return false;
    const uint8_t tag = single ? 12 : 13;
    const auto sig = signature(module.image, method);
    if (name == "Truncate") {
        return !method.impl_flags && !method.local_count && method.parameter_count == 1 &&
               sig == Bytes{0, 1, tag, tag} && linked_signature(sig, 0, false, slots);
    }
    const auto token = linked_round_parameter(type, name, sig);
    if (!token || method.impl_flags != (math ? 0x100 : 0) || method.parameter_count != sig[1] ||
        method.local_count != (math && sig[1] == 3 ? 2u : 0u) || !midpoint(module, token)) return false;
    const Type number{single ? Kind::F32 : Kind::F64};
    slots = {{number, {number, {Kind::I32}}, false}, tag, {tag, 0x11}};
    if (sig[1] == 3) {
        slots.signature.parameters.push_back({Kind::I32});
        slots.parameters.insert(slots.parameters.begin() + 1, 8);
    }
    return true;
}

LinkedEnum closed_enum(const LinkedFunction& caller, const Method& method, const Bytes& args) {
    if (!caller.round_mode() || !enum_helper(method) || !valid_linked_internal(caller) ||
        args.size() < 4 || args[0] != 0x0a || args[1] != 1 || args[2] != 0x11) return {};
    const auto& module = *caller.module;
    size_t pos = 3;
    const auto coded = metadata::accessor::compressed(metadata::ByteReader(args), pos);
    const auto& parent = *caller.function.method;
    const auto token = linked_round_parameter(parent.type, parent.name, signature(module.image, parent));
    if (!token || pos != args.size() || coded != ((token & 0xffffffu) << 2)) return {};
    metadata::TypeNode actual{};
    actual.kind = metadata::ElementType::ValueType;
    actual.type_token = token;
    metadata::validate_generic_method_constraints(module.pe, module.tables, method.token, {}, {actual});
    return {&module.image, token};
}

bool value_edge(const LinkedFunction& body, const Instruction& ins, LinkedEdge& edge) {
    const auto& module = *body.module;
    if (body.enum_error() && ins.op == 0xd0 && ins.operand >> 24 == 27 &&
        blob(module, 27, ins.operand & 0xffffffu, 0) == Bytes{0x1e, 0} && valid_linked_internal(body)) {
        edge.kind = LinkedKind::TypeToken;
        edge.signature.result = {Kind::TypeHandle};
        return true;
    }
    if (!body.type_from_handle() || ins.op != 0x7b || ins.operand >> 24 != 4 ||
        !valid_linked_internal(body)) return false;
    const auto& t = module.tables;
    const auto row = ins.operand & 0xffffffu;
    const auto owner = module.owners.find(ins.operand);
    const auto sig = metadata::read_method_signature(module.pe, t, body.function.method->token);
    if (!row || row > t.count(4) || owner == module.owners.end() ||
        owner->second != sig.signature.children.at(1).type_token ||
        t.string(t.get(4, row, 1)) != "m_type" || t.get(4, row, 0) != 3u) return false;
    const auto data = blob(module, 4, row, 2);
    if (data.size() < 3 || data[0] != 6 || data[1] != 0x12) return false;
    size_t pos = 2;
    const auto coded = metadata::accessor::compressed(metadata::ByteReader(data), pos);
    const auto rid = coded >> 2;
    if (pos != data.size() || coded & 3u || !rid || rid > t.count(2) ||
        t.string(t.get(2, rid, 1)) != "RuntimeType" || t.string(t.get(2, rid, 2)) != "System") return false;
    const auto& runtime = module.classes.at(0x02000000u | rid);
    if (runtime.attributes != 0x100100u || runtime.enclosing || runtime.generic) return false;
    edge.kind = LinkedKind::HandleType;
    edge.signature = {{Kind::RuntimeType}, {{Kind::ReadOnlyObjectAddress}}, false};
    return true;
}

bool service(const LinkedFunction& body, const Method& method, uint32_t op, LinkedEdge& edge) {
    const auto& module = *body.module;
    if (method.il_size || method.has_sections || method.local_count || !linked_core_module(module))
        return false;
    const auto& owner = module.classes.at(module.owners.at(method.token));
    if (owner.generic || owner.enclosing) return false;
    if (op == 0x6f && body.enum_error() && method.type == "System.Reflection.MemberInfo" &&
        method.name == "get_Name" && owner.attributes == 0x100081u &&
        method.flags == 0x0dc6 && !method.impl_flags && method.calling_convention == 0x20 &&
        !method.parameter_count &&
        signature(module.image, method) == Bytes{0x20, 0, 14} && valid_linked_internal(body)) {
        edge.kind = LinkedKind::TypeName;
        edge.signature = {{Kind::String}, {{Kind::RuntimeType}}, false};
    } else {
        if (op != 0x28 || method.impl_flags != 0x1000 || method.calling_convention ||
            owner.attributes != 0x100181u ||
            method.type != body.function.method->type ||
            (method.type != "System.Math" && method.type != "System.MathF") ||
            !valid_linked_internal(body)) return false;
        const uint8_t tag = method.type == "System.MathF" ? 12 : 13;
        const Type number{tag == 12 ? Kind::F32 : Kind::F64};
        const auto sig = signature(module.image, method);
        if (method.name == "ModF" && body.truncation() && method.flags == 0x91 && method.parameter_count == 2 &&
            sig == Bytes{0, 2, tag, tag, 0x0f, tag}) {
            edge.kind = LinkedKind::ModF;
            edge.signature = {number, {number, {Kind::NativeAddress, tag}}, false};
        } else if (body.sincos_pair() && method.flags == 0x91 && method.parameter_count == 3 &&
                   method.name == "SinCos" && sig == Bytes{0, 3, 1, tag, 0x0f, tag, 0x0f, tag}) {
            const Type address{Kind::NativeAddress, tag};
            edge.kind = LinkedKind::Trigonometric;
            edge.signature = {{}, {number, address, address}, false};
        } else if (body.sincos_pair() && method.flags == 0x96 && method.parameter_count == 1 &&
                   (method.name == "Sin" || method.name == "Cos") && sig == Bytes{0, 1, tag, tag}) {
            edge.kind = LinkedKind::Trigonometric;
            edge.signature = {number, {number}, false};
        } else if (body.round_mode() && method.flags == 0x96 && method.parameter_count == 1 &&
                   (method.name == "Ceiling" || method.name == "Floor") && sig == Bytes{0, 1, tag, tag}) {
            edge.kind = method.name == "Ceiling" ? LinkedKind::Ceiling : LinkedKind::Floor;
            edge.signature = {number, {number}, false};
        } else return false;
    }
    edge.service = &method;
    return true;
}

}  // namespace rounding
