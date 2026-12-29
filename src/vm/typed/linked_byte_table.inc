// Included by linked_span.cpp. This constant fold only consumes immutable
// image data and closed primitive arguments. No pointer is materialized.
namespace {

bool xml_table_owner(const Module& module, const Method& method) {
    if (method.type != "System.Xml.XmlCharType" || module.image.assembly_name != "System.Private.Xml" ||
        metadata::token_identity(module.pe, module.tables) != xml_private_identity) return false;
    const auto token = owner(module, method);
    const auto entry = module.classes.find(token);
    if (entry == module.classes.end() || !named(module, token, "System.Xml", "XmlCharType")) return false;
    const auto& type = entry->second;
    return !type.generic && !type.enclosing && type.attributes == 0x100180u &&
           type.base >> 24 == 1 && runtime_type(module, type.base & rid_mask, "Object");
}

uint32_t external_span_token(const Module& source, Slots& sig) {
    const auto code = sig.number();
    const auto row = code >> 2;
    if ((code & 3u) != 1 || !row || row > source.tables.count(1) ||
        !runtime_type(source, row, "ReadOnlySpan`1")) return 0;
    return 0x01000000u | row;
}

const Method* byte_span_constructor(const Module& source, uint32_t member, uint32_t reference,
                                    const Module& core, uint32_t type) {
    const auto row = member & rid_mask;
    const auto& caller = source.tables;
    if (member >> 24 != 10 || !row || row > caller.count(10) ||
        caller.string(caller.get(10, row, 1)) != ".ctor") return nullptr;
    if (&source == &core) {
        if (span_parent(source, member, ElementType::U1) != type) return nullptr;
    } else {
        const auto parent = caller.get(10, row, 0);
        if ((parent & 7u) != 4 || !(parent >> 3) || parent >> 3 > caller.count(27)) return nullptr;
        Slots receiver(source, caller.blob(caller.get(27, parent >> 3, 0)));
        if (!receiver.take({0x15, 0x11}) || external_span_token(source, receiver) != reference ||
            !receiver.take({1, 5}) || !receiver.end()) return nullptr;
    }
    Slots constructor(source, caller.blob(caller.get(10, row, 2)));
    if (!constructor.take({0x20, 2, 1, 0x0f, 1, 8}) || !constructor.end()) return nullptr;
    const auto& t = core.tables;
    const auto rid = type & rid_mask;
    const auto end = rid == t.count(2) ? t.count(6) + 1 : t.get(2, rid + 1, 5);
    const Method* found = nullptr;
    for (auto i = t.get(2, rid, 5); i < end; ++i) {
        const auto& method = core.image.methods.at(i - 1);
        if (method.name != ".ctor") continue;
        Slots target(core, t.blob(t.get(6, i, 4)));
        if (!target.take({0x20, 2, 1, 0x0f, 1, 8}) || !target.end()) continue;
        if (found || owner(core, method) != type || method.flags != 0x1886u ||
            method.impl_flags != 0x100u || method.parameter_count != 2 ||
            method.calling_convention != 0x20 || method.local_count || method.has_sections) return nullptr;
        found = &method;
    }
    return found;
}

uint32_t reference_query(const Module& module, uint32_t token) {
    if ((token >> 24) != 43) return 0;
    const auto spec = metadata::read_method_spec(module.pe, module.tables, token, {1, 0});
    const auto row = spec.method_token & rid_mask;
    if (spec.arguments.size() != 1 || spec.arguments.front().kind != ElementType::Var ||
        spec.arguments.front().variable || spec.method_token >> 24 != 6 ||
        !row || row > module.image.methods.size()) return 0;
    const auto& method = module.image.methods[row - 1];
    if (!top_level(module, owner(module, method), "System.Runtime.CompilerServices",
                   "RuntimeHelpers", 0x100181u, "Object") ||
        method.name != "IsReferenceOrContainsReferences" || method.flags != 0x96u ||
        method.impl_flags || method.parameter_count || method.calling_convention != 0x10) return 0;
    Slots sig(module, {method.signature_offset, method.signature_size});
    return sig.take({0x10, 1, 0, 2}) && sig.end() ? method.token : 0;
}

bool simple_instruction(const Instruction& ins) {
    return !ins.constraint && !ins.tail && !ins.read_only && !ins.is_volatile && !ins.alignment;
}

// Track which operand actually flows to each field. The receiver cannot
// escape, and the original forward branches must avoid every throwing path.
// The result remains unpublished until both stores and the return are seen.
bool fold_byte_constructor(const Module& module, const Method& method, uint32_t type,
                           uint32_t length, LinkedByteTable& result) {
    if (method.il_size > 256 || method.max_stack > 16 || !length || length > 0x7fffffffu) return false;
    Function fn;
    fn.method = &method;
    fn.origin = &module.image;
    fn.owner = type;
    fn.signature = {{}, {{Kind::FieldHandle}, {Kind::I32}}, true};
    decode(module, fn);
    enum class Operand { Receiver, Address, Count, Integer, Predicate };
    struct Constant { Operand kind; uint32_t bits; };
    const Constant args[] = {{Operand::Receiver, 0}, {Operand::Address, result.field}, {Operand::Count, length}};
    std::vector<Constant> stack;
    bool wrote_count = false, wrote_address = false;
    bool checked_type = false, checked_length = false;
    for (size_t pc = 0; pc < fn.code.size();) {
        const auto& ins = fn.code[pc++];
        ++result.instructions;
        if (!simple_instruction(ins)) return false;
        if (ins.op == 0x28) {
            if (result.reference_test || !stack.empty()) return false;
            result.reference_test = reference_query(module, ins.operand);
            if (!result.reference_test) return false;
            // The closed TypeSpec has exactly one primitive U1 argument.
            stack.push_back({Operand::Predicate, 0});
        } else if (ins.op >= 0x02 && ins.op <= 0x04) {
            stack.push_back(args[ins.operand]);
        } else if (ins.op >= 0x15 && ins.op <= 0x20) {
            stack.push_back({Operand::Integer, ins.operand});
        } else if (ins.op == 0x2c || ins.op == 0x39) {
            if (stack.size() != 1 || stack.back().kind != Operand::Predicate ||
                stack.back().bits || ins.target < pc) return false;
            stack.clear();
            checked_type = true;
            pc = ins.target;
        } else if (ins.op == 0x2f || ins.op == 0x3c) {
            if (stack.size() != 2 || stack.front().kind != Operand::Count ||
                stack.back().kind != Operand::Integer || stack.back().bits ||
                stack.front().bits > 0x7fffffffu || ins.target < pc) return false;
            stack.clear();
            checked_length = true;
            pc = ins.target;
        } else if (ins.op == 0x7d) {
            bool count = false;
            if (!checked_type || !checked_length || stack.size() != 2 ||
                stack.front().kind != Operand::Receiver || !span_field(module, type, ins, count)) return false;
            if (count) {
                if (wrote_count || stack.back().kind != Operand::Count || stack.back().bits != length) return false;
                wrote_count = true;
            } else {
                if (wrote_address || stack.back().kind != Operand::Address ||
                    stack.back().bits != result.field) return false;
                wrote_address = true;
            }
            stack.clear();
        } else if (ins.op == 0x2a) {
            return stack.empty() && wrote_address && wrote_count && pc == fn.code.size();
        } else {
            return false;
        }
        if (stack.size() > method.max_stack) return false;
    }
    return false;
}

bool byte_table(const Module& module, const Method& getter, const LinkedModules* bindings,
                LinkedByteTable& result) {
    const bool hex = linked_core_module(module) && getter.type == "System.HexConverter" &&
                     getter.name == "get_CharToHexLookup";
    if (getter.flags != (hex ? 0x896u : 0x891u) || getter.impl_flags ||
        getter.calling_convention || getter.parameter_count || getter.local_count || getter.has_sections ||
        getter.max_stack < 2 || getter.il_size > 64) return false;
    const auto declaring = owner(module, getter);
    Slots sig(module, {getter.signature_offset, getter.signature_size});
    if (!sig.take({0, 0, 0x15, 0x11})) return false;
    uint32_t span = 0, reference = 0;
    const Module* core = &module;
    if (linked_core_module(module)) {
        if (hex) {
            if (!top_level(module, declaring, "System", "HexConverter", 0x100180u, "Object")) return false;
        } else if (getter.type == "System.Text.Rune") {
            if (getter.name != "get_AsciiCharInfo" ||
                !top_level(module, declaring, "System.Text", "Rune", 0x100109u, "ValueType")) return false;
        } else if (getter.type == "System.Numerics.BitOperations") {
            if ((getter.name != "get_Log2DeBruijn" && getter.name != "get_TrailingZeroCountDeBruijn") ||
                !top_level(module, declaring, "System.Numerics", "BitOperations", 0x100181u, "Object")) return false;
        } else if (!top_level(module, declaring, "System", "Char", 0x102109u, "ValueType") &&
                   !top_level(module, declaring, "System.Globalization", "CharUnicodeInfo", 0x100181u, "Object")) {
            return false;
        }
        span = sig.definition();
    } else {
        if (!bindings || getter.name != "get_CharProperties" || !xml_table_owner(module, getter)) return false;
        reference = external_span_token(module, sig);
        if (!reference) return false;
        core = bindings->runtime_definition(module, reference, span);
        if (!core || !linked_core_module(*core)) return false;
    }
    if (!span_type(*core, span) || !sig.take({1, 5}) || !sig.end()) return false;
    Function fn;
    fn.origin = &module.image;
    fn.method = &getter;
    fn.owner = declaring;
    fn.signature.result = {Kind::LinkedU32Span, 5};
    decode(module, fn);
    const auto& code = fn.code;
    if (code.size() != 4 || !std::all_of(code.begin(), code.end(), simple_instruction) ||
        code[0].op != 0x7f || code[1].op < 0x15 || code[1].op > 0x20 ||
        code[2].op != 0x73 || code[3].op != 0x2a) return false;
    const auto* ctor = byte_span_constructor(module, code[2].operand, reference, *core, span);
    const auto field = code[0].operand;
    const auto storage = module.owners.find(field);
    if (!ctor || field >> 24 != 4 || storage == module.owners.end() ||
        !named(module, storage->second, "", "<PrivateImplementationDetails>") ||
        module.tables.get(4, field & rid_mask, 0) != 0x133u) return false;
    LinkedByteTable table;
    table.field = field;
    table.constructor = ctor->token;
    table.instructions = static_cast<uint32_t>(code.size());
    if (reference && &bindings->checked(core->image, *ctor) != core) return false;
    if (!fold_byte_constructor(*core, *ctor, span, code[1].operand, table)) return false;
    table.bytes = reference ? metadata::read_byte_data(module.pe, module.tables, field) :
                              metadata::read_core_byte_data(module.pe, module.tables, field, code[1].operand);
    if (table.bytes.size() != code[1].operand) return false;
    result = std::move(table);
    return true;
}

}  // namespace

bool linked_byte_table(const Module& module, const Method& getter, LinkedByteTable& result) {
    return byte_table(module, getter, nullptr, result);
}

// Bind only a replay of the complete decoded getter. A matching field or
// constructor token alone cannot authorize access to the underlying bytes.
bool linked_byte_table_edge(const LinkedFunction& body, const Instruction& ins, LinkedEdge& edge) {
    const auto& fn = body.function;
    if (!body.module || !fn.method || fn.origin != &body.module->image ||
        body.scope.image != fn.origin || body.scope.entry != fn.method->token ||
        fn.owner != owner(*body.module, *fn.method) || fn.signature.result != linked_byte_span ||
        body.slots.result != 0x15 || !indirect::equal(fn.signature, body.slots.signature) ||
        !fn.signature.parameters.empty() || fn.signature.instance || fn.code.size() != 4 ||
        (ins.op != 0x7f && ins.op != 0x73)) return false;
    LinkedByteTable table;
    if (!byte_table(*body.module, *fn.method, body.bindings, table)) return false;
    const auto& code = fn.code;
    if (code[0].op != 0x7f || code[0].operand != table.field || code[1].op < 0x15 ||
        code[1].op > 0x20 || code[1].operand != table.bytes.size() ||
        code[2].op != 0x73 || code[3].op != 0x2a ||
        &ins != &code[ins.op == 0x7f ? 0 : 2]) return false;
    if (ins.op == 0x7f) {
        edge.kind = LinkedKind::FieldToken;
        edge.signature.result = linked_byte_handle;
        // Several methods in a single caller can use the same large table.
        // Charge the stored words against the existing graph budget, without
        // inflating each byte to a separate UInt32. Never expose padding.
        if (!linked_core_module(*body.module) && table.bytes.size() % 4 == 0) {
            edge.field = LinkedField::PackedBytes;
            edge.data.resize(table.bytes.size() / 4);
            for (size_t i = 0; i < table.bytes.size(); ++i)
                edge.data[i / 4] |= uint32_t{table.bytes[i]} << (8 * (i % 4));
        } else {
            edge.data.assign(table.bytes.begin(), table.bytes.end());
        }
    } else {
        edge.kind = LinkedKind::ByteSpan;
        edge.signature = {linked_byte_span, {linked_byte_handle, {Kind::I32}}, false};
    }
    return true;
}
