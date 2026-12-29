// Boundaries between the approved task IL and this invocation's existing
// cancellation, task and stream storage. The wrapper controls cancellation,
// the cache comparison, and exception handling in managed frames.
namespace stream_async {
using Op = LinkedTaskOp;
bool operation(LinkedEdge& edge, LinkedKind kind, Op op, Type result, std::initializer_list<Type> args,
               const Method* service = nullptr) {
    edge.kind = kind;
    edge.signature = {result, args, false};
    edge.service = service;
    edge.data = {static_cast<uint32_t>(op)};
    return true;
}

bool field(const LinkedFunction& body, const Instruction& ins, LinkedEdge& edge) {
    const auto& m = *body.module;
    const auto& t = m.tables;
    const auto row = ins.operand & 0xffffffu;
    const auto owner = m.owners.find(ins.operand);
    if (ins.operand >> 24 != 4 || !row || row > t.count(4) ||
        owner == m.owners.end() || owner->second != body.function.owner) return false;
    const auto flags = t.get(4, row, 0);
    const auto name = t.string(t.get(4, row, 1));
    Shape sig(m, t.blob(t.get(4, row, 2)));
    constexpr auto kind = LinkedKind::TaskField;
    uint32_t type = 0;
    if (ins.is_volatile) {
        uint32_t marker = 0;
        if (body.receiver != Type{Kind::CancelSource} || ins.op != 0x7b || name != "_state" ||
            flags != 1 || !sig.take({6, 0x1f}) || !sig.type_def(marker) ||
            !named(m, marker, "System.Runtime.CompilerServices", "IsVolatile", 0x100181) ||
            !sig.take({0x11}) || !sig.type_def(type) || !sig.end()) return false;
        const auto& state = m.classes.at(type);
        return state.enclosing == body.function.owner && state.attributes == 0x103 &&
               t.string(t.get(2, type & 0xffffffu, 1)) == "States" &&
               operation(edge, kind, Op::State, integer, {body.receiver});
    }
    if (body.async_override()) {
        return body.function.method->name == "ReadAsync" && ins.op == 0x7c &&
               name == "_lastReadTask" && flags == 1 && sig.take({6, 0x11}) &&
               sig.type_def(type) && sig.end() && named(m, type, tasks, "CachedCompletedInt32Task", 0x100108) &&
               operation(edge, kind, Op::CacheAddress, linked_task_cache, {body.receiver});
    }
    if (body.receiver == linked_task_cache) {
        if (name != "_task" || flags != 1 || !sig.take({6}) || !task_type(sig, true) || !sig.end())
            return false;
        if (ins.op == 0x7d) return operation(edge, kind, Op::CacheWrite, {}, {linked_task_cache, task_int});
        return ins.op == 0x7b && operation(edge, kind, Op::CacheRead, task_int, {linked_task_cache});
    }
    if (body.receiver == Type{Kind::CancelAddress})
        return ins.op == 0x7b && name == "_source" && flags == 0x21 && sig.take({6, 0x12}) &&
               sig.type_def(type) && named(m, type, threading, "CancellationTokenSource", 0x100001) &&
               sig.end() && operation(edge, kind, Op::Source, {Kind::CancelSource}, {body.receiver});
    if (body.receiver.kind == Kind::Exception)
        return ins.op == 0x7b && name == "_cancellationToken" && flags == 0x81 &&
               sig.take({6}) && token_type(sig) && sig.end() &&
               operation(edge, kind, Op::Token, cancel, {body.receiver});
    uint32_t result = 0;
    return body.function.method->name == "get_CompletedTask" && ins.op == 0x7e &&
           name == "s_cachedCompleted" && flags == 0x33 && sig.take({6, 0x15, 0x12}) && sig.type_def(type) &&
           named(m, type, tasks, "Task`1", 0x100001, true) && sig.take({1, 0x11}) && sig.type_def(result) &&
           named(m, result, tasks, "VoidTaskResult", 0x100108) && sig.end() &&
           operation(edge, kind, Op::Completed, task, {});
}

bool initialize(const LinkedFunction& body, const Instruction& ins, LinkedEdge& edge) {
    if (body.function.locals.size() != 1) return false;
    const auto& m = *body.module;
    const auto row = ins.operand & 0xffffffu;
    constexpr auto kind = LinkedKind::TaskInitialize;
    if (body.function.method->name == "get_None")
        return ins.operand == body.function.owner && operation(edge, kind, Op::InitToken, {}, {{Kind::CancelAddress}});
    return body.function.method->name == "FromCanceled" && ins.operand >> 24 == 27 &&
           row && row <= m.tables.count(27) && blob(m, 27, row, 0) == Bytes{0x1e, 0} &&
           operation(edge, kind, Op::InitResult, {}, {{Kind::ByRef}});
}

// A closed Task<T> MemberRef must resolve uniquely to the matching method
// on the same approved TypeDef. Constructors here receive TResult = Int32.
const Method* task_member(const Module& m, uint32_t token, bool result) {
    const auto& t = m.tables;
    const auto row = token & 0xffffffu;
    if (token >> 24 != 10 || !row || row > t.count(10)) return nullptr;
    const auto owner = t.get(10, row, 0);
    const auto spec = owner >> 3;
    if ((owner & 7u) != 4u || !spec || spec > t.count(27)) return nullptr;
    Shape parent(m, t.blob(t.get(27, spec, 0)));
    uint32_t type = 0;
    if (!parent.take({0x15, 0x12}) || !parent.type_def(type) || !named(m, type, tasks, "Task`1", 0x100001, true) ||
        !(result ? parent.end({1, 8}) : parent.end({1, 0x1e, 0}))) return nullptr;
    const auto rid = type & 0xffffffu;
    const auto name = t.string(t.get(10, row, 1));
    if (name != (result ? "get_Result" : ".ctor")) return nullptr;
    const auto raw = blob(m, 10, row, 2);
    const auto end = rid == t.count(2) ? t.count(6) + 1 : t.get(2, rid + 1, 5);
    const Method* target = nullptr;
    for (auto i = t.get(2, rid, 5); i < end; ++i) {
        const auto& method = definition(m.image, 0x06000000u | i);
        if (method.name != name || signature(m.image, method) != raw) continue;
        if (target || m.owners.at(method.token) != type) return nullptr;
        target = &method;
    }
    if (target) {
        metadata::TypeNode word{};
        word.kind = metadata::ElementType::I4;
        metadata::validate_generic_method_constraints(m.pe, t, target->token, {word}, {});
    }
    return target;
}

bool service(const LinkedFunction& body, const Instruction& ins, LinkedEdge& edge) {
    const auto& m = *body.module;
    const auto& t = m.tables;
    const bool cached = body.receiver == linked_task_cache;
    const auto name = body.function.method->name;
    const bool read = body.null_stream_receiver() && body.async_override() && name == "ReadAsync";
    if (!cached && !read && name != "FromCanceled" && name != "FromException") return false;
    bool generic = false;
    const bool member = ins.operand >> 24 == 10;
    const auto* method = member ? task_member(m, ins.operand, cached) : method_definition(m, ins.operand, generic);
    if (!method || !method->il_size || method->has_sections ||
        method->impl_flags != (generic ? 0x100u : 0u)) return false;
    if (!member && !named(m, m.owners.at(method->token), tasks, "Task", 0x100001)) return false;
    Shape sig(m, t.blob(t.get(6, method->token & 0xffffffu, 4)));
    constexpr auto kind = LinkedKind::TaskService;
    if (cached || read) {
        if (read && member) return false;
        if (member)
            return ins.op == 0x6f && method->flags == 0x886 && sig.end({0x20, 0, 0x13, 0}) &&
                   operation(edge, kind, Op::Result, integer, {task_int}, method);
        if (ins.op != 0x28 || !generic || method->name != "FromResult" || method->flags != 0x96 ||
            !sig.take({0x10, 1, 1}) || !task_type(sig, true, true) || !sig.end({0x1e, 0})) return false;
        metadata::TypeNode word{};
        word.kind = metadata::ElementType::I4;
        metadata::validate_generic_method_constraints(m.pe, m.tables, method->token, {}, {word});
        return operation(edge, kind, Op::FromResult, task_int, {integer}, method);
    }
    if (generic) return false;
    const auto output = body.function.signature.result;
    const auto input = body.function.signature.parameters.front();
    if (ins.op == 0x73) {
        if (method->flags != 0x1883 || method->name != ".ctor" || member != (output == task_int)) return false;
        if (input.kind == Kind::Exception)
            return sig.end({0x20, 0, 1}) && operation(edge, kind, Op::Pending, output, {}, method);
        uint32_t options = 0;
        if (!(member ? sig.take({0x20, 4, 1, 2, 0x13, 0}) : sig.take({0x20, 3, 1, 2})) ||
            !sig.take({0x11}) || !sig.type_def(options) || !named(m, options, tasks, "TaskCreationOptions", 0x101) ||
            !token_type(sig) || !sig.end()) return false;
        return member ? operation(edge, kind, Op::Canceled, output, {integer, integer, integer, cancel}, method)
                      : operation(edge, kind, Op::Canceled, output, {integer, integer, cancel}, method);
    }
    if (ins.op != 0x6f || member || input.kind != Kind::Exception || method->flags != 0x83) return false;
    if (name == "FromException")
        return method->name == "TrySetException" && sig.end({0x20, 1, 2, 0x1c}) &&
               operation(edge, kind, Op::SetFault, integer, {output, input}, method);
    return method->name == "TrySetCanceled" && sig.take({0x20, 2, 2}) && token_type(sig) && sig.end({0x1c}) &&
           operation(edge, kind, Op::SetCanceled, integer, {output, cancel, input}, method);
}

bool slot(const LinkedFunction& body, const Instruction& ins, LinkedEdge& edge) {
    if (ins.constraint || ins.tail || ins.implementation || ins.alignment || ins.read_only) return false;
    if (ins.op == 0x7b || ins.op == 0x7c || ins.op == 0x7d || ins.op == 0x7e) return field(body, ins, edge);
    const bool read = body.null_stream_receiver() && body.async_override() &&
                      body.function.method->name == "ReadAsync";
    if ((!body.task_helper() && !read) || ins.is_volatile) return false;
    if (ins.op == 0xfe15) return initialize(body, ins, edge);
    return (ins.op == 0x28 || ins.op == 0x6f || ins.op == 0x73) && service(body, ins, edge);
}
}  // namespace stream_async
