// Stream+SyncStream inherits both FlushAsync slots from Stream. Its task
// delegate captures only the state argument and calls the synchronous slot.
namespace stream_work {
using stream_async::task;
using stream_async::cancel;
using stream_async::integer;
using stream_async::named;
using stream_async::tasks;
using Op = StreamWorkOp;
constexpr auto stream = io_record::stream_type;
constexpr Type factory{Kind::TaskService, 3}, scheduler{Kind::TaskService, 2};
// These opaque values have no public signature or native address.
using stream_work_slot::singleton;
using stream_work_slot::action;
using stream_work_slot::pointer;

bool class_slot(Shape& sig, std::string_view name, uint32_t flags, uint8_t tag = 0x12) {
    uint32_t token = 0;
    return sig.take({tag}) && sig.type_def(token) && named(sig.module(), token, tasks, name, flags);
}

bool action_type(Shape& sig, uint32_t& owner) {
    return sig.take({0x15, 0x12}) && sig.type_def(owner) &&
        named(sig.module(), owner, "System", "Action`1", 0x101, true) && sig.take({1, 0x1c});
}

bool closure_type(const Module& module, uint32_t token) {
    const auto it = module.classes.find(token);
    if (it == module.classes.end() || token >> 24 != 2) return false;
    const auto& cls = it->second;
    const auto& t = module.tables;
    const auto row = token & 0xffffffu;
    return !cls.generic && cls.attributes == 0x102103 && cls.enclosing &&
        stream_definition(module, cls.enclosing, "Stream", 0x100081) &&
        linked_time::named(module, cls.base, "Object") &&
        t.string(t.get(2, row, 2)).empty() && t.string(t.get(2, row, 1)) == "<>c";
}

bool delegate_type(Shape& sig) {
    uint32_t owner = 0;
    return sig.take({0x12}) && sig.type_def(owner) &&
        named(sig.module(), owner, "System", "Delegate", 0x100081);
}

bool worker(const Module& m, const Method& method, LinkedSignature& slots, Type& receiver) {
    if (!linked_core_module(m) || method.impl_flags || !method.il_size || method.has_sections ||
        method.local_signature || method.local_count) return false;
    const auto owner = m.owners.at(method.token);
    const auto& name = method.name;
    Shape sig(m, {method.signature_offset, method.signature_size});
    uint32_t action_owner = 0;
    if (method.type == "System.IO.Stream+<>c" && name == "<FlushAsync>b__38_0") {
        if (!closure_type(m, owner) || method.flags != 0x83 || !sig.end({0x20, 1, 1, 0x1c})) return false;
        receiver = singleton;
        slots = {{{}, {stream}, true}, 1, {0x1c}};
    } else if (method.type == "System.Threading.Tasks.TaskScheduler" && name == "get_Default") {
        if (!named(m, owner, tasks, "TaskScheduler", 0x100081) || method.flags != 0x896 ||
            !sig.take({0, 0}) || !class_slot(sig, "TaskScheduler", 0x100081) || !sig.end()) return false;
        slots = {{scheduler, {}, false}, 0x12, {}};
    } else if (method.type == "System.Threading.Tasks.TaskFactory" && name == "StartNew") {
        if (!named(m, owner, tasks, "TaskFactory", 0x100001) || method.flags != 0x86 ||
            !sig.take({0x20, 5}) || !stream_async::task_type(sig, false) || !action_type(sig, action_owner) ||
            !sig.take({0x1c}) || !stream_async::token_type(sig) ||
            !class_slot(sig, "TaskCreationOptions", 0x101, 0x11) ||
            !class_slot(sig, "TaskScheduler", 0x100081) || !sig.end()) return false;
        receiver = factory;
        slots = {{task, {action, stream, cancel, integer, scheduler}, true}, 0x12, {0x15, 0x1c, 0x11, 0x11, 0x12}};
    } else if (method.type == "System.Threading.Tasks.Task" && named(m, owner, tasks, "Task", 0x100001)) {
        if (name == "get_Factory") {
            if (method.flags != 0x896 || !sig.take({0, 0}) || !class_slot(sig, "TaskFactory", 0x100001) ||
                !sig.end()) return false;
            slots = {{factory, {}, false}, 0x12, {}};
        } else if (name == "get_InternalCurrent") {
            if (method.flags != 0x893 || !sig.take({0, 0}) || !stream_async::task_type(sig, false) ||
                !sig.end()) return false;
            slots = {{task, {}, false}, 0x12, {}};
        } else if (name == "InternalCurrentIfAttached") {
            if (method.flags != 0x93 || !sig.take({0, 1}) || !stream_async::task_type(sig, false) ||
                !class_slot(sig, "TaskCreationOptions", 0x101, 0x11) || !sig.end()) return false;
            slots = {{task, {integer}, false}, 0x12, {0x11}};
        } else if (name == "InternalStartNew") {
            if (method.flags != 0x93 || !sig.take({0, 7}) || !stream_async::task_type(sig, false) ||
                !stream_async::task_type(sig, false) || !delegate_type(sig) || !sig.take({0x1c}) ||
                !stream_async::token_type(sig) || !class_slot(sig, "TaskScheduler", 0x100081) ||
                !class_slot(sig, "TaskCreationOptions", 0x101, 0x11) ||
                !class_slot(sig, "InternalTaskOptions", 0x100, 0x11) || !sig.end()) return false;
            slots = {{task, {task, action, stream, cancel, scheduler, integer, integer}, false},
                     0x12, {0x12, 0x12, 0x1c, 0x11, 0x12, 0x11, 0x11}};
        } else return false;
    } else return false;
    return method.parameter_count == slots.parameters.size() &&
        method.calling_convention == (slots.signature.instance ? 0x20 : 0);
}

bool operation(LinkedEdge& edge, Op op, Type result, std::initializer_list<Type> args,
               const Method* service = nullptr) {
    edge.kind = LinkedKind::StreamWork;
    edge.data = {static_cast<uint32_t>(op)};
    edge.signature = {result, args, false};
    edge.service = service;
    return true;
}

bool field(const LinkedFunction& body, const Instruction& ins, LinkedEdge& edge) {
    const auto& m = *body.module;
    const auto& t = m.tables;
    const auto rid = ins.operand & 0xffffffu;
    const auto it = m.owners.find(ins.operand);
    if (ins.operand >> 24 != 4 || !rid || rid > t.count(4) || it == m.owners.end()) return false;
    const auto flags = t.get(4, rid, 0);
    const auto name = t.string(t.get(4, rid, 1));
    Shape sig(m, t.blob(t.get(4, rid, 2)));
    if (!sig.take({6})) return false;
    const auto& method = *body.function.method;
    if (body.synchronized_flush()) {
        const auto type = it->second;
        if (!closure_type(m, type) || m.classes.at(type).enclosing != body.function.owner) return false;
        uint32_t owner = 0;
        if (name == "<>9")
            return flags == 0x36 && ins.op == 0x7e && sig.take({0x12}) && sig.type_def(owner) &&
                owner == type && sig.end() && operation(edge, Op::Closure, singleton, {});
        if (name != "<>9__38_0" || flags != 0x16 || !action_type(sig, owner) || !sig.end()) return false;
        return ins.op == 0x7e ? operation(edge, Op::Cached, action, {}) :
            ins.op == 0x80 && operation(edge, Op::Publish, {}, {action});
    }
    if (it->second != body.function.owner || ins.op != 0x7e) return false;
    if (method.name == "get_Factory" && name == "<Factory>k__BackingField" && flags == 0x31)
        return class_slot(sig, "TaskFactory", 0x100001) && sig.end() && operation(edge, Op::Factory, factory, {});
    if (method.name == "get_Default" && name == "s_defaultTaskScheduler" && flags == 0x31)
        return class_slot(sig, "TaskScheduler", 0x100081) && sig.end() &&
               operation(edge, Op::Scheduler, scheduler, {});
    return method.name == "get_InternalCurrent" && name == "t_currentTask" && flags == 0x13 &&
        stream_async::task_type(sig, false) && sig.end() && operation(edge, Op::Current, task, {});
}

const Method* action_ctor(const Module& m, uint32_t token) {
    const auto& t = m.tables;
    const auto row = token & 0xffffffu;
    if (token >> 24 != 10 || !row || row > t.count(10) || t.string(t.get(10, row, 1)) != ".ctor" ||
        blob(m, 10, row, 2) != Bytes{0x20, 2, 1, 0x1c, 0x18}) return nullptr;
    const auto coded = t.get(10, row, 0);
    if ((coded & 7u) != 4 || !(coded >> 3) || (coded >> 3) > t.count(27)) return nullptr;
    Shape shape(m, t.blob(t.get(27, coded >> 3, 0)));
    uint32_t owner = 0;
    if (!action_type(shape, owner) || !shape.end()) return nullptr;
    const auto rid = owner & 0xffffffu;
    const auto end = rid == t.count(2) ? t.count(6) + 1 : t.get(2, rid + 1, 5);
    const Method* found = nullptr;
    for (auto i = t.get(2, rid, 5); i < end; ++i) {
        const auto& method = definition(m.image, 0x06000000u | i);
        if (method.name != ".ctor" || signature(m.image, method) != blob(m, 10, row, 2)) continue;
        if (found || method.flags != 0x1886 || method.impl_flags != 3 || method.il_size) return nullptr;
        found = &method;
    }
    return found;
}

// A managed edge is resolved inside the same signed module. VM work slots
// remain separate, so creating a pending record cannot run the delegate.
bool project(const LinkedFunction& body, const Instruction& ins, LinkedEdge& edge, const Method*& target) {
    if (!body.flush_worker() || ins.constraint || ins.tail || ins.implementation || ins.read_only ||
        ins.alignment || ins.is_volatile || !valid_linked_internal(body)) return false;
    const auto& m = *body.module;
    const auto& caller = *body.function.method;
    if (ins.op == 0x7e || ins.op == 0x80) return field(body, ins, edge);
    if (body.synchronized_flush() && ins.op == 0x73) {
        const auto* ctor = action_ctor(m, ins.operand);
        return ctor && operation(edge, Op::Delegate, action, {singleton, pointer}, ctor);
    }
    if (body.flush_callback() && ins.op == 0x74)
        return ins.operand == m.classes.at(body.function.owner).enclosing &&
               operation(edge, Op::CastStream, stream, {stream});
    if (ins.operand >> 24 != 6 || !(ins.operand & 0xffffffu) ||
        (ins.operand & 0xffffffu) > m.image.methods.size()) return false;
    const auto& method = definition(m.image, ins.operand);
    const auto owner = m.owners.at(method.token);
    const auto& name = method.name;
    if (body.flush_callback()) {
        if (ins.op != 0x6f || name != "Flush" || method.flags != 0x5c6 || method.impl_flags || method.il_size ||
            owner != m.classes.at(body.function.owner).enclosing ||
            signature(m.image, method) != Bytes{0x20, 0, 1}) return false;
        const auto type = nested_stream_implementation(m, owner, "SyncStream");
        target = matching_stream_slot(m, type, method);
        LinkedSignature checked;
        return target && sync_stream_signature(m, *target, checked) && operation(edge, Op::Call, {}, {stream});
    }
    if (caller.name == "InternalStartNew") {
        Shape sig(m, {method.signature_offset, method.signature_size});
        if (method.impl_flags || !method.il_size) return false;
        if (ins.op == 0x28 && method.type == "System.ThrowHelper" && name == "ThrowArgumentNullException") {
            uint32_t argument = 0;
            return method.flags == 0x93 && sig.take({0, 1, 1, 0x11}) && sig.type_def(argument) && sig.end() &&
                named(m, argument, "System", "ExceptionArgument", 0x100) &&
                operation(edge, Op::Guard, {}, {integer});
        }
        if (owner != body.function.owner) return false;
        if (ins.op == 0x73 && name == ".ctor" && method.flags == 0x1883)
            return sig.take({0x20, 7, 1}) && delegate_type(sig) && sig.take({0x1c}) &&
                stream_async::task_type(sig, false) && stream_async::token_type(sig) &&
                class_slot(sig, "TaskCreationOptions", 0x101, 0x11) &&
                class_slot(sig, "InternalTaskOptions", 0x100, 0x11) &&
                class_slot(sig, "TaskScheduler", 0x100081) && sig.end() &&
                operation(edge, Op::Create, task, {action, stream, task, cancel, integer, integer, scheduler}, &method);
        return ins.op == 0x6f && name == "ScheduleAndStart" && method.flags == 0x83 &&
            sig.end({0x20, 1, 1, 2}) && operation(edge, Op::Schedule, {}, {task, integer}, &method);
    }
    LinkedSignature checked;
    Type receiver;
    if (!worker(m, method, checked, receiver)) return false;
    if (ins.op == 0xfe06) {
        if (!body.synchronized_flush() || receiver != singleton ||
            m.classes.at(owner).enclosing != body.function.owner) return false;
        target = &method;
        return operation(edge, Op::Function, pointer, {});
    }
    if (ins.op != (checked.signature.instance ? 0x6fu : 0x28u)) return false;
    if (!(body.synchronized_flush() ? name == "get_Factory" || name == "get_Default" || name == "StartNew" :
          caller.name == "StartNew" ? name == "InternalCurrentIfAttached" || name == "InternalStartNew" :
          caller.name == "InternalCurrentIfAttached" && name == "get_InternalCurrent")) return false;
    target = &method;
    operation(edge, Op::Call, checked.signature.result, {});
    if (checked.signature.instance) edge.signature.parameters.push_back(receiver);
    const auto& args = checked.signature.parameters;
    edge.signature.parameters.insert(edge.signature.parameters.end(), args.begin(), args.end());
    return true;
}


// The projected VM singleton may be used only for the compiler's empty
// closure. A changed constructor or an initializer with other side effects
// must not be treated as the same backing field.
bool empty_closure(const Module& m, uint32_t field_token) {
    const auto& t = m.tables;
    const auto owner = m.owners.at(field_token);
    const auto row = owner & 0xffffffu;
    const auto end = row == t.count(2) ? t.count(6) + 1 : t.get(2, row + 1, 5);
    const Method* init = nullptr;
    const Method* ctor = nullptr;
    for (auto rid = t.get(2, row, 5); rid < end; ++rid) {
        const auto& method = definition(m.image, 0x06000000u | rid);
        if (method.name != ".ctor" && method.name != ".cctor") continue;
        auto& slot = method.name == ".ctor" ? ctor : init;
        if (slot || method.impl_flags || method.has_sections || method.local_signature ||
            m.owners.at(method.token) != owner) return false;
        slot = &method;
    }
    if (!init || !ctor || init->flags != 0x1891 || ctor->flags != 0x1886 ||
        signature(m.image, *init) != Bytes{0, 0, 1} || signature(m.image, *ctor) != Bytes{0x20, 0, 1} ||
        init->il_size != 11 || ctor->il_size != 7) return false;
    const metadata::ByteReader il(m.image.bytes);
    const auto at = init->il_offset;
    const auto base = ctor->il_offset;
    if (il.read8(at) != 0x73 || il.read32(at + 1) != ctor->token || il.read8(at + 5) != 0x80 ||
        il.read32(at + 6) != field_token || il.read8(at + 10) != 0x2a ||
        il.read8(base) != 2 || il.read8(base + 1) != 0x28 || il.read8(base + 6) != 0x2a) return false;
    const auto parent = il.read32(base + 2);
    if (parent >> 24 != 6 || !(parent & 0xffffffu) || (parent & 0xffffffu) > m.image.methods.size()) return false;
    const auto& object = definition(m.image, parent);
    LinkedSignature checked;
    return m.owners.at(parent) == m.classes.at(owner).base && sync_factory_signature(m, object, checked) &&
           object.il_size == 1 && il.read8(object.il_offset) == 0x2a;
}

bool inherits_flush(const Module& m, uint32_t type) {
    if (!type) return false;
    const auto row = type & 0xffffffu;
    const auto& t = m.tables;
    const auto end = row == t.count(2) ? t.count(6) + 1 : t.get(2, row + 1, 5);
    for (auto i = t.get(2, row, 5); i < end; ++i)
        if (definition(m.image, 0x06000000u | i).name == "FlushAsync") return false;
    return true;
}

// The static delegate is reachable only from the checked cache miss path.
// Attach and scheduler guards are checked before the graph becomes callable.
bool shape(const LinkedFunction& body) {
    const auto& code = body.function.code;
    const auto matches = [&](std::initializer_list<uint32_t> ops) {
        return code.size() == ops.size() &&
            std::equal(code.begin(), code.end(), ops.begin(),
                       [](const Instruction& ins, uint32_t op) { return ins.op == op; });
    };
    const auto& name = body.function.method->name;
    if (body.synchronized_flush()) {
        if (!matches({0x28, 0x7e, 0x25, 0x2d, 0x26, 0x7e, 0xfe06, 0x73, 0x25, 0x80,
                      2, 3, 0x1e, 0x28, 0x6f, 0x2a}) ||
            code[3].target != 10 || code[1].operand != code[9].operand) return false;
        const auto& owners = body.module->owners;
        return empty_closure(*body.module, code[5].operand) &&
               owners.at(code[5].operand) == owners.at(code[6].operand) &&
               owners.at(code[1].operand) == owners.at(code[5].operand);
    }
    if (body.flush_callback()) return matches({3, 0x74, 0x6f, 0x2a});
    if (name == "StartNew")
        return matches({0x0e, 0x28, 3, 4, 5, 0x0e, 0x0e, 0x16, 0x28, 0x2a}) &&
            code[0].operand == 4 && code[5].operand == 5 && code[6].operand == 4;
    if (name == "InternalCurrentIfAttached")
        return matches({2, 0x1a, 0x5f, 0x2d, 0x14, 0x2a, 0x28, 0x2a}) && code[3].target == 6;
    if (name == "InternalStartNew")
        return matches({0x0e, 0x2d, 0x1f, 0x28, 3, 4, 2, 5, 0x0e, 0x0e, 0x20, 0x60, 0x0e,
                        0x73, 0x25, 0x16, 0x6f, 0x2a}) && code[1].target == 4 &&
            code[0].operand == 4 && code[2].operand == 0x2f && code[8].operand == 5 && code[9].operand == 6 &&
            code[10].operand == 0x2000 && code[12].operand == 4;
    return matches({0x7e, 0x2a});
}

}  // namespace stream_work
