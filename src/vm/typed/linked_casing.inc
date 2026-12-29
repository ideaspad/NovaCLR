// Included by linked_span.cpp. Only the host's invariant profile has a
// globalization backend. The two getters still execute in CoreLib. Project
// the readonly Settings field, and refuse ICU/NLS calls if IL reaches them.
namespace {

bool globalization_mode(const Module& module, uint32_t type) {
    return top_level(module, type, "System.Globalization", "GlobalizationMode", 0x100180u, "Object");
}

bool globalization_settings(const Module& module, uint32_t type) {
    const auto found = module.classes.find(type);
    if (found == module.classes.end() || !named(module, type, "", "Settings")) return false;
    const auto& cls = found->second;
    return !cls.generic && cls.attributes == 0x100183u && named(module, cls.base, "System", "Object") &&
           globalization_mode(module, cls.enclosing);
}

bool text_info(const Module& module, uint32_t type) {
    return top_level(module, type, "System.Globalization", "TextInfo", 0x100101u, "Object");
}

bool invariant_case_name(std::string_view name) {
    return name == "ToLowerInvariant" || name == "ToUpperInvariant";
}

bool casing_signature(const Module& module, const Method& method, LinkedSignature& slots) {
    if (method.type != "System.Globalization.TextInfo" &&
        method.type != "System.Globalization.InvariantModeCasing" &&
        method.type != "System.Globalization.GlobalizationMode" &&
        method.type != "System.Globalization.GlobalizationMode+Settings") return false;
    if (method.calling_convention || method.has_sections || !method.il_size || method.local_signature ||
        method.local_count || !linked_core_module(module)) return false;
    const auto type = owner(module, method);
    Slots sig(module, {method.signature_offset, method.signature_size});
    if (method.name == "get_Invariant") {
        if (method.parameter_count || method.flags != 0x893u || method.impl_flags ||
            (!globalization_mode(module, type) && !globalization_settings(module, type)) ||
            !sig.take({0, 0, 2}) || !sig.end()) return false;
        slots = {{{Kind::I32}, {}, false}, 2, {}};
        return true;
    }
    if (method.parameter_count != 1 || method.impl_flags != 0x100u ||
        !sig.take({0, 1, 3, 3}) || !sig.end()) return false;
    if (text_info(module, type)) {
        if ((!invariant_case_name(method.name) && method.name != "ToLowerAsciiInvariant" &&
             method.name != "ToUpperAsciiInvariant") ||
            method.flags != (method.name == "ToLowerAsciiInvariant" ? 0x91u : 0x93u)) return false;
    } else if (method.flags != 0x93u || (method.name != "ToLower" && method.name != "ToUpper") ||
               !top_level(module, type, "System.Globalization", "InvariantModeCasing", 0x100180u, "Object"))
        return false;
    slots = {{{Kind::I32}, {{Kind::I32}}, false}, 3, {3}};
    return true;
}

}  // namespace

bool linked_casing_service(const LinkedFunction& body, const Instruction& ins, LinkedEdge& edge) {
    if (!body.module || !body.function.method || !linked_core_module(*body.module)) return false;
    const auto& module = *body.module;
    const auto& source = *body.function.method;
    const auto type = body.function.owner;
    const bool mode = source.name == "get_Invariant" && globalization_settings(module, type);
    const bool rune = source.type == "System.Text.Rune";
    if (!mode && (!invariant_case_name(source.name) || (!rune && !text_info(module, type)))) return false;
    if (!valid_linked_internal(body)) return false;
    const auto row = ins.operand & rid_mask;
    if (ins.op == 0x7e) {
        const auto& t = module.tables;
        const auto field = module.owners.find(ins.operand);
        if (ins.operand >> 24 != 4 || !row || row > t.count(4) || field == module.owners.end()) return false;
        const auto name = t.string(t.get(4, row, 1));
        Slots sig(module, t.blob(t.get(4, row, 2)));
        if (mode) {
            if (field->second != type || name != "<Invariant>k__BackingField" ||
                t.get(4, row, 0) != 0x31u || !sig.take({6, 2}) || !sig.end()) return false;
            edge.kind = LinkedKind::GlobalizationMode;
            edge.signature.result = {Kind::I32};
        } else {
            if (!text_info(module, field->second) || name != "Invariant" || t.get(4, row, 0) != 0x33u ||
                !sig.take({6, 0x12}) || sig.definition() != field->second || !sig.end()) return false;
            edge.kind = LinkedKind::UnsupportedBranch;
            edge.signature.result = invariant_text_info;
        }
        return true;
    }
    if (mode || ins.operand >> 24 != 6 || !row || row > module.image.methods.size()) return false;
    const auto& target = module.image.methods[row - 1];
    if (owner(module, target) != type || target.impl_flags || target.has_sections || !target.il_size ||
        target.token != ins.operand) return false;
    Slots sig(module, {target.signature_offset, target.signature_size});
    if (rune) {
        if (ins.op != 0x28 || target.name != "ChangeCaseCultureAware" || target.flags != 0x91u ||
            target.parameter_count != 3 || target.calling_convention ||
            !sig.take({0, 3, 0x11}) || sig.definition() != type || !sig.take({0x11}) ||
            sig.definition() != type || !sig.take({0x12}) || !text_info(module, sig.definition()) ||
            !sig.take({2}) || !sig.end()) return false;
        edge.signature = {{Kind::Rune}, {{Kind::Rune}, invariant_text_info, {Kind::I32}}, false};
    } else {
        if (ins.op != 0x6f || target.name != "ChangeCase" || target.flags != 0x81u ||
            target.parameter_count != 2 || target.calling_convention != 0x20 ||
            !sig.take({0x20, 2, 3, 3, 2}) || !sig.end()) return false;
        edge.signature = {{Kind::I32}, {invariant_text_info, {Kind::I32}, {Kind::I32}}, false};
    }
    edge.kind = LinkedKind::UnsupportedBranch;
    edge.service = &target;
    return true;
}
