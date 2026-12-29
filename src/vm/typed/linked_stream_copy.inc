// Included by linked_scalar.cpp. Signatures with a Stream parameter are
// authenticated against the declaring TypeDef, including in static helpers.
bool stream_definition(const Module& module, uint32_t token, std::string_view name, uint32_t flags) {
    const auto row = token & 0xffffffu;
    const auto& t = module.tables;
    return token >> 24 == 2 && row && row <= t.count(2) && t.get(2, row, 0) == flags &&
        t.string(t.get(2, row, 1)) == name && t.string(t.get(2, row, 2)) == "System.IO" &&
        !module.classes.at(token).generic && !module.classes.at(token).enclosing;
}

uint32_t stream_implementation(const Module& module, uint32_t base) {
    if (!stream_definition(module, base, "Stream", 0x100081)) return 0;
    uint32_t owner = 0;
    for (const auto& entry : module.classes) {
        if (entry.second.base != base || !stream_definition(module, entry.first, "MemoryStream", 0x100001))
            continue;
        if (owner) return 0;
        owner = entry.first;
    }
    return owner;
}

#include "vm/typed/linked_stream_overrides.inc"

bool stream_base_signature(const Module& module, const Method& method, LinkedSignature& slots) {
    if (method.type != "System.IO.Stream" || !linked_core_module(module) || method.impl_flags ||
        !method.il_size || method.has_sections) return false;
    const auto owner = module.owners.at(method.token);
    if (!stream_definition(module, owner, "Stream", 0x100081)) return false;
    if (method.name == "GetCopyBufferSize") {
        if (method.flags != 0x81 || method.parameter_count || method.calling_convention != 0x20 ||
            method.local_count != 4 || method.local_signature >> 24 != 17 ||
            blob(module, 17, method.local_signature & 0xffffffu, 0) != Bytes{7, 4, 8, 10, 10, 10} ||
            signature(module.image, method) != Bytes{0x20, 0, 8}) return false;
        slots = {{{Kind::I32}, {}, true}, 8, {}};
        return true;
    }
    const bool check = method.name == "ValidateCopyToArguments";
    if ((!check && method.name != "CopyTo") || method.flags != (check ? 0x94u : 0x86u) ||
        method.calling_convention != (check ? 0u : 0x20u) || method.local_count ||
        method.parameter_count != (check ? 2u : 1u)) return false;
    using E = metadata::ElementType;
    const auto sig = metadata::read_method_signature(module.pe, module.tables, method.token);
    const auto& a = sig.signature.children;
    if (sig.generic_arity || a.size() != (check ? 3u : 2u) || a[0].kind != E::Void ||
        a[1].kind != E::Class || !a[1].children.empty() || a[1].type_token != owner ||
        (check && a[2].kind != E::I4)) return false;
    slots = {{{}, {io_record::stream_type}, !check}, 1, {0x12}};
    if (check) {
        slots.signature.parameters.push_back({Kind::I32});
        slots.parameters.push_back(8);
    }
    return true;
}

bool core_slot(const Module&, const metadata::TypeNode&, std::string_view, uint32_t);

bool runtime_comparison(const Module& module, const Method& method, LinkedSignature& slots) {
    if (method.type != "System.Type" || (method.name != "op_Equality" && method.name != "op_Inequality") ||
        method.flags != 0x896 || method.impl_flags || method.calling_convention || !method.il_size ||
        method.local_count || method.has_sections || method.parameter_count != 2 || !linked_core_module(module))
        return false;
    const auto sig = metadata::read_method_signature(module.pe, module.tables, method.token);
    const auto& a = sig.signature.children;
    using E = metadata::ElementType;
    if (sig.generic_arity || a.size() != 3 || a[0].kind != E::Boolean ||
        a[1].kind != E::Class || a[2].kind != E::Class || a[1].type_token != module.owners.at(method.token) ||
        a[1].type_token != a[2].type_token || !core_slot(module, a[1], "Type", 0x100081) ||
        !a[2].children.empty()) return false;
    slots = {{{Kind::I32}, {{Kind::RuntimeType}, {Kind::RuntimeType}}, false}, 2, {0x12, 0x12}};
    return true;
}

namespace stream_async {
bool write_slot(const Module& module, const Method& slot);
}

// Runtime type handles stay module-local. Only the exact VM-owned stream
// receiver can produce one, and ordinary managed equality operators still run.
bool stream_type_edge(const LinkedFunction& body, const Instruction& ins, LinkedEdge& edge) {
    const auto& method = *body.function.method;
    const bool copy = (body.async_copy_override() && !body.null_stream_receiver()) || (body.stream_transfer() &&
        method.type == "System.IO.MemoryStream" && method.name == "CopyTo");
    const bool exact = copy || body.span_transfer();
    const bool compare = method.type == "System.Type" && method.name == "op_Equality";
    if ((!exact && !compare && !body.copy_validator() && !body.sync_factory()) || !valid_linked_internal(body) ||
        ins.constraint || ins.tail || ins.alignment || ins.is_volatile || ins.read_only) return false;
    const auto& module = *body.module;
    const auto token = ins.operand;
    const auto owner = body.function.owner;
    const Type runtime{Kind::RuntimeType}, handle{Kind::TypeHandle};
    if (body.sync_factory()) {
        if (ins.op != 0x75 || !nested_stream_type(module, token, "SyncStream") ||
            module.classes.at(token).base != owner) return false;
        edge.kind = LinkedKind::StreamInstance;
        edge.signature = {io_record::stream_type, {io_record::stream_type}, false};
        return true;
    }
    if (ins.op == 0xd0 && exact && token == owner) {
        edge.kind = LinkedKind::TypeLiteral;
        edge.signature.result = handle;
        return true;
    }
    if (ins.op == 0x75 && body.async_copy_override() && token == owner) {
        edge.kind = LinkedKind::StreamInstance;
        edge.signature = {io_record::memory_stream, {io_record::stream_type}, false};
        return true;
    }
    if (ins.op == 0x75 && compare && token >> 24 == 2) {
        metadata::TypeNode type{};
        type.type_token = token;
        if (!core_slot(module, type, "RuntimeType", 0x100100)) return false;
        edge.kind = LinkedKind::RuntimeTypeCast;
        edge.signature = {runtime, {runtime}, false};
        return true;
    }
    if ((ins.op != 0x28 && ins.op != 0x6f) || token >> 24 != 6) return false;
    const auto& target = definition(module.image, token);
    const auto& name = target.name;
    if (target.impl_flags || target.token != token) return false;
    const auto sig = metadata::read_method_signature(module.pe, module.tables, token);
    const auto& a = sig.signature.children;
    if (sig.generic_arity || a.empty()) return false;
    using E = metadata::ElementType;
    const auto is_type = [&](size_t i) {
        return a[i].kind == E::Class && core_slot(module, a[i], "Type", 0x100081);
    };
    if (target.type == "System.Object" && name == "GetType" && (exact || body.copy_validator()) &&
        ins.op == (exact ? 0x28u : 0x6fu) && target.flags == 0x86 && target.il_size &&
        a.size() == 1 && is_type(0)) {
        const auto type = exact ? owner : body.stream_route == StreamRoute::NullSink ?
            null_stream_implementation(module, owner) : stream_implementation(module, owner);
        if (!type) return false;
        edge.data = {type};
        edge.kind = LinkedKind::ObjectType;
        edge.signature = {runtime, {exact ? io_record::memory_stream : io_record::stream_type}, false};
    } else if (exact && target.type == "System.Type" && name == "GetTypeFromHandle" && target.flags == 0x96 &&
               ins.op == 0x28 && target.il_size && a.size() == 2 && is_type(0) &&
               a[1].kind == E::ValueType && core_slot(module, a[1], "RuntimeTypeHandle", 0x100109)) {
        edge.kind = LinkedKind::TypeFromHandle;
        edge.signature = {runtime, {handle}, false};
    } else if (body.copy_validator() && target.type == "System.Reflection.MemberInfo" && name == "get_Name" &&
               ins.op == 0x6f && target.flags == 0xdc6 && !target.il_size &&
               signature(module.image, target) == Bytes{0x20, 0, 14}) {
        edge.kind = LinkedKind::TypeName;
        edge.signature = {{Kind::String}, {runtime}, false};
    } else if (exact && ins.op == 0x28 && target.type == "System.IO.Stream" && name == method.name &&
               module.owners.at(token) == module.classes.at(owner).base && target.flags == 0x1c6 &&
               target.il_size && signature(module.image, target) == signature(module.image, method)) {
        // Only the precise MemoryStream receiver enters this graph. The base
        // implementation uses ArrayPool and must not re-enter the override.
        edge.kind = LinkedKind::UnsupportedBranch;
        edge.signature = body.function.signature;
        edge.signature.instance = false;
        edge.signature.parameters.insert(edge.signature.parameters.begin(), io_record::memory_stream);
    } else if (body.async_copy_override() && body.stream_route != StreamRoute::NullSink && ins.op == 0x6f &&
               module.owners.at(token) == module.classes.at(owner).base && stream_async::write_slot(module, target)) {
        // The NullStream sink binds the actual WriteAsync slot. The
        // MemoryStream sink instead takes the synchronous Write branch.
        edge.kind = LinkedKind::UnsupportedBranch;
        edge.signature = {{Kind::TaskValue}, {io_record::stream_type, {Kind::ByteArray}, {Kind::I32},
                                              {Kind::I32}, {Kind::CancelToken}}, false};
    } else if (compare && ins.op == 0x6f && target.type == "System.Type" && name == "Equals" &&
               target.flags == 0x1c6 && target.il_size && a.size() == 2 && a[0].kind == E::Boolean && is_type(1)) {
        edge.kind = LinkedKind::UnsupportedBranch;
        edge.signature = {{Kind::I32}, {runtime, runtime}, false};
    } else return false;
    edge.service = &target;
    return true;
}
