// Validate the original MethodSpec in the JSON image. Resolve both
// ReadOnlySpan<byte> declarations and MemoryExtensions to the same CoreLib.
const Module* json_span_definition(const LinkedFunction& body, const Instruction& ins,
                                   uint32_t& owner, SpanOrderRequest& request) {
    if ((!body.reader_text_helper() && !body.reader_escape()) || !body.bindings ||
        ins.op != 0x28 || ins.operand >> 24 != 43 ||
        ins.tail || ins.constraint || !valid_linked_internal(body)) return nullptr;
    const auto& module = *body.module;
    const auto& t = module.tables;
    const auto scope = metadata::method_definition_scope(t, body.function.method->token);
    const auto spec = metadata::read_method_spec(module.pe, t, ins.operand, scope);
    if (spec.method_token >> 24 != 10 || spec.arguments.size() != 1 ||
        spec.arguments.front().kind != metadata::ElementType::U1 || !spec.arguments.front().children.empty())
        return nullptr;
    const auto row = spec.method_token & 0xffffffu;
    const auto parent = t.get(10, row, 0);
    const auto name = t.string(t.get(10, row, 1));
    const bool index = name == "IndexOf";
    if ((body.reader_escape() ? !index && name != "StartsWith" : name != "SequenceEqual") ||
        (parent & 7u) != 1 ||
        !assembly_type_ref(module, parent >> 3, "MemoryExtensions", "System", byte_sequence::identity))
        return nullptr;
    uint32_t first = 0, second = 0, span = 0;
    Shape sig(module, t.blob(t.get(10, row, 2)));
    const uint8_t result = index ? 8 : 2;
    if (!sig.take({0x10, 1, 2, result, 0x15, 0x11}) || !sig.runtime("ReadOnlySpan`1", "System", &first) ||
        !sig.take({1, 0x1e, 0})) return nullptr;
    if (index) {
        if (!sig.end({0x1e, 0})) return nullptr;
    } else if (!sig.take({0x15, 0x11}) || !sig.runtime("ReadOnlySpan`1", "System", &second) ||
               first != second || !sig.end({1, 0x1e, 0})) return nullptr;
    const auto* core = body.bindings->memory_definition(module, 0x01000000u | (parent >> 3), owner);
    if (!core || !linked_core_module(*core) || body.bindings->runtime_definition(module, first, span) != core ||
        owner >> 24 != 2 || span >> 24 != 2) return nullptr;
    const Type input{Kind::ReadOnlyByteSpan};
    request = {{{Kind::I32}, {input, index ? Type{Kind::I32} : input}, false}, 5, !index, false,
               index ? "IndexOf" : body.reader_escape() ? "StartsWith" : "SequenceEqual"};
    return core;
}

bool json_span_edge(const LinkedFunction& body, const Instruction& ins, const LinkedEdge& edge) {
    const auto found = body.scope.linked_calls.find(ins.operand);
    if (edge.target || edge.service || edge.exception || found == body.scope.linked_calls.end() || !found->second)
        return false;
    uint32_t owner = 0;
    SpanOrderRequest expected;
    const auto* core = json_span_definition(body, ins, owner, expected);
    const auto* graph = found->second->span_order();
    if (!core || !graph || !found->second->matches(nullptr, body.module->image, ins.operand, body.function))
        return false;
    const auto& root = graph->root();
    const auto& req = graph->request();
    return root.origin == &core->image && root.method && root.method->name == expected.name &&
           core->owners.at(root.method->token) == owner && req.tag == 5 && req.pair == expected.pair &&
           !req.writable && req.name == expected.name && indirect::equal(expected.signature, req.signature) &&
           indirect::equal(edge.signature, req.signature) &&
           indirect::equal(root.signature, req.signature);
}

// Both arms require their own getter guard and a single entry. The
// sequence arm cannot execute on the single-segment store.
bool json_text_branch(const LinkedFunction& body, const Instruction& ins, bool sequence) {
    if (!body.reader_text_helper()) return false;
    const auto& code = body.function.code;
    for (size_t i = 5; i + 2 < code.size(); ++i) {
        if (code[i].il != ins.il) continue;
        const auto& branch = code[i - 3];
        const auto token = code[i - 4].operand;
        if (code[i - 5].op != 2 || code[i - 4].op != 0x28 || token >> 24 != 6 ||
            !(token & 0xffffffu) || (token & 0xffffffu) > body.module->image.methods.size() ||
            (branch.op != 0x2c && branch.op != 0x39) || branch.target != i + 2 ||
            code[i - 2].op != 2 || code[i - 1].op != 3 || code[i + 1].op != 0x2a) return false;
        const auto& guard = definition(body.module->image, token);
        if (body.module->owners.at(token) != body.function.owner ||
            guard.name != (sequence ? "get_HasValueSequence" : "get_ValueIsEscaped")) return false;
        const auto enters = [i](uint32_t pc) { return pc > i - 5 && pc <= i + 1; };
        for (const auto& op : code)
            if (enters(op.target) || std::any_of(op.targets.begin(), op.targets.end(), enters)) return false;
        return true;
    }
    return false;
}

// GetString selects one of two string projections from the same local.
// Do not let a substituted helper reinterpret escaped input as plain text.
bool json_string_projection(const LinkedFunction& body, const Instruction& ins, bool escaped) {
    const auto& code = body.function.code;
    for (size_t i = 0; i + 8 < code.size(); ++i) {
        const auto& test = code[i + 2];
        if (code[i + (escaped ? 4 : 7)].il != ins.il || code[i].op != 2 || code[i + 1].op != 0x28 ||
            (test.op != 0x2c && test.op != 0x39) || test.target != i + 6 ||
            code[i + 3].op != 6 || code[i + 4].op != 0x28 || code[i + 5].op != 0x2a ||
            code[i + 6].op != 6 || code[i + 7].op != 0x28 || code[i + 8].op != 0x2a) continue;
        const auto token = code[i + 1].operand;
        if (token >> 24 != 6 || !(token & 0xffffffu) || (token & 0xffffffu) > body.module->image.methods.size() ||
            body.module->owners.at(token) != body.function.owner ||
            definition(body.module->image, token).name != "get_ValueIsEscaped") return false;
        const auto enters = [i](uint32_t pc) { return pc > i && pc <= i + 8; };
        for (const auto& op : code)
            if (&op != &test && (enters(op.target) || std::any_of(op.targets.begin(), op.targets.end(), enters)))
                return false;
        return true;
    }
    return false;
}

const Method* json_text_child(const LinkedFunction& body, const Instruction& ins, const Method& callee) {
    const auto& module = *body.module;
    const auto& name = callee.name;
    if (body.reader_comment()) {
        if (callee.type == "System.Text.Json.ThrowHelper")
            return name == "ThrowInvalidOperationException_ExpectedComment" ? &callee : nullptr;
        if (module.owners.at(callee.token) == body.function.owner)
            return name == "get_TokenType" || name == "get_HasValueSequence" || name == "get_ValueSpan" ?
                &callee : nullptr;
        return callee.type == "System.Text.Json.JsonReaderHelper" && name == "TranscodeHelper" ? &callee : nullptr;
    }
    if (body.reader_string()) {
        if (callee.type == "System.Text.Json.ThrowHelper")
            return name == "ThrowInvalidOperationException_ExpectedString" ? &callee : nullptr;
        if (module.owners.at(callee.token) == body.function.owner)
            return name == "get_TokenType" || name == "get_HasValueSequence" || name == "get_ValueSpan" ||
                   name == "get_ValueIsEscaped" ? &callee : nullptr;
        const bool escaped = name == "GetUnescapedString";
        return callee.type == "System.Text.Json.JsonReaderHelper" && (escaped || name == "TranscodeHelper") &&
               json_string_projection(body, ins, escaped) ? &callee : nullptr;
    }
    if (body.reader_escape()) {
        if (module.owners.at(callee.token) == body.function.owner) return name == "get_ValueSpan" ? &callee : nullptr;
        return callee.type == "System.Text.Json.JsonReaderHelper" && name == "UnescapeAndCompare" ? &callee : nullptr;
    }
    if (body.reader_text_helper()) {
        if (module.owners.at(callee.token) != body.function.owner) return nullptr;
        if (name == "get_HasValueSequence" || name == "get_ValueIsEscaped" || name == "get_ValueSpan") return &callee;
        if ((name == "CompareToSequence" || name == "UnescapeAndCompare") &&
            json_text_branch(body, ins, name == "CompareToSequence")) return &callee;
        return nullptr;
    }
    if (callee.type == "System.Text.Json.ThrowHelper")
        return name == "ThrowInvalidOperationException_ExpectedStringComparison" ? &callee : nullptr;
    if (module.owners.at(callee.token) != body.function.owner) return nullptr;
    return name == "get_TokenType" || name == "IsTokenTypeString" || name == "TextEqualsHelper" ? &callee : nullptr;
}
