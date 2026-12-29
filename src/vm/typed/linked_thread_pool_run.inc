// Included in Execution. A PoolCell carries a checked reference to a member
// of this invocation's queue. Managed payloads stay in the GC-scanned job.
using PoolRoutine = LinkedThreadPool::Routine;
using PoolField = LinkedThreadPool::Field;
enum class PoolTag : uint8_t {
    Null, Number, Callback, State, Thread, Context, Item, Queue, Concurrent, Segment, Slots,
    Separated, Positions, Outstanding, Tail, Slot, Sequence, Work, Native, Address, Local,
    Handle, Text, Exception, Closure, Action, ItemAddress
};
struct PoolCell {
    PoolTag tag = PoolTag::Null;
    uint32_t bits = 0;
    void require(PoolTag expected, Location site) const {
        if (tag != expected) site.error(3, "invalid queue operand");
    }
};
struct PoolJob {
    const LinkedThreadPool* graph = nullptr;
    Value callback, state;
    PoolCell stored_callback, stored_state, context;
    uint32_t ticket = 0;
    uint32_t enqueue_il = 0;
    bool claimed = false;
    bool stored = false;
    bool published = false;
    bool invoked = false;
};

// The single-segment queue is private to this cooperative scheduler. A full
// segment reaches EnqueueSlow, which is outside this profile and fails closed.
static constexpr uint32_t pool_capacity = 32;
static constexpr uint32_t pool_marker = 0x51570001u;
using PoolWord = threading::InterlockedCell<int32_t>;
struct PoolQueue {
    PoolWord sequence[pool_capacity];
    PoolWord tail, outstanding;
    threading::InterlockedCell<int64_t> work;
    uint32_t head = 0;
    bool requested = false;
    PoolCell closure, shim;
    PoolQueue() {
        for (uint32_t i = 0; i < pool_capacity; ++i)
            sequence[i].volatile_write(static_cast<int32_t>(i));
    }
} pool_queue_;
std::map<uint32_t, PoolJob> pool_jobs_;

PoolCell pool_field(PoolJob& job, const Instruction& ins, PoolCell self, PoolCell value, Location site) {
    using F = PoolField;
    using T = PoolTag;
    const auto read = [&](T owner, uint32_t op = 0x7b) {
        self.require(owner, site);
        if (ins.op != op) site.error(3, "invalid queue field access");
    };
    const auto number = [](uint32_t n) { return PoolCell{T::Number, n}; };
    const auto index = job.ticket % pool_capacity;
    switch (job.graph->field(ins.operand)) {
    case F::ThreadSlot:
        if (ins.op == 0x80) {
            value.require(T::Thread, site);
            check_current_thread({value.bits, Kind::SyncPrimitive}, site, true);
            return {};
        }
        read(T::Null, 0x7e);
        return {T::Thread, current_thread_slot().bits};
    case F::ExecutionContext:
        if (ins.op == 0x7d) {
            read(T::Thread, 0x7d);
            check_current_thread({self.bits, Kind::SyncPrimitive}, site, false);
            value.require(T::Context, site);
            if (!job.published || !value.bits || value.bits != job.context.bits ||
                value.bits > ambient_payloads_.size()) site.error(3, "invalid captured context");
            // execute_task_work owns the ambient restore scope, including exception paths.
            ambient_context_ = value.bits;
            return {};
        }
        read(T::Thread);
        check_current_thread({self.bits, Kind::SyncPrimitive}, site, false);
        if (!ambient_suppressed_ && ambient_context_ == 1) return {};
        return {T::Context, ambient_context_};
    case F::DefaultContext:
        read(T::Null, 0x7e);
        return {T::Context, 1};
    case F::Suppressed:
        read(T::Context);
        return number(ambient_suppressed_);
    case F::DefaultFlag:
        read(T::Context);
        return number(self.bits == 1);
    case F::WorkQueue:
        read(T::Null, 0x7e);
        return {T::Queue, 1};
    case F::Notifications:
        read(T::Context);
        // The ambient provider supports scalar AsyncLocal keys without change callbacks.
        return {};
    case F::Context:
        if (ins.op == 0x7b) {
            read(T::Item);
            return job.context;
        }
        read(T::Item, 0x7d);
        value.require(T::Context, site);
        if (!value.bits || value.bits != ambient_context_ || ambient_suppressed_)
            site.error(3, "invalid context capture");
        job.context = value;
        return {};
    case F::ContextShim: case F::Closure: {
        const bool action = job.graph->field(ins.operand) == F::ContextShim;
        auto& cell = action ? pool_queue_.shim : pool_queue_.closure;
        if (ins.op == 0x80) {
            value.require(action ? T::Action : T::Closure, site);
            if (cell.bits) site.error(3, "duplicate work item initialization");
            cell = value;
            return {};
        }
        read(T::Null, 0x7e);
        if (!cell.bits) site.error(3, "missing work item initialization");
        return cell;
    }
    case F::CapturedCallback: case F::Callback:
        self.require(T::Item, site);
        if (ins.op == 0x7b) return job.stored_callback;
        read(T::Item, 0x7d);
        value.require(job.stored_callback.bits ? T::Null : T::Callback, site);
        job.stored_callback = value;
        return {};
    case F::CapturedState: case F::State:
        self.require(T::Item, site);
        if (ins.op == 0x7b) return job.stored_state;
        read(T::Item, 0x7d);
        if (value.tag != T::Null) value.require(T::State, site);
        job.stored_state = value;
        return {};
    case F::Logging:
        read(T::Queue);
        return number(0);
    case F::Experiment: case F::Assignable:
        // Single global queue without ETW logging or worker-local partitions.
        read(T::Null, 0x7e);
        return number(0);
    case F::WorkItems:
        read(T::Queue);
        return {T::Concurrent, 1};
    case F::Separated:
        read(T::Queue, 0x7c);
        return {T::Separated, 1};
    case F::Outstanding:
        read(T::Separated, 0x7c);
        return {T::Outstanding, 1};
    case F::Segment:
        read(T::Concurrent);
        if (!ins.is_volatile) site.error(3, "non-volatile queue tail");
        return {T::Segment, 1};
    case F::Slots:
        read(T::Segment);
        return {T::Slots, 1};
    case F::Mask:
        read(T::Segment);
        return number(pool_capacity - 1);
    case F::Positions:
        read(T::Segment, 0x7c);
        return {T::Positions, 1};
    case F::Tail:
        read(T::Positions, 0x7c);
        return {T::Tail, 1};
    case F::Sequence:
        read(T::Slot, 0x7c);
        return {T::Sequence, self.bits};
    case F::Item:
        read(T::Slot, 0x7d);
        value.require(T::Item, site);
        if (!job.claimed || job.stored || index != self.bits) site.error(3, "invalid queue slot assignment");
        job.stored = true;
        return {};
    case F::VolatileValue:
        if (!ins.is_volatile) site.error(3, "non-volatile queue sequence");
        if (ins.op == 0x7b) {
            if (self.tag == T::Tail) return number(pool_queue_.tail.volatile_read());
            self.require(T::Sequence, site);
            return number(pool_queue_.sequence[self.bits].volatile_read());
        }
        read(T::Sequence, 0x7d);
        value.require(T::Number, site);
        if (!job.stored || job.published || index != self.bits || value.bits != job.ticket + 1)
            site.error(3, "invalid queue publication");
        pool_queue_.sequence[index].volatile_write(interp::signed_bits(value.bits));
        job.published = true;
        return {};
    case F::Windows:
        read(T::Null, 0x7e);
        return number(1);
    case F::Work:
        if (ins.op == 0x7f) return {T::Work, 1};
        read(T::Null, 0x7e);
        return {T::Native, static_cast<uint32_t>(pool_queue_.work.volatile_read())};
    case F::Zero:
        read(T::Null, 0x7e);
        return {T::Native, 0};
    default:
        site.error(5, "unsupported thread pool field");
    }
}

std::optional<PoolCell> pool_service(PoolJob& job, PoolRoutine id, const std::vector<PoolCell>& args,
                                     std::vector<PoolCell>& locals, Location site) {
    using T = PoolTag;
    using R = PoolRoutine;
    const auto get = [&](size_t index, T expected) {
        const auto cell = args.at(index);
        cell.require(expected, site);
        return cell.bits;
    };
    const auto number = [](uint32_t n) { return PoolCell{T::Number, n}; };
    switch (id) {
    case R::Handle:
        return PoolCell{T::Handle, get(0, T::Local)};
    case R::GetThread: {
        auto& local = locals.at(get(0, T::Handle));
        local.require(T::Null, site);
        local = {T::Thread, acquire_thread(site).bits};
        return std::nullopt;
    }
    case R::Exchange:
        get(0, T::Outstanding);
        return number(pool_queue_.outstanding.exchange(interp::signed_bits(get(1, T::Number))));
    case R::CompareExchange: {
        get(0, T::Tail);
        const auto desired = get(1, T::Number), expected = get(2, T::Number);
        if (job.claimed || desired != expected + 1) site.error(3, "invalid queue claim");
        const auto old = pool_queue_.tail.compare_exchange(interp::signed_bits(desired), interp::signed_bits(expected));
        if (static_cast<uint32_t>(old) == expected) {
            job.ticket = expected;
            job.claimed = true;
        }
        return number(old);
    }
    case R::CompareWide:
        get(0, T::Work);
        return PoolCell{T::Native, static_cast<uint32_t>(
            pool_queue_.work.compare_exchange(get(1, T::Native), get(2, T::Native)))};
    case R::As: case R::AsRef:
        if (args.at(0).tag != T::Tail && args[0].tag != T::Sequence && args[0].tag != T::Work)
            site.error(3, "invalid queue byref");
        return args[0];
    case R::Create:
        if (!get(0, T::Address) || get(1, T::Native) || get(2, T::Native))
            site.error(5, "unsupported worker configuration");
        return PoolCell{T::Native, 1};
    case R::Submit:
        if (!job.published || !get(0, T::Native) || args[0].bits != static_cast<uint32_t>(pool_queue_.work.volatile_read()))
            site.error(3, "invalid worker request");
        pool_queue_.requested = true;
        return std::nullopt;
    case R::ActionCtor:
        if (!get(0, T::Closure) || job.graph->call(get(1, T::Address)) != R::Shim)
            site.error(3, "invalid context delegate");
        return PoolCell{T::Action, args[1].bits};
    case R::Invoke:
        if (job.invoked || !job.published || !get(0, T::Callback) || job.stored_callback.bits ||
            args.at(1).tag != job.stored_state.tag || args[1].bits != job.stored_state.bits)
            site.error(3, "invalid queued callback");
        job.invoked = true;
        return std::nullopt;
    case R::NullCtor: {
        constexpr auto reason = "System.ArgumentNullException";
        const auto error = exception_id(reason, site);
        auto& record = exception_types_.at(error - 1);
        record.parameter = strings_.create(job.graph->text(get(0, T::Text)));
        record.message = exception_text(strings_, reason, 0, record.parameter);
        return PoolCell{T::Exception, error};
    }
    default:
        site.error(5, "unsupported thread pool service");
    }
}

std::optional<PoolCell> pool_run(PoolJob& job, PoolRoutine routine, const std::vector<PoolCell>& args,
                                 size_t depth, Location caller) {
    using R = PoolRoutine;
    using T = PoolTag;
    if (frames_.size() + depth >= depth_) caller.error(7, "thread pool call depth");
    const auto& graph = *job.graph;
    const auto& fn = graph.body(routine);
    std::vector<PoolCell> stack;
    std::vector<PoolCell> locals(fn.method->local_count);
    size_t pc = 0;
    while (pc < fn.code.size()) {
        const auto& ins = fn.code[pc++];
        const Location site{fn.method->token, ins.il, fn.origin};
        if (job.invoked && ins.op != 0x2a) site.error(3, "unexpected work after WaitCallback.Invoke");
        if (!remaining_) site.error(7, "thread pool instruction limit");
        --remaining_;
        const auto pop = [&]() {
            if (stack.empty()) site.error(3, "empty thread pool stack");
            const auto top = stack.back();
            stack.pop_back();
            return top;
        };
        const auto op = ins.op;
        if (op >= 0x02 && op <= 0x05) stack.push_back(args.at(ins.operand));
        else if (op >= 0x06 && op <= 0x09) stack.push_back(locals.at(ins.operand));
        else if (op >= 0x0a && op <= 0x0d) locals.at(ins.operand) = pop();
        else if (op >= 0x15 && op <= 0x20) stack.push_back({T::Number, ins.operand});
        else switch (op) {
        case 0x0f:
            args.at(ins.operand).require(T::Item, site);
            stack.push_back({T::ItemAddress, args.at(ins.operand).bits});
            break;
        case 0x12: stack.push_back({T::Local, ins.operand}); break;
        case 0x14: stack.push_back({}); break;
        case 0x25: {
            const auto value = pop();
            stack.push_back(value);
            stack.push_back(value);
            break;
        }
        case 0x26: pop(); break;
        case 0x28: case 0x6f: case 0x73: {
            const auto id = graph.call(ins.operand);
            if (id == R::Unsupported) site.error(5, "unsupported thread pool call");
            const auto& target = graph.body(id);
            const auto& method = *target.method;
            const bool construct = op == 0x73;
            const auto count = method.parameter_count + (!construct && !(method.flags & 0x10u) ? 1u : 0u);
            if (count > stack.size()) site.error(3, "missing thread pool arguments");
            std::vector<PoolCell> parameters(stack.end() - count, stack.end());
            stack.resize(stack.size() - count);
            if (construct) {
                if (id == R::ItemCtor || id == R::CaptureCtor)
                    parameters.insert(parameters.begin(), PoolCell{T::Item, 1});
                else if (id == R::ClosureCtor)
                    parameters.insert(parameters.begin(), PoolCell{T::Closure, 1});
                else if (id != R::NullCtor && id != R::ActionCtor)
                    site.error(5, "unsupported thread pool constructor");
            }
            std::optional<PoolCell> result;
#ifdef NOVACLR_BCL_AUDIT
            const auto trace = [&](const char* event) {
                const auto* hash = graph.image().sha256.data();
                priority_linked(hash, fn.method->token, ins.il, ins.operand, hash, method.token,
                                method.type.c_str(), method.name.c_str(), event);
            };
            trace(target.code.empty() ? "service" : "enter");
#endif
            if (id == R::ConcurrentEnqueue && routine == R::Enqueue) job.enqueue_il = ins.il;
            if (id == R::ActionInvoke) {
                parameters.at(0).require(T::Action, site);
                parameters.at(1).require(T::Item, site);
                const auto shim = graph.call(parameters.front().bits);
                if (shim != R::Shim) site.error(3, "invalid worker delegate target");
#ifdef NOVACLR_BCL_AUDIT
                const auto& shim_method = *graph.body(shim).method;
                const auto shim_trace = [&](const char* event) {
                    const auto* hash = graph.image().sha256.data();
                    priority_linked(hash, fn.method->token, ins.il, ins.operand, hash, shim_method.token,
                                    shim_method.type.c_str(), shim_method.name.c_str(), event);
                };
                shim_trace("enter");
                try {
#endif
                    result = pool_run(job, shim, {pool_queue_.closure, parameters[1]}, depth + 1, site);
#ifdef NOVACLR_BCL_AUDIT
                } catch (...) {
                    shim_trace("unwind");
                    throw;
                }
                shim_trace("return");
#endif
            } else if (target.code.empty()) {
                result = pool_service(job, id, parameters, locals, site);
            } else {
#ifdef NOVACLR_BCL_AUDIT
                try {
#endif
                    result = pool_run(job, id, parameters, depth + 1, site);
#ifdef NOVACLR_BCL_AUDIT
                } catch (...) {
                    trace("unwind");
                    throw;
                }
                trace("return");
#endif
            }
            if (construct && !target.code.empty()) result = parameters.front();
            if (result) stack.push_back(*result);
            break;
        }
        case 0x2a:
            if (stack.size() > 1) site.error(3, "unbalanced thread pool stack");
            if (stack.empty()) return std::nullopt;
            return pop();
        case 0x2b: pc = ins.target; break;
        case 0x2c: case 0x2d:
            if ((pop().bits != 0) == (op == 0x2d)) pc = ins.target;
            break;
        case 0x2e: case 0x2f: case 0x31: case 0x33: {
            const auto right = interp::signed_bits(pop().bits), left = interp::signed_bits(pop().bits);
            if ((op == 0x2e && left == right) || (op == 0x2f && left >= right) ||
                (op == 0x31 && left <= right) || (op == 0x33 && left != right)) pc = ins.target;
            break;
        }
        case 0x45: {
            const auto index = pop().bits;
            if (index < ins.targets.size()) pc = ins.targets[index];
            break;
        }
        case 0x58: case 0x59: case 0x5f: {
            const auto right = pop(), left = pop();
            left.require(T::Number, site);
            right.require(T::Number, site);
            stack.push_back({T::Number, op == 0x58 ? left.bits + right.bits :
                                       op == 0x59 ? left.bits - right.bits : left.bits & right.bits});
            break;
        }
        case 0x6a: case 0xd3: {
            const auto handle = pop();
            handle.require(T::Native, site);
            stack.push_back(handle);
            break;
        }
        case 0x71: {
            const auto address = pop();
            address.require(T::ItemAddress, site);
            stack.push_back({T::Item, address.bits});
            break;
        }
        case 0x72: stack.push_back({T::Text, ins.operand}); break;
        case 0x7a: {
            const auto error = pop();
            error.require(T::Exception, site);
#ifdef NOVACLR_BCL_AUDIT
            const auto* hash = graph.image().sha256.data();
            priority_linked(hash, fn.method->token, ins.il, 0, hash, fn.method->token,
                            fn.method->type.c_str(), fn.method->name.c_str(), "throw");
#endif
            throw Raised{{6, site.token, site.il, "System.ArgumentNullException", site.image}, error.bits};
        }
        case 0x7b: case 0x7c: case 0x7d: case 0x7e: case 0x7f: case 0x80: {
            const bool store = op == 0x7d || op == 0x80;
            const auto value = store ? pop() : PoolCell{};
            const auto owner = op <= 0x7d ? pop() : PoolCell{};
            if (op == 0x7e) {
                const auto field_id = graph.field(ins.operand);
                const auto init = field_id == PoolField::ContextShim && !pool_queue_.shim.bits ? R::ClassInit
                                : field_id == PoolField::Closure && !pool_queue_.closure.bits ? R::ClosureInit
                                : R::Unsupported;
                if (init != R::Unsupported) {
#ifdef NOVACLR_BCL_AUDIT
                    const auto& cctor = *graph.body(init).method;
                    const auto init_trace = [&](const char* event) {
                        const auto* hash = graph.image().sha256.data();
                        priority_linked(hash, fn.method->token, ins.il, ins.operand, hash, cctor.token,
                                        cctor.type.c_str(), cctor.name.c_str(), event);
                    };
                    init_trace("enter");
                    try {
#endif
                        pool_run(job, init, {}, depth + 1, site);
#ifdef NOVACLR_BCL_AUDIT
                    } catch (...) {
                        init_trace("unwind");
                        throw;
                    }
                    init_trace("return");
#endif
                }
            }
            const auto result = pool_field(job, ins, owner, value, site);
            if (!store) stack.push_back(result);
            break;
        }
        case 0x8f: {
            const auto index = pop();
            index.require(T::Number, site);
            pop().require(T::Slots, site);
            if (index.bits >= pool_capacity) site.error(3, "invalid queue slot index");
            stack.push_back({T::Slot, index.bits});
            break;
        }
        case 0xfe03: {
            const auto right = pop(), left = pop();
            stack.push_back({T::Number, left.bits > right.bits ? 1u : 0u});
            break;
        }
        case 0xfe06:
            if (graph.call(ins.operand) != R::DispatchAddress && graph.call(ins.operand) != R::Shim)
                site.error(5, "unsupported worker callback");
            stack.push_back({T::Address, ins.operand});
            break;
        default:
            site.error(5, "unsupported thread pool instruction");
        }
    }
    caller.error(3, "unterminated thread pool method");
}

void thread_pool_call(Frame& frame, const Instruction& ins, const Call& bound, Location site) {
    const auto* graph = plan_.dependencies ? plan_.dependencies->thread_pool(*plan_.image, ins.operand) : nullptr;
    if (!graph) site.error(5, "missing thread pool graph");
    const auto args = frame.take(bound.signature.parameters.size());
    CallbackFrame guard(callbacks_, {}, args);
    PoolJob job;
    job.graph = graph;
    job.callback = args.at(0);
    job.state = args.size() == 2 && args[1].bits ? args[1] : Value{0, Kind::Object};
    if (job.callback.bits && job.callback.kind != Kind::Delegate) site.error(3, "invalid WaitCallback");
    std::vector<PoolCell> parameters{{PoolTag::Callback, job.callback.bits}};
    if (args.size() == 2) parameters.push_back({PoolTag::State, job.state.bits});
#ifdef NOVACLR_BCL_AUDIT
    linked_event(frame, ins, graph->image(), graph->entry(), "enter");
    const auto leave = [&](bool failed) {
        linked_event(frame, ins, graph->image(), graph->entry(), failed ? "unwind" : "return");
        priority_trace(graph->entry().type.c_str(), graph->entry().name.c_str(), frame.function->method->token,
                       ins.il, failed ? 0x20001u : 0x20000u, graph->entry().token);
    };
    try {
#endif
        const auto status = pool_run(job, graph->root(), parameters, 0, site);
        if (!status || status->tag != PoolTag::Number || !status->bits ||
            !job.published || !job.enqueue_il || !pool_queue_.requested || !job.stored_callback.bits)
            site.error(3, "incomplete thread pool enqueue");
        // The first request opens the cooperative worker. Further publications
        // can share that outstanding request until the first dequeue.
        const auto child = task_values_.pending();
        pool_jobs_.emplace(child, job);
        auto& work = task_work_[child];
        work.callback = {child, Kind::TaskService, pool_marker};
        work.observer = true;
        activate_task(child, false, site);
        frame.stack.push_back(Value::number(interp::signed_bits(status->bits)));
#ifdef NOVACLR_BCL_AUDIT
    } catch (...) {
        leave(true);
        throw;
    }
    leave(false);
#endif
}

Value run_pool_worker(uint32_t child, Location site) {
    const auto pending = pool_jobs_.find(child);
    if (pending == pool_jobs_.end()) site.error(3, "missing thread pool job");
    auto& job = pending->second;
    auto& queue = pool_queue_;
    auto& sequence = queue.sequence[job.ticket % pool_capacity];
    if (queue.head != job.ticket || static_cast<uint32_t>(sequence.volatile_read()) != job.ticket + 1)
        site.error(3, "invalid worker dequeue");
    ++queue.head;
    queue.outstanding.exchange(0);
    queue.requested = false;
    sequence.volatile_write(interp::signed_bits(job.ticket + pool_capacity));
    const auto callback = job.callback;
    const auto state = job.state;
    const auto entry = job.context.bits ? PoolRoutine::CaptureExecute : PoolRoutine::Execute;
#ifdef NOVACLR_BCL_AUDIT
    const auto& graph = *job.graph;
    const auto& enqueue = *graph.body(PoolRoutine::Enqueue).method;
    const auto& target = *graph.body(entry).method;
    const auto trace = [&](const char* event) {
        const auto* hash = graph.image().sha256.data();
        priority_linked(hash, enqueue.token, job.enqueue_il, target.token, hash, target.token,
                        target.type.c_str(), target.name.c_str(), event);
    };
    trace("enter");
#endif
    try {
        const auto result = pool_run(job, entry, {{PoolTag::Item, 1}}, 0, site);
        if (result || !job.invoked) site.error(3, "incomplete queued callback");
    } catch (...) {
#ifdef NOVACLR_BCL_AUDIT
        trace("unwind");
#endif
        pool_jobs_.erase(pending);
        throw;
    }
#ifdef NOVACLR_BCL_AUDIT
    trace("return");
#endif
    pool_jobs_.erase(pending);
    invoke_delegate(callback, {state}, site);
    return {};
}
