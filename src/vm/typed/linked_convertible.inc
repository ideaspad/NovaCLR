// Included by linked_scalar.cpp. Preserve the CLI type of a concrete box and
// dispatch a MethodDef interface slot through its declaring TypeDef's map.
// Conversion behavior, strings and control flow remain in the linked bodies.
namespace convertible {

using linked_convertible::Primitive;
using linked_convertible::types;
using linked_convertible::scalar;

bool private_pair(uint8_t source, uint8_t result) {
    const auto other = [](uint8_t tag) { return tag == 2 || tag == 12 || tag == 13; };
    return (source == 3 && other(result)) || (result == 3 && other(source));
}

bool request(std::string_view name, const LinkedSignature& slots) {
    if (slots.signature.instance || slots.parameters.size() != 1) return false;
    const auto* source = scalar(slots.parameters.front());
    const auto* target = scalar(slots.result);
    return source && target && target->operation == name && private_pair(source->tag, target->tag);
}

bool parameter(const Module& module, const Method& method) {
    const auto& t = module.tables;
    const auto row = method.token & 0xffffffu;
    const auto first = t.get(6, row, 5);
    const auto end = row == t.count(6) ? t.count(8) + 1 : t.get(6, row + 1, 5);
    return method.parameter_count == 1 && first && first <= t.count(8) && end == first + 1 &&
        !t.get(8, first, 0) && t.get(8, first, 1) == 1;
}

bool storage(const Module& module, uint32_t token, const Primitive& type) {
    const linked_time::Projection layout{type.type, type.stack(), Kind::Void, 0x102109,
                                         "m_value", 0x21, type.tag, LinkedField::None};
    return linked_time::storage(module, token, layout) != 0;
}

bool box(const LinkedFunction& body, uint32_t token, LinkedEdge& edge) {
    const auto& module = *body.module;
    const auto& fn = body.function;
    const auto& method = *fn.method;
    LinkedSignature expected;
    if (method.type != "System.Convert" || !request(method.name, body.slots) ||
        !timeout_declaration(module, method, 0x96, 0) || !parameter(module, method) ||
        !timeout_class(module, fn.owner, "System", "Convert", 0x100181) ||
        module.owners.at(method.token) != fn.owner || !body.arguments.empty() || body.borrow ||
        body.receiver != Type{} || body.slots.readonly_parameters || body.slots.out_parameters ||
        !linked_signature(signature(module.image, method), 0, false, expected) ||
        !indirect::equal(fn.signature, expected.signature) || !indirect::equal(body.slots.signature, fn.signature) ||
        body.slots.parameters != expected.parameters || body.slots.result != expected.result) return false;
    const auto* type = scalar(expected.parameters.front());
    if (!type || !storage(module, token, *type)) return false;
    edge.kind = LinkedKind::Box;
    edge.element = type->tag;
    edge.signature = {{Kind::Object}, {fn.signature.parameters.front()}, false};
    return true;
}

bool contract(const Module& module, const Method& method, uint8_t result, uint32_t expected = 0) {
    const auto& t = module.tables;
    const auto blob = t.blob(t.get(6, method.token & 0xffffffu, 4));
    Shape shape(module, blob);
    uint32_t provider = 0;
    return blob.offset == method.signature_offset && blob.size == method.signature_size &&
        parameter(module, method) && shape.take({0x20, 1, result, 0x12}) && shape.type_def(provider) && shape.end() &&
        timeout_class(module, provider, "System", "IFormatProvider", 0x1000a1) &&
        (!expected || expected == provider) && !module.classes.at(provider).generic;
}

constexpr std::string_view prefix = "System.IConvertible.";

bool implementation(const Module& module, const Method& method, LinkedSignature& slots) {
    const std::string_view name(method.name);
    if (name.substr(0, prefix.size()) != prefix || !timeout_declaration(module, method, 0x1e1, 0x20)) return false;
    for (const auto& type : types) {
        if (type.type != method.type || !storage(module, module.owners.at(method.token), type)) continue;
        for (const auto& result : types) {
            if (name.substr(prefix.size()) != result.operation || !contract(module, method, result.tag)) continue;
            slots = {{{result.stack()}, {number_provider}, true}, result.tag, {0x12}};
            return true;
        }
    }
    return false;
}

const Method* resolve(const Module& module, const Method& slot, uint32_t owner, uint8_t result) {
    const auto& t = module.tables;
    const auto row = slot.token & 0xffffffu;
    const auto iface = module.owners.at(slot.token);
    if (slot.type != "System.IConvertible" ||
        !timeout_class(module, iface, "System", "IConvertible", 0x1000a1) || module.classes.at(iface).generic ||
        slot.calling_convention != 0x20 || slot.flags != 0x5c6 || slot.impl_flags || slot.il_size ||
        t.get(6, row, 0) || t.get(6, row, 1) || t.get(6, row, 2) != slot.flags ||
        t.string(t.get(6, row, 3)) != slot.name || !contract(module, slot, result)) return nullptr;

    const auto* selected = explicit_box_method(module, slot, owner);
    LinkedSignature projected;
    if (!selected || !implementation(module, *selected, projected) || projected.result != result) return nullptr;
    return selected;
}

const Method* target(const LinkedFunction& body, const Method& slot) {
    if (slot.name != body.function.method->name) return nullptr;
    // The verifier separately proves that the receiver on every incoming
    // stack is this box. Ambiguous box sources require a dynamic dispatch.
    uint32_t owner = 0;
    for (const auto& ins : body.function.code) {
        if (ins.op != 0x8c) continue;
        LinkedEdge checked;
        if (owner || !box(body, ins.operand, checked)) return nullptr;
        owner = ins.operand;
    }
    if (!owner) return nullptr;
    return resolve(*body.module, slot, owner, body.slots.result);
}

// Numeric overloads may use ordinary locals for range checks and rounding.
// Replay the declaration and the same module's actual local signature.
bool conversion_body(const Module& module, const Method& method, const Function& fn) {
    if (!method.local_count)
        return fn.locals.empty() && timeout_declaration(module, method, 0x96, 0);
    const auto& t = module.tables;
    const auto row = method.token & 0xffffffu;
    const auto range = t.blob(t.get(6, row, 4));
    return linked_core_module(module) && &definition(module.image, method.token) == &method &&
        !method.has_sections && method.il_size && method.local_signature >> 24 == 0x11 &&
        !method.impl_flags && method.flags == 0x96 && !method.calling_convention &&
        t.get(6, row, 0) && !t.get(6, row, 1) && t.get(6, row, 2) == method.flags &&
        t.string(t.get(6, row, 3)) == method.name && range.offset == method.signature_offset &&
        range.size == method.signature_size && fn.locals.size() == method.local_count &&
        fn.locals == module.locals(method);
}

// The evaluation stack projects Boolean, Char and Int32 to I4. Preserve
// their distinct CLI tags when following a value-type implementation into
// its actual Convert overload, even on replay of an already linked graph.
bool conversion(const LinkedFunction& body, const Instruction& ins, const LinkedEdge& edge, const Method& method) {
    const auto& module = *body.module;
    const auto* target = edge.target;
    const auto* result = scalar(body.slots.result);
    if (!result || !target || edge.kind != LinkedKind::Call || edge.exception || edge.service ||
        ins.op != 0x28 || ins.constraint || ins.operand != method.token || target->module != &module ||
        target->function.method != &method || target->function.origin != &module.image ||
        target->scope.image != &module.image || target->scope.entry != method.token ||
        method.type != "System.Convert" || method.name != result->operation ||
        module.owners.at(method.token) != target->function.owner ||
        !timeout_class(module, target->function.owner, "System", "Convert", 0x100181) ||
        !conversion_body(module, method, target->function) || !parameter(module, method) ||
        !target->arguments.empty() || target->receiver != Type{} || target->borrow ||
        target->slots.readonly_parameters || target->slots.out_parameters) return false;
    for (const auto& type : types) {
        if (type.box != body.boxed_kind()) continue;
        const auto blob = signature(module.image, method);
        LinkedSignature expected;
        return blob == Bytes{0, 1, result->tag, type.tag} && linked_signature(blob, 0, false, expected) &&
            target->slots.parameters == expected.parameters && target->slots.result == expected.result &&
            indirect::equal(expected.signature, edge.signature) &&
            indirect::equal(expected.signature, target->function.signature) &&
            indirect::equal(expected.signature, target->slots.signature);
    }
    return false;
}

// An application MemberRef can be shared by several different box
// instructions. Resolve its interface and provider TypeRefs in the caller,
// then close the dispatch set over the forwarded primitive references.
std::vector<LinkedTarget> overrides(LinkedModules& modules, const Module& source, uint32_t member,
                                    const MemberIdentity& ref) {
    const auto& t = source.tables;
    const auto row = member & 0xffffffu;
    if (member >> 24 != 10 || !row || row > t.count(10) || !linked_convertible_member(ref))
        unsupported("invalid linked interface member");
    const auto parent = t.get(10, row, 0);
    const auto result = ref.signature[2];
    uint32_t iface = 0, provider = 0, param = 0;
    Shape shape(source, t.blob(t.get(10, row, 2)));
    if ((parent & 7u) != 1 || t.string(t.get(10, row, 1)) != ref.name ||
        !shape.take({0x20, 1, result, 0x12}) || !shape.type_ref(param) || !shape.end())
        unsupported("invalid linked interface signature");
    const auto* core = modules.runtime_definition(source, 0x01000000u | (parent >> 3), iface);
    if (!core || !linked_core_module(*core) || modules.runtime_definition(source, param, provider) != core ||
        !timeout_class(*core, iface, "System", "IConvertible", 0x1000a1) ||
        !timeout_class(*core, provider, "System", "IFormatProvider", 0x1000a1))
        unsupported("invalid linked interface forwarding");
    const auto& tables = core->tables;
    const auto owner = iface & 0xffffffu;
    const auto end = owner == tables.count(2) ? tables.count(6) + 1 : tables.get(2, owner + 1, 5);
    const Method* slot = nullptr;
    for (auto i = tables.get(2, owner, 5); i < end; ++i) {
        const auto& method = definition(core->image, 0x06000000u | i);
        if (method.name != ref.name) continue;
        if (slot || core->owners.at(method.token) != iface || !contract(*core, method, result, provider))
            unsupported("ambiguous linked interface declaration");
        slot = &method;
    }
    if (!slot) unsupported("missing linked interface declaration");

    std::vector<LinkedTarget> targets;
    for (const auto& type : types) {
        uint32_t declared = 0;
        for (uint32_t i = 1; i <= t.count(1); ++i) {
            if (t.string(t.get(1, i, 1)) != type.type.substr(7) || !runtime_type(source, i, type.type.substr(7)))
                continue;
            uint32_t actual = 0;
            if (modules.runtime_definition(source, 0x01000000u | i, actual) != core ||
                (declared && declared != actual) || !storage(*core, actual, type))
                unsupported("invalid primitive forwarding");
            declared = actual;
        }
        if (!declared) continue;
        const auto* method = resolve(*core, *slot, declared, result);
        if (!method) unsupported("missing explicit interface implementation");
        targets.push_back({&core->image, method, {}});
    }
    if (targets.empty()) unsupported("no supported interface receivers");
    return targets;
}

}  // namespace convertible
