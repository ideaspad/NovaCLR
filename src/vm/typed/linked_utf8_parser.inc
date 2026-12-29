// Typed CoreLib parser signatures. A ReadOnlySpan<byte> input belongs to
// the suspended caller. The hexadecimal lookup table remains RVA storage.
bool utf8_span(Shape& sig, uint32_t& token) {
    if (!sig.take({0x15, 0x11}) || !sig.type_def(token) || !sig.take({1, 5})) return false;
    const auto& module = sig.module();
    const auto& type = module.classes.at(token);
    const auto& tables = module.tables;
    const auto row = token & 0xffffffu;
    return type.generic && !type.enclosing && type.attributes == 0x100109u &&
           local_system_type(module, type.base, "ValueType") &&
           tables.string(tables.get(2, row, 1)) == "ReadOnlySpan`1" &&
           tables.string(tables.get(2, row, 2)) == "System";
}

bool utf8_parameters(const Module& module, const Method& method, bool format) {
    const auto& t = module.tables;
    const auto row = method.token & 0xffffffu;
    const auto first = t.get(6, row, 5);
    const auto end = row == t.count(6) ? t.count(8) + 1 : t.get(6, row + 1, 5);
    if (!first || end <= first || end > t.count(8) + 1 || end - first != method.parameter_count) return false;
    for (uint32_t i = 0; i < method.parameter_count; ++i) {
        const auto flags = !i ? 0u : i < 3 ? 2u : format ? 0x1010u : 0u;
        if (t.get(8, first + i, 1) != i + 1 || t.get(8, first + i, 0) != flags) return false;
    }
    return true;
}

bool utf8_locals(const Module& module, const Method& method, uint32_t span, uint8_t tag,
                 std::vector<Type>& locals) {
    const auto row = method.local_signature & 0xffffffu;
    if (method.local_signature >> 24 != 17 || !row || row > module.tables.count(17)) return false;
    Shape local(module, module.tables.blob(module.tables.get(17, row, 0)));
    const auto& name = method.name;
    const Type word{sizeof(void*) == 8 ? Kind::I64 : Kind::I32};
    if (name == "TryParse") {
        if (!local.end({7, 1, 8})) return false;
        locals = {{Kind::I32}};
    } else if (name == "TryParseUInt32X" || name == "TryParseUInt64X") {
        uint32_t table = 0;
        if (!local.take({7, 7, 5, 5}) || !utf8_span(local, table) || table != span ||
            !local.end({tag, 8, 8, 8})) return false;
        locals.assign(7, {Kind::I32});
        locals[2] = linked_byte_span;
        if (tag == 11) locals[3] = {Kind::I64};
    } else if (name == "TryParseInt64D") {
        if (!local.end({7, 7, 10, 8, 0x19, 11, 8, 0x19, 0x19})) return false;
        locals = {{Kind::I64}, {Kind::I32}, word, {Kind::I64}, {Kind::I32}, word, word};
    } else if (name == "TryParseUInt64D") {
        if (!local.end({7, 5, 0x19, 11, 8, 0x19, 0x19})) return false;
        locals = {word, {Kind::I64}, {Kind::I32}, word, word};
    } else {
        const bool sign = tag == 8 || tag == 10;
        const uint8_t last = tag < 10 ? 8 : 10;
        if (sign ? !local.end({7, 4, 8, 8, 8, last}) : !local.end({7, 3, 8, 8, last})) return false;
        locals.assign(sign ? 4 : 3, {Kind::I32});
        if (tag >= 10) locals.back() = {Kind::I64};
    }
    return method.local_count == locals.size();
}

uint8_t utf8_result(Shape& sig, std::string_view name) {
    for (const auto& type : linked_integer_text::overloads) {
        if (name == "TryParse") {
            if (sig.end({0x10, type.tag, 0x10, 8, 3})) return type.tag;
        } else if (name == type.decimal || name == type.number ||
                   ((type.tag == 9 || type.tag == 11) && name == type.hex)) {
            if (sig.end({0x10, type.tag, 0x10, 8})) return type.tag;
        }
    }
    return 0;
}

bool utf8_signature(const Module& module, const Method& method, LinkedSignature& slots,
                    std::vector<Type>& locals, uint32_t& span, const LinkedArguments& closed = {}) {
    const bool parser = method.type == "System.Buffers.Text.Utf8Parser";
    const bool helpers = method.type == "System.Buffers.Text.ParserHelpers";
    const bool format = method.type == "System.ThrowHelper" &&
                        method.name == "ThrowFormatException_BadFormatSpecifier";
    if ((!parser && !helpers && !format) || !linked_core_module(module) || !linked_static_body(method) ||
        method.has_sections || !closed.declaring.empty() || !closed.enum_types.empty() ||
        (!method.calling_convention && !closed.method.empty())) return false;
    const auto& type = module.classes.at(module.owners.at(method.token));
    if (type.generic || type.enclosing || type.attributes != (parser ? 0x100181u : 0x100180u) ||
        !local_system_type(module, type.base, "Object")) return false;
    Shape sig(module, {method.signature_offset, method.signature_size});
    if (format || (helpers && method.name == "IsDigit")) {
        if (method.local_count || method.local_signature || method.calling_convention) return false;
        if (format) {
            if (method.flags != 0x93 || method.impl_flags || method.parameter_count || !sig.end({0, 0, 1}))
                return false;
            slots = {{{}, {}, false}, 1, {}};
        } else {
            if (method.flags != 0x96 || method.impl_flags != 0x100 || method.parameter_count != 1 ||
                !sig.end({0, 1, 2, 8})) return false;
            slots = {{{Kind::I32}, {{Kind::I32}}, false}, 2, {8}};
        }
        return true;
    }

    const bool root = parser && method.name == "TryParse";
    if (method.impl_flags || method.parameter_count != (root ? 4u : 3u) ||
        !utf8_parameters(module, method, root)) return false;
    uint8_t tag = 0;
    if (helpers) {
        if (method.name != "TryParseThrowFormatException" || method.flags != 0x96 ||
            method.calling_convention != 0x10 || method.local_count || method.local_signature ||
            !sig.take({0x10, 1, 3, 2}) || !utf8_span(sig, span) || !sig.end({0x10, 0x1e, 0, 0x10, 8}) ||
            closed.method.size() != 1 || linked_integer_text::output(closed.method.front()) == Type{}) return false;
        tag = closed.method.front();
    } else {
        if (method.calling_convention || method.flags != (root ? 0x96u : 0x91u) ||
            !sig.take({0, static_cast<uint8_t>(method.parameter_count), 2}) || !utf8_span(sig, span)) return false;
        tag = utf8_result(sig, method.name);
        if (!tag || !utf8_locals(module, method, span, tag, locals)) return false;
    }
    slots = {{{Kind::I32}, {{Kind::ReadOnlyByteSpan}, linked_integer_text::output(tag), {Kind::ByRef}}, false},
             2, {0x15, 0x10, 0x10}};
    if (root) {
        slots.parameters.push_back(3);
        slots.signature.parameters.push_back({Kind::I32});
    }
    slots.out_parameters = 6;
    return true;
}

bool utf8_body(const LinkedFunction& body) {
    const auto& fn = body.function;
    LinkedSignature expected;
    std::vector<Type> locals;
    uint32_t span = 0;
    if (!body.bindings || body.receiver != Type{} || body.borrow || !body.enum_slots.empty() ||
        !utf8_signature(*body.module, *fn.method, expected, locals, span, body.arguments)) return false;
    return fn.locals == locals && indirect::equal(fn.signature, expected.signature) &&
           indirect::equal(body.slots.signature, expected.signature) && body.slots.parameters == expected.parameters &&
           body.slots.result == expected.result && !body.slots.readonly_parameters &&
           body.slots.out_parameters == expected.out_parameters;
}

// Both ldarga(source) and ldloca(table) use the same MemberRef. The
// verifier still requires the correct storage provenance on each path.
bool utf8_table_access(const LinkedFunction& body, const Instruction& ins) {
    if (!body.utf8_hex()) return false;
    const auto& code = body.function.code;
    for (size_t i = 2; i < code.size(); ++i) {
        if (code[i].il != ins.il) continue;
        return code[i - 2].op == 0x12 && code[i - 2].operand == 2;
    }
    return false;
}

const LinkedSpanBorrow* utf8_borrow(const LinkedFunction& body, const Instruction& ins) {
    return body.utf8_parser() && !utf8_table_access(body, ins) ?
        linked_rune_span_borrow(Kind::ReadOnlyByteSpan) : nullptr;
}

// Unsafe.As preserves the same address and width across signedness.
// SkipInit has no store. Neither intrinsic implements any numeric parsing.
bool utf8_intrinsic(const LinkedFunction& body, const Method& method, const Bytes& args, LinkedEdge& edge) {
    if (!body.utf8_input() || method.type != "System.Runtime.CompilerServices.Unsafe" ||
        method.flags != 0x96 || method.impl_flags != 0x100 || !method.il_size || method.has_sections ||
        method.parameter_count != 1 || method.calling_convention != 0x10) return false;
    const auto& module = *body.module;
    const auto& type = module.classes.at(module.owners.at(method.token));
    if (type.attributes != 0x100181u || type.generic || type.enclosing ||
        !local_system_type(module, type.base, "Object")) return false;
    const auto tag = body.utf8_tag();
    const bool signed_root = body.utf8_parser() && body.function.method->name == "TryParse" &&
                             (tag == 8 || tag == 10);
    const auto& tables = module.tables;
    const auto row = method.token & 0xffffffu;
    const auto first = tables.get(6, row, 5);
    const auto end = row == tables.count(6) ? tables.count(8) + 1 : tables.get(6, row + 1, 5);
    if (!first || end != first + 1 || end > tables.count(8) + 1 || tables.get(8, first, 1) != 1) return false;
    const auto flags = tables.get(8, first, 0);
    const auto sig = signature(module.image, method);
    if (method.name == "SkipInit" && flags == 2 && sig == Bytes{0x10, 1, 1, 1, 0x10, 0x1e, 0}) {
        const bool consumed = body.utf8_helper() && args == Bytes{0x0a, 1, 8};
        if (!consumed && !(body.utf8_helper() && args == Bytes{0x0a, 1, 0x1e, 0}) &&
            !(signed_root && args == Bytes{0x0a, 1, tag})) return false;
        edge.kind = LinkedKind::SkipInitialization;
        edge.signature = {{}, {linked_integer_text::output(consumed ? 8 : tag)}, false};
    } else if (signed_root && method.name == "As" && !flags &&
               sig == Bytes{0x10, 2, 1, 0x10, 0x1e, 1, 0x10, 0x1e, 0} &&
               args == Bytes{0x0a, 2, tag, static_cast<uint8_t>(tag + 1)}) {
        edge.kind = LinkedKind::ReinterpretUnsigned;
        edge.signature = {linked_integer_text::output(static_cast<uint8_t>(tag + 1)), {linked_integer_text::output(tag)}, false};
    } else return false;
    edge.service = &method;
    return true;
}

bool utf8_child(const LinkedFunction& body, const Method& method, const Bytes& args) {
    if (body.utf8_formats())
        return method.type == "System.SR" && method.name == "get_Argument_BadFormatSpecifier" &&
               args.empty() && signature(body.module->image, method) == Bytes{0, 0, 14};
    if (body.utf8_helper())
        return body.utf8_input() && args.empty() && method.type == "System.ThrowHelper" &&
               method.name == "ThrowFormatException_BadFormatSpecifier";
    if (body.function.method->name == "TryParse") {
        const auto tag = body.utf8_tag();
        if (method.type == "System.Buffers.Text.ParserHelpers")
            return method.name == "TryParseThrowFormatException" && args == Bytes{0x0a, 1, tag};
        if (!args.empty() || body.module->owners.at(method.token) != body.function.owner) return false;
        for (const auto& type : linked_integer_text::overloads)
            if (type.tag == tag)
                return method.name == type.decimal || method.name == type.number || method.name == type.hex;
        return false;
    }
    if (body.utf8_hex())
        return args.empty() && method.type == "System.HexConverter" && method.name == "get_CharToHexLookup";
    return args.empty() && method.type == "System.Buffers.Text.ParserHelpers" && method.name == "IsDigit";
}
