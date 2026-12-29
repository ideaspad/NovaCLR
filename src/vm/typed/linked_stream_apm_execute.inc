// Included inside Execution via linked_execute.inc.
// Invocation-owned state for Stream.Synchronized ReadAsync/WriteAsync
// over Memory<byte>/ReadOnlyMemory<byte> executing original .NET 10.0.14
// CoreLib APM IL (FromAsyncTrim, SyncStream.Begin*/End*, ReadWriteTask,
// SemaphoreSlim serialization).

struct StreamApmParams {
    uint32_t buffer = 0;
    bool read_only = false;
    int32_t offset = 0;
    int32_t count = 0;
};

struct StreamApmPromise {
    uint32_t stream = 0;
    uint32_t end_delegate = 0;
    bool is_read = false;
};

struct StreamApmWork {
    bool is_read = false;
    bool apm = false;
    bool end_called = false;
    bool completion_action = false;
    uint32_t stream = 0;
    uint32_t buffer = 0;
    bool buffer_read_only = false;
    int32_t offset = 0;
    int32_t count = 0;
    uint32_t callback = 0;
    uint32_t context = 0;
    const LinkedFunction* ctor_source = nullptr;
};

struct StreamApmSemaphore {
    int32_t count = 1;
    std::deque<uint32_t> waiters;
};

struct StreamApmDelegateEntry {
    const LinkedFunction* owner = nullptr;
    uint32_t il = 0;
    const LinkedFunction* target = nullptr;
};

std::vector<StreamApmParams> stream_apm_params_;
std::map<uint32_t, StreamApmPromise> stream_apm_promises_;
std::map<uint32_t, StreamApmWork> stream_apm_works_;
std::map<uint32_t, StreamApmSemaphore> stream_apm_semaphores_;
std::vector<StreamApmDelegateEntry> stream_apm_delegates_;
std::array<const Method*, 9> stream_apm_published_{};

uint32_t stream_apm_delegate_view(const LinkedFunction& owner, uint32_t il,
                                  const LinkedFunction& target, Location site) {
    for (size_t i = 0; i < stream_apm_delegates_.size(); ++i) {
        const auto& e = stream_apm_delegates_[i];
        if (e.owner == &owner && e.il == il && e.target == &target)
            return static_cast<uint32_t>(i + 1);
    }
    if (stream_apm_delegates_.size() >= UINT32_MAX - 1) site.error(7, "stream APM delegate limit");
    stream_apm_delegates_.push_back({&owner, il, &target});
    return static_cast<uint32_t>(stream_apm_delegates_.size());
}

const StreamApmDelegateEntry& stream_apm_delegate(uint32_t id, Location site) const {
    if (!id || id > stream_apm_delegates_.size()) site.error(3, "missing stream APM delegate");
    return stream_apm_delegates_[id - 1];
}

// Find the sole ldftn edge in source matching the expected cache slot.
const Instruction& stream_apm_ldftn(const LinkedFunction& source, uint32_t cache_slot, Location site) const {
    const auto role = source.apm_role();
    size_t pc = SIZE_MAX;
    if (role == StreamApmRole::BeginEndRead || role == StreamApmRole::BeginEndWrite) {
        pc = (cache_slot == 0 || cache_slot == 2) ? 31u : 40u;
    } else if (role == StreamApmRole::BeginRead || role == StreamApmRole::BeginWrite) {
        pc = 28u;
    } else if (role == StreamApmRole::Ready) {
        pc = 12u;
    } else if (role == StreamApmRole::WorkComplete) {
        pc = 25u;
    }
    if (pc >= source.function.code.size() || source.function.code[pc].op != 0xfe06)
        site.error(3, "invalid stream APM ldftn site");
    return source.function.code[pc];
}

bool valid_apm_slot_value(const Value& value, Type expected) const {
    if (value.kind == Kind::Null && !value.bits) return true;
    if (expected.kind == Kind::TaskService) {
        if (value.kind != Kind::TaskService) return false;
        if (expected == stream_apm_slot::params_addr || expected == stream_apm_slot::void_addr)
            return value.index == expected.token && value.frame != 0 && value.bits != 0;
        if (expected == stream_apm_slot::scheduler) return value.bits == 2u;
        return value.index == expected.token && !value.frame && !value.field;
    }
    if (expected.kind == Kind::TaskValue)
        return value.kind == Kind::TaskValue && !value.frame && !value.field;
    if (expected.kind == Kind::IoRecord)
        return value.kind == Kind::IoRecord && !value.frame && !value.field;
    if (expected.kind == Kind::ByteArray)
        return value.kind == Kind::ByteArray && !value.frame && !value.field;
    if (expected.kind == Kind::AsyncResult)
        return value.kind == Kind::AsyncResult && !value.frame && !value.field;
    if (expected.kind == Kind::CancelToken)
        return value.kind == Kind::CancelToken && !value.frame && !value.field;
    if (expected.kind == Kind::Exception)
        return value.kind == Kind::Exception && !value.frame && !value.field;
    if (expected.kind == Kind::CancelAddress || expected.kind == Kind::TaskAwaiterAddress ||
        expected.kind == Kind::ByRef)
        return value.kind == expected.kind && value.bits == 1 && value.frame != 0;
    if (expected.kind == Kind::Object) return value.kind == Kind::Object || value.kind == Kind::Null;
    return value.kind == expected.kind;
}

void push_stream_apm(std::deque<LinkedActivation>& calls, Frame& parent, const Instruction& ins,
                     const LinkedFunction& target, Location site) {
    if (!parent.linked) site.error(3, "missing stream APM caller");
    const auto& edge = parent.linked->edges.at(ins.il);
    if (edge.kind != LinkedKind::StreamApm || edge.target != &target ||
        !valid_stream_apm_edge(*parent.linked, ins, edge))
        site.error(3, "invalid stream APM caller");
    using Op = StreamApmOp;
    const auto op = static_cast<Op>(edge.data.front());
    const auto& sig = edge.signature;
    std::vector<Value> args;
    if (parent.id == 0 && (op == Op::Function || op == Op::AddCompletion)) {
        const auto count = target.function.signature.parameters.size() +
                           (target.function.signature.instance ? 1u : 0u);
        args = parent.take(count);
        if (op == Op::AddCompletion &&
            (args[0].kind != Kind::TaskService || args[0].index != stream_apm_slot::rw_task.token ||
             !args[0].bits || args[1].bits != args[0].bits))
            site.error(3, "invalid ReadWriteTask completion activation");
    } else {
        args = parent.take(sig.parameters.size());
        for (size_t i = 0; i < args.size(); ++i) {
            if (!valid_apm_slot_value(args[i], sig.parameters[i]))
                site.error(3, "invalid stream APM call argument");
        }
        if (op == Op::NewPromise) {
            const auto id = task_values_.pending();
            Value self{id, Kind::TaskService, stream_apm_slot::promise.token};
            args.insert(args.begin(), self);
        } else if (op == Op::NewWork) {
            const auto id = task_values_.pending();
            Value self{id, Kind::TaskService, stream_apm_slot::rw_task.token};
            args.insert(args.begin(), self);
        } else if (op == Op::InvokeBegin || op == Op::InvokeEnd) {
            const auto& entry = stream_apm_delegate(args[0].bits, site);
            if (entry.target != &target) site.error(3, "mismatched stream APM delegate target");
            args[0] = {1, Kind::TaskService, stream_apm_slot::singleton.token};
        } else if (op == Op::InvokeAsyncCallback) {
            const auto& entry = stream_apm_delegate(args[0].bits, site);
            if (entry.target != &target) site.error(3, "mismatched stream APM AsyncCallback target");
            const auto rwt_id = args[1].bits;
            args = {{rwt_id, Kind::AsyncResult}};
        } else if (op == Op::RunContext) {
            args = {args[2]};
        } else if (target.apm_role() == StreamApmRole::BeginRead ||
                   target.apm_role() == StreamApmRole::BeginWrite) {
            if (args[4].kind == Kind::Null) args[4] = {0, Kind::TaskService, stream_apm_slot::callback.token};
            if (args[5].kind == Kind::Null) args[5] = {0, Kind::TaskService, stream_apm_slot::promise.token};
        }
        if (target.buffer_validator()) {
            args[0].read_only = true;
        } else if (target.stream_receiver() && !target.apm_worker()) {
            const bool empty = target.stream_route == StreamRoute::SyncNull;
            if (args.empty() || !args[0].bits ||
                !(empty ? memory_streams_.is_null_instance(args[0].bits)
                        : memory_streams_.is_memory_instance(args[0].bits)))
                site.error(3, "invalid stream APM inner receiver");
            if (target.array_transfer()) args[1].read_only = target.readonly_array();
        }
        // For SyncStream APM lock wrappers calling inner methods, verify monitor ownership.
        if (parent.linked->apm_sync() && !target.monitor()) {
            const auto inner = memory_streams_.synchronized_inner(parent.variables.front().bits);
            const auto taken_idx = parent.function->signature.parameters.size() + (parent.linked->apm_begin() ? 3u : 2u);
            if (!inner || args.empty() || args.front().bits != inner ||
                parent.variables.at(taken_idx).bits != 1 || !owns_monitor(args.front()))
                site.error(3, "unlocked synchronized APM inner call");
        }
        if (parent.linked->apm_sync() && target.monitor()) {
            const auto inner = memory_streams_.synchronized_inner(parent.variables.front().bits);
            const auto obj_idx = parent.function->signature.parameters.size() + (parent.linked->apm_begin() ? 2u : 1u);
            if (!inner || args.empty() || args.front().bits != inner ||
                parent.variables.at(obj_idx).bits != inner)
                site.error(3, "invalid synchronized APM monitor target");
        }
    }
    calls.push_back({{++sequence_, std::move(args), {}, &target.function}, &parent, &ins});
    auto& active = calls.back();
    active.frame.linked = &target;
    push_frame(active.frame, target.function);
#ifdef NOVACLR_BCL_AUDIT
    linked_record(active, "enter", 0);
#endif
}

void stream_apm_return(Frame& parent, const Frame& frame, const Instruction* ins, Value result, Location site) {
    const auto role = frame.linked->apm_role();
    if (role == StreamApmRole::PromiseCtor || role == StreamApmRole::WorkCtor) {
        parent.stack.push_back(frame.variables.front());
        return;
    }
    const auto out_type = frame.function->signature.result;
    if (out_type.kind == Kind::Void) return;
    if (role == StreamApmRole::Trim) {
        if (result.kind != Kind::TaskService || result.index != stream_apm_slot::promise.token || !result.bits)
            site.error(3, "invalid FromAsyncTrim promise return");
        (void)task_values_.get(result.bits);
        parent.stack.push_back({result.bits, Kind::TaskValue});
        return;
    }
    if (role == StreamApmRole::BeginRead || role == StreamApmRole::BeginWrite) {
        if (result.kind != Kind::TaskService || result.index != stream_apm_slot::rw_task.token || !result.bits)
            site.error(3, "invalid BeginReadInternal/BeginWriteInternal return");
        const bool want_task = parent.linked && (parent.linked->apm_role() == StreamApmRole::BeginEndRead ||
                                                 parent.linked->apm_role() == StreamApmRole::BeginEndWrite);
        parent.stack.push_back({result.bits, want_task ? Kind::TaskValue : Kind::AsyncResult});
        return;
    }
    if (role == StreamApmRole::BeginEndRead || role == StreamApmRole::BeginEndWrite) {
        if (result.kind != Kind::TaskValue || !result.bits)
            site.error(3, "invalid BeginEnd*Async return");
        (void)task_values_.get(result.bits);
        parent.stack.push_back(result);
        return;
    }
    if (!valid_apm_slot_value(result, out_type))
        site.error(3, "invalid stream APM return value");
    (void)ins;
    parent.stack.push_back(result);
}

Value invoke_stream_apm_delegate(Value callback, const std::vector<Value>& args, Location site) {
    const auto& entry = stream_apm_delegate(callback.bits, site);
    const auto& source = *entry.owner;
    const auto* ins = static_cast<const Instruction*>(nullptr);
    for (const auto& op : source.function.code) {
        if (op.il == entry.il) { ins = &op; break; }
    }
    if (!ins || !entry.target) site.error(3, "invalid stream APM deferred delegate");
    std::vector<Value> stack;
    stack.push_back({1, Kind::TaskService, stream_apm_slot::singleton.token});
    if (callback.index == stream_apm_slot::work_fn.token) {
        if (args.size() != 1) site.error(3, "invalid stream APM work args");
        stack.push_back({args[0].bits, Kind::TaskService, stream_apm_slot::promise.token});
    } else if (callback.index == stream_apm_slot::ready_fn.token) {
        if (args.size() != 2) site.error(3, "invalid stream APM ready args");
        stack.push_back({args[0].bits, Kind::TaskValue});
        stack.push_back({args[1].bits, Kind::TaskService, stream_apm_slot::rw_task.token});
    } else site.error(3, "unknown stream APM delegate kind");
    Frame origin{0, {}, std::move(stack), &source.function};
    origin.linked = &source;
    linked_call(origin, *ins, site, *entry.target);
    if (callback.index == stream_apm_slot::work_fn.token) {
        if (origin.stack.size() != 1 || origin.stack.back().kind != Kind::I32)
            site.error(3, "invalid stream APM work result");
        return origin.stack.back();
    }
    if (!origin.stack.empty()) site.error(3, "unexpected stream APM ready result");
    return {};
}

void run_stream_apm_completion(uint32_t rwt_id, Location site) {
    const auto it = stream_apm_works_.find(rwt_id);
    if (it == stream_apm_works_.end() || !it->second.completion_action || !it->second.ctor_source)
        site.error(3, "missing ReadWriteTask completion state");
    const auto& ctor = *it->second.ctor_source;
    const auto& ins = ctor.function.code.at(35); // call Task::AddCompletionAction
    const auto& edge = ctor.edges.at(ins.il);
    if (!edge.target || edge.target->apm_role() != StreamApmRole::WorkComplete)
        site.error(3, "invalid ReadWriteTask completion target");
    const Value self{rwt_id, Kind::TaskService, stream_apm_slot::rw_task.token};
    Frame origin{0, {}, {self, self}, &ctor.function};
    origin.linked = &ctor;
    linked_call(origin, ins, site, *edge.target);
    if (!origin.stack.empty()) site.error(3, "unexpected ReadWriteTask completion result");
}

void run_stream_apm(Frame& frame, const Instruction& ins, const LinkedEdge& edge, Location site) {
    if (!valid_stream_apm_edge(*frame.linked, ins, edge))
        site.error(3, "invalid stream APM instruction");
    const auto& sig = edge.signature;
    auto args = frame.take(sig.parameters.size());
    for (size_t i = 0; i < args.size(); ++i) {
        if (!valid_apm_slot_value(args[i], sig.parameters[i]))
            site.error(3, "invalid stream APM operand");
    }
    const auto op = static_cast<StreamApmOp>(edge.data.front());
    const auto extra = edge.data.size() > 1 ? edge.data[1] : 0u;
#ifdef NOVACLR_BCL_AUDIT
    if (edge.service && op != StreamApmOp::RunContext)
        linked_event(frame, ins, *frame.function->origin, *edge.service, "service");
#endif
    const auto& source = *frame.linked;
    using Op = StreamApmOp;
    using WorkField = StreamApmWorkField;
    using namespace stream_apm_slot;
    switch (op) {
    case Op::HasOverride: {
        const auto id = args[0].bits;
        if (!id) site.error(3, "null stream override query");
        const bool overridden = memory_streams_.is_synchronized(id) || memory_streams_.is_null_instance(id);
        frame.stack.push_back(Value::number(overridden ? 1 : 0));
        return;
    }
    case Op::InitParams: {
        const auto slot_idx = args[0].bits - 1;
        if (args[0].frame != frame.id || slot_idx >= frame.variables.size())
            site.error(3, "invalid ReadWriteParameters slot");
        stream_apm_params_.push_back({});
        const auto id = static_cast<uint32_t>(stream_apm_params_.size());
        frame.variables[slot_idx] = {id, Kind::TaskService, params.token};
        return;
    }
    case Op::SetBuffer:
    case Op::SetOffset:
    case Op::SetCount: {
        const auto slot_idx = args[0].bits - 1;
        if (args[0].frame != frame.id || slot_idx >= frame.variables.size())
            site.error(3, "invalid ReadWriteParameters write slot");
        const auto pid = frame.variables[slot_idx].bits;
        if (!pid || pid > stream_apm_params_.size()) site.error(3, "uninitialized ReadWriteParameters");
        auto& rec = stream_apm_params_[pid - 1];
        if (op == Op::SetBuffer) { rec.buffer = args[1].bits; rec.read_only = args[1].read_only; }
        else if (op == Op::SetOffset) rec.offset = static_cast<int32_t>(args[1].bits);
        else rec.count = static_cast<int32_t>(args[1].bits);
        return;
    }
    case Op::GetBuffer:
    case Op::GetOffset:
    case Op::GetCount: {
        const auto pid = args[0].bits;
        if (!pid || pid > stream_apm_params_.size()) site.error(3, "invalid ReadWriteParameters read");
        const auto& rec = stream_apm_params_[pid - 1];
        if (op == Op::GetBuffer) frame.stack.push_back({rec.buffer, Kind::ByteArray, 0, 0, rec.read_only});
        else if (op == Op::GetOffset) frame.stack.push_back(Value::number(rec.offset));
        else frame.stack.push_back(Value::number(rec.count));
        return;
    }
    case Op::Closure:
        frame.stack.push_back({1, Kind::TaskService, singleton.token});
        return;
    case Op::Cached:
    case Op::ContextCached: {
        const auto& ld = stream_apm_ldftn(source, extra, site);
        const auto& fn_edge = source.edges.at(ld.il);
        const auto* published = stream_apm_published_.at(extra);
        if (published && published != fn_edge.target->function.method)
            site.error(3, "mismatched stream APM cached delegate");
        const auto view = published ? stream_apm_delegate_view(source, ld.il, *fn_edge.target, site) : 0u;
        frame.stack.push_back({view, Kind::TaskService, sig.result.token});
        return;
    }
    case Op::Function:
        frame.stack.push_back({ins.operand, Kind::TaskService, pointer.token});
        return;
    case Op::Delegate:
    case Op::ContextDelegate: {
        const auto* ld = static_cast<const Instruction*>(nullptr);
        for (size_t i = 0; i < source.function.code.size(); ++i) {
            if (source.function.code[i].il == ins.il && i > 0 && source.function.code[i - 1].op == 0xfe06) {
                ld = &source.function.code[i - 1];
                break;
            }
        }
        if (!ld || args[1].bits != ld->operand) site.error(3, "invalid stream APM delegate constructor");
        if (op == Op::Delegate && args[0].bits != 1) site.error(3, "invalid stream APM closure target");
        const auto& fn_edge = source.edges.at(ld->il);
        const auto view = stream_apm_delegate_view(source, ld->il, *fn_edge.target, site);
        frame.stack.push_back({view, Kind::TaskService, sig.result.token});
        return;
    }
    case Op::Publish:
    case Op::ContextPublish: {
        const auto& ld = stream_apm_ldftn(source, extra, site);
        const auto& entry = stream_apm_delegate(args[0].bits, site);
        const auto& fn_edge = source.edges.at(ld.il);
        if (entry.owner != &source || entry.target != fn_edge.target)
            site.error(3, "invalid stream APM delegate publication");
        stream_apm_published_.at(extra) = entry.target->function.method;
        return;
    }
    case Op::BasePromiseCtor: {
        const auto id = args[0].bits;
        if (!id || !task_values_.get(id).pending) site.error(3, "invalid promise base constructor");
        auto& rec = stream_apm_promises_[id];
        rec.is_read = !source.apm_write();
        return;
    }
    case Op::SetPromiseStream:
        stream_apm_promises_.at(args[0].bits).stream = args[1].bits;
        return;
    case Op::SetPromiseEnd:
        stream_apm_promises_.at(args[0].bits).end_delegate = args[1].bits;
        return;
    case Op::GetPromiseStream:
        frame.stack.push_back({stream_apm_promises_.at(args[0].bits).stream, Kind::IoRecord});
        return;
    case Op::GetPromiseEnd:
        frame.stack.push_back({stream_apm_promises_.at(args[0].bits).end_delegate, Kind::TaskService, end_fn.token});
        return;
    case Op::AddrPromiseStream:
        frame.stack.push_back({args[0].bits, Kind::TaskService, promise_stream_addr.token});
        return;
    case Op::InitPromiseStream:
        stream_apm_promises_.at(args[0].bits).stream = 0;
        return;
    case Op::AsyncCallback: {
        const auto view = stream_apm_delegate_view(source, ins.il, *edge.target, site);
        frame.stack.push_back({view, Kind::TaskService, callback.token});
        return;
    }
    case Op::CompletedSync: {
        const auto found = task_adapters_.find(args[0].bits);
        frame.stack.push_back(Value::number(found != task_adapters_.end() && found->second.synchronous ? 1 : 0));
        return;
    }
    case Op::AsyncState: {
        const auto it = source_options_.find(args[0].bits);
        if (it == source_options_.end()) {
            frame.stack.push_back({0, Kind::TaskService, promise.token});
        } else {
            frame.stack.push_back({it->second.state.bits, Kind::TaskService, promise.token});
        }
        return;
    }
    case Op::IsPromise: {
        const auto id = args[0].bits;
        const auto ok = id && stream_apm_promises_.count(id);
        frame.stack.push_back({ok ? id : 0u, Kind::TaskService, promise.token});
        return;
    }
    case Op::TrySetResult:
    case Op::DangerousSetResult: {
        const auto id = args[0].bits;
        const auto val = source.apm_write() ? 0u : args[1].bits;
        const bool ok = task_values_.complete(id, val, 0);
        if (ok) resume_tasks(id, site);
        if (op == Op::TrySetResult) frame.stack.push_back(Value::number(ok ? 1 : 0));
        return;
    }
    case Op::TrySetCanceled: {
        const auto id = args[0].bits;
        const auto cause = linked_exception_value(args[2], 0x12, site);
        const bool ok = task_values_.complete(id, 0, cause.bits, true, args[1].bits);
        if (ok) resume_tasks(id, site);
        frame.stack.push_back(Value::number(ok ? 1 : 0));
        return;
    }
    case Op::TrySetException: {
        const auto id = args[0].bits;
        const auto cause = linked_exception_value(args[1], 0x12, site);
        const bool ok = task_values_.complete(id, 0, cause.bits, false, 0);
        if (ok) resume_tasks(id, site);
        frame.stack.push_back(Value::number(ok ? 1 : 0));
        return;
    }
    case Op::InnerStream: {
        const auto inner = memory_streams_.synchronized_inner(args[0].bits);
        if (!inner) site.error(3, "missing synchronized inner stream");
        frame.stack.push_back({inner, Kind::IoRecord});
        return;
    }
    case Op::InitVoid: {
        const auto slot_idx = args[0].bits - 1;
        if (args[0].frame != frame.id || slot_idx >= frame.variables.size())
            site.error(3, "invalid VoidTaskResult slot");
        frame.variables[slot_idx] = {0, Kind::TaskService, void_result.token};
        return;
    }
    case Op::DefaultTask: {
        const auto id = task_values_.from_result(0);
        integer_tasks_.insert(id);
        frame.stack.push_back({id, Kind::TaskValue});
        return;
    }
    case Op::AdapterBegin: {
        const auto src = args[0].bits;
        if (!src || task_values_.get(src).pending) site.error(3, "invalid NullStream TaskToAsyncResult source");
        const auto id = task_values_.pending();
        task_adapters_.emplace(id, TaskAdapter{src, true});
        source_options_[id] = {{args[2].bits, Kind::TaskValue}, 0};
        if (!task_values_.transfer(id, src, false)) site.error(3, "duplicate NullStream adapter completion");
        frame.stack.push_back({id, Kind::AsyncResult});
        return;
    }
    case Op::AdapterEnd:
    case Op::AdapterEndInt: {
        const auto id = args[0].bits;
        const auto found = task_adapters_.find(id);
        if (found == task_adapters_.end() ||
            (op == Op::AdapterEndInt && !integer_tasks_.count(found->second.original)))
            site.error(3, "invalid NullStream TaskToAsyncResult end");
        const auto res = task_result(found->second.original,
                                     op == Op::AdapterEndInt ? Kind::I32 : Kind::Void, true, site);
        if (op == Op::AdapterEndInt) frame.stack.push_back(res);
        return;
    }
    case Op::Semaphore: {
        const auto stream_id = args[0].bits;
        if (!stream_id) site.error(3, "null stream semaphore owner");
        stream_apm_semaphores_.try_emplace(stream_id, StreamApmSemaphore{});
        frame.stack.push_back({stream_id, Kind::TaskService, semaphore.token});
        return;
    }
    case Op::LoadSemaphore: {
        const auto stream_id = args[0].bits;
        if (!stream_apm_semaphores_.count(stream_id)) site.error(3, "uninitialized stream semaphore");
        frame.stack.push_back({stream_id, Kind::TaskService, semaphore.token});
        return;
    }
    case Op::WaitAsync: {
        auto& sem = stream_apm_semaphores_.at(args[0].bits);
        if (sem.count > 0) {
            --sem.count;
            frame.stack.push_back({task_values_.completed(), Kind::TaskValue});
        } else {
            const auto waiter = task_values_.pending();
            sem.waiters.push_back(waiter);
            frame.stack.push_back({waiter, Kind::TaskValue});
        }
        return;
    }
    case Op::WaitSync: {
        auto& sem = stream_apm_semaphores_.at(args[0].bits);
        if (sem.count <= 0) site.error(5, "contended synchronous stream semaphore wait");
        --sem.count;
        return;
    }
    case Op::Release: {
        auto& sem = stream_apm_semaphores_.at(args[0].bits);
        if (!sem.waiters.empty()) {
            const auto waiter = sem.waiters.front();
            sem.waiters.pop_front();
            if (!task_values_.complete(waiter, 0, 0)) site.error(3, "duplicate semaphore waiter completion");
            resume_tasks(waiter, site);
            frame.stack.push_back(Value::number(0));
        } else {
            if (sem.count != 0) site.error(3, "stream semaphore over-release");
            ++sem.count;
            frame.stack.push_back(Value::number(0));
        }
        return;
    }
    case Op::BaseWorkCtor: {
        const auto id = args[0].bits;
        if (!id || !task_values_.get(id).pending || args[3].bits || args[4].bits != 8u)
            site.error(3, "invalid ReadWriteTask base constructor");
        TaskWork work{{args[1].bits, Kind::TaskService, work_fn.token}};
        work.context = capture_task_context();
        work.options = args[4].bits;
        work.stateful = true;
        work.phase = WorkPhase::Created;
        work.ticket = ++next_ticket_;
        task_work_.emplace(id, work);
        source_options_[id] = {{args[2].bits, Kind::TaskValue}, static_cast<int32_t>(work.options)};
        stream_apm_works_[id] = StreamApmWork{};
        return;
    }
    case Op::SetWorkField: {
        auto& rec = stream_apm_works_.at(args[0].bits);
        switch (static_cast<WorkField>(extra)) {
        case WorkField::IsRead: rec.is_read = args[1].bits != 0; return;
        case WorkField::Apm: rec.apm = args[1].bits != 0; return;
        case WorkField::EndCalled: rec.end_called = args[1].bits != 0; return;
        case WorkField::Stream: rec.stream = args[1].bits; return;
        case WorkField::Buffer: rec.buffer = args[1].bits; rec.buffer_read_only = args[1].read_only; return;
        case WorkField::Offset: rec.offset = static_cast<int32_t>(args[1].bits); return;
        case WorkField::Count: rec.count = static_cast<int32_t>(args[1].bits); return;
        case WorkField::Callback: rec.callback = args[1].bits; return;
        case WorkField::Context: rec.context = args[1].bits; return;
        }
        site.error(3, "invalid ReadWriteTask field write");
    }
    case Op::GetWorkField: {
        const auto& rec = stream_apm_works_.at(args[0].bits);
        switch (static_cast<WorkField>(extra)) {
        case WorkField::IsRead: frame.stack.push_back(Value::number(rec.is_read ? 1 : 0)); return;
        case WorkField::Apm: frame.stack.push_back(Value::number(rec.apm ? 1 : 0)); return;
        case WorkField::EndCalled: frame.stack.push_back(Value::number(rec.end_called ? 1 : 0)); return;
        case WorkField::Stream: frame.stack.push_back({rec.stream, Kind::IoRecord}); return;
        case WorkField::Buffer: frame.stack.push_back({rec.buffer, Kind::ByteArray, 0, 0, rec.buffer_read_only}); return;
        case WorkField::Offset: frame.stack.push_back(Value::number(rec.offset)); return;
        case WorkField::Count: frame.stack.push_back(Value::number(rec.count)); return;
        case WorkField::Callback: frame.stack.push_back({rec.callback, Kind::TaskService, callback.token}); return;
        case WorkField::Context: frame.stack.push_back({rec.context, Kind::TaskService, context.token}); return;
        }
        site.error(3, "invalid ReadWriteTask field read");
    }
    case Op::CaptureContext:
        frame.stack.push_back({capture_task_context(), Kind::TaskService, context.token});
        return;
    case Op::AddCompletion: {
        const auto id = args[0].bits;
        if (!id || args[1].bits != id || args[2].bits)
            site.error(3, "invalid ReadWriteTask AddCompletionAction");
        const auto promise_id = source_options_.at(id).state.bits;
        if (!promise_id || !task_values_.get(promise_id).pending)
            site.error(3, "invalid ReadWriteTask completion promise");
        auto& rec = stream_apm_works_.at(id);
        rec.completion_action = true;
        rec.ctor_source = &source;
        register_async_wait(id, {{id, Kind::TaskService, completion.token}, {}, promise_id}, site);
        return;
    }
    case Op::IsCompleted:
        frame.stack.push_back(Value::number(!task_values_.get(args[0].bits).pending ? 1 : 0));
        return;
    case Op::InitCancel: {
        const auto& addr = args[0];
        if (addr.frame != frame.id || addr.index >= frame.variables.size())
            site.error(3, "invalid stream APM CancellationToken slot");
        frame.variables[addr.index] = {0, Kind::CancelToken};
        return;
    }
    case Op::ContinueWith: {
        const auto antecedent = args[0].bits;
        if (!antecedent || args[3].bits || args[4].bits != 0x80000u || args[5].bits != 2u)
            site.error(3, "invalid RunReadWriteTaskWhenReady ContinueWith");
        TaskWork work{{args[1].bits, Kind::TaskService, ready_fn.token}};
        work.parent = antecedent;
        work.context = capture_task_context();
        work.options = 0; // Run queued at top level once antecedent semaphore task completes
        work.scheduler = 2;
        work.stateful = true;
        const auto cont = register_task_work(TaskOp::Continue, work,
                                             {args[2].bits, Kind::TaskValue}, {}, site);
        frame.stack.push_back(cont);
        return;
    }
    case Op::SetScheduler: {
        const auto id = args[0].bits;
        if (args[1].bits != 2u || !task_work_.count(id))
            site.error(3, "invalid ReadWriteTask scheduler");
        task_work_.at(id).scheduler = 2;
        return;
    }
    case Op::Schedule: {
        const auto id = args[0].bits;
        if (!id || args[1].bits) site.error(3, "invalid ReadWriteTask schedule");
        const auto& t = task_values_.get(id);
        if (!t.pending || task_work_.at(id).phase != WorkPhase::Created)
            site.error(3, "invalid ReadWriteTask schedule phase");
        activate_task(id, false, site);
        return;
    }
    case Op::IsWork:
    case Op::CastWork: {
        const auto id = args[0].bits;
        const bool ok = id && stream_apm_works_.count(id);
        if (op == Op::CastWork && !ok) site.error(6, "System.InvalidCastException");
        frame.stack.push_back({ok ? id : 0u, Kind::TaskService, rw_task.token});
        return;
    }
    case Op::GetAwaiter: {
        const auto id = args[0].bits;
        if (!id || !stream_apm_works_.count(id)) site.error(3, "invalid ReadWriteTask awaiter");
        Value aw{id, Kind::TaskAwaiter, 1};
        aw.high = 1;
        frame.stack.push_back(aw);
        return;
    }
    case Op::GetResult: {
        const auto& addr = args[0];
        if (addr.frame != frame.id || addr.index >= frame.variables.size())
            site.error(3, "invalid ReadWriteTask awaiter address");
        const auto aw = frame.variables[addr.index];
        if (aw.kind != Kind::TaskAwaiter || !aw.bits || !stream_apm_works_.count(aw.bits))
            site.error(3, "invalid ReadWriteTask awaiter value");
        try {
            frame.stack.push_back(task_result(aw.bits, Kind::I32, true, site));
        } catch (const Raised&) {
#ifdef NOVACLR_BCL_AUDIT
            linked_fault(frame, ins, "throw");
#endif
            throw;
        }
        return;
    }
    case Op::RunContext: {
        const auto ctx = args[0].bits;
        const auto& entry = stream_apm_delegate(args[1].bits, site);
        if (entry.target != edge.target) site.error(3, "mismatched ExecutionContext callback");
        TaskAmbientScope ambient(*this, ctx, true);
        Frame origin{0, {}, {args[0], args[1], args[2]}, frame.function};
        origin.linked = frame.linked;
        linked_call(origin, ins, site, *edge.target);
        if (!origin.stack.empty()) site.error(3, "unexpected ExecutionContext callback result");
        return;
    }
    default:
        site.error(5, "unsupported stream APM operation");
    }
}
