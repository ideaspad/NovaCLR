// Included by linked_scalar.cpp. Constructor calls retain the concrete
// exception allocated by newobj, including through a direct base call.
// Only the public empty and string overloads of these application-visible
// types have a checked CoreLib constructor graph. The message and HRESULT
// come from the actual IL, including any intervening base constructor.
struct ExceptionConstructor {
    std::string_view name;
    std::string_view base;
    std::string_view resource;
};

const ExceptionConstructor* application_exception(std::string_view type) {
    static constexpr ExceptionConstructor constructors[] = {
        {"InvalidOperationException", "SystemException", "get_Arg_InvalidOperationException"},
        {"ArithmeticException", "SystemException", "get_Arg_ArithmeticException"},
        {"OverflowException", "ArithmeticException", "get_Arg_OverflowException"},
        {"DivideByZeroException", "ArithmeticException", "get_Arg_DivideByZero"},
        {"FormatException", "SystemException", "get_Arg_FormatException"},
        {"ArgumentException", "SystemException", "get_Arg_ArgumentException"},
        {"NullReferenceException", "SystemException", "get_Arg_NullReferenceException"},
        {"NotSupportedException", "SystemException", "get_Arg_NotSupportedException"},
    };
    if (type.substr(0, 7) != "System.") return nullptr;
    for (const auto& constructor : constructors)
        if (constructor.name == type.substr(7)) return &constructor;
    return nullptr;
}

bool exception_init_signature(const Module& module, const Method& method, LinkedSignature& result) {
    const bool setter = method.name == "set_HResult";
    if ((!setter && method.name != ".ctor") || method.calling_convention != 0x20 ||
        method.flags != (setter ? 0x886u : 0x1886u) || method.impl_flags || !method.il_size ||
        method.local_count || method.local_signature || method.has_sections || !linked_core_module(module))
        return false;
    const bool object = method.type == "System.Object";
    const bool root = method.type == "System.Exception";
    const bool system = method.type == "System.SystemException";
    const bool access = method.type == "System.UnauthorizedAccessException";
    const auto* application = application_exception(method.type);
    const bool io = method.type == "System.IO.IOException";
    const bool eof = method.type == "System.IO.EndOfStreamException";
    if (!object && !root && !system && !access && !io && !eof && !application) return false;
    const auto token = module.owners.at(method.token);
    const auto& type = module.classes.at(token);
    if (io || eof) {
        if (!stream_definition(module, token, eof ? "EndOfStreamException" : "IOException", 0x102001) ||
            (eof ? !stream_definition(module, type.base, "IOException", 0x102001)
                 : !local_system_type(module, type.base, "SystemException"))) return false;
    } else if (type.attributes != 0x102001u ||
               !local_system_type(module, token, std::string_view(method.type).substr(7)) ||
               (object ? type.base != 0 : !local_system_type(module, type.base, application ? application->base :
                       root ? "Object" : system ? "Exception" : "SystemException")))
        return false;
    const auto sig = signature(module.image, method);
    if (setter) {
        if (!root || method.parameter_count != 1 || sig != Bytes{0x20, 1, 1, 8}) return false;
        result = {{{}, {{Kind::I32}}, true}, 1, {8}};
    } else if (method.parameter_count == 0) {
        if ((!object && !root && !system && !application) || sig != Bytes{0x20, 0, 1}) return false;
        result = {{{}, {}, true}, 1, {}};
    } else if (method.parameter_count == 1) {
        if (object || sig != Bytes{0x20, 1, 1, 14}) return false;
        result = {{{}, {{Kind::String}}, true}, 1, {14}};
    } else if (method.parameter_count == 2) {
        if (!root && !system && !application) return false;
        Shape shape(module, {method.signature_offset, method.signature_size});
        uint32_t ex_token = 0;
        if (!shape.take({0x20, 2, 1, 14, 0x12}) || !shape.type_def(ex_token) || !shape.end() ||
            !local_system_type(module, ex_token, "Exception")) return false;
        result = {{{}, {{Kind::String}, {Kind::Exception, ex_token}}, true}, 1, {14, 0x12}};
    } else {
        return false;
    }
    return true;
}

bool exception_init_owner(const LinkedFunction& body, const Method& callee, uint32_t op) {
    const auto& module = *body.module;
    const auto& caller = *body.function.method;
    const auto owner = module.owners.at(callee.token);
    if (op == 0x73)
        return ((body.exposes_buffer() && callee.type == "System.UnauthorizedAccessException") ||
                (body.end_of_file_helper() && caller.name == "CreateEndOfFileException" &&
                 callee.type == "System.IO.EndOfStreamException")) &&
               callee.name == ".ctor" && callee.parameter_count == 1;
    if (op != 0x28 || !body.exception_initializer() || caller.name != ".ctor") return false;
    const auto base = module.classes.at(body.function.owner).base;
    const auto* application = application_exception(caller.type);
    if (callee.name == "set_HResult") {
        if (callee.type != "System.Exception" || caller.type == "System.Exception") return false;
        // EndOfStreamException and OverflowException each have one more
        // checked ancestor before SystemException.
        const bool intermediate = caller.type == "System.IO.EndOfStreamException" ||
            (application && application->base == "ArithmeticException");
        const auto parent = intermediate ? module.classes.at(base).base : base;
        return parent == owner || (local_system_type(module, parent, "SystemException") &&
                                   module.classes.at(parent).base == owner);
    }
    if (callee.name != ".ctor") return false;
    if (caller.type == "System.Exception" && (caller.parameter_count == 1 || caller.parameter_count == 2))
        return owner == body.function.owner && callee.parameter_count == 0;
    if (caller.type == "System.SystemException" && caller.parameter_count == 0)
        return owner == base && callee.parameter_count == 1;
    // Parameterless overloads pass a default SR string to the immediate base.
    // 1-arg and 2-arg overloads forward the exact same arity to the immediate base.
    if (application) return owner == base && callee.parameter_count == (caller.parameter_count ? caller.parameter_count : 1u);
    return owner == base && caller.parameter_count == callee.parameter_count;
}

// The application MemberRef and the CoreLib MethodDef live in different
// token spaces. Resolve the TypeRef through the owning registry, including
// any facade. Never use the caller's RID as an index into CoreLib.
bool application_exception_reference(const LinkedFunction& caller, const Instruction& ins,
                                     MemberIdentity& reference) {
    if (!caller.module || !caller.bindings || !caller.function.method ||
        caller.function.origin != &caller.module->image || caller.function.signature.instance ||
        !linked_static_body(*caller.function.method) || linked_core_module(*caller.module) ||
        ins.op != 0x73 || (ins.operand >> 24) != 10 || ins.constraint || ins.tail ||
        ins.is_volatile || ins.read_only || ins.alignment) return false;
    const auto& source = *caller.module;
    if (metadata::read_member_identity(source.pe, source.tables, ins.operand, reference) ||
        reference.name != ".ctor") return false;
    const bool zero_or_one = reference.signature == Bytes{0x20, 0, 1} ||
                             reference.signature == Bytes{0x20, 1, 1, 14};
    bool two_arg = false;
    if (!zero_or_one) {
        Shape s(source, source.tables.blob(source.tables.get(10, ins.operand & 0xffffffu, 2)));
        two_arg = s.take({0x20, 2, 1, 14, 0x12}) && s.runtime("Exception", "System") && s.end();
    }
    if (!zero_or_one && !two_arg) return false;
    const auto* application = application_exception(reference.type);
    const std::string_view short_name = application ? application->name :
        reference.type == "System.Exception" ? std::string_view("Exception") :
        reference.type == "System.SystemException" ? std::string_view("SystemException") : std::string_view{};
    const auto parent = source.tables.get(10, ins.operand & 0xffffffu, 0);
    return !short_name.empty() && (parent & 7u) == 1 && runtime_type(source, parent >> 3, short_name);
}

LinkedTarget application_exception_target(const LinkedFunction& caller, const Instruction& ins) {
    MemberIdentity reference;
    if (!application_exception_reference(caller, ins, reference)) return {};
    const auto& source = *caller.module;
    const auto parent = source.tables.get(10, ins.operand & 0xffffffu, 0);
    uint32_t owner = 0;
    const auto* core = caller.bindings->runtime_definition(source, 0x01000000u | (parent >> 3), owner);
    const auto* application = application_exception(reference.type);
    const std::string_view short_name = application ? application->name :
        reference.type == "System.Exception" ? std::string_view("Exception") :
        reference.type == "System.SystemException" ? std::string_view("SystemException") : std::string_view{};
    if (!core || core == &source || !linked_core_module(*core) || short_name.empty() ||
        !local_system_type(*core, owner, short_name))
        throw ParseError{4, 0, "invalid exception constructor owner"};
    const uint32_t want_params = reference.signature.size() >= 2 ? reference.signature[1] : 0u;
    const auto& t = core->tables;
    const auto row = owner & 0xffffffu;
    const auto first = t.get(2, row, 5);
    const auto end = row == t.count(2) ? t.count(6) + 1 : t.get(2, row + 1, 5);
    if (!first || first > end || end > t.count(6) + 1)
        throw ParseError{3, 0, "invalid exception method range"};
    const Method* method = nullptr;
    for (auto i = first; i < end; ++i) {
        const auto& candidate = definition(core->image, 0x06000000u | i);
        if (candidate.name != reference.name || candidate.parameter_count != want_params) continue;
        LinkedSignature slots;
        if (candidate.parameter_count != 2 && signature(core->image, candidate) != reference.signature) continue;
        if (!exception_init_signature(*core, candidate, slots)) continue;
        if (method || candidate.token != (0x06000000u | i) || candidate.type != reference.type ||
            core->owners.at(candidate.token) != owner)
            throw ParseError{4, candidate.signature_offset, "ambiguous or invalid exception constructor"};
        method = &candidate;
    }
    if (!method) throw ParseError{4, 0, "missing exception constructor"};
    return {&core->image, method, {}};
}

bool exception_init_field(const LinkedFunction& body, const Instruction& ins, LinkedEdge& edge) {
    if (ins.op != 0x7d || ins.operand >> 24 != 4 || !valid_linked_internal(body)) return false;
    const auto& method = *body.function.method;
    if (method.type != "System.Exception") return false;
    const auto& module = *body.module;
    const auto& t = module.tables;
    const auto owner = body.function.owner & 0xffffffu;
    const auto first = t.get(2, owner, 4);
    const auto last = owner == t.count(2) ? t.count(4) + 1 : t.get(2, owner + 1, 4);
    const auto row = ins.operand & 0xffffffu;
    if (!first || row < first || row >= last || last > t.count(4) + 1) return false;
    const auto field = t.string(t.get(4, row, 1));
    const bool setter = method.name == "set_HResult";
    const bool message = !setter && (method.parameter_count == 1 || method.parameter_count == 2) && field == "_message";
    const bool inner = !setter && method.parameter_count == 2 && field == "_innerException";
    const bool code = !setter && method.parameter_count == 0 && field == "_xcode";
    const bool result = (setter || !method.parameter_count) && field == "_HResult";
    if (!message && !inner && !code && !result) return false;
    const uint32_t expected_flags = message ? 3u : (code || inner) ? 0x21u : 1u;
    if (t.get(4, row, 0) != expected_flags) return false;
    if (inner) {
        Shape fs(module, t.blob(t.get(4, row, 2)));
        uint32_t ex_tok = 0;
        if (!fs.take({6, 0x12}) || !fs.type_def(ex_tok) || !fs.end() || ex_tok != body.function.owner) return false;
    } else if (blob(module, 4, row, 2) != (message ? Bytes{6, 14} : Bytes{6, 8})) {
        return false;
    }
    for (auto i = first; i < last; ++i) {
        if (i != row && t.string(t.get(4, i, 1)) == field) return false;
    }
    edge.kind = LinkedKind::StoreField;
    edge.field = message ? LinkedField::ExceptionMessage :
        inner ? LinkedField::ExceptionInner :
        code ? LinkedField::ExceptionCode : LinkedField::ExceptionResult;
    const Type val_type = message ? Type{Kind::String} :
        inner ? body.function.signature.parameters.at(1) : Type{Kind::I32};
    edge.signature = {{}, {body.receiver, val_type}, false};
    return true;
}
