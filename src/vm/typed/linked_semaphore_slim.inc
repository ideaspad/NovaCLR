// Included inside Executor in src/vm/typed/execute.cpp.
// Executes verified .NET 10 CoreLib IL for System.Threading.SemaphoreSlim,
// preserving Monitor lock/finally unwinding, FIFO async TaskNode queueing,
// and GC root tracking across GC.Collect.
    struct LinkedSemBox {
        uint32_t obj_ref = 0; // GC-managed object handle used for Monitor identity
        bool value = false;   // StrongBox<bool>.Value (disposed flag)
    };

    struct LinkedSemNode {
        uint32_t prev = 0; // TaskNode task_id (0 = null)
        uint32_t next = 0; // TaskNode task_id (0 = null)
    };

    struct LinkedSemState {
        int32_t current_count = 0;
        int32_t max_count = 0;
        int32_t wait_count = 0;
        int32_t pulsed_count = 0;
        uint32_t lock_box = 0;     // 1-based index into linked_sem_boxes_
        uint32_t wait_handle = 0;  // 1-based index into sync_states_ (ManualEvent, 0 = null)
        uint32_t async_head = 0;   // TaskNode task_id (0 = null)
        uint32_t async_tail = 0;   // TaskNode task_id (0 = null)
    };

    std::map<uint32_t, LinkedSemState> linked_sems_; // keyed by 1-based sync_states_ slot
    std::vector<LinkedSemBox> linked_sem_boxes_;
    std::map<uint32_t, LinkedSemNode> linked_sem_nodes_; // keyed by task_id
    bool linked_sem_cctor_done_ = false;
    uint32_t linked_sem_cancel_handler_ = 0; // non-zero sentinel after .cctor
    bool linked_spin_cctor_done_ = false;
    int32_t linked_spin_count_for_wait_ = 0;

    struct SemWord {
        enum Role : uint8_t {
            Empty, I32, I64, F64, Sem, Box, WaitHandle, TaskNode, Task, TaskAwaiter,
            CancelToken, CancelReg, SpinWait, String, Exception, BoxedObj, TypeObj,
            ActionDelegate, FnPtr, LocalRef, ArgRef, Null
        };
        Role role = Empty;
        uint64_t bits = 0;
        uint32_t extra = 0; // Secondary payload (e.g., BoxedObj kind, Exception id)
        int32_t i32() const { return static_cast<int32_t>(bits); }
        uint32_t u32() const { return static_cast<uint32_t>(bits); }
        int64_t i64() const { return static_cast<int64_t>(bits); }
        double f64() const {
            double v = 0.0;
            std::memcpy(&v, &bits, sizeof(v));
            return v;
        }
        static SemWord from_f64(double v) {
            uint64_t b = 0;
            std::memcpy(&b, &v, sizeof(b));
            return {F64, b};
        }
        static SemWord from_i32(int32_t v) { return {I32, static_cast<uint32_t>(v)}; }
        static SemWord from_i64(int64_t v) { return {I64, static_cast<uint64_t>(v)}; }
        bool truthy() const { return role != Null && role != Empty && bits != 0; }
    };

    using SemArgs = std::array<SemWord, 6>;

    static uint64_t sem_monotonic_ms() {
        using namespace std::chrono;
        return static_cast<uint64_t>(duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count());
    }

    Value sem_monitor_gate(const SemWord& w, Location site) {
        if (w.role != SemWord::Box || !w.u32() || w.u32() > linked_sem_boxes_.size())
            site.error(3, "invalid SemaphoreSlim lock box");
        const auto obj = linked_sem_boxes_[w.u32() - 1].obj_ref;
        if (!obj) site.error(3, "uninitialized SemaphoreSlim lock object");
        return {obj, Kind::Object};
    }

    SemWord sem_service(const LinkedSemaphoreSlim& graph, LinkedSemaphoreSlim::Target target,
                        const SemArgs& args, std::vector<uint32_t>& completed_waiters,
                        std::vector<Value>& held_monitors, Location site) {
        using G = LinkedSemaphoreSlim;
        using W = SemWord;
        switch (target) {
        case G::SvcResource: {
            if (args[0].role != W::String) site.error(3, "invalid SemaphoreSlim resource key");
            return {W::String, linked_resource_id(*graph.module, graph.module->image, args[0].u32(), site)};
        }
        case G::SvcMonitorTryEnterFast: {
            const auto gate = sem_monitor_gate(args[0], site);
            const bool acquired = acquire_monitor(gate, true, site);
            if (acquired) held_monitors.push_back(gate);
            return W::from_i32(acquired ? 1 : 0);
        }
        case G::SvcMonitorExitFast: {
            const auto gate = sem_monitor_gate(args[0], site);
            const bool owned = owns_monitor(gate);
            if (owned) {
                release_monitor(gate, site);
                for (auto it = held_monitors.rbegin(); it != held_monitors.rend(); ++it) {
                    if (it->kind == gate.kind && it->bits == gate.bits) {
                        held_monitors.erase(std::next(it).base());
                        break;
                    }
                }
            }
            return W::from_i32(owned ? 0 : 4);
        }
        case G::SvcMonitorEnterSlow: {
            const auto gate = sem_monitor_gate(args[0], site);
            const bool acquired = acquire_monitor(gate, false, site);
            if (acquired) held_monitors.push_back(gate);
            return {};
        }
        case G::SvcMonitorExitSlow: {
            const auto gate = sem_monitor_gate(args[1], site);
            release_monitor(gate, site);
            return {};
        }
        case G::SvcMonitorPulse: {
            const auto gate = sem_monitor_gate(args[0], site);
            (void)monitor_condition(gate, AtomicOp::Pulse, 0, site);
            return {};
        }
        case G::SvcMonitorWait: {
            const auto gate = sem_monitor_gate(args[0], site);
            const auto v = monitor_condition(gate, AtomicOp::Wait, args[1].i32(), site);
            return W::from_i32(v.integer());
        }
        case G::SvcActionObjectCtor: {
            if (args[1].role != W::FnPtr || !args[1].u32()) site.error(3, "invalid SemaphoreSlim delegate ctor");
            return {W::ActionDelegate, args[1].u32()};
        }
        case G::SvcTaskNodeBaseCtor: {
            if (args[0].role != W::TaskNode || !args[0].u32()) site.error(3, "invalid TaskNode base ctor");
            return {};
        }
        case G::SvcTaskFromResult: {
            const uint32_t tid = task_values_.from_boolean(args[0].u32() ? 1u : 0u);
            return {W::Task, tid};
        }
        case G::SvcTaskFromCanceled: {
            const uint32_t ct = args[0].u32();
            const uint32_t tid = task_values_.pending();
            task_values_.complete(tid, 0, 0, true, ct, 0);
            return {W::Task, tid};
        }
        case G::SvcTaskTrySetResult: {
            const uint32_t tid = args[0].u32();
            if (!tid) site.error(3, "invalid TaskNode TrySetResult");
            const bool changed = task_values_.complete(tid, args[1].u32() ? 1u : 0u, 0, false, 0, 0);
            if (changed) completed_waiters.push_back(tid);
            return W::from_i32(changed ? 1 : 0);
        }
        case G::SvcTaskGetAwaiter: {
            if (!args[0].u32()) site.error(3, "null Task GetAwaiter in SemaphoreSlim");
            return {W::TaskAwaiter, args[0].u32()};
        }
        case G::SvcTaskAwaiterGetResult: {
            if (args[0].role != W::TaskAwaiter || !args[0].u32())
                site.error(3, "invalid TaskAwaiter GetResult in SemaphoreSlim");
            const auto val = task_result(args[0].u32(), Kind::I32, true, site);
            return W::from_i32(val.integer());
        }
        case G::SvcWaitUntilCountOrTimeoutAsync:
            site.error(5, "timed or cancelable SemaphoreSlim.WaitAsync is out of scope");
        case G::SvcCtsIsCanceled: {
            const uint32_t ct = args[0].u32();
            return W::from_i32(ct && cancellation_requested(ct) ? 1 : 0);
        }
        case G::SvcCtsRegister:
            site.error(5, "non-empty CancellationToken registration is out of scope");
        case G::SvcCtrUnregister:
        case G::SvcCtrWaitCallback:
            site.error(5, "non-empty CancellationTokenRegistration dispose is out of scope");
        case G::SvcSyncContextCurrent:
        case G::SvcExecContextCapture:
            return {W::Null, 0};
        case G::SvcGcSuppressFinalize:
            return {};
        case G::SvcManualResetEventCtor: {
            if (sync_states_.size() >= 65536) site.error(7, "synchronization slot limit");
            sync_primitive::State created;
            created.family = sync_primitive::ManualEvent;
            created.auto_reset = false;
            created.current = args[0].u32() ? 1 : 0;
            sync_states_.push_back(created);
            return {W::WaitHandle, static_cast<uint32_t>(sync_states_.size())};
        }
        case G::SvcEventWaitHandleReset: {
            const uint32_t id = args[0].u32();
            if (!id || id > sync_states_.size()) site.error(3, "invalid ManualResetEvent handle");
            sync_states_[id - 1].current = 0;
            return W::from_i32(1);
        }
        case G::SvcEventWaitHandleSet: {
            const uint32_t id = args[0].u32();
            if (!id || id > sync_states_.size()) site.error(3, "invalid ManualResetEvent handle");
            sync_states_[id - 1].current = 1;
            return W::from_i32(1);
        }
        case G::SvcWaitHandleDispose: {
            const uint32_t id = args[0].u32();
            if (!id || id > sync_states_.size()) site.error(3, "invalid WaitHandle dispose");
            sync_states_[id - 1].disposed = true;
            return {};
        }
        case G::SvcObjectGetType: {
            if (args[0].role != W::Sem) site.error(3, "unexpected Object.GetType receiver in SemaphoreSlim");
            return {W::TypeObj, graph.sem_type};
        }
        case G::SvcTypeFullName: {
            if (args[0].role != W::TypeObj || args[0].u32() != graph.sem_type)
                site.error(3, "unexpected Type.FullName in SemaphoreSlim");
            return {W::String, strings_.create(u"System.Threading.SemaphoreSlim")};
        }
        case G::SvcExceptionSetHResult: {
            if (args[0].role != W::Exception || !args[0].u32())
                site.error(3, "invalid Exception.set_HResult in SemaphoreSlim");
            exception_types_.at(args[0].u32() - 1).hresult = args[1].u32();
            return {};
        }
        case G::SvcSystemExCtor:
        case G::SvcInvalidOpExCtor:
        case G::SvcOpCanceledExCtor1: {
            if (args[0].role != W::Exception || !args[0].u32())
                site.error(3, "invalid exception base ctor in SemaphoreSlim");
            auto& rec = exception_types_.at(args[0].u32() - 1);
            if (args[1].role == W::String && args[1].u32()) {
                rec.message = args[1].u32();
                rec.arity = 1;
            }
            return {};
        }
        case G::SvcArgExCtor2: {
            if (args[0].role != W::Exception || !args[0].u32())
                site.error(3, "invalid ArgumentException ctor in SemaphoreSlim");
            auto& rec = exception_types_.at(args[0].u32() - 1);
            const uint32_t msg = args[1].role == W::String ? args[1].u32() : 0u;
            const uint32_t param = args[2].role == W::String ? args[2].u32() : 0u;
            rec.parameter = param;
            rec.arity = 2;
            rec.message = exception_text(strings_, rec.reason, msg, param);
            return {};
        }
        case G::SvcOpCanceledSetToken: {
            if (args[0].role != W::Exception || !args[0].u32())
                site.error(3, "invalid OperationCanceledException.set_CancellationToken");
            exception_types_.at(args[0].u32() - 1).cancellation = args[1].u32();
            return {};
        }
        case G::SvcArgNullThrow: {
            const auto id = exception_id("System.ArgumentNullException", site);
            auto& rec = exception_types_.at(id - 1);
            if (args[0].role == W::String && args[0].u32()) rec.parameter = args[0].u32();
            rec.message = exception_text(strings_, rec.reason, 0, rec.parameter);
            throw Raised{{6, site.token, site.il, rec.reason}, id};
        }
        case G::SvcArgOutOfRangeThrowIfLessThan: {
            if (args[0].i32() < args[1].i32()) {
                const auto id = exception_id("System.ArgumentOutOfRangeException", site);
                auto& rec = exception_types_.at(id - 1);
                if (args[2].role == W::String && args[2].u32()) rec.parameter = args[2].u32();
                rec.actual = {storage_.box(args[0].i32()), Kind::Object};
                rec.message = exception_text(strings_, rec.reason, 0, rec.parameter);
                throw Raised{{6, site.token, site.il, rec.reason}, id};
            }
            return {};
        }
        case G::SvcKernel32TickCount64:
            return W::from_i64(static_cast<int64_t>(sem_monotonic_ms()));
        case G::SvcEnvProcessorCount:
            return W::from_i32(1);
        case G::SvcThreadSpinWait:
        case G::SvcThreadSleep:
            return {};
        case G::SvcThreadYield:
            return W::from_i32(0);
        case G::SvcThreadOptimalSpin:
            return W::from_i32(7);
        default:
            site.error(3, "unsupported SemaphoreSlim service boundary");
        }
    }

    SemWord sem_body(const LinkedSemaphoreSlim& graph, LinkedSemaphoreSlim::Target target,
                     SemArgs& args, std::vector<uint32_t>& completed_waiters,
                     std::vector<Value>& held_monitors, uint32_t depth, Location site) {
        using G = LinkedSemaphoreSlim;
        using W = SemWord;
        if (!depth) site.error(7, "SemaphoreSlim call depth limit");
        const auto& body = graph.bodies[target];
        const auto& fn = body.fn;
        const auto& code = fn.code;
        std::array<W, 8> stack{};
        std::array<W, 16> locals{};
        size_t sp = 0;

        struct PendingFinally {
            size_t handler_index = 0;
            size_t resume_pc = 0;
            bool has_exception = false;
            Raised exception{{0, 0, 0, nullptr}, 0};
            size_t exception_pc = 0;
        };
        std::vector<PendingFinally> finally_stack;

        const auto push = [&](W w) {
            if (sp >= stack.size()) site.error(3, "SemaphoreSlim eval stack overflow");
            stack[sp++] = w;
        };
        const auto pop = [&]() -> W {
            if (!sp) site.error(3, "SemaphoreSlim eval stack underflow");
            return stack[--sp];
        };

        const auto sem_of = [&](const W& w) -> LinkedSemState& {
            if (w.role != W::Sem) site.error(3, "invalid SemaphoreSlim receiver");
            const auto it = linked_sems_.find(w.u32());
            if (it == linked_sems_.end()) site.error(3, "missing SemaphoreSlim state");
            return it->second;
        };

        const auto run_cctor = [&](G::Target cctor_target, size_t at_pc) {
            if (depth <= 1) site.error(7, "SemaphoreSlim cctor call depth");
            const auto& cm = *graph.bodies[cctor_target].fn.method;
#ifdef NOVACLR_BCL_AUDIT
            const auto& parent = *fn.method;
            const auto* digest = graph.module->image.sha256.data();
            const auto& ins_at = code[at_pc];
            priority_linked(digest, parent.token, ins_at.il, ins_at.operand, digest, cm.token,
                            cm.type.c_str(), cm.name.c_str(), "enter");
            try {
#else
            (void)at_pc;
            (void)cm;
#endif
                SemArgs empty{};
                (void)sem_body(graph, cctor_target, empty, completed_waiters, held_monitors, depth - 1, site);
#ifdef NOVACLR_BCL_AUDIT
            } catch (...) {
                priority_linked(digest, parent.token, ins_at.il, ins_at.operand, digest, cm.token,
                                cm.type.c_str(), cm.name.c_str(), "unwind");
                throw;
            }
            priority_linked(digest, parent.token, ins_at.il, ins_at.operand, digest, cm.token,
                            cm.type.c_str(), cm.name.c_str(), "return");
#endif
        };

        const auto handle_raised = [&](const Raised& raised, size_t origin_pc, size_t& pc, size_t start_handler) -> bool {
            sp = 0;
            for (size_t hi = start_handler; hi < fn.handlers.size(); ++hi) {
                const auto& h = fn.handlers[hi];
                if (origin_pc < h.begin || origin_pc >= h.end) continue;
                if (h.catch_type) {
                    if (h.catch_type == graph.op_canceled_type &&
                        exception_assignable("System.OperationCanceledException", raised.error.reason)) {
                        push({W::Exception, raised.id});
                        pc = h.handler;
                        return true;
                    }
                    continue;
                }
                finally_stack.push_back(PendingFinally{hi, 0, true, raised, origin_pc});
                pc = h.handler;
                return true;
            }
            return false;
        };

        for (size_t pc = 0; pc < code.size();) {
            if (!remaining_) site.error(7, "SemaphoreSlim instruction budget");
            --remaining_;
            const size_t cur_pc = pc;
            const auto& ins = code[pc++];
            try {
                switch (ins.op) {
                case 0x00: break;
                case 0x02: case 0x03: case 0x04: case 0x05: case 0x0e:
                    push(args.at(ins.operand));
                    break;
                case 0x0f:
                    push({W::ArgRef, ins.operand});
                    break;
                case 0x10:
                    args.at(ins.operand) = pop();
                    break;
                case 0x06: case 0x07: case 0x08: case 0x09: case 0x11:
                    push(locals.at(ins.operand));
                    break;
                case 0x0a: case 0x0b: case 0x0c: case 0x0d: case 0x13:
                    locals.at(ins.operand) = pop();
                    break;
                case 0x12:
                    push({W::LocalRef, ins.operand});
                    break;
                case 0x14:
                    push({W::Null, 0});
                    break;
                case 0x15: case 0x16: case 0x17: case 0x18: case 0x19: case 0x1a: case 0x1b:
                case 0x1c: case 0x1d: case 0x1e: case 0x1f: case 0x20:
                    push(W::from_i32(static_cast<int32_t>(ins.operand)));
                    break;
                case 0x21:
                    push({W::I64, ins.wide});
                    break;
                case 0x23:
                    push({W::F64, ins.wide});
                    break;
                case 0x25: {
                    if (!sp) site.error(3, "SemaphoreSlim dup underflow");
                    push(stack[sp - 1]);
                    break;
                }
                case 0x26:
                    (void)pop();
                    break;
                case 0x2a:
                    if (!body.has_return) return {};
                    return pop();
                case 0x2b: case 0x38:
                    pc = ins.target;
                    break;
                case 0x2c: case 0x39:
                    if (!pop().truthy()) pc = ins.target;
                    break;
                case 0x2d: case 0x3a:
                    if (pop().truthy()) pc = ins.target;
                    break;
                case 0x2e: case 0x3b: { // beq
                    const auto r = pop(), l = pop();
                    const bool eq = (l.role == W::F64 || r.role == W::F64) ? (l.f64() == r.f64())
                                  : (l.role == W::I64 || r.role == W::I64) ? (l.i64() == r.i64())
                                  : (l.bits == r.bits);
                    if (eq) pc = ins.target;
                    break;
                }
                case 0x2f: case 0x3c: { // bge
                    const auto r = pop(), l = pop();
                    const bool ok = (l.role == W::F64 || r.role == W::F64) ? (l.f64() >= r.f64())
                                  : (l.role == W::I64 || r.role == W::I64) ? (l.i64() >= r.i64())
                                  : (l.i32() >= r.i32());
                    if (ok) pc = ins.target;
                    break;
                }
                case 0x30: case 0x3d: { // bgt
                    const auto r = pop(), l = pop();
                    const bool ok = (l.role == W::F64 || r.role == W::F64) ? (l.f64() > r.f64())
                                  : (l.role == W::I64 || r.role == W::I64) ? (l.i64() > r.i64())
                                  : (l.i32() > r.i32());
                    if (ok) pc = ins.target;
                    break;
                }
                case 0x31: case 0x3e: { // ble
                    const auto r = pop(), l = pop();
                    const bool ok = (l.role == W::F64 || r.role == W::F64) ? (l.f64() <= r.f64())
                                  : (l.role == W::I64 || r.role == W::I64) ? (l.i64() <= r.i64())
                                  : (l.i32() <= r.i32());
                    if (ok) pc = ins.target;
                    break;
                }
                case 0x32: case 0x3f: { // blt
                    const auto r = pop(), l = pop();
                    const bool ok = (l.role == W::F64 || r.role == W::F64) ? (l.f64() < r.f64())
                                  : (l.role == W::I64 || r.role == W::I64) ? (l.i64() < r.i64())
                                  : (l.i32() < r.i32());
                    if (ok) pc = ins.target;
                    break;
                }
                case 0x33: case 0x40: { // bne.un
                    const auto r = pop(), l = pop();
                    const bool ne = (l.role == W::F64 || r.role == W::F64) ? !(l.f64() == r.f64())
                                  : (l.role == W::I64 || r.role == W::I64) ? (l.bits != r.bits)
                                  : (l.u32() != r.u32());
                    if (ne) pc = ins.target;
                    break;
                }
                case 0x34: case 0x41: { // bge.un
                    const auto r = pop(), l = pop();
                    const bool ok = (l.role == W::F64 || r.role == W::F64) ? !(l.f64() < r.f64())
                                  : (l.role == W::I64 || r.role == W::I64) ? (l.bits >= r.bits)
                                  : (l.u32() >= r.u32());
                    if (ok) pc = ins.target;
                    break;
                }
                case 0x36: case 0x43: { // ble.un
                    const auto r = pop(), l = pop();
                    const bool ok = (l.role == W::F64 || r.role == W::F64) ? !(l.f64() > r.f64())
                                  : (l.role == W::I64 || r.role == W::I64) ? (l.bits <= r.bits)
                                  : (l.u32() <= r.u32());
                    if (ok) pc = ins.target;
                    break;
                }
                case 0x35: case 0x42: { // bgt.un
                    const auto r = pop(), l = pop();
                    const bool ok = (l.role == W::F64 || r.role == W::F64) ? !(l.f64() <= r.f64())
                                  : (l.role == W::I64 || r.role == W::I64) ? (l.bits > r.bits)
                                  : (l.u32() > r.u32());
                    if (ok) pc = ins.target;
                    break;
                }
                case 0x37: case 0x44: { // blt.un
                    const auto r = pop(), l = pop();
                    const bool ok = (l.role == W::F64 || r.role == W::F64) ? !(l.f64() >= r.f64())
                                  : (l.role == W::I64 || r.role == W::I64) ? (l.bits < r.bits)
                                  : (l.u32() < r.u32());
                    if (ok) pc = ins.target;
                    break;
                }
                case 0x47: { // ldind.u1 (Monitor.Enter reading ref bool lockTaken)
                    const auto addr = pop();
                    if (addr.role == W::LocalRef) push(W::from_i32(locals.at(addr.u32()).u32() & 1u));
                    else if (addr.role == W::ArgRef) push(W::from_i32(args.at(addr.u32()).u32() & 1u));
                    else site.error(3, "invalid ldind.u1 address in SemaphoreSlim");
                    break;
                }
                case 0x52: { // stind.i1 (Monitor.Enter writing ref bool lockTaken)
                    const auto val = pop(), addr = pop();
                    const auto byte_val = W::from_i32(val.u32() & 1u);
                    if (addr.role == W::LocalRef) locals.at(addr.u32()) = byte_val;
                    else if (addr.role == W::ArgRef) args.at(addr.u32()) = byte_val;
                    else site.error(3, "invalid stind.i1 address in SemaphoreSlim");
                    break;
                }
                case 0x58: { // add
                    const auto r = pop(), l = pop();
                    if (l.role == W::I64 || r.role == W::I64) push({W::I64, l.bits + r.bits});
                    else push(W::from_i32(static_cast<int32_t>(l.u32() + r.u32())));
                    break;
                }
                case 0x59: { // sub
                    const auto r = pop(), l = pop();
                    if (l.role == W::I64 || r.role == W::I64) push({W::I64, l.bits - r.bits});
                    else push(W::from_i32(static_cast<int32_t>(l.u32() - r.u32())));
                    break;
                }
                case 0x5a: { // mul
                    const auto r = pop(), l = pop();
                    push(W::from_i32(static_cast<int32_t>(l.u32() * r.u32())));
                    break;
                }
                case 0x5b: { // div
                    const auto r = pop(), l = pop();
                    if (l.role == W::F64 || r.role == W::F64) {
                        push(W::from_f64(l.f64() / r.f64()));
                    } else {
                        if (!r.i32()) site.error(6, "System.DivideByZeroException");
                        if (l.i32() == INT32_MIN && r.i32() == -1) site.error(6, "System.OverflowException");
                        push(W::from_i32(l.i32() / r.i32()));
                    }
                    break;
                }
                case 0x5d: { // rem
                    const auto r = pop(), l = pop();
                    if (!r.i32()) site.error(6, "System.DivideByZeroException");
                    if (l.i32() == INT32_MIN && r.i32() == -1) site.error(6, "System.OverflowException");
                    push(W::from_i32(l.i32() % r.i32()));
                    break;
                }
                case 0x5f: { // and
                    const auto r = pop(), l = pop();
                    push(W::from_i32(static_cast<int32_t>(l.u32() & r.u32())));
                    break;
                }
                case 0x62: { // shl
                    const auto r = pop(), l = pop();
                    push(W::from_i32(static_cast<int32_t>(l.u32() << (r.u32() & 31u))));
                    break;
                }
                case 0x69: { // conv.i4
                    const auto v = pop();
                    push(W::from_i32(static_cast<int32_t>(v.bits)));
                    break;
                }
                case 0x6a: { // conv.i8
                    const auto v = pop();
                    if (v.role == W::F64) push(W::from_i64(static_cast<int64_t>(v.f64())));
                    else push(W::from_i64(static_cast<int64_t>(v.i32())));
                    break;
                }
                case 0x6c: { // conv.r8
                    const auto v = pop();
                    if (v.role == W::I64) push(W::from_f64(static_cast<double>(v.i64())));
                    else push(W::from_f64(static_cast<double>(v.i32())));
                    break;
                }
                case 0x71: { // ldobj (CancellationToken)
                    const auto addr = pop();
                    if (body.types[cur_pc] != G::TypeTag::CancelToken)
                        site.error(3, "unexpected ldobj in SemaphoreSlim");
                    if (addr.role == W::ArgRef) push(args.at(addr.u32()));
                    else if (addr.role == W::LocalRef) push(locals.at(addr.u32()));
                    else if (addr.role == W::CancelToken) push(addr);
                    else site.error(3, "invalid ldobj source in SemaphoreSlim");
                    break;
                }
                case 0x72: {
                    const auto& text = body.literals.at(cur_pc);
                    push({W::String, strings_.symbol(text)});
                    break;
                }
                case 0x7a: { // throw
                    const auto ex = pop();
                    if (ex.role != W::Exception || !ex.u32()) site.error(6, "System.NullReferenceException");
                    const auto& rec = exception_types_.at(ex.u32() - 1);
#ifdef NOVACLR_BCL_AUDIT
                    const auto* digest = graph.module->image.sha256.data();
                    priority_linked(digest, fn.method->token, ins.il, 0, digest, fn.method->token,
                                    fn.method->type.c_str(), fn.method->name.c_str(), "throw");
#endif
                    throw Raised{{6, fn.method->token, ins.il, rec.reason, &graph.module->image}, ex.u32()};
                }
                case 0x7b: { // ldfld
                    const auto obj = pop();
                    switch (body.fields[cur_pc]) {
                    case G::SemCurrentCount: push(W::from_i32(sem_of(obj).current_count)); break;
                    case G::SemMaxCount: push(W::from_i32(sem_of(obj).max_count)); break;
                    case G::SemWaitCount: push(W::from_i32(sem_of(obj).wait_count)); break;
                    case G::SemPulsedCount: push(W::from_i32(sem_of(obj).pulsed_count)); break;
                    case G::SemLockObj: push({W::Box, sem_of(obj).lock_box}); break;
                    case G::SemWaitHandle: {
                        const uint32_t wh = sem_of(obj).wait_handle;
                        push(wh ? W{W::WaitHandle, wh} : W{W::Null, 0});
                        break;
                    }
                    case G::SemAsyncHead: {
                        const uint32_t id = sem_of(obj).async_head;
                        push(id ? W{W::TaskNode, id} : W{W::Null, 0});
                        break;
                    }
                    case G::SemAsyncTail: {
                        const uint32_t id = sem_of(obj).async_tail;
                        push(id ? W{W::TaskNode, id} : W{W::Null, 0});
                        break;
                    }
                    case G::BoxValue: {
                        if (obj.role != W::Box || !obj.u32() || obj.u32() > linked_sem_boxes_.size())
                            site.error(3, "invalid StrongBox read in SemaphoreSlim");
                        push(W::from_i32(linked_sem_boxes_[obj.u32() - 1].value ? 1 : 0));
                        break;
                    }
                    case G::NodePrev: {
                        if (obj.role != W::TaskNode || !obj.u32()) site.error(6, "System.NullReferenceException");
                        const uint32_t prev = linked_sem_nodes_.at(obj.u32()).prev;
                        push(prev ? W{W::TaskNode, prev} : W{W::Null, 0});
                        break;
                    }
                    case G::NodeNext: {
                        if (obj.role != W::TaskNode || !obj.u32()) site.error(6, "System.NullReferenceException");
                        const uint32_t next = linked_sem_nodes_.at(obj.u32()).next;
                        push(next ? W{W::TaskNode, next} : W{W::Null, 0});
                        break;
                    }
                    case G::TimeSpanTicks: {
                        if (obj.role == W::ArgRef) push({W::I64, args.at(obj.u32()).bits});
                        else if (obj.role == W::LocalRef) push({W::I64, locals.at(obj.u32()).bits});
                        else push({W::I64, obj.bits});
                        break;
                    }
                    case G::SpinCountField: {
                        if (obj.role == W::LocalRef) push(W::from_i32(locals.at(obj.u32()).i32()));
                        else if (obj.role == W::ArgRef) push(W::from_i32(args.at(obj.u32()).i32()));
                        else push(W::from_i32(obj.i32()));
                        break;
                    }
                    case G::CtSource: {
                        const uint32_t ct = obj.role == W::ArgRef ? args.at(obj.u32()).u32()
                                          : obj.role == W::LocalRef ? locals.at(obj.u32()).u32()
                                          : obj.u32();
                        push(ct ? W{W::CancelToken, ct} : W{W::Null, 0});
                        break;
                    }
                    case G::CtrNode:
                    case G::CtrId:
                    case G::CbRegistrations:
                        push({W::Null, 0});
                        break;
                    default:
                        site.error(3, "unhandled ldfld in SemaphoreSlim");
                    }
                    break;
                }
                case 0x7d: { // stfld
                    const auto val = pop(), obj = pop();
                    switch (body.fields[cur_pc]) {
                    case G::SemCurrentCount: sem_of(obj).current_count = val.i32(); break;
                    case G::SemMaxCount: sem_of(obj).max_count = val.i32(); break;
                    case G::SemWaitCount: sem_of(obj).wait_count = val.i32(); break;
                    case G::SemPulsedCount: sem_of(obj).pulsed_count = val.i32(); break;
                    case G::SemLockObj:
                        if (val.role != W::Box) site.error(3, "invalid lock box store");
                        sem_of(obj).lock_box = val.u32();
                        break;
                    case G::SemWaitHandle:
                        sem_of(obj).wait_handle = val.role == W::Null ? 0u : val.u32();
                        break;
                    case G::SemAsyncHead:
                        sem_of(obj).async_head = val.role == W::Null ? 0u : val.u32();
                        break;
                    case G::SemAsyncTail:
                        sem_of(obj).async_tail = val.role == W::Null ? 0u : val.u32();
                        break;
                    case G::BoxValue:
                        if (obj.role != W::Box || !obj.u32() || obj.u32() > linked_sem_boxes_.size())
                            site.error(3, "invalid StrongBox store in SemaphoreSlim");
                        linked_sem_boxes_[obj.u32() - 1].value = val.u32() != 0;
                        break;
                    case G::NodePrev:
                        if (obj.role != W::TaskNode || !obj.u32()) site.error(6, "System.NullReferenceException");
                        linked_sem_nodes_.at(obj.u32()).prev = val.role == W::Null ? 0u : val.u32();
                        break;
                    case G::NodeNext:
                        if (obj.role != W::TaskNode || !obj.u32()) site.error(6, "System.NullReferenceException");
                        linked_sem_nodes_.at(obj.u32()).next = val.role == W::Null ? 0u : val.u32();
                        break;
                    case G::SpinCountField:
                        if (obj.role == W::LocalRef) locals.at(obj.u32()) = W::from_i32(val.i32());
                        else if (obj.role == W::ArgRef) args.at(obj.u32()) = W::from_i32(val.i32());
                        else site.error(3, "invalid SpinWait._count store");
                        break;
                    case G::ObjDisposedName:
                        if (obj.role != W::Exception || !obj.u32()) site.error(3, "invalid ObjectDisposedException");
                        if (val.role == W::String && val.u32()) {
                            auto& rec = exception_types_.at(obj.u32() - 1);
                            rec.parameter = val.u32();
                            rec.message = exception_text(strings_, rec.reason, rec.message, rec.parameter);
                        }
                        break;
                    case G::ArgOutOfRangeActual:
                        if (obj.role != W::Exception || !obj.u32())
                            site.error(3, "invalid ArgumentOutOfRangeException");
                        if (val.role == W::BoxedObj && val.u32())
                            exception_types_.at(obj.u32() - 1).actual = {val.u32(), Kind::Object};
                        break;
                    default:
                        site.error(3, "unhandled stfld in SemaphoreSlim");
                    }
                    break;
                }
                case 0x7e: { // ldsfld
                    switch (body.fields[cur_pc]) {
                    case G::SemCancelHandler:
                        if (!linked_sem_cctor_done_) {
                            linked_sem_cctor_done_ = true;
                            run_cctor(G::Cctor, cur_pc);
                        }
                        push({W::ActionDelegate, linked_sem_cancel_handler_});
                        break;
                    case G::SpinCountStatic:
                        if (!linked_spin_cctor_done_) {
                            linked_spin_cctor_done_ = true;
                            run_cctor(G::SpinWaitCctor, cur_pc);
                        }
                        push(W::from_i32(linked_spin_count_for_wait_));
                        break;
                    default:
                        site.error(3, "unhandled ldsfld in SemaphoreSlim");
                    }
                    break;
                }
                case 0x80: { // stsfld
                    const auto val = pop();
                    switch (body.fields[cur_pc]) {
                    case G::SemCancelHandler:
                        linked_sem_cancel_handler_ = val.u32();
                        break;
                    case G::SpinCountStatic:
                        linked_spin_count_for_wait_ = val.i32();
                        break;
                    default:
                        site.error(3, "unhandled stsfld in SemaphoreSlim");
                    }
                    break;
                }
                case 0x8c: { // box
                    const auto val = pop();
                    if (body.types[cur_pc] == G::TypeTag::Int32) {
                        push({W::BoxedObj, storage_.box(val.i32())});
                    } else if (body.types[cur_pc] == G::TypeTag::TimeSpan) {
                        push({W::BoxedObj, storage_.box_i64(val.bits, Kind::TimeSpan)});
                    } else {
                        site.error(3, "unexpected box type in SemaphoreSlim");
                    }
                    break;
                }
                case 0xdd: case 0xde: { // leave / leave.s
                    sp = 0;
                    const size_t dest = ins.target;
                    bool entered_finally = false;
                    for (size_t hi = 0; hi < fn.handlers.size(); ++hi) {
                        const auto& h = fn.handlers[hi];
                        if (h.catch_type) continue;
                        if (cur_pc >= h.begin && cur_pc < h.end && (dest < h.begin || dest >= h.end)) {
                            finally_stack.push_back(PendingFinally{hi, dest, false, {{0, 0, 0, nullptr}, 0}, 0});
                            pc = h.handler;
                            entered_finally = true;
                            break;
                        }
                    }
                    if (!entered_finally) pc = dest;
                    break;
                }
                case 0xdc: { // endfinally
                    if (finally_stack.empty()) site.error(3, "unmatched endfinally in SemaphoreSlim");
                    const auto pf = finally_stack.back();
                    finally_stack.pop_back();
                    if (pf.has_exception) {
                        if (!handle_raised(pf.exception, pf.exception_pc, pc, pf.handler_index + 1)) {
                            throw pf.exception;
                        }
                    } else {
                        bool more = false;
                        for (size_t hi = pf.handler_index + 1; hi < fn.handlers.size(); ++hi) {
                            const auto& h = fn.handlers[hi];
                            if (h.catch_type) continue;
                            if (fn.handlers[pf.handler_index].begin >= h.begin &&
                                fn.handlers[pf.handler_index].end <= h.end &&
                                (pf.resume_pc < h.begin || pf.resume_pc >= h.end)) {
                                finally_stack.push_back(PendingFinally{hi, pf.resume_pc, false,
                                                                       {{0, 0, 0, nullptr}, 0}, 0});
                                pc = h.handler;
                                more = true;
                                break;
                            }
                        }
                        if (!more) pc = pf.resume_pc;
                    }
                    break;
                }
                case 0xfe01: { // ceq
                    const auto r = pop(), l = pop();
                    push(W::from_i32(l.bits == r.bits ? 1 : 0));
                    break;
                }
                case 0xfe03: { // cgt.un
                    const auto r = pop(), l = pop();
                    const bool gt = (l.role == W::I64 || r.role == W::I64) ? (l.bits > r.bits) : (l.u32() > r.u32());
                    push(W::from_i32(gt ? 1 : 0));
                    break;
                }
                case 0xfe06: // ldftn
                    push({W::FnPtr, body.cancel_handler_fn});
                    break;
                case 0xfe15: { // initobj
                    const auto addr = pop();
                    const auto tag = body.types[cur_pc];
                    W zero{};
                    if (tag == G::TypeTag::CancelToken) zero = {W::CancelToken, 0};
                    else if (tag == G::TypeTag::CancelReg) zero = {W::CancelReg, 0};
                    else if (tag == G::TypeTag::SpinWait) zero = {W::SpinWait, 0};
                    else site.error(3, "unexpected initobj in SemaphoreSlim");
                    if (addr.role == W::LocalRef) locals.at(addr.u32()) = zero;
                    else if (addr.role == W::ArgRef) args.at(addr.u32()) = zero;
                    else site.error(3, "invalid initobj target in SemaphoreSlim");
                    break;
                }
                case 0x28: case 0x6f: case 0x73: {
                    const auto callee = body.calls[cur_pc];
                    const auto& cbody = graph.bodies[callee];
                    const auto& cm = *cbody.fn.method;
                    const bool is_new = ins.op == 0x73;
                    const bool has_this = (cm.flags & 0x10u) == 0;
                    const size_t nargs = cm.parameter_count + (is_new ? 0u : (has_this ? 1u : 0u));
                    SemArgs cargs{};
                    for (size_t i = nargs; i > 0; --i) {
                        const auto v = pop();
                        cargs.at(i - 1 + (is_new ? 1u : 0u)) = v;
                    }
                    W constructed{};
                    if (is_new) {
                        if (callee == G::StrongBoxCtor) {
                            if (linked_sem_boxes_.size() >= 65536) site.error(7, "SemaphoreSlim box limit");
                            linked_sem_boxes_.push_back(LinkedSemBox{storage_.object(0), false});
                            constructed = {W::Box, static_cast<uint32_t>(linked_sem_boxes_.size())};
                        } else if (callee == G::TaskNodeCtor) {
                            const uint32_t tid = task_values_.pending();
                            linked_sem_nodes_.emplace(tid, LinkedSemNode{});
                            constructed = {W::TaskNode, tid};
                        } else if (callee == G::FullExCtor) {
                            constructed = {W::Exception, exception_id("System.Threading.SemaphoreFullException", site)};
                        } else if (callee == G::ObjDisposedCtor1 || callee == G::ObjDisposedCtor2) {
                            constructed = {W::Exception, exception_id("System.ObjectDisposedException", site)};
                        } else if (callee == G::ArgOutOfRangeCtor3) {
                            constructed = {W::Exception, exception_id("System.ArgumentOutOfRangeException", site)};
                        } else if (callee == G::OpCanceledCtor2) {
                            constructed = {W::Exception, exception_id("System.OperationCanceledException", site)};
                        } else if (callee == G::SvcArgExCtor2) {
                            constructed = {W::Exception, exception_id("System.ArgumentException", site)};
                        } else if (callee == G::SvcActionObjectCtor || callee == G::SvcManualResetEventCtor) {
                            // Allocated directly by service return value; shift args down to 0-based.
                            for (size_t i = 0; i < nargs; ++i) cargs[i] = cargs[i + 1];
                        } else {
                            site.error(3, "unexpected newobj in SemaphoreSlim");
                        }
                        if (constructed.role != W::Empty) cargs[0] = constructed;
                    }

                    // Reference-by-value pass using slot 5 of SemArgs (unused by <= 4-param callees),
                    // keeping zero raw pointers while supporting arbitrary struct/byref forwarding depth.
                    struct WriteBack {
                        bool is_local = false;
                        uint32_t index = 0;
                    };
                    std::optional<WriteBack> writeback;
                    const auto bind_byref = [&](size_t pos) {
                        if (cargs[pos].role == W::LocalRef) {
                            const uint32_t idx = cargs[pos].u32();
                            writeback = WriteBack{true, idx};
                            cargs[5] = locals.at(idx);
                            cargs[pos] = {W::ArgRef, 5};
                        } else if (cargs[pos].role == W::ArgRef) {
                            const uint32_t idx = cargs[pos].u32();
                            writeback = WriteBack{false, idx};
                            cargs[5] = args.at(idx);
                            cargs[pos] = {W::ArgRef, 5};
                        }
                    };
                    if (callee == G::MonitorEnter) {
                        bind_byref(1);
                    } else if (callee == G::SpinWaitGetCount || callee == G::SpinWaitSpinOnce ||
                               callee == G::SpinWaitSpinOnceCore || callee == G::CtIsCanceled ||
                               callee == G::CtCanBeCanceled || callee == G::CtThrowIfCanceled ||
                               callee == G::CtThrowOpCanceled || callee == G::CtUnsafeRegister ||
                               callee == G::CtRegister4 || callee == G::CtrDispose ||
                               callee == G::TimeSpanTotalMs) {
                        bind_byref(0);
                    } else if (callee == G::SvcTaskAwaiterGetResult && cargs[0].role == W::LocalRef) {
                        cargs[0] = locals.at(cargs[0].u32());
                    }

                    const bool is_service = callee >= G::FirstService;
                    if (!is_service && depth <= 1) site.error(7, "SemaphoreSlim nested call depth");
#ifdef NOVACLR_BCL_AUDIT
                    const auto& parent = *fn.method;
                    const auto* digest = graph.module->image.sha256.data();
                    const auto emit = [&](const char* kind) {
                        priority_linked(digest, parent.token, ins.il, ins.operand, digest, cm.token,
                                        cm.type.c_str(), cm.name.c_str(), kind);
                    };
                    trace_site(graph.module->image, parent, ins.il, ins.op, ins.operand);
                    emit(is_service ? "service" : "enter");
#endif
                    if (is_service) {
                        const auto res = sem_service(graph, callee, cargs, completed_waiters, held_monitors, site);
                        if (is_new && constructed.role != W::Empty) push(constructed);
                        else if (res.role != W::Empty) push(res);
                        break;
                    }
                    W res{};
#ifdef NOVACLR_BCL_AUDIT
                    try {
#endif
                        res = sem_body(graph, callee, cargs, completed_waiters, held_monitors, depth - 1, site);
#ifdef NOVACLR_BCL_AUDIT
                    } catch (...) {
                        emit("unwind");
                        throw;
                    }
                    emit("return");
#endif
                    if (writeback) {
                        if (writeback->is_local) locals.at(writeback->index) = cargs[5];
                        else args.at(writeback->index) = cargs[5];
                    }
                    if (is_new) push(constructed);
                    else if (cbody.has_return) push(res);
                    break;
                }
                default:
                    site.error(3, "unsupported instruction in SemaphoreSlim execution");
                }
            } catch (const Raised& raised) {
                if (!handle_raised(raised, cur_pc, pc, 0)) throw;
            }
        }
        site.error(3, "missing return in SemaphoreSlim body");
    }

    void retain_linked_semaphore(uint32_t slot, std::vector<gc::Ref>& roots,
                                 const std::function<void(uint32_t)>& retain_task_fn) const {
        const auto it = linked_sems_.find(slot);
        if (it == linked_sems_.end()) return;
        const auto& sem = it->second;
        if (sem.lock_box && sem.lock_box <= linked_sem_boxes_.size()) {
            const uint32_t ref = linked_sem_boxes_[sem.lock_box - 1].obj_ref;
            if (ref) roots.push_back(ref);
        }
        // Trace the doubly-linked FIFO async waiter queue (m_asyncHead -> Next).
        uint32_t cur = sem.async_head;
        size_t steps = 0;
        while (cur && steps <= linked_sem_nodes_.size()) {
            retain_task_fn(cur);
            const auto node = linked_sem_nodes_.find(cur);
            if (node == linked_sem_nodes_.end()) break;
            cur = node->second.next;
            ++steps;
        }
    }

    bool linked_semaphore_call(Frame& frame, const Instruction& ins, const Call& bound, Location site,
                               bool interface_dispose) {
        using G = LinkedSemaphoreSlim;
        using W = SemWord;
        if (!plan_.dependencies) return false;
        const auto* graph = plan_.dependencies->semaphore_slim();
        if (!graph) return false;

        const bool construct = ins.op == 0x73;
        const G::Target target = interface_dispose ? G::Dispose0 : G::entry(bound);
        if (target == G::Size) return false;
        if (ins.constraint || ins.tail) site.error(3, "invalid SemaphoreSlim call prefix");
        if (construct != (target == G::Ctor1 || target == G::Ctor2))
            site.error(3, "invalid SemaphoreSlim constructor opcode");

        const size_t nargs = bound.signature.parameters.size();
        const size_t needed = nargs + (construct ? 0u : 1u);
        if (frame.stack.size() < needed) site.error(3, "SemaphoreSlim call stack underflow");
        const size_t base = frame.stack.size() - needed;

        uint32_t sem_slot = 0;
        if (!construct) {
            const auto receiver = frame.stack[base];
            if (interface_dispose) {
                if (receiver.kind != Kind::SyncPrimitive || !linked_sems_.count(receiver.bits)) return false;
            }
            site.nonnull(receiver);
            if (receiver.kind != Kind::SyncPrimitive || !linked_sems_.count(receiver.bits))
                site.error(3, "invalid SemaphoreSlim instance");
            sem_slot = receiver.bits;
        } else {
            if (sync_states_.size() >= 65536) site.error(7, "synchronization slot limit");
            sync_primitive::State stub;
            stub.family = sync_primitive::Semaphore;
            sync_states_.push_back(stub);
            sem_slot = static_cast<uint32_t>(sync_states_.size());
            linked_sems_.emplace(sem_slot, LinkedSemState{});
        }

        if (frames_.size() >= depth_) site.error(7, "SemaphoreSlim call depth");

        // Build argument array for CoreLib IL invocation.
        SemArgs args{};
        args[0] = {W::Sem, sem_slot};
        std::vector<Value> root_args;
        root_args.reserve(nargs + 1);
        root_args.push_back({sem_slot, Kind::SyncPrimitive});
        for (size_t i = 0; i < nargs; ++i) {
            const auto& v = frame.stack[base + (construct ? 0u : 1u) + i];
            root_args.push_back(v);
            const auto expected = bound.signature.parameters[i];
            if (expected == Type{Kind::I32}) args[i + 1] = W::from_i32(v.integer());
            else if (expected == Type{Kind::TimeSpan}) args[i + 1] = W::from_i64(static_cast<int64_t>(v.numeric().bits));
            else if (expected == Type{Kind::CancelToken}) args[i + 1] = {W::CancelToken, v.bits};
            else site.error(3, "unexpected SemaphoreSlim argument type");
        }
        CallbackFrame roots(callbacks_, {sem_slot, Kind::SyncPrimitive}, root_args);

        std::vector<uint32_t> completed_waiters;
        std::vector<Value> held_monitors;
        const auto release_leaked_monitors = [&] {
            while (!held_monitors.empty()) {
                const auto gate = held_monitors.back();
                held_monitors.pop_back();
                if (owns_monitor(gate)) release_monitor(gate, site);
            }
        };

#ifdef NOVACLR_BCL_AUDIT
        const auto& method = *graph->bodies[target].fn.method;
        linked_event(frame, ins, graph->module->image, method, "enter");
        const auto leave = [&](bool failure) {
            linked_event(frame, ins, graph->module->image, method, failure ? "unwind" : "return");
            priority_trace(method.type.c_str(), method.name.c_str(), frame.function->method->token,
                           ins.il, failure ? 0x20001u : 0x20000u, method.token);
        };
#endif
        W result{};
        try {
            result = sem_body(*graph, target, args, completed_waiters, held_monitors,
                              depth_ - static_cast<uint32_t>(frames_.size()), site);
        } catch (...) {
            release_leaked_monitors();
            if (construct) linked_sems_.erase(sem_slot);
#ifdef NOVACLR_BCL_AUDIT
            leave(true);
#endif
            throw;
        }
        release_leaked_monitors();
#ifdef NOVACLR_BCL_AUDIT
        leave(false);
#endif

        // Pop arguments and push return value BEFORE resuming async waiter continuations,
        // matching TaskCreationOptions.RunContinuationsAsynchronously.
        frame.stack.resize(base);
        if (construct) {
            frame.stack.push_back({sem_slot, Kind::SyncPrimitive});
        } else if (bound.signature.result.kind != Kind::Void) {
            const auto r = bound.signature.result;
            if (r == Type{Kind::I32}) {
                frame.stack.push_back(Value::number(result.i32()));
            } else if (r == Type{Kind::SyncPrimitive, sync_primitive::Handle}) {
                frame.stack.push_back({result.u32(), Kind::SyncPrimitive});
            } else if (r.kind == Kind::TaskValue) {
                frame.stack.push_back({result.u32(), Kind::TaskValue});
            } else {
                site.error(3, "unexpected SemaphoreSlim return type");
            }
        }

        // Resume any FIFO async waiters completed by Release() after Monitor.Exit and frame return.
        for (const uint32_t tid : completed_waiters) {
            resume_tasks(tid, site);
        }
        return true;
    }
