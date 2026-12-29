// Included in linked_time. Only dependencies of a checked managed graph
// may use these Int128 slots. The graph executes all arithmetic in IL.
bool int128_method(const Module& module, const Method& method, LinkedSignature& result) {
    const bool product = method.type == "System.Math" && method.name == "BigMul" && method.parameter_count == 2;
    const bool duration = method.type == "System.TimeSpan" && method.name == "FromMicroseconds" &&
                          method.parameter_count == 1;
    const bool wide = method.type == "System.Int128";
    if (!product && !duration && !wide) return false;
    const auto owner = module.owners.at(method.token);
    const auto sig = signature(module.image, method);
    if (method.has_sections || !method.il_size || !linked_core_module(module) ||
        method.impl_flags != (duration ? 0x100 : 0)) return false;

    if (wide && method.name == ".ctor") {
        if (method.flags != 0x1886 || method.calling_convention != 0x20 || method.local_count ||
            method.parameter_count != 2 || sig != Bytes{0x20, 2, 1, 11, 11} ||
            !linked_int128_fields(module, owner).low) return false;
        result = {{{}, {{Kind::I64}, {Kind::I64}}, true}, 1, {11, 11}};
        return true;
    }

    if (method.flags != (duration ? 0x91 : product ? 0x96 : 0x896) || method.calling_convention ||
        sig.size() < 4 || sig[0] || sig[1] != method.parameter_count) return false;
    if (product) {
        if (!named(module, owner, "Math")) return false;
        const auto& type = module.classes.at(owner);
        if (type.generic || type.attributes != 0x100181 || !named(module, type.base, "Object")) return false;
    }
    if (duration && !storage(module, owner, *layout(method.type))) return false;

    const bool add = wide && method.name == "op_Addition";
    const bool extend = wide && method.name == "op_Implicit";
    const bool narrow = wide && method.name == "op_Explicit";
    const bool compare = wide && (method.name == "op_GreaterThan" || method.name == "op_LessThan");
    if (!duration && !product && !add && !extend && !narrow && !compare) return false;
    const uint8_t count = product || add || compare ? 2 : 1;
    const uint8_t locals = add ? 2 : extend || product ? 1 : 0;
    if (method.parameter_count != count || method.local_count != locals) return false;
    if (locals && (method.local_signature >> 24 != 17 ||
        blob(module, 17, method.local_signature & 0xffffffu, 0) != (add ? Bytes{7, 2, 11, 11} : Bytes{7, 1, 10})))
        return false;

    // Every occurrence of Int128, including the result, must name the
    // same local TypeDef. UInt128 is not interchangeable despite its size.
    size_t pos = 2;
    uint32_t integer = wide ? owner : 0;
    const auto slot = [&](uint8_t tag, bool span) {
        if (pos >= sig.size() || sig[pos++] != tag) return false;
        if (tag != 0x11) return true;
        if (pos == sig.size()) return false;
        const auto type = local_type(sig, pos);
        if (!type) return false;
        if (span) return type == owner;
        if (!integer) integer = type;
        return integer == type;
    };
    const uint8_t ret = narrow ? 10 : compare ? 2 : 0x11;
    const uint8_t arg = product || extend ? 10 : 0x11;
    if (!slot(ret, duration)) return false;
    for (uint8_t i = 0; i < count; ++i)
        if (!slot(arg, false)) return false;
    if (pos != sig.size() || !integer || !linked_int128_fields(module, integer).low) return false;
    const Type output{duration ? Kind::TimeSpan : compare ? Kind::I32 : narrow ? Kind::I64 : Kind::Int128Bits};
    const Type input{arg == 10 ? Kind::I64 : Kind::Int128Bits};
    result = {{output, std::vector<Type>(count, input), false}, ret, Bytes(count, arg)};
    return true;
}

bool int128_field(const LinkedFunction& body, const Instruction& ins, LinkedEdge& edge) {
    const auto& fn = body.function;
    const bool store = ins.op == 0x7d;
    if ((!store && ins.op != 0x7b) || store != body.time_ctor() || !valid_linked_internal(body) ||
        (!store && (fn.signature.parameters.empty() ||
                    fn.signature.parameters.front() != Type{Kind::Int128Bits}))) return false;
    const auto fields = linked_int128_fields(*body.module, fn.owner);
    if (!fields.low || (ins.operand != fields.low && ins.operand != fields.high)) return false;
    edge.field = ins.operand == fields.low ? LinkedField::Int128Low : LinkedField::Int128High;
    edge.kind = store ? LinkedKind::StoreField : LinkedKind::LoadField;
    edge.signature = store ? Signature{{}, {linked_int128_address, {Kind::I64}}, false} :
                             Signature{{Kind::I64}, {{Kind::Int128Bits}}, false};
    return true;
}
