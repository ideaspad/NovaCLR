// Completed awaiters queue the action for another turn. Pending tasks use
// their normal completion tickets, respecting RunContinuationsAsynchronously.
// No callback can outlive the invocation or enter on a background thread.
Value observe_awaiter(Type owner, Value receiver, Value callback, bool flow, Location site) {
    if (!callback.bits) null_serialization_argument("continuation", site);
    const auto awaited = read(receiver, site);
    const bool value = owner.kind == Kind::ConfiguredAwaiter ? (owner.token & 2u) != 0 :
                       (owner.token == 3 || owner.token == 6 || owner.token == 7);
    const bool immediate = owner == yield_awaiter || (value && !awaited.high);
    if (!immediate) site.nonnull(awaited);
    const bool pending = !immediate && task_values_.get(awaited.bits).pending;
    const auto child = task_values_.pending();
    auto& work = task_work_[child];
    work.callback = callback;
    work.observer = true;
    // The caller chooses execution-context flow independently of capturing
    // its current scheduler. AwaitUnsafeOnCompleted on a generated machine
    // is separate: its builder preserves the logical context at suspension.
    if (flow) work.context = capture_task_context();
    if (owner.kind != Kind::ConfiguredAwaiter || owner == yield_awaiter || (awaited.index & 1u))
        work.scheduler = visible_scheduler();
    if (pending) {
        work.phase = WorkPhase::Waiting;
        register_async_wait(awaited.bits, {{}, callback, child}, site);
    } else {
        activate_task(child, false, site);
    }
    return {};
}

// A class object can be reachable through a static root after this invocation
// exits. Persist a non-recycling cookie, never the per-invocation task index.
// Only the owner's managed field keeps an AsyncState object alive; the two
// lookup maps contain scalar ids and are not extra collection roots.
void task_source_field(Frame& frame, const Instruction& ins, Location site) {
    const auto field = ins.operand;
    if (ins.op == 0x7b) {
        const auto cookie = storage_.read(frame.pop().bits, field);
        uint32_t source = 0;
        if (cookie) {
            const auto found = source_by_cookie_.find(cookie);
            if (found == source_by_cookie_.end()) site.error(5, "task source belongs to another invocation");
            source = found->second;
        }
        frame.stack.push_back({source, Kind::TaskSource});
        return;
    }
    if (ins.op != 0x7d) site.error(5, "unsupported task source field address");
    const auto source = frame.pop();
    const auto owner = frame.pop();
    site.nonnull(owner);
    uint32_t state = 0, cookie = 0;
    if (source.bits) {
        if (source.kind != Kind::TaskSource) site.error(3, "invalid task source field store");
        const auto options = source_options_.find(source.bits);
        if (options != source_options_.end() && options->second.state.bits) {
            const auto value = options->second.state;
            if (value.kind == Kind::Object || value.kind == Kind::Array) state = value.bits;
            else if (value.kind != Kind::String) site.error(5, "unsupported task source state field");
        }
        auto& assigned = source_cookies_[source.bits];
        if (!assigned) {
            assigned = new_gc_handle_id();
            if (!assigned) site.error(7, "task source field cookie limit");
            source_by_cookie_.emplace(assigned, source.bits);
        }
        cookie = assigned;
    }
    storage_.write_task_source(owner.bits, field, cookie, state);
}
