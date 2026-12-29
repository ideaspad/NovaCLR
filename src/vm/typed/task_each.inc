// A sequence owns one notification per input slot, including repeated tasks.
// Its first MoveNextAsync claims the stream. Another enumerator is empty,
// and disposing an unused enumerator does not consume the sequence.
struct EachStream {
    std::vector<uint32_t> ready;
    size_t next = 0;
    uint32_t pending = 0;
    uint32_t active = 0;
};

struct EachCursor {
    uint32_t stream;
    uint32_t cancellation;
    uint32_t current = 0;
    uint32_t move = 0;
    uint64_t ticket = 0;
    bool done = false;
};

std::vector<EachStream> each_streams_;
std::vector<EachCursor> each_cursors_;
size_t each_slots_ = 0;

Value each_start(Value items, Type output, Location site) {
    const bool span = items.kind == Kind::TaskSpan;
    if (!span && !items.bits) site.error(6, "System.ArgumentNullException");
    const auto count = span ? items.count : static_cast<uint32_t>(task_values_.array(items.bits).size());
    if (each_streams_.size() >= 65536 || count > 65536 - each_slots_)
        site.error(7, "task stream limit");
    const auto inputs = task_values_.snapshot(items.bits, span ? items.index : 0u, count);
    for (const auto id : inputs)
        if (!id) site.error(6, "System.ArgumentException");
    each_slots_ += count;
    auto& stream = each_streams_.emplace_back();
    stream.ready.reserve(count);
    Value result{static_cast<uint32_t>(each_streams_.size()), Kind::TaskService, output.token};
    uint32_t gate = 0;
    for (const auto id : inputs) {
        if (task_values_.get(id).pending) {
            if (!gate) gate = task_values_.pending();
            register_async_wait(id, {result, {}, gate}, site);
            ++stream.pending;
        } else {
            stream.ready.push_back(id);
        }
    }
    return result;
}

void each_notify(Value handle, uint32_t gate, uint32_t parent, Location site) {
    auto& stream = each_streams_.at(handle.bits - 1);
    if (!stream.pending) site.error(3, "duplicate stream notification");
    if (!--stream.pending) task_values_.complete(gate, 0, 0);
    stream.ready.push_back(parent);
    if (!stream.active) return;
    auto& cursor = each_cursors_.at(stream.active - 1);
    const auto move = cursor.move;
    if (!move || !task_values_.get(move).pending) return;
    cursor.current = stream.ready.at(stream.next++);
    cursor.move = 0;
    if (cursor.ticket) {
        const auto slot = cancellation_waiters_.find(cursor.cancellation);
        if (slot != cancellation_waiters_.end()) {
            slot->second.erase(cursor.ticket);
            if (slot->second.empty()) cancellation_waiters_.erase(slot);
        }
        cursor.ticket = 0;
    }
    task_values_.complete(move, 1, 0);
    resume_tasks(move, site);
}

Value each_operation(TaskOp op, Value receiver, Location site) {
    site.nonnull(receiver);
    auto& cursor = each_cursors_.at(receiver.bits - 1);
    if (op == TaskOp::EachCurrent) return {cursor.current, Kind::TaskValue};
    if (cursor.move) {
        if (task_values_.get(cursor.move).pending)
            site.error(5, "concurrent operations on an async task enumerator");
        cursor.done = true; // The pending move was canceled.
    }
    cursor.current = 0;
    if (op == TaskOp::EachDispose) {
        cursor.done = true;
        return {0, Kind::ValueTaskInt, 1};
    }
    auto& stream = each_streams_.at(cursor.stream - 1);
    if (!cursor.done && !stream.active) stream.active = receiver.bits;
    const bool ready = stream.next < stream.ready.size();
    if (cursor.done || stream.active != receiver.bits || (!ready && !stream.pending)) {
        cursor.done = true;
        return {0, Kind::ValueTaskInt, 2};
    }
    const auto token = cursor.cancellation;
    if (cancellation_requested(token)) {
        cursor.done = true;
        const auto id = task_values_.pending();
        uint32_t cause = 0;
        if (ready) {
            cause = exception_id("System.OperationCanceledException", site);
            exception_types_.at(cause - 1).cancellation = token;
        }
        task_values_.complete(id, 0, cause, true, token);
        Value canceled{id, Kind::ValueTaskInt, 2};
        canceled.high = 1;
        return canceled;
    }
    if (ready) {
        cursor.current = stream.ready.at(stream.next++);
        return {1, Kind::ValueTaskInt, 2};
    }
    cursor.move = task_values_.pending(true);
    if (token >= 2 && !cancel_sources_.at(token - 2).disposed) {
        cursor.ticket = ++next_ticket_;
        cancellation_waiters_[token].emplace(cursor.ticket, CancellationWaiter{0, cursor.move});
    }
    Value pending{cursor.move, Kind::ValueTaskInt, 2};
    pending.high = 1;
    return pending;
}
