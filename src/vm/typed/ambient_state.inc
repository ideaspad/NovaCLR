// A single invocation owns all identities. Capturing an execution context
// copies an ID. AsyncLocal writes publish a new snapshot, never mutate one
// already shared by Capture or a cancellation registration.
struct AmbientLocal {
    int32_t value = 0;
    bool created = false;
    bool disposed = false;
    Value factory;
};
struct AmbientRegistration {
    uint32_t token;
    uint64_t ticket;
    Value callback;
    uint32_t context;
    uint32_t synchronization;
    bool stateful;
    Value argument;
};
std::vector<AmbientRegistration> ambient_callbacks_;
std::vector<AmbientLocal> ambient_locals_;
std::vector<std::map<uint32_t, int32_t>> ambient_snapshots_{1};
// Re-enabling flow with nonempty logical data produces a new context
// identity, but can reuse the same immutable dictionary.
std::vector<uint32_t> ambient_payloads_{0};
size_t ambient_entries_ = 0;
uint32_t ambient_context_ = 1;
uint32_t ambient_sync_ = 0;
uint32_t ambient_sync_count_ = 0;
bool ambient_suppressed_ = false;

void enable_task_flow(Location site) {
    const auto payload = ambient_payloads_.at(ambient_context_ - 1);
    if (payload) {
        if (ambient_payloads_.size() >= 65536) site.error(7, "execution context identity limit");
        ambient_payloads_.push_back(payload);
        ambient_context_ = static_cast<uint32_t>(ambient_payloads_.size());
    }
    ambient_suppressed_ = false;
}

// As with TaskCompletionSource fields, a target can escape through a static
// reference. Store a non-recycling cookie instead of an invocation-local ID.
// Neither immutable contexts nor AsyncLocal<int> keys own managed references.
std::map<std::pair<uint32_t, uint32_t>, uint32_t> ambient_cookies_;
std::map<uint32_t, std::pair<uint32_t, uint32_t>> ambient_by_cookie_;

void ambient_field(Frame& frame, const Instruction& ins, Type type, Location site) {
    if (!ambient::flow_reference(type)) site.error(5, "unsupported ambient field");
    if (ins.op == 0x7b) {
        const auto owner = frame.pop();
        site.nonnull(owner);
        const auto cookie = storage_.read(owner.bits, ins.operand);
        uint32_t id = 0;
        if (cookie) {
            const auto found = ambient_by_cookie_.find(cookie);
            if (found == ambient_by_cookie_.end() || found->second.first != type.token)
                site.error(5, "execution context field belongs to another invocation");
            id = found->second.second;
        }
        frame.stack.push_back({id, type.kind, type.token});
        return;
    }
    if (ins.op != 0x7d) site.error(5, "unsupported execution context field address");
    const auto value = frame.pop();
    const auto owner = frame.pop();
    site.nonnull(owner);
    uint32_t cookie = 0;
    if (value.bits) {
        const auto limit = type == ambient::context ? ambient_payloads_.size() : ambient_locals_.size();
        if (value.kind != type.kind || value.index != type.token || value.bits > limit)
            site.error(3, "invalid execution context field store");
        const auto key = std::make_pair(type.token, value.bits);
        auto& assigned = ambient_cookies_[key];
        if (!assigned) {
            assigned = new_gc_handle_id();
            if (!assigned) site.error(7, "execution context field cookie limit");
            ambient_by_cookie_.emplace(assigned, key);
        }
        cookie = assigned;
    }
    storage_.write(owner.bits, ins.operand, cookie);
}

uint32_t capture_task_context() const {
    return ambient_suppressed_ ? 0u : ambient_context_;
}

// The iterative completion drain can outlive an inner callback's scope.
// Depth distinguishes a prior capture from a direct completion even when
// both happen to refer to the same immutable snapshot.
size_t ambient_scope_depth_ = 0;
struct TaskSite {
    size_t depth;
    uint32_t logical;
    uint32_t sync;
    uint32_t scheduler;
    uint32_t task;
    bool suppressed;
};

TaskSite task_site() const {
    return {ambient_scope_depth_, ambient_context_, ambient_sync_, active_scheduler_,
            current_task_, ambient_suppressed_};
}

void restore_task_site(TaskSite site) {
    ambient_context_ = site.logical;
    ambient_sync_ = site.sync;
    active_scheduler_ = site.scheduler;
    current_task_ = site.task;
    ambient_suppressed_ = site.suppressed;
}

// Keep the logical capture separate from the execution site. An inline
// callback sees the current synchronization context. Posting to the base
// SynchronizationContext or the default queue starts a clean turn.
// Zero is an absent capture; one is the initial, empty logical snapshot.
class TaskAmbientScope {
public:
    TaskAmbientScope(Execution& execution, uint32_t capture, bool posted, bool direct = false)
        : owner_(execution), previous_(execution.task_site()), direct_(direct) {
        if (!direct_) ++owner_.ambient_scope_depth_;
        if (posted) owner_.ambient_sync_ = 0;
        if (capture || posted) {
            owner_.ambient_context_ = capture ? capture : 1u;
            owner_.ambient_suppressed_ = false;
        }
    }
    TaskAmbientScope(const TaskAmbientScope&) = delete;
    TaskAmbientScope& operator=(const TaskAmbientScope&) = delete;
    ~TaskAmbientScope() {
        if (direct_) {
            owner_.active_scheduler_ = previous_.scheduler;
            owner_.current_task_ = previous_.task;
        } else {
            --owner_.ambient_scope_depth_;
            owner_.restore_task_site(previous_);
        }
    }

private:
    Execution& owner_;
    TaskSite previous_;
    bool direct_;
};

void detach_ambient_callbacks(uint32_t token, bool reset = false) {
    const auto found = cancellation_waiters_.find(token);
    if (found == cancellation_waiters_.end()) return;
    for (const auto& item : found->second) {
        if (!item.second.registration) continue;
        auto& entry = ambient_callbacks_.at(item.second.registration - 1);
        entry.callback = {};
        entry.argument = {};
        if (reset) entry.ticket = 0;
    }
}

void run_ambient_callback(uint32_t id, Location site) {
    // A callback may register new listeners or run nested cancellation.
    // Drop the table reference before entering managed code.
    const auto item = ambient_callbacks_.at(id - 1);
    ambient_callbacks_.at(id - 1).callback = {};
    ambient_callbacks_.at(id - 1).argument = {};
    ambient_callbacks_.at(id - 1).ticket = 0;
    std::optional<TaskAmbientScope> scope;
    if (item.context) scope.emplace(*this, item.context, false);
    const auto synchronization = ambient_sync_;
    if (item.synchronization) ambient_sync_ = item.synchronization;
    const auto restore = [&] {
        if (item.synchronization) ambient_sync_ = synchronization;
    };
    try {
        if (item.stateful) invoke_delegate(item.callback, {item.argument}, site);
        else invoke_delegate(item.callback, {}, site);
    } catch (...) {
        restore();
        throw;
    }
    restore();
}

void dispose_ambient(Value receiver, Location site) {
    site.nonnull(receiver);
    if (receiver.index == ambient::local.token) {
        ambient_locals_.at(receiver.bits - 1).disposed = true;
        ambient_locals_.at(receiver.bits - 1).factory = {};
    } else if (receiver.index != ambient::context.token) {
        site.error(3, "invalid disposable context");
    }
}

Value ambient_local_text(Value receiver, Location site) {
    Call query{};
    query.owner = ambient::local;
    query.id = static_cast<uint32_t>(ambient::Op::LocalText);
    return ambient_operation(query, receiver, {}, site);
}

Value ambient_operation(const Call& call, Value receiver, const std::vector<Value>& args, Location site) {
    using Op = ambient::Op;
    const auto op = static_cast<Op>(call.id);
    const auto object = [](Type type, uint32_t id) { return Value{id, type.kind, type.token}; };
    const auto fail_context = [&](const char* reason, const char16_t* name = nullptr, const char16_t* message = nullptr) {
        const auto id = exception_id(reason, site);
        auto& record = exception_types_.at(id - 1);
        if (name) record.parameter = strings_.create(name);
        record.message = exception_text(strings_, reason, message ? strings_.create(message) : 0, record.parameter);
        throw Raised{{6, site.token, site.il, reason}, id};
    };
    constexpr auto invalid = "System.InvalidOperationException";
    if (op == Op::Construct && call.owner == ambient::source) {
        const bool interval = args[0].kind == Kind::TimeSpan;
        if (args.size() > 1 && !args[1].bits) fail_context("System.ArgumentNullException", u"timeProvider");
        int64_t delay = args[0].integer();
        if (interval) {
            const auto ticks = args[0].numeric().bits;
            delay = ticks > INT64_MAX ? -static_cast<int64_t>((0ull - ticks) / 10000)
                                      : static_cast<int64_t>(ticks / 10000);
        }
        if (delay < -1 || delay > 4294967294LL)
            fail_context("System.ArgumentOutOfRangeException", interval ? u"delay" : u"millisecondsDelay");
        if (delay > 0) site.error(5, "positive cancellation delay requires a scheduler");
        const auto created = new_cancel_source({}, site);
        if (!delay) cancel_source(created.bits, site);
        return created;
    }
    if (op == Op::Construct && (call.owner == ambient::local || call.owner == ambient::async)) {
        if (ambient_locals_.size() >= 65536) site.error(7, "thread local limit");
        const bool factory = !args.empty() && call.signature.parameters[0].kind == Kind::Delegate;
        if (factory && !args[0].bits) fail_context("System.ArgumentNullException", u"valueFactory");
        ambient_locals_.emplace_back();
        if (factory) ambient_locals_.back().factory = args[0];
        return object(call.owner, static_cast<uint32_t>(ambient_locals_.size()));
    }
    if (op == Op::Run || op == Op::Send) {
        const bool run = op == Op::Run;
        if (!run) site.nonnull(receiver);
        if (run && !args[0].bits) fail_context(invalid, nullptr, u"Cannot call Set on a null context");
        const Value callback = args.at(run ? 1 : 0);
        site.nonnull(callback);
        if (!run) return invoke_delegate(callback, {args.back()}, site);
        TaskAmbientScope scope(*this, args[0].bits, false);
        invoke_delegate(callback, {args.back()}, site);
        return {};
    }
    if (op == Op::Register || op == Op::RegisterState || op == Op::RegisterUnsafe) {
        if (!args.at(0).bits) fail_context("System.ArgumentNullException", u"callback");
        const auto token = slot(receiver, site).bits;
        const bool stateful = op != Op::Register;
        if (cancellation_requested(token)) {
            if (stateful) invoke_delegate(args[0], {args.at(1)}, site);
            else invoke_delegate(args[0], {}, site);
            return {0, Kind::AmbientValue};
        }
        if (!token || cancel_sources_.at(token - 2).disposed) return {0, Kind::AmbientValue};
        if (ambient_callbacks_.size() >= 65536) site.error(7, "registration limit");
        const auto ticket = ++next_ticket_;
        const auto sync = args.size() > (stateful ? 2u : 1u) && (args.back().bits & 255u) ? ambient_sync_ : 0u;
        const auto capture = ambient_suppressed_ || op == Op::RegisterUnsafe ? 0u : ambient_context_;
        ambient_callbacks_.push_back({token, ticket, args[0], capture, sync, stateful, stateful ? args[1] : Value{}});
        const auto id = static_cast<uint32_t>(ambient_callbacks_.size());
        cancellation_waiters_[token].emplace(ticket, CancellationWaiter{0, 0, false, id});
        return {id, Kind::AmbientValue};
    }
    if (op == Op::Equal || op == Op::NotEqual) {
        const auto first = call.signature.instance ? slot(receiver, site) : args.at(0);
        return Value::number((first.bits == args.back().bits) == (op == Op::Equal));
    }
    if (op == Op::Hash) return {slot(receiver, site).bits};
    if (call.owner == ambient::registration) {
        const auto id = slot(receiver, site).bits;
        if (op == Op::Token) return {id ? ambient_callbacks_.at(id - 1).token : 0u, Kind::CancelToken};
        bool removed = false;
        if (id) {
            auto& entry = ambient_callbacks_.at(id - 1);
            if (entry.ticket) {
                const auto source = cancellation_waiters_.find(entry.token);
                if (source != cancellation_waiters_.end()) {
                    source->second.erase(entry.ticket);
                    if (source->second.empty()) cancellation_waiters_.erase(source);
                }
                entry.callback = {};
                entry.argument = {};
                entry.ticket = 0;
                removed = true;
            }
        }
        if (op == Op::DisposeAsync) return {0, Kind::ValueTaskInt, 1};
        return op == Op::Unregister ? Value::number(removed) : Value{};
    }
    if (call.owner == ambient::control) {
        auto& control = slot(receiver, site);
        if (!control.bits) return {};
        if (!ambient_suppressed_) fail_context(invalid, nullptr,
            u"AsyncFlowControl objects can be used to restore flow only on a Context that had its flow suppressed.");
        enable_task_flow(site);
        control.bits = 0;
        return {};
    }
    if (op == Op::Dispose) {
        dispose_ambient(receiver, site);
        return {};
    }
    if (call.signature.instance && op != Op::Construct) site.nonnull(receiver);
    if (call.owner == ambient::local) {
        auto& state = ambient_locals_.at(receiver.bits - 1);
        if (state.disposed) fail_context("System.ObjectDisposedException",
            u"System.Threading.ThreadLocal`1[[System.Int32, System.Private.CoreLib, Version=10.0.0.0, "
            u"Culture=neutral, PublicKeyToken=7cec85d7bea7798e]]");
        if (op == Op::CreationStatus) return Value::number(state.created);
        if (op == Op::Set) {
            state.created = true;
            state.value = args.at(0).integer();
            return {};
        }
        if (!state.created && state.factory.bits) {
            const auto value = invoke_delegate(state.factory, {}, site);
            auto& target = ambient_locals_.at(receiver.bits - 1);
            if (target.created) fail_context(invalid, nullptr,
                u"The initialization function attempted to reference Value on this instance.");
            if (target.disposed) site.error(6, "System.ObjectDisposedException");
            target.value = value.integer();
        }
        auto& current = ambient_locals_.at(receiver.bits - 1);
        current.created = true;
        if (op == Op::LocalText) return {integer_text(strings_, static_cast<uint32_t>(current.value)), Kind::String};
        return Value::number(current.value);
    }
    if (call.owner == ambient::async) {
        const auto& values = ambient_snapshots_.at(ambient_payloads_.at(ambient_context_ - 1));
        if (op == Op::Get) {
            const auto it = values.find(receiver.bits);
            return Value::number(it == values.end() ? 0 : it->second);
        }
        if (ambient_payloads_.size() >= 65536 || values.size() + 1 > 262144 - ambient_entries_)
            site.error(7, "execution context snapshot limit");
        auto next = values;
        next[receiver.bits] = args.at(0).integer();
        ambient_entries_ += next.size();
        ambient_snapshots_.push_back(std::move(next));
        ambient_payloads_.push_back(static_cast<uint32_t>(ambient_snapshots_.size() - 1));
        ambient_context_ = static_cast<uint32_t>(ambient_payloads_.size());
        return {};
    }
    switch (op) {
    case Op::Capture:
        return object(ambient::context, ambient_suppressed_ ? 0 : ambient_context_);
    case Op::Restore:
        if (!args.at(0).bits) fail_context(invalid, nullptr, u"Cannot call Set on a null context");
        ambient_context_ = args[0].bits;
        ambient_suppressed_ = false;
        return {};
    case Op::IsSuppressed: return Value::number(ambient_suppressed_);
    case Op::Suppress:
        if (ambient_suppressed_) return {0, Kind::AmbientValue};
        ambient_suppressed_ = true;
        return {1, Kind::AmbientValue};
    case Op::RestoreFlow:
        if (!ambient_suppressed_) fail_context(invalid, nullptr, u"Cannot restore context flow when it is not suppressed.");
        enable_task_flow(site);
        return {};
    case Op::Current: return object(ambient::sync, ambient_sync_);
    case Op::SetCurrent:
        ambient_sync_ = args.at(0).bits;
        return {};
    case Op::Operation: return {}; // Base SynchronizationContext has no operation tracker.
    case Op::WaitRequired: return Value::number(0);
    case Op::Copy:
        if (call.owner == ambient::context) return receiver;
        [[fallthrough]];
    case Op::Construct:
        if (ambient_sync_count_ >= 65536) site.error(7, "synchronization context limit");
        return object(ambient::sync, ++ambient_sync_count_);
    default: site.error(3, "invalid ambient operation");
    }
}
