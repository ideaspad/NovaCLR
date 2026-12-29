// A reader can be copied by value while an instance method borrows its
// original slot. Keep the nested BitStack receiver and its owner distinct.
bool json_iteration_method(const Method& m) {
    if (m.type == "System.Text.Json.BitStack") return m.name == "get_CurrentDepth";
    return m.type == "System.Text.Json.Utf8JsonReader" &&
        (m.name == "get_CurrentDepth" || m.name == "get_ValueSpan" || m.name == "GetBoolean" ||
         m.name == "ValueTextEquals" || m.name == "TextEqualsHelper" ||
         m.name == "UnescapeAndCompare" || m.name == "CopyString" || m.name == "GetString" ||
         m.name == "GetComment" ||
         linked_integer_text::reader_tag(m.name, &linked_integer_text::Overload::getter) ||
         linked_integer_text::reader_tag(m.name, &linked_integer_text::Overload::attempt) ||
         m.name == "Read" ||
         m.name == "ReadSingleSegment" || m.name == "HasMoreData" || m.name == "get_IsLastSpan" ||
         m.name == "SkipWhiteSpace" || m.name == "ConsumeNextTokenOrRollback" ||
         m.name == "Skip" || m.name == "SkipHelper" || m.name == "TrySkip" || m.name == "TrySkipPartial");
}

bool json_consume_result(const Module& module, uint32_t token) {
    const auto& t = module.tables;
    const auto row = token & 0xffffffu;
    return enum_tag(module, token, true) == 5 && t.string(t.get(2, row, 1)) == "ConsumeTokenResult" &&
           t.string(t.get(2, row, 2)) == "System.Text.Json";
}

bool json_iteration_signature(const Module& module, const Method& method, const LinkedModules& bindings,
                              LinkedSignature& slots, Type& receiver, std::vector<Type>& locals) {
    if (!json_iteration_method(method) || !method.il_size || method.has_sections ||
        method.calling_convention != 0x20 || metadata::token_identity(module.pe, module.tables) != json_identity)
        return false;
    const auto owner = module.owners.at(method.token);
    const auto& type = module.classes.at(owner);
    const bool stack = method.type == "System.Text.Json.BitStack";
    if (!json_named_value(module, owner, stack ? "BitStack" : "Utf8JsonReader")) return false;
    uint32_t base = 0;
    const auto* core = bindings.runtime_definition(module, type.base, base);
    if (!core || !linked_core_module(*core) || base >> 24 != 2) return false;
    const auto& name = method.name;
    if (name == "CopyString") {
        const auto row = method.local_signature & 0xffffffu;
        Shape sig(module, {method.signature_offset, method.signature_size});
        if (method.flags != 0x86 || method.impl_flags || method.parameter_count != 1 ||
            method.local_count != 2 || method.local_signature >> 24 != 17 ||
            !row || row > module.tables.count(17)) return false;
        const auto destination = json_copy_kind(sig);
        if (destination == Kind::Void) return false;
        uint32_t token = 0;
        Shape local(module, module.tables.blob(module.tables.get(17, row, 0)));
        if (!local.take({7, 2, 0x11}) || !local.type_def(token) ||
            !json_named_value(module, token, "JsonTokenType") || !local.end({2})) return false;
        receiver = {Kind::JsonReaderAddress};
        slots = {{{Kind::I32}, {{destination}}, true}, 8, {0x15}};
        locals = {{Kind::I32}, {Kind::I32}};
        return true;
    }
    if (name == "ValueTextEquals" || name == "TextEqualsHelper" || name == "UnescapeAndCompare") {
        const bool entry = name == "ValueTextEquals";
        Shape sig(module, {method.signature_offset, method.signature_size});
        if (method.flags != (entry ? 0x86 : 0x81) || method.impl_flags != (name == "TextEqualsHelper" ? 0x100 : 0) ||
            method.parameter_count != 1 || !sig.take({0x20, 1, 2}) || !json_bytes(sig) || !sig.end()) return false;
        if (name == "UnescapeAndCompare") {
            const auto row = method.local_signature & 0xffffffu;
            if (method.local_count != 2 || method.local_signature >> 24 != 17 ||
                !row || row > module.tables.count(17)) return false;
            Shape local(module, module.tables.blob(module.tables.get(17, row, 0)));
            if (!local.take({7, 2}) || !json_bytes(local) || !local.end({8})) return false;
            locals = {{Kind::ReadOnlyByteSpan}, {Kind::I32}};
        } else if (method.local_count || method.local_signature) return false;
        receiver = {Kind::JsonReaderAddress};
        slots = {{{Kind::I32}, {{Kind::ReadOnlyByteSpan}}, true}, 2, {0x15}};
        return true;
    }
    const bool helper = name == "SkipHelper";
    const auto integer = linked_integer_text::reader_tag(name, &linked_integer_text::Overload::getter);
    const auto attempt = linked_integer_text::reader_tag(name, &linked_integer_text::Overload::attempt);
    const bool partial = name == "TrySkipPartial";
    const bool getter = name == "get_ValueSpan" || name == "get_CurrentDepth";
    const bool segment = name == "ReadSingleSegment";
    const bool space = name == "SkipWhiteSpace";
    const bool more = name == "HasMoreData";
    const bool last = name == "get_IsLastSpan";
    const bool rollback = name == "ConsumeNextTokenOrRollback";
    const bool hidden = helper || segment || space || more || rollback;
    if (method.flags != (getter ? 0x886 : last ? 0x881 : hidden ? 0x81 : partial ? 0x83 : 0x86) ||
        method.impl_flags != (helper || more ? 0x100 : 0) || method.parameter_count != (partial || rollback || attempt ? 1u : 0u))
        return false;
    receiver = stack ? Type{Kind::LinkedJsonStackAddress, owner} : Type{Kind::JsonReaderAddress};
    Shape sig(module, {method.signature_offset, method.signature_size});
    if (attempt) {
        if (!sig.end({0x20, 1, 2, 0x10, attempt}) || !json_integer_out(module, method)) return false;
        slots = {{{Kind::I32}, {linked_integer_text::output(attempt)}, true}, 2, {0x10}};
        slots.out_parameters = 1;
    } else if (name == "GetString" || name == "GetComment") {
        if (!sig.end({0x20, 0, 14})) return false;
        slots = {{{Kind::String}, {}, true}, 14, {}};
    } else if (name == "get_ValueSpan") {
        if (!sig.take({0x20, 0}) || !json_bytes(sig) || !sig.end()) return false;
        slots = {{{Kind::ReadOnlyByteSpan}, {}, true}, 0x15, {}};
    } else if (rollback) {
        if (!sig.end({0x20, 1, 2, 5})) return false;
        slots = {{{Kind::I32}, {{Kind::I32}}, true}, 2, {5}};
    } else if (partial) {
        if (!sig.end({0x20, 1, 2, 8})) return false;
        slots = {{{Kind::I32}, {{Kind::I32}}, true}, 2, {8}};
    } else {
        const bool predicate = name == "TrySkip" || name == "Read" || name == "GetBoolean" ||
                               segment || more || last;
        const uint8_t result = integer ? integer : getter ? 8 : predicate ? 2 : 1;
        if (!sig.end({0x20, 0, result})) return false;
        const auto kind = result == 1 ? Kind::Void : integer >= 10 ? Kind::I64 : Kind::I32;
        slots = {{{kind}, {}, true}, result, {}};
    }
    if (stack || last || name == "Skip" || name == "get_ValueSpan") return !method.local_count;
    const auto row = method.local_signature & 0xffffffu;
    if (method.local_signature >> 24 != 17 || !row || row > module.tables.count(17)) return false;
    Shape local(module, module.tables.blob(module.tables.get(17, row, 0)));
    uint32_t token = 0;
    if (integer) {
        if (method.local_count != 1 || !local.end({7, 1, integer})) return false;
        locals = {linked_integer_text::local(integer)};
    } else if (attempt || name == "GetString" || name == "GetComment") {
        const bool comment = name == "GetComment";
        const uint8_t count = comment ? 1 : 2;
        if (method.local_count != count || !local.take({7, count}) || (!comment && !json_bytes(local)) ||
            !json_sequence(local, token)) return false;
        uint32_t definition = 0;
        if (!bindings.memory_definition(module, token, definition)) return false;
        if (!comment) locals.push_back({Kind::ReadOnlyByteSpan});
        locals.push_back(byte_sequence::sequence);
    } else if (name == "GetBoolean") {
        if (method.local_count != 1 || !local.take({7, 1, 0x11}) || !local.type_def(token) ||
            !json_named_value(module, token, "JsonTokenType") || !local.end()) return false;
        locals = {{Kind::I32}};
    } else if (segment) {
        if (method.local_count != 6 || !local.take({7, 6, 2, 5}) || !json_bytes(local) ||
            !local.end({8, 10, 10})) return false;
        locals = {{Kind::I32}, {Kind::I32}, {Kind::ReadOnlyByteSpan}, {Kind::I32}, {Kind::I64}, {Kind::I64}};
    } else if (space || more) {
        if (method.local_count != 2 || !local.take({7, 2}) || !json_bytes(local)) return false;
        if (space ? !local.end({5}) : (!local.take({0x11}) || !local.type_def(token) ||
            !json_named_value(module, token, "JsonTokenType") || !local.end())) return false;
        locals = {{Kind::ReadOnlyByteSpan}, {Kind::I32}};
    } else if (rollback) {
        if (method.local_count != 6 || !local.take({7, 6, 8, 10, 10, 0x11}) || !local.type_def(token) ||
            !json_named_value(module, token, "JsonTokenType") || !local.take({2, 0x11}) ||
            !local.type_def(token) || !json_consume_result(module, token) || !local.end()) return false;
        locals = {{Kind::I32}, {Kind::I64}, {Kind::I64}, {Kind::I32}, {Kind::I32}, {Kind::I32}};
    } else if (name == "Read") {
        if (method.local_count != 1 || !local.take({7, 1}) || !json_bytes(local) || !local.end()) return false;
        locals = {{Kind::ReadOnlyByteSpan}};
    } else if (name == "TrySkip") {
        if (method.local_count != 1 || !local.take({7, 1, 0x11}) || !local.type_def(token) ||
            token != owner || !local.end()) return false;
        locals = {{Kind::JsonReader}};
    } else {
        const uint8_t count = partial ? 2 : 3;
        if (method.local_count != count || !local.take({7, count}) || (getter && !local.take({8})) ||
            !local.take({0x11}) || !local.type_def(token) || !json_named_value(module, token, "JsonTokenType") ||
            !local.take({2}) || (helper && !local.take({8})) || !local.end()) return false;
        locals.assign(count, Type{Kind::I32});
    }
    return true;
}

// The segment owns the cursor. Only the whitespace loop and the two
// rollback paths may update offsets. _buffer is never writable.
bool json_scan_field(const LinkedFunction& body, const Instruction& ins, LinkedEdge& edge,
                     std::string_view name, uint32_t flags, Shape sig) {
    const auto& caller = body.function.method->name;
    const bool segment = caller == "ReadSingleSegment";
    const bool space = caller == "SkipWhiteSpace";
    const bool rollback = caller == "ConsumeNextTokenOrRollback";
    if (caller == "get_IsLastSpan") {
        if (ins.op != 0x7b || !sig.end({6, 2})) return false;
        if (name == "_isMultiSegment" && flags == 0x21) edge.field = LinkedField::JsonMultiSegment;
        else if (name == "_isFinalBlock" && flags == 0x21) edge.field = LinkedField::JsonFinal;
        else if (name == "_isLastSegment" && flags == 1) edge.field = LinkedField::JsonLastSegment;
        else return false;
        return true;
    }
    if (flags != 1) return false;
    if (name == "_buffer") {
        if (rollback || ins.op != (space ? 0x7bu : 0x7cu) || !sig.take({6}) || !json_bytes(sig) || !sig.end())
            return false;
        edge.field = LinkedField::JsonBuffer;
        edge.signature.result = {space ? Kind::ReadOnlyByteSpan : Kind::ByteSpanAddress};
        return true;
    }
    if (ins.op != 0x7b && (ins.op != 0x7d || !body.reader_mutates())) return false;
    if (name == "_consumed" && sig.end({6, 8})) edge.field = LinkedField::JsonUsed;
    else if ((name == "_lineNumber" || name == "_bytePositionInLine") && body.reader_mutates() &&
             sig.end({6, 10})) {
        edge.field = name == "_lineNumber" ? LinkedField::JsonLine : LinkedField::JsonBytePosition;
        edge.signature.result = {Kind::I64};
    } else if (name == "_tokenType" && !space) {
        uint32_t token = 0;
        if (!sig.take({6, 0x11}) || !sig.type_def(token) || !sig.end() ||
            !json_named_value(*body.module, token, "JsonTokenType")) return false;
        edge.field = LinkedField::JsonStateToken;
    } else if (name == "_trailingCommaBeforeComment" && rollback && sig.end({6, 2})) {
        edge.field = LinkedField::JsonBeforeComment;
    } else if (name == "_isNotPrimitive" && caller == "HasMoreData" && sig.end({6, 2})) {
        edge.field = LinkedField::JsonContainer;
    } else return false;
    if (ins.op == 0x7d) {
        if (!segment && !space && !rollback) return false;
        edge.kind = LinkedKind::StoreField;
        edge.signature.parameters.push_back(edge.signature.result);
        edge.signature.result = {};
    }
    return true;
}

bool json_iteration_field(const LinkedFunction& body, const Instruction& ins, LinkedEdge& edge) {
    const auto& module = *body.module;
    const auto& method = *body.function.method;
    // These getters call get_TokenType instead of reading token fields.
    if (body.reader_boolean() || body.reader_text() || body.reader_integer() || body.reader_value_buffer()) return false;
    if (body.reader_span_local(ins)) {
        const auto index = method.name == "ReadSingleSegment" ? 2u : 0u;
        if (body.function.locals.at(index) != Type{Kind::ReadOnlyByteSpan}) return false;
        const auto at = method.il_offset + ins.il;
        const metadata::ByteReader bytes(module.image.bytes);
        if (ins.il >= method.il_size) return false;
        if (ins.op == 0xfe15) {
            const auto row = ins.operand & 0xffffffu;
            if (method.il_size - ins.il < 6 || bytes.read8(at) != 0xfe || bytes.read8(at + 1) != 0x15 ||
                bytes.read32(at + 2) != ins.operand || ins.operand >> 24 != 27 ||
                !row || row > module.tables.count(27)) return false;
            Shape span(module, module.tables.blob(module.tables.get(27, row, 0)));
            if (!json_bytes(span) || !span.end()) return false;
            edge.kind = LinkedKind::StoreValue;
            edge.signature = {{}, {{Kind::ByteSpanAddress}}, false};
        } else {
            if (bytes.read8(at) != ins.op || (ins.op == 0x12 &&
                (method.il_size - ins.il < 2 || ins.operand != index || bytes.read8(at + 1) != index))) return false;
            edge.kind = LinkedKind::LoadValue;
            edge.signature.result = {ins.op == 0x12 ? Kind::ByteSpanAddress : Kind::ReadOnlyByteSpan};
        }
        return true;
    }
    if (ins.il > method.il_size || method.il_size - ins.il < 5 ||
        module.image.bytes.at(method.il_offset + ins.il) != ins.op ||
        metadata::ByteReader(module.image.bytes).read32(method.il_offset + ins.il + 1) != ins.operand)
        return false;
    if (ins.op == 0x71 || ins.op == 0x81) {
        if (method.name != "TrySkip" || ins.operand != body.function.owner) return false;
        if (ins.op == 0x71) {
            edge.kind = LinkedKind::LoadValue;
            edge.signature = {{Kind::JsonReader}, {body.receiver}, false};
        } else {
            edge.kind = LinkedKind::StoreValue;
            edge.signature = {{}, {body.receiver, {Kind::JsonReader}}, false};
        }
        return true;
    }
    const auto it = module.owners.find(ins.operand);
    if (ins.operand >> 24 != 4 || it == module.owners.end() || it->second != body.function.owner) return false;
    const auto& t = module.tables;
    const auto id = ins.operand & 0xffffffu;
    const auto name = t.string(t.get(4, id, 1));
    const auto flags = t.get(4, id, 0);
    Shape sig(module, t.blob(t.get(4, id, 2)));
    edge.kind = LinkedKind::LoadField;
    edge.signature = {{Kind::I32}, {body.receiver}, false};
    if (ins.op == 0x7c && body.receiver == Type{Kind::JsonReaderAddress} &&
        (method.name == "get_CurrentDepth" || method.name == "HasMoreData") && name == "_bitStack" && flags == 1) {
        uint32_t type = 0;
        if (!sig.take({6, 0x11}) || !sig.type_def(type) || !sig.end() ||
            !json_named_value(module, type, "BitStack")) return false;
        edge.field = LinkedField::JsonStack;
        edge.signature.result = {Kind::LinkedJsonStackAddress, type};
    } else if (ins.op == 0x7c && (body.reader_read() || method.name == "HasMoreData") &&
               name == "_readerOptions" && flags == 1) {
        uint32_t type = 0;
        if (!sig.take({6, 0x11}) || !sig.type_def(type) || !sig.end() ||
            !json_named_value(module, type, "JsonReaderOptions")) return false;
        edge.field = LinkedField::JsonStateOptions;
        edge.signature.result = {Kind::JsonReadSettingsAddress};
    } else if (body.reader_scan() ||
               (body.reader_copy() && ins.op == 0x7b && name == "_tokenType")) {
        return json_scan_field(body, ins, edge, name, flags, sig);
    } else if (ins.op != 0x7b) return false;
    else if (body.receiver.kind == Kind::LinkedJsonStackAddress) {
        if (name != "_currentDepth" || flags != 1 || !sig.end({6, 8})) return false;
        edge.field = LinkedField::JsonStackDepth;
    } else if (name == "_isMultiSegment" && flags == 0x21 && body.reader_read() && sig.end({6, 2})) {
        edge.field = LinkedField::JsonMultiSegment;
    } else if (name == "_isFinalBlock" && flags == 0x21 && body.reader_mutates() && sig.end({6, 2})) {
        edge.field = LinkedField::JsonFinal;
    } else if (name == "<ValueSpan>k__BackingField" && method.name == "get_ValueSpan" &&
               flags == 1 && sig.take({6}) && json_bytes(sig) && sig.end()) {
        edge.field = LinkedField::JsonValueSpan;
        edge.signature.result = {Kind::ReadOnlyByteSpan};
    } else return false;
    return true;
}
