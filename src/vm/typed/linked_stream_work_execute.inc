
// Invocation-local projection of the compiler singleton and its static
// Action<object>. Each receiver specialization retains its own sealed graph.
// A task stores only an integer view id and its normal, GC-visible state.
std::vector<const LinkedFunction*> stream_actions_;
const Method* published_stream_action_ = nullptr;

uint32_t stream_action_view(const LinkedFunction& source, Location site) {
    const auto it = std::find(stream_actions_.begin(), stream_actions_.end(), &source);
    if (it != stream_actions_.end()) return static_cast<uint32_t>(it - stream_actions_.begin() + 1);
    if (stream_actions_.size() == UINT32_MAX) site.error(7, "linked delegate limit");
    stream_actions_.push_back(&source);
    return static_cast<uint32_t>(stream_actions_.size());
}

const LinkedFunction& stream_action(uint32_t id, Location site) const {
    if (!id || id > stream_actions_.size()) site.error(3, "missing stream delegate");
    return *stream_actions_[id - 1];
}

void check_stream_work_value(const Value& value, Type type, Location site) const {
    if (value.kind != type.kind || value.frame || value.field || value.index || value.high ||
        value.stack_backed || value.count || value.read_only || value.list_span || value.sql_present ||
        (type.kind == Kind::CancelToken && value.bits > 1 && value.bits - 2 >= cancel_sources_.size()) ||
        (type.kind == Kind::TaskService && type.token <= 3 && value.bits != type.token))
        site.error(3, "invalid stream task value");
}

void push_stream_worker(std::deque<LinkedActivation>& calls, Frame& parent, const Instruction& ins,
                        const LinkedFunction& target, Location site) {
    if (!parent.linked) site.error(3, "missing stream work caller");
    const auto& edge = parent.linked->edges.at(ins.il);
    if (edge.target != &target || !valid_stream_work_edge(*parent.linked, ins, edge))
        site.error(3, "invalid stream work caller");
    const auto& sig = target.function.signature;
    auto args = parent.take(sig.parameters.size() + (sig.instance ? 1 : 0));
    if (sig.instance) {
        check_stream_work_value(args.front(), target.receiver, site);
        if (!args.front().bits) site.error(3, "missing stream work receiver");
    }
    for (size_t i = 0; i < sig.parameters.size(); ++i)
        check_stream_work_value(args[i + (sig.instance ? 1 : 0)], sig.parameters[i], site);
    calls.push_back({{++sequence_, std::move(args), {}, &target.function}, &parent, &ins});
    auto& active = calls.back();
    active.frame.linked = &target;
    push_frame(active.frame, target.function);
#ifdef NOVACLR_BCL_AUDIT
    linked_record(active, "enter", 0);
#endif
}

void invoke_stream_action(Value callback, const std::vector<Value>& args, Location site) {
    const auto& source = stream_action(callback.bits, site);
    const auto& ins = source.function.code.at(6);
    const auto& edge = source.edges.at(ins.il);
    if (args.size() != 1 || !edge.target || !edge.target->flush_callback() ||
        edge.target->function.method != published_stream_action_ || !valid_stream_work_edge(source, ins, edge))
        site.error(3, "invalid stream task action");
    // The scheduling frame is gone. Preserve the actual ldftn site as the
    // deferred caller, without reentering it or retaining a pointer to it.
    Frame origin{0, {}, {{1, Kind::TaskService}, args.front()}, &source.function};
    origin.linked = &source;
    linked_call(origin, ins, site, *edge.target);
    if (!origin.stack.empty()) site.error(3, "invalid stream action result");
}

void stream_work_return(Frame& parent, const Frame& frame, Value result, Location site) {
    const auto type = frame.function->signature.result;
    if (type.kind == Kind::Void) return;
    const auto& name = frame.function->method->name;
    const bool current = name == "InternalCurrentIfAttached" || name == "get_InternalCurrent";
    if (current && result.kind == Kind::Null && !result.bits) result.kind = Kind::TaskValue;
    check_stream_work_value(result, type, site);
    if (type.kind == Kind::TaskValue) {
        if (!current && !result.bits) site.error(3, "missing stream task");
        if (result.bits) (void)task_values_.get(result.bits);
    }
    parent.stack.push_back(result);
}

void run_stream_work(Frame& frame, const Instruction& ins, const LinkedEdge& edge, Location site) {
    if (!valid_stream_work_edge(*frame.linked, ins, edge)) site.error(3, "invalid stream work instruction");
    const auto& signature = edge.signature;
    auto args = frame.take(signature.parameters.size());
    for (size_t i = 0; i < args.size(); ++i) check_stream_work_value(args[i], signature.parameters[i], site);
#ifdef NOVACLR_BCL_AUDIT
    if (edge.service) linked_event(frame, ins, *frame.function->origin, *edge.service, "service");
#endif
    const auto& source = *frame.linked;
    using Op = StreamWorkOp;
    switch (static_cast<Op>(edge.data.front())) {
    case Op::Factory:
    case Op::Scheduler:
        frame.stack.push_back({signature.result.token, Kind::TaskService});
        return;
    case Op::Current:
        frame.stack.push_back({current_task_, Kind::TaskValue});
        return;
    case Op::Closure:
        frame.stack.push_back({1, Kind::TaskService});
        return;
    case Op::Cached: {
        const auto& fn = source.edges.at(frame.function->code.at(6).il);
        if (published_stream_action_ && fn.target->function.method != published_stream_action_)
            site.error(3, "mismatched stream action");
        const auto view = published_stream_action_ ? stream_action_view(source, site) : 0u;
        frame.stack.push_back({view, Kind::TaskService});
        return;
    }
    case Op::Function:
        frame.stack.push_back({ins.operand, Kind::TaskService});
        return;
    case Op::Delegate:
        if (args[0].bits != 1 || args[1].bits != frame.function->code.at(6).operand)
            site.error(3, "invalid stream action constructor");
        frame.stack.push_back({stream_action_view(source, site), Kind::TaskService});
        return;
    case Op::Publish: {
        const auto& fn = source.edges.at(frame.function->code.at(6).il);
        if (&stream_action(args.front().bits, site) != &source || published_stream_action_)
            site.error(3, "invalid stream action publication");
        published_stream_action_ = fn.target->function.method;
        return;
    }
    case Op::CastStream:
        if (args.front().bits != frame.variables.at(1).bits || !memory_streams_.synchronized_inner(args.front().bits))
            site.error(3, "invalid stream action state");
        frame.stack.push_back(args.front());
        return;
    // Task identity, captured context, cancellation and pending state
    // live in the invocation-owned task store. Neither VM boundary
    // executes a stream method or supplies a synthetic completion.
    case Op::Create: {
        const auto& binding = stream_action(args[0].bits, site);
        if (binding.stream_route != source.stream_route || binding.bindings != source.bindings ||
            binding.module != source.module || !published_stream_action_ || args[2].bits || args[4].bits != 8 ||
            args[5].bits != 0x2000 || !memory_streams_.synchronized_inner(args[1].bits))
            site.error(3, "invalid private Task constructor");
        TaskWork work{args[0]};
        work.callback.index = stream_work_slot::action.token;
        work.context = capture_task_context();
        work.token = args[3].bits;
        work.options = args[4].bits;
        work.scheduler = args[6].bits;
        work.stateful = true;
        frame.stack.push_back(register_task_work(TaskOp::WorkCtor, work, args[1], {}, site));
        return;
    }
    case Op::Schedule: {
        const auto id = args[0].bits;
        if (!id || args[1].bits || frame.stack.empty() || frame.stack.back().kind != Kind::TaskValue ||
            frame.stack.back().bits != id) site.error(3, "invalid stream task schedule");
        const auto& task = task_values_.get(id);
        if (task.pending) {
            const auto& work = task_work_.at(id);
            if (work.phase != WorkPhase::Created || work.callback.kind != Kind::TaskService ||
                work.callback.index != stream_work_slot::action.token)
                site.error(3, "invalid stream task phase");
            activate_task(id, false, site);
        } else if (!task.canceled) site.error(3, "unexpected completed stream task");
        return;
    }
    default: site.error(5, "unsupported stream task operation");
    }
}
