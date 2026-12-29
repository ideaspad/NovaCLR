// Included in novaclr::vm by managed_calls.cpp.
// Structurally verifies and binds the .NET 10 CoreLib System.Threading.SemaphoreSlim
// IL closure (zero hardcoded CoreLib SHA-256 or metadata tokens).
namespace {
namespace sem_binding {

using G = typed::LinkedSemaphoreSlim;
using Pattern = std::vector<uint32_t>;
constexpr uint32_t mask = 0xffffffu;

void require(bool ok, const char* reason) {
    if (!ok) throw ParseError{5, 0, reason};
}

struct Binder {
    const Module& core;
    const metadata::Tables& tables;
    G& graph;

    // CoreLib TypeDef tokens
    uint32_t object = 0, value_type = 0, int32_type = 0, time_span = 0, math = 0, gc = 0, type_t = 0;
    uint32_t sr = 0, env = 0, throw_helper = 0, exception = 0, sys_ex = 0, inv_op_ex = 0;
    uint32_t arg_ex = 0, arg_null_ex = 0, arg_oor_ex = 0, obj_disp_ex = 0, op_cancel_ex = 0;
    uint32_t disposable = 0, delegate_t = 0, action1 = 0, strong_box1 = 0, task_awaiter1 = 0;
    uint32_t is_volatile = 0, monitor = 0, leave_action = 0, thread = 0, spin_wait = 0;
    uint32_t timeout_helper = 0, cancel_token = 0, cancel_reg = 0, cancel_src = 0;
    uint32_t cb_node = 0, cb_regs = 0, sync_ctx = 0, exec_ctx = 0;
    uint32_t wait_handle = 0, event_wh = 0, manual_re = 0, sem_full_ex = 0;
    uint32_t sem = 0, task_node = 0, task = 0, task1 = 0, task_opts = 0, kernel32 = 0;
    uint32_t cancel_handler_method = 0;

    // Verified FieldDef / MemberRef lookup tables
    std::map<uint32_t, G::Field> field_defs;
    uint32_t strong_box_bool_ctor = 0;
    uint32_t strong_box_bool_value = 0;
    uint32_t task_bool_ctor = 0;
    uint32_t task_bool_try_set = 0;
    uint32_t task_bool_get_awaiter = 0;
    uint32_t awaiter_bool_get_result = 0;
    uint32_t action_obj_ctor = 0;
    uint32_t task_from_result_bool = 0;
    uint32_t task_from_canceled_bool = 0;
    uint32_t oor_throw_if_lt_int = 0;
    std::map<uint32_t, G::Target> method_map;

    bool match(metadata::FileRange blob, const Pattern& pattern) const {
        typed::Shape probe(core.view(), blob);
        for (const auto item : pattern) {
            if (item <= 0xffu) {
                if (!probe.take({static_cast<uint8_t>(item)})) return false;
            } else {
                uint32_t token = 0;
                if (!probe.type_def(token) || token != item) return false;
            }
        }
        return probe.end();
    }

    bool spec_matches(uint32_t rid, const Pattern& pat) const {
        return rid && rid <= tables.count(27) && match(tables.blob(tables.get(27, rid, 0)), pat);
    }

    uint32_t find_type(std::string_view ns, std::string_view name) const {
        uint32_t found = 0;
        for (uint32_t rid = 1; rid <= tables.count(2); ++rid) {
            if (tables.string(tables.get(2, rid, 1)) != name ||
                tables.string(tables.get(2, rid, 2)) != ns) continue;
            // Exclude nested types for top-level lookup.
            const auto flags = tables.get(2, rid, 0) & 7u;
            if (flags >= 2u) continue;
            require(!found, "duplicate CoreLib type for SemaphoreSlim");
            found = 0x02000000u | rid;
        }
        require(found != 0, "missing CoreLib type for SemaphoreSlim");
        return found;
    }

    uint32_t find_nested(uint32_t owner, std::string_view name) const {
        uint32_t found = 0;
        const auto owner_rid = owner & mask;
        for (uint32_t i = 1; i <= tables.count(41); ++i) {
            if (tables.get(41, i, 1) != owner_rid) continue;
            const auto child = tables.get(41, i, 0);
            if (tables.string(tables.get(2, child, 1)) != name) continue;
            require(!found, "duplicate nested CoreLib type for SemaphoreSlim");
            found = 0x02000000u | child;
        }
        require(found != 0, "missing nested CoreLib type for SemaphoreSlim");
        return found;
    }

    const Method& find_method(uint32_t owner, std::string_view name, const Pattern& sig,
                              bool need_il = true) const {
        const Method* found = nullptr;
        const auto rid = owner & mask;
        for (auto i = core.first(rid); i < core.first(rid + 1); ++i) {
            const auto& m = core.image.methods.at(i - 1);
            if (m.name != name || !match(tables.blob(tables.get(6, i, 4)), sig)) continue;
            require(!found && m.token == (0x06000000u | i) && core.view().owners.at(m.token) == owner,
                    "invalid CoreLib method for SemaphoreSlim");
            if (need_il) require(m.rva != 0 && m.il_size != 0, "missing CoreLib IL body for SemaphoreSlim");
            found = &m;
        }
        require(found != nullptr, "missing CoreLib method for SemaphoreSlim");
        return *found;
    }

    uint32_t find_field(uint32_t owner, std::string_view name, const Pattern& sig) const {
        const auto rid = owner & mask;
        const auto end = rid == tables.count(2) ? tables.count(4) + 1 : tables.get(2, rid + 1, 4);
        uint32_t found = 0;
        for (auto i = tables.get(2, rid, 4); i < end; ++i) {
            if (tables.string(tables.get(4, i, 1)) != name) continue;
            require(!found && match(tables.blob(tables.get(4, i, 2)), sig),
                    "invalid CoreLib field for SemaphoreSlim");
            found = 0x04000000u | i;
        }
        require(found != 0, "missing CoreLib field for SemaphoreSlim");
        return found;
    }

    bool member_ref_matches(uint32_t token, const Pattern& owner_spec,
                            std::string_view name, const Pattern& sig) const {
        if ((token >> 24) != 10) return false;
        const auto rid = token & mask;
        if (!rid || rid > tables.count(10)) return false;
        const auto parent = tables.get(10, rid, 0);
        return (parent & 7u) == 4 && spec_matches(parent >> 3, owner_spec) &&
               tables.string(tables.get(10, rid, 1)) == name &&
               match(tables.blob(tables.get(10, rid, 2)), sig);
    }

    bool method_spec_matches(uint32_t token, uint32_t generic_def, const Pattern& inst) const {
        if ((token >> 24) != 43) return false;
        const auto rid = token & mask;
        if (!rid || rid > tables.count(43)) return false;
        return tables.get(43, rid, 0) == ((generic_def & mask) << 1) &&
               match(tables.blob(tables.get(43, rid, 1)), inst);
    }

    void resolve_types_and_fields() {
        object = find_type("System", "Object");
        value_type = find_type("System", "ValueType");
        int32_type = find_type("System", "Int32");
        time_span = find_type("System", "TimeSpan");
        math = find_type("System", "Math");
        gc = find_type("System", "GC");
        type_t = find_type("System", "Type");
        sr = find_type("System", "SR");
        env = find_type("System", "Environment");
        throw_helper = find_type("System", "ThrowHelper");
        exception = find_type("System", "Exception");
        sys_ex = find_type("System", "SystemException");
        inv_op_ex = find_type("System", "InvalidOperationException");
        arg_ex = find_type("System", "ArgumentException");
        arg_null_ex = find_type("System", "ArgumentNullException");
        arg_oor_ex = find_type("System", "ArgumentOutOfRangeException");
        obj_disp_ex = find_type("System", "ObjectDisposedException");
        op_cancel_ex = find_type("System", "OperationCanceledException");
        disposable = find_type("System", "IDisposable");
        delegate_t = find_type("System", "Delegate");
        action1 = find_type("System", "Action`1");
        strong_box1 = find_type("System.Runtime.CompilerServices", "StrongBox`1");
        task_awaiter1 = find_type("System.Runtime.CompilerServices", "TaskAwaiter`1");
        is_volatile = find_type("System.Runtime.CompilerServices", "IsVolatile");
        monitor = find_type("System.Threading", "Monitor");
        leave_action = find_nested(monitor, "LeaveHelperAction");
        thread = find_type("System.Threading", "Thread");
        spin_wait = find_type("System.Threading", "SpinWait");
        timeout_helper = find_type("System.Threading", "TimeoutHelper");
        cancel_token = find_type("System.Threading", "CancellationToken");
        cancel_reg = find_type("System.Threading", "CancellationTokenRegistration");
        cancel_src = find_type("System.Threading", "CancellationTokenSource");
        cb_node = find_nested(cancel_src, "CallbackNode");
        cb_regs = find_nested(cancel_src, "Registrations");
        sync_ctx = find_type("System.Threading", "SynchronizationContext");
        exec_ctx = find_type("System.Threading", "ExecutionContext");
        wait_handle = find_type("System.Threading", "WaitHandle");
        event_wh = find_type("System.Threading", "EventWaitHandle");
        manual_re = find_type("System.Threading", "ManualResetEvent");
        sem_full_ex = find_type("System.Threading", "SemaphoreFullException");
        sem = find_type("System.Threading", "SemaphoreSlim");
        task_node = find_nested(sem, "TaskNode");
        task = find_type("System.Threading.Tasks", "Task");
        task1 = find_type("System.Threading.Tasks", "Task`1");
        task_opts = find_type("System.Threading.Tasks", "TaskCreationOptions");
        const auto interop = find_type("", "Interop");
        kernel32 = find_nested(interop, "Kernel32");

        // Verify SemaphoreSlim and TaskNode hierarchy.
        const auto sem_rid = sem & mask;
        require(tables.get(2, sem_rid, 3) == ((object & mask) << 2), "invalid SemaphoreSlim base");
        const auto tn_rid = task_node & mask;
        const auto tn_base = tables.get(2, tn_rid, 3);
        require((tn_base & 3u) == 2 && spec_matches(tn_base >> 2, {0x15, 0x12, task1, 1, 2}),
                "invalid SemaphoreSlim+TaskNode base");
        // Verify SemaphoreSlim implements IDisposable.
        bool implements_disp = false;
        for (uint32_t i = 1; i <= tables.count(9); ++i) {
            if (tables.get(9, i, 0) != sem_rid) continue;
            if (tables.get(9, i, 1) == ((disposable & mask) << 2)) implements_disp = true;
        }
        require(implements_disp, "SemaphoreSlim missing IDisposable");

        graph.sem_type = sem;
        graph.task_node_type = task_node;
        graph.op_canceled_type = op_cancel_ex;

        // Verify all CoreLib fields used by the closure.
        field_defs[find_field(sem, "m_currentCount", {6, 0x1f, is_volatile, 8})] = G::SemCurrentCount;
        field_defs[find_field(sem, "m_maxCount", {6, 8})] = G::SemMaxCount;
        field_defs[find_field(sem, "m_waitCount", {6, 8})] = G::SemWaitCount;
        field_defs[find_field(sem, "m_countOfWaitersPulsedToWake", {6, 8})] = G::SemPulsedCount;
        field_defs[find_field(sem, "m_lockObjAndDisposed", {6, 0x15, 0x12, strong_box1, 1, 2})] = G::SemLockObj;
        field_defs[find_field(sem, "m_waitHandle", {6, 0x1f, is_volatile, 0x12, manual_re})] = G::SemWaitHandle;
        field_defs[find_field(sem, "m_asyncHead", {6, 0x12, task_node})] = G::SemAsyncHead;
        field_defs[find_field(sem, "m_asyncTail", {6, 0x12, task_node})] = G::SemAsyncTail;
        field_defs[find_field(sem, "s_cancellationTokenCanceledEventHandler",
                              {6, 0x15, 0x12, action1, 1, 0x1c})] = G::SemCancelHandler;
        field_defs[find_field(task_node, "Prev", {6, 0x12, task_node})] = G::NodePrev;
        field_defs[find_field(task_node, "Next", {6, 0x12, task_node})] = G::NodeNext;
        field_defs[find_field(time_span, "_ticks", {6, 0x0a})] = G::TimeSpanTicks;
        field_defs[find_field(spin_wait, "SpinCountforSpinBeforeWait", {6, 8})] = G::SpinCountStatic;
        field_defs[find_field(spin_wait, "_count", {6, 8})] = G::SpinCountField;
        field_defs[find_field(cancel_token, "_source", {6, 0x12, cancel_src})] = G::CtSource;
        field_defs[find_field(cancel_reg, "_id", {6, 0x0a})] = G::CtrId;
        field_defs[find_field(cancel_reg, "_node", {6, 0x12, cb_node})] = G::CtrNode;
        field_defs[find_field(cb_node, "Registrations", {6, 0x12, cb_regs})] = G::CbRegistrations;
        field_defs[find_field(obj_disp_ex, "_objectName", {6, 0x0e})] = G::ObjDisposedName;
        field_defs[find_field(arg_oor_ex, "_actualValue", {6, 0x1c})] = G::ArgOutOfRangeActual;
        find_field(strong_box1, "Value", {6, 0x13, 0});
    }

    void reg(G::Target target, const Method& m, bool has_ret) {
        graph.bodies[target].fn.method = &m;
        graph.bodies[target].fn.owner = core.view().owners.at(m.token);
        graph.bodies[target].fn.origin = &core.image;
        graph.bodies[target].has_return = has_ret;
        method_map[m.token] = target;
    }

    void resolve_methods() {
        const Pattern task_bool{0x15, 0x12, task1, 1, 2};
        const Pattern ct{0x11, cancel_token};
        const Pattern ts{0x11, time_span};
        const Pattern act_obj{0x15, 0x12, action1, 1, 0x1c};
        const auto concat = [](std::initializer_list<Pattern> parts) {
            Pattern out;
            for (const auto& p : parts) out.insert(out.end(), p.begin(), p.end());
            return out;
        };

        reg(G::Ctor1, find_method(sem, ".ctor", {0x20, 1, 1, 8}), false);
        reg(G::Ctor2, find_method(sem, ".ctor", {0x20, 2, 1, 8, 8}), false);
        reg(G::Cctor, find_method(sem, ".cctor", {0, 0, 1}), false);
        reg(G::CurrentCount, find_method(sem, "get_CurrentCount", {0x20, 0, 8}), true);
        reg(G::AvailableWaitHandle, find_method(sem, "get_AvailableWaitHandle", {0x20, 0, 0x12, wait_handle}), true);
        reg(G::Wait0, find_method(sem, "Wait", {0x20, 0, 1}), false);
        reg(G::WaitToken, find_method(sem, "Wait", concat({{0x20, 1, 1}, ct})), false);
        reg(G::WaitSpan, find_method(sem, "Wait", concat({{0x20, 1, 2}, ts})), true);
        reg(G::WaitSpanToken, find_method(sem, "Wait", concat({{0x20, 2, 2}, ts, ct})), true);
        reg(G::WaitInt, find_method(sem, "Wait", {0x20, 1, 2, 8}), true);
        reg(G::WaitIntToken, find_method(sem, "Wait", concat({{0x20, 2, 2, 8}, ct})), true);
        reg(G::WaitCore, find_method(sem, "WaitCore", concat({{0x20, 2, 2, 0x0a}, ct})), true);
        reg(G::WaitUntilCountOrTimeout,
            find_method(sem, "WaitUntilCountOrTimeout", concat({{0x20, 3, 2, 0x0a, 0x0a}, ct})), true);
        reg(G::WaitAsync0, find_method(sem, "WaitAsync", {0x20, 0, 0x12, task}), true);
        reg(G::WaitAsyncToken, find_method(sem, "WaitAsync", concat({{0x20, 1, 0x12, task}, ct})), true);
        reg(G::WaitAsyncInt, find_method(sem, "WaitAsync", concat({{0x20, 1}, task_bool, {8}})), true);
        reg(G::WaitAsyncSpan, find_method(sem, "WaitAsync", concat({{0x20, 1}, task_bool, ts})), true);
        reg(G::WaitAsyncSpanToken, find_method(sem, "WaitAsync", concat({{0x20, 2}, task_bool, ts, ct})), true);
        reg(G::WaitAsyncIntToken, find_method(sem, "WaitAsync", concat({{0x20, 2}, task_bool, {8}, ct})), true);
        reg(G::WaitAsyncCore, find_method(sem, "WaitAsyncCore", concat({{0x20, 2}, task_bool, {0x0a}, ct})), true);
        reg(G::CreateAndAddAsyncWaiter,
            find_method(sem, "CreateAndAddAsyncWaiter", {0x20, 0, 0x12, task_node}), true);
        reg(G::RemoveAsyncWaiter, find_method(sem, "RemoveAsyncWaiter", {0x20, 1, 2, 0x12, task_node}), true);
        reg(G::Release0, find_method(sem, "Release", {0x20, 0, 8}), true);
        reg(G::Release1, find_method(sem, "Release", {0x20, 1, 8, 8}), true);
        reg(G::Dispose0, find_method(sem, "Dispose", {0x20, 0, 1}), false);
        reg(G::DisposeBool, find_method(sem, "Dispose", {0x20, 1, 1, 2}), false);
        reg(G::CheckDispose, find_method(sem, "CheckDispose", {0x20, 0, 1}), false);
        cancel_handler_method = find_method(sem, "CancellationTokenCanceledEventHandler", {0, 1, 1, 0x1c}).token;

        reg(G::TaskNodeCtor, find_method(task_node, ".ctor", {0x20, 0, 1}), false);
        reg(G::StrongBoxCtor, find_method(strong_box1, ".ctor", {0x20, 0, 1}), false);
        reg(G::ObjectCtor, find_method(object, ".ctor", {0x20, 0, 1}), false);
        reg(G::FullExCtor, find_method(sem_full_ex, ".ctor", {0x20, 0, 1}), false);
        reg(G::ObjDisposedThrowIf, find_method(obj_disp_ex, "ThrowIf", {0, 2, 1, 2, 0x1c}), false);
        reg(G::ThrowHelperDisposed, find_method(throw_helper, "ThrowObjectDisposedException", {0, 1, 1, 0x1c}), false);
        reg(G::ObjDisposedCtor1, find_method(obj_disp_ex, ".ctor", {0x20, 1, 1, 0x0e}), false);
        reg(G::ObjDisposedCtor2, find_method(obj_disp_ex, ".ctor", {0x20, 2, 1, 0x0e, 0x0e}), false);
        reg(G::ArgOutOfRangeCtor3, find_method(arg_oor_ex, ".ctor", {0x20, 3, 1, 0x0e, 0x1c, 0x0e}), false);
        reg(G::OpCanceledCtor2, find_method(op_cancel_ex, ".ctor", concat({{0x20, 2, 1, 0x0e}, ct})), false);
        reg(G::ArgNullThrowIfNull, find_method(arg_null_ex, "ThrowIfNull", {0, 2, 1, 0x1c, 0x0e}), false);
        reg(G::MonitorEnter, find_method(monitor, "Enter", {0, 2, 1, 0x1c, 0x10, 2}), false);
        reg(G::MonitorExit, find_method(monitor, "Exit", {0, 1, 1, 0x1c}), false);
        reg(G::MonitorThrowLockTaken, find_method(monitor, "ThrowLockTakenException", {0, 0, 1}), false);
        reg(G::MathMin, find_method(math, "Min", {0, 2, 8, 8, 8}), true);
        reg(G::TimeSpanTotalMs, find_method(time_span, "get_TotalMilliseconds", {0x20, 0, 0x0d}), true);
        reg(G::TimeoutUpdate, find_method(timeout_helper, "UpdateTimeOut", {0, 2, 0x0a, 0x0a, 0x0a}), true);
        reg(G::EnvTickCount64, find_method(env, "get_TickCount64", {0, 0, 0x0a}), true);
        reg(G::EnvIsSingleProc, find_method(env, "get_IsSingleProcessor", {0, 0, 2}), true);
        reg(G::SpinWaitCctor, find_method(spin_wait, ".cctor", {0, 0, 1}), false);
        reg(G::SpinWaitGetCount, find_method(spin_wait, "get_Count", {0x20, 0, 8}), true);
        reg(G::SpinWaitSpinOnce, find_method(spin_wait, "SpinOnce", {0x20, 1, 1, 8}), false);
        reg(G::SpinWaitSpinOnceCore, find_method(spin_wait, "SpinOnceCore", {0x20, 1, 1, 8}), false);
        reg(G::CtGetNone, find_method(cancel_token, "get_None", concat({{0, 0}, ct})), true);
        reg(G::CtIsCanceled, find_method(cancel_token, "get_IsCancellationRequested", {0x20, 0, 2}), true);
        reg(G::CtCanBeCanceled, find_method(cancel_token, "get_CanBeCanceled", {0x20, 0, 2}), true);
        reg(G::CtThrowIfCanceled, find_method(cancel_token, "ThrowIfCancellationRequested", {0x20, 0, 1}), false);
        reg(G::CtThrowOpCanceled, find_method(cancel_token, "ThrowOperationCanceledException", {0x20, 0, 1}), false);
        reg(G::CtUnsafeRegister,
            find_method(cancel_token, "UnsafeRegister",
                        concat({{0x20, 2, 0x11, cancel_reg}, act_obj, {0x1c}})), true);
        reg(G::CtRegister4,
            find_method(cancel_token, "Register", {0x20, 4, 0x11, cancel_reg, 0x12, delegate_t, 0x1c, 2, 2}), true);
        reg(G::CtrDispose, find_method(cancel_reg, "Dispose", {0x20, 0, 1}), false);

        // System.SR resource getters
        reg(G::SrInitialCountWrong, find_method(sr, "get_SemaphoreSlim_ctor_InitialCountWrong", {0, 0, 0x0e}), true);
        reg(G::SrMaxCountWrong, find_method(sr, "get_SemaphoreSlim_ctor_MaxCountWrong", {0, 0, 0x0e}), true);
        reg(G::SrReleaseCountWrong, find_method(sr, "get_SemaphoreSlim_Release_CountWrong", {0, 0, 0x0e}), true);
        reg(G::SrTimeoutWrong, find_method(sr, "get_SemaphoreSlim_Wait_TimeoutWrong", {0, 0, 0x0e}), true);
        reg(G::SrSpanTimeoutWrong, find_method(sr, "get_SemaphoreSlim_Wait_TimeSpanTimeoutWrong", {0, 0, 0x0e}), true);
        reg(G::SrFullException, find_method(sr, "get_Threading_SemaphoreFullException", {0, 0, 0x0e}), true);
        reg(G::SrObjectDisposedGeneric, find_method(sr, "get_ObjectDisposed_Generic", {0, 0, 0x0e}), true);
        reg(G::SrOperationCanceled, find_method(sr, "get_OperationCanceled", {0, 0, 0x0e}), true);
        reg(G::SrArgMustBeFalse, find_method(sr, "get_Argument_MustBeFalse", {0, 0, 0x0e}), true);
        reg(G::SrArgOutOfRange, find_method(sr, "get_Arg_ArgumentOutOfRangeException", {0, 0, 0x0e}), true);

        // VM service boundaries
        reg(G::SvcResource, find_method(sr, "GetResourceString", {0, 1, 0x0e, 0x0e}, false), true);
        reg(G::SvcMonitorTryEnterFast, find_method(monitor, "TryEnter_FastPath", {0, 1, 2, 0x1c}, false), true);
        reg(G::SvcMonitorExitFast,
            find_method(monitor, "Exit_FastPath", {0, 1, 0x11, leave_action, 0x1c}, false), true);
        reg(G::SvcMonitorEnterSlow, find_method(monitor, "Enter_Slowpath", {0, 1, 1, 0x1c}, false), false);
        reg(G::SvcMonitorExitSlow,
            find_method(monitor, "Exit_Slowpath", {0, 2, 1, 0x11, leave_action, 0x1c}, false), false);
        reg(G::SvcMonitorPulse, find_method(monitor, "Pulse", {0, 1, 1, 0x1c}, false), false);
        reg(G::SvcMonitorWait, find_method(monitor, "Wait", {0, 2, 2, 0x1c, 8}, false), true);
        reg(G::SvcActionObjectCtor, find_method(action1, ".ctor", {0x20, 2, 1, 0x1c, 0x18}, false), false);
        reg(G::SvcTaskNodeBaseCtor,
            find_method(task1, ".ctor", {0x20, 2, 1, 0x1c, 0x11, task_opts}, false), false);
        reg(G::SvcTaskFromResult,
            find_method(task, "FromResult", {0x10, 1, 1, 0x15, 0x12, task1, 1, 0x1e, 0, 0x1e, 0}, false), true);
        reg(G::SvcTaskFromCanceled,
            find_method(task, "FromCanceled",
                        concat({{0x10, 1, 1, 0x15, 0x12, task1, 1, 0x1e, 0}, ct}), false), true);
        reg(G::SvcTaskTrySetResult, find_method(task1, "TrySetResult", {0x20, 1, 2, 0x13, 0}, false), true);
        reg(G::SvcTaskGetAwaiter,
            find_method(task1, "GetAwaiter", {0x20, 0, 0x15, 0x11, task_awaiter1, 1, 0x13, 0}, false), true);
        reg(G::SvcTaskAwaiterGetResult, find_method(task_awaiter1, "GetResult", {0x20, 0, 0x13, 0}, false), true);
        reg(G::SvcWaitUntilCountOrTimeoutAsync,
            find_method(sem, "WaitUntilCountOrTimeoutAsync",
                        concat({{0x20, 3}, task_bool, {0x12, task_node, 0x0a}, ct}), false), true);
        reg(G::SvcCtsIsCanceled, find_method(cancel_src, "get_IsCancellationRequested", {0x20, 0, 2}, false), true);
        reg(G::SvcCtsRegister,
            find_method(cancel_src, "Register",
                        {0x20, 4, 0x11, cancel_reg, 0x12, delegate_t, 0x1c, 0x12, sync_ctx, 0x12, exec_ctx}, false),
            true);
        reg(G::SvcCtrUnregister,
            find_method(cb_regs, "Unregister", {0x20, 2, 2, 0x0a, 0x12, cb_node}, false), true);
        reg(G::SvcCtrWaitCallback,
            find_method(cancel_reg, "<Dispose>g__WaitForCallbackIfNecessary|3_0",
                        {0, 2, 1, 0x0a, 0x12, cb_node}, false), false);
        reg(G::SvcSyncContextCurrent,
            find_method(sync_ctx, "get_Current", {0, 0, 0x12, sync_ctx}, false), true);
        reg(G::SvcExecContextCapture,
            find_method(exec_ctx, "Capture", {0, 0, 0x12, exec_ctx}, false), true);
        reg(G::SvcGcSuppressFinalize, find_method(gc, "SuppressFinalize", {0, 1, 1, 0x1c}, false), false);
        reg(G::SvcManualResetEventCtor, find_method(manual_re, ".ctor", {0x20, 1, 1, 2}, false), false);
        reg(G::SvcEventWaitHandleReset, find_method(event_wh, "Reset", {0x20, 0, 2}, false), true);
        reg(G::SvcEventWaitHandleSet, find_method(event_wh, "Set", {0x20, 0, 2}, false), true);
        reg(G::SvcWaitHandleDispose, find_method(wait_handle, "Dispose", {0x20, 0, 1}, false), false);
        reg(G::SvcObjectGetType, find_method(object, "GetType", {0x20, 0, 0x12, type_t}, false), true);
        reg(G::SvcTypeFullName, find_method(type_t, "get_FullName", {0x20, 0, 0x0e}, false), true);
        reg(G::SvcExceptionSetHResult, find_method(exception, "set_HResult", {0x20, 1, 1, 8}, false), false);
        reg(G::SvcSystemExCtor, find_method(sys_ex, ".ctor", {0x20, 1, 1, 0x0e}, false), false);
        reg(G::SvcInvalidOpExCtor, find_method(inv_op_ex, ".ctor", {0x20, 1, 1, 0x0e}, false), false);
        reg(G::SvcArgExCtor2, find_method(arg_ex, ".ctor", {0x20, 2, 1, 0x0e, 0x0e}, false), false);
        reg(G::SvcOpCanceledExCtor1, find_method(op_cancel_ex, ".ctor", {0x20, 1, 1, 0x0e}, false), false);
        reg(G::SvcOpCanceledSetToken,
            find_method(op_cancel_ex, "set_CancellationToken", concat({{0x20, 1, 1}, ct}), false), false);
        reg(G::SvcArgNullThrow, find_method(arg_null_ex, "Throw", {0, 1, 1, 0x0e}, false), false);
        reg(G::SvcArgOutOfRangeThrowIfLessThan,
            find_method(arg_oor_ex, "ThrowIfLessThan", {0x10, 1, 3, 1, 0x1e, 0, 0x1e, 0, 0x0e}, false), false);
        reg(G::SvcKernel32TickCount64, find_method(kernel32, "GetTickCount64", {0, 0, 0x0b}, false), true);
        reg(G::SvcEnvProcessorCount, find_method(env, "get_ProcessorCount", {0, 0, 8}, false), true);
        reg(G::SvcThreadSpinWait, find_method(thread, "SpinWait", {0, 1, 1, 8}, false), false);
        reg(G::SvcThreadYield, find_method(thread, "Yield", {0, 0, 2}, false), true);
        reg(G::SvcThreadSleep, find_method(thread, "Sleep", {0, 1, 1, 8}, false), false);
        reg(G::SvcThreadOptimalSpin,
            find_method(thread, "get_OptimalMaxSpinWaitsPerSpinIteration", {0, 0, 8}, false), true);
    }

    G::Target resolve_callee(uint32_t token) const {
        if (const auto it = method_map.find(token); it != method_map.end()) return it->second;
        const Pattern sb_bool{0x15, 0x12, strong_box1, 1, 2};
        const Pattern task_bool{0x15, 0x12, task1, 1, 2};
        const Pattern awaiter_bool{0x15, 0x11, task_awaiter1, 1, 2};
        const Pattern act_obj{0x15, 0x12, action1, 1, 0x1c};
        if (member_ref_matches(token, sb_bool, ".ctor", {0x20, 0, 1})) return G::StrongBoxCtor;
        if (member_ref_matches(token, act_obj, ".ctor", {0x20, 2, 1, 0x1c, 0x18})) return G::SvcActionObjectCtor;
        if (member_ref_matches(token, task_bool, ".ctor", {0x20, 2, 1, 0x1c, 0x11, task_opts}))
            return G::SvcTaskNodeBaseCtor;
        if (member_ref_matches(token, task_bool, "TrySetResult", {0x20, 1, 2, 0x13, 0}))
            return G::SvcTaskTrySetResult;
        if (member_ref_matches(token, task_bool, "GetAwaiter",
                               {0x20, 0, 0x15, 0x11, task_awaiter1, 1, 0x13, 0}))
            return G::SvcTaskGetAwaiter;
        if (member_ref_matches(token, awaiter_bool, "GetResult", {0x20, 0, 0x13, 0}))
            return G::SvcTaskAwaiterGetResult;
        if (method_spec_matches(token, graph.bodies[G::SvcTaskFromResult].fn.method->token, {0x0a, 1, 2}))
            return G::SvcTaskFromResult;
        if (method_spec_matches(token, graph.bodies[G::SvcTaskFromCanceled].fn.method->token, {0x0a, 1, 2}))
            return G::SvcTaskFromCanceled;
        if (method_spec_matches(token, graph.bodies[G::SvcArgOutOfRangeThrowIfLessThan].fn.method->token,
                                {0x0a, 1, 8}))
            return G::SvcArgOutOfRangeThrowIfLessThan;
        return G::Size;
    }

    G::Field resolve_field(uint32_t token) const {
        if (const auto it = field_defs.find(token); it != field_defs.end()) return it->second;
        const Pattern sb_bool{0x15, 0x12, strong_box1, 1, 2};
        if (member_ref_matches(token, sb_bool, "Value", {6, 0x13, 0})) return G::BoxValue;
        return G::None;
    }

    G::TypeTag resolve_type_tag(uint32_t token) const {
        if (token == int32_type) return G::TypeTag::Int32;
        if (token == time_span) return G::TypeTag::TimeSpan;
        if (token == cancel_token) return G::TypeTag::CancelToken;
        if (token == cancel_reg) return G::TypeTag::CancelReg;
        if (token == spin_wait) return G::TypeTag::SpinWait;
        if (token == op_cancel_ex) return G::TypeTag::OperationCanceled;
        return G::TypeTag::None;
    }

    int32_t stack_delta(const typed::Instruction& ins, G::Target callee) const {
        switch (ins.op) {
        case 0x00: case 0x2b: case 0x38: case 0x67: case 0x68: case 0x69: case 0x6a:
        case 0x6b: case 0x6c: case 0x6d: case 0x6e: case 0x71: case 0x7b: case 0x7c:
        case 0xd3: case 0xe0: case 0x46: case 0x47: case 0x4a:
            return 0;
        case 0x02: case 0x03: case 0x04: case 0x05: case 0x06: case 0x07: case 0x08: case 0x09:
        case 0x0e: case 0x0f: case 0x11: case 0x12: case 0x14: case 0x15: case 0x16: case 0x17:
        case 0x18: case 0x19: case 0x1a: case 0x1b: case 0x1c: case 0x1d: case 0x1e: case 0x1f:
        case 0x20: case 0x21: case 0x22: case 0x23: case 0x25: case 0x72: case 0x7e: case 0xfe06:
            return 1;
        case 0x0a: case 0x0b: case 0x0c: case 0x0d: case 0x10: case 0x13: case 0x26:
        case 0x2c: case 0x2d: case 0x39: case 0x3a: case 0x58: case 0x59: case 0x5a: case 0x5b:
        case 0x5d: case 0x5f: case 0x60: case 0x62: case 0x80: case 0x8c: case 0xfe01: case 0xfe02:
        case 0xfe03: case 0xfe04: case 0xfe05: case 0xfe15:
            return ins.op == 0x8c ? 0 : -1;
        case 0x2e: case 0x2f: case 0x30: case 0x31: case 0x32: case 0x33: case 0x34: case 0x35:
        case 0x36: case 0x37: case 0x3b: case 0x3c: case 0x3d: case 0x3e: case 0x3f: case 0x40:
        case 0x41: case 0x42: case 0x43: case 0x44: case 0x52: case 0x7d:
            return -2;
        case 0x28: case 0x6f: case 0x73: {
            const auto& cb = graph.bodies[callee];
            const auto& cm = *cb.fn.method;
            const bool has_this = (cm.flags & 0x10u) == 0;
            const int32_t popped = static_cast<int32_t>(cm.parameter_count) + (ins.op == 0x73 ? 0 : (has_this ? 1 : 0));
            const int32_t pushed = ins.op == 0x73 ? 1 : (cb.has_return ? 1 : 0);
            return pushed - popped;
        }
        default: return 0;
        }
    }

    void decode_and_verify(G::Target target) {
        auto& body = graph.bodies[target];
        auto& fn = body.fn;
        const auto& m = *fn.method;
        require(m.il_size > 0 && m.il_size <= 1024 && m.max_stack > 0 && m.max_stack <= 8,
                "invalid CoreLib SemaphoreSlim body limits");
        require(m.local_count <= 16, "invalid CoreLib SemaphoreSlim local count");
        typed::decode(core.view(), fn);
        if (m.has_sections) typed::decode_handlers(core.view(), fn);
        require(!fn.code.empty(), "empty CoreLib SemaphoreSlim body");
        graph.bytes += m.il_size;

        body.fields.assign(fn.code.size(), G::None);
        body.calls.assign(fn.code.size(), G::Size);
        body.types.assign(fn.code.size(), G::TypeTag::None);

        const uint32_t arg_limit = m.parameter_count + ((m.flags & 0x10u) == 0 ? 1u : 0u);
        for (size_t pc = 0; pc < fn.code.size(); ++pc) {
            const auto& ins = fn.code[pc];
            require(!ins.tail && !ins.constraint && !ins.alignment && !ins.read_only,
                    "unsupported prefix in CoreLib SemaphoreSlim IL");
            switch (ins.op) {
            case 0x00: case 0x14: case 0x15: case 0x16: case 0x17: case 0x18: case 0x19: case 0x1a:
            case 0x1b: case 0x1c: case 0x1d: case 0x1e: case 0x1f: case 0x20: case 0x21: case 0x23:
            case 0x25: case 0x26: case 0x2a: case 0x47: case 0x52:
            case 0x58: case 0x59: case 0x5a: case 0x5b: case 0x5d: case 0x5f: case 0x62:
            case 0x69: case 0x6a: case 0x6c: case 0x7a: case 0xdc:
            case 0xfe01: case 0xfe03:
                require(!ins.is_volatile, "unexpected volatile prefix");
                break;
            case 0x02: case 0x03: case 0x04: case 0x05: case 0x0e: case 0x0f: case 0x10:
                require(!ins.is_volatile && ins.operand < arg_limit, "invalid arg index in SemaphoreSlim IL");
                break;
            case 0x06: case 0x07: case 0x08: case 0x09: case 0x0a: case 0x0b: case 0x0c: case 0x0d:
            case 0x11: case 0x12: case 0x13:
                require(!ins.is_volatile && ins.operand < m.local_count, "invalid local index in SemaphoreSlim IL");
                break;
            case 0x2b: case 0x2c: case 0x2d: case 0x2e: case 0x2f: case 0x30: case 0x31: case 0x32:
            case 0x33: case 0x34: case 0x35: case 0x36: case 0x37: case 0x38: case 0x39: case 0x3a:
            case 0x3b: case 0x3c: case 0x3d: case 0x3e: case 0x3f: case 0x40: case 0x41: case 0x42:
            case 0x43: case 0x44: case 0xdd: case 0xde:
                require(!ins.is_volatile && ins.target < fn.code.size(), "invalid branch target in SemaphoreSlim IL");
                break;
            case 0x72: {
                require(!ins.is_volatile, "volatile ldstr");
                auto text = metadata::UserStringHeap(core.pe).read(ins.operand, m.il_offset + ins.il + 1, 256);
                graph.literal_units += text.size();
                body.literals.emplace(pc, std::move(text));
                break;
            }
            case 0x7b: case 0x7d: case 0x7e: case 0x80: {
                const auto f = resolve_field(ins.operand);
                require(f != G::None, "unverified field in CoreLib SemaphoreSlim IL");
                body.fields[pc] = f;
                break;
            }
            case 0x71: case 0x8c: case 0xfe15: {
                require(!ins.is_volatile, "volatile type op");
                const auto tag = resolve_type_tag(ins.operand);
                require(tag != G::TypeTag::None, "unverified type token in CoreLib SemaphoreSlim IL");
                body.types[pc] = tag;
                break;
            }
            case 0xfe06:
                require(target == G::Cctor && ins.operand == cancel_handler_method,
                        "unexpected ldftn in CoreLib SemaphoreSlim IL");
                body.cancel_handler_fn = ins.operand;
                break;
            case 0x28: case 0x6f: case 0x73: {
                require(!ins.is_volatile, "volatile call");
                const auto callee = resolve_callee(ins.operand);
                require(callee != G::Size, "unverified callee in CoreLib SemaphoreSlim IL");
                body.calls[pc] = callee;
                break;
            }
            default:
                require(false, "unsupported opcode in CoreLib SemaphoreSlim IL");
            }
        }

        // Verify exception handler regions.
        for (const auto& h : fn.handlers) {
            require(h.begin < h.end && h.end <= fn.code.size() &&
                    h.handler < h.handler_end && h.handler_end <= fn.code.size() &&
                    h.filter == UINT32_MAX && !h.fault,
                    "invalid EH region in CoreLib SemaphoreSlim IL");
            if (h.catch_type) {
                require(h.catch_type == op_cancel_ex, "unexpected catch type in CoreLib SemaphoreSlim IL");
            }
        }

        // Static CFG and stack-height dataflow verification.
        std::vector<int32_t> heights(fn.code.size(), -1);
        std::vector<size_t> work;
        const auto visit = [&](size_t at, int32_t h) {
            require(at < fn.code.size() && h >= 0 && h <= static_cast<int32_t>(m.max_stack),
                    "invalid stack height in CoreLib SemaphoreSlim IL");
            if (heights[at] == -1) {
                heights[at] = h;
                work.push_back(at);
            } else {
                require(heights[at] == h, "inconsistent stack merge in CoreLib SemaphoreSlim IL");
            }
        };
        visit(0, 0);
        for (const auto& h : fn.handlers) visit(h.handler, h.catch_type ? 1 : 0);
        while (!work.empty()) {
            const auto pc = work.back();
            work.pop_back();
            const auto& ins = fn.code[pc];
            const auto h = heights[pc];
            if (ins.op == 0x2a) {
                require(h == (body.has_return ? 1 : 0), "invalid return stack height in SemaphoreSlim IL");
                continue;
            }
            if (ins.op == 0x7a) {
                require(h >= 1, "empty throw stack in SemaphoreSlim IL");
                continue;
            }
            if (ins.op == 0xdc) {
                require(h == 0, "non-empty endfinally stack in SemaphoreSlim IL");
                continue;
            }
            if (ins.op == 0xdd || ins.op == 0xde) {
                visit(ins.target, 0);
                continue;
            }
            if (ins.op == 0x2b || ins.op == 0x38) {
                visit(ins.target, h);
                continue;
            }
            const auto next_h = h + stack_delta(ins, body.calls[pc]);
            require(next_h >= 0 && next_h <= static_cast<int32_t>(m.max_stack),
                    "stack underflow/overflow in SemaphoreSlim IL");
            if ((ins.op >= 0x2c && ins.op <= 0x37) || (ins.op >= 0x39 && ins.op <= 0x44)) {
                visit(ins.target, next_h);
            }
            require(pc + 1 < fn.code.size(), "fallthrough past end of SemaphoreSlim IL");
            visit(pc + 1, next_h);
        }
    }

    bool has_call(G::Target body, G::Target callee) const {
        for (auto c : graph.bodies[body].calls) if (c == callee) return true;
        return false;
    }

    bool has_field(G::Target body, G::Field f, uint32_t op = 0, bool need_volatile = false) const {
        const auto& b = graph.bodies[body];
        for (size_t i = 0; i < b.fields.size(); ++i) {
            if (b.fields[i] != f) continue;
            if (op && b.fn.code[i].op != op) continue;
            if (need_volatile && !b.fn.code[i].is_volatile) continue;
            return true;
        }
        return false;
    }

    bool has_finally_call(G::Target body, G::Target callee) const {
        const auto& b = graph.bodies[body];
        for (const auto& h : b.fn.handlers) {
            if (h.catch_type) continue;
            for (size_t i = h.handler; i < h.handler_end; ++i)
                if (b.calls[i] == callee) return true;
        }
        return false;
    }

    void verify_contracts() const {
        // Enforce core semantic contracts so tampered CoreLib IL fails closed at bind time.
        require(has_call(G::Ctor1, G::Ctor2), "invalid SemaphoreSlim..ctor(int)");
        require(has_call(G::Ctor2, G::ObjectCtor) && has_call(G::Ctor2, G::StrongBoxCtor) &&
                has_call(G::Ctor2, G::SrInitialCountWrong) && has_call(G::Ctor2, G::SrMaxCountWrong) &&
                has_call(G::Ctor2, G::ArgOutOfRangeCtor3) &&
                has_field(G::Ctor2, G::SemMaxCount, 0x7d) &&
                has_field(G::Ctor2, G::SemCurrentCount, 0x7d, true) &&
                has_field(G::Ctor2, G::SemLockObj, 0x7d),
                "invalid SemaphoreSlim..ctor(int, int)");
        require(has_field(G::CurrentCount, G::SemCurrentCount, 0x7b, true), "invalid CurrentCount");
        require(has_call(G::AvailableWaitHandle, G::CheckDispose) &&
                has_call(G::AvailableWaitHandle, G::MonitorEnter) &&
                has_finally_call(G::AvailableWaitHandle, G::MonitorExit) &&
                has_call(G::AvailableWaitHandle, G::SvcManualResetEventCtor),
                "invalid AvailableWaitHandle");
        require(has_call(G::WaitCore, G::CheckDispose) && has_call(G::WaitCore, G::CtThrowIfCanceled) &&
                has_call(G::WaitCore, G::CtUnsafeRegister) && has_call(G::WaitCore, G::MonitorEnter) &&
                has_finally_call(G::WaitCore, G::MonitorExit) && has_finally_call(G::WaitCore, G::CtrDispose) &&
                has_call(G::WaitCore, G::WaitAsyncCore) && has_call(G::WaitCore, G::WaitUntilCountOrTimeout),
                "invalid WaitCore");
        require(has_call(G::WaitAsyncCore, G::CheckDispose) && has_call(G::WaitAsyncCore, G::CtIsCanceled) &&
                has_call(G::WaitAsyncCore, G::SvcTaskFromCanceled) &&
                has_call(G::WaitAsyncCore, G::MonitorEnter) &&
                has_finally_call(G::WaitAsyncCore, G::MonitorExit) &&
                has_call(G::WaitAsyncCore, G::SvcTaskFromResult) &&
                has_call(G::WaitAsyncCore, G::CreateAndAddAsyncWaiter) &&
                has_call(G::WaitAsyncCore, G::CtCanBeCanceled) &&
                has_call(G::WaitAsyncCore, G::SvcWaitUntilCountOrTimeoutAsync),
                "invalid WaitAsyncCore");
        require(has_call(G::CreateAndAddAsyncWaiter, G::TaskNodeCtor) &&
                has_field(G::CreateAndAddAsyncWaiter, G::SemAsyncHead, 0x7d) &&
                has_field(G::CreateAndAddAsyncWaiter, G::SemAsyncTail, 0x7d) &&
                has_field(G::CreateAndAddAsyncWaiter, G::NodeNext, 0x7d) &&
                has_field(G::CreateAndAddAsyncWaiter, G::NodePrev, 0x7d),
                "invalid CreateAndAddAsyncWaiter");
        require(has_field(G::RemoveAsyncWaiter, G::SemAsyncHead, 0x7d) &&
                has_field(G::RemoveAsyncWaiter, G::SemAsyncTail, 0x7d) &&
                has_field(G::RemoveAsyncWaiter, G::NodeNext, 0x7d) &&
                has_field(G::RemoveAsyncWaiter, G::NodePrev, 0x7d),
                "invalid RemoveAsyncWaiter");
        require(has_call(G::Release0, G::Release1), "invalid Release()");
        require(has_call(G::Release1, G::CheckDispose) && has_call(G::Release1, G::SrReleaseCountWrong) &&
                has_call(G::Release1, G::ArgOutOfRangeCtor3) && has_call(G::Release1, G::MonitorEnter) &&
                has_finally_call(G::Release1, G::MonitorExit) && has_call(G::Release1, G::FullExCtor) &&
                has_call(G::Release1, G::MathMin) && has_call(G::Release1, G::RemoveAsyncWaiter) &&
                has_call(G::Release1, G::SvcTaskTrySetResult) &&
                has_call(G::Release1, G::SvcEventWaitHandleSet) &&
                has_field(G::Release1, G::SemMaxCount, 0x7b) &&
                has_field(G::Release1, G::SemCurrentCount, 0x7d, true),
                "invalid Release(int)");
        require(has_call(G::Dispose0, G::DisposeBool) && has_call(G::Dispose0, G::SvcGcSuppressFinalize),
                "invalid Dispose()");
        require(has_call(G::DisposeBool, G::SvcWaitHandleDispose) &&
                has_field(G::DisposeBool, G::BoxValue, 0x7d) &&
                has_field(G::DisposeBool, G::SemAsyncHead, 0x7d) &&
                has_field(G::DisposeBool, G::SemAsyncTail, 0x7d),
                "invalid Dispose(bool)");
        require(has_field(G::CheckDispose, G::SemLockObj, 0x7b) &&
                has_field(G::CheckDispose, G::BoxValue, 0x7b) &&
                has_call(G::CheckDispose, G::ObjDisposedThrowIf),
                "invalid CheckDispose");
        require(has_call(G::MonitorEnter, G::ArgNullThrowIfNull) &&
                has_call(G::MonitorEnter, G::SvcMonitorTryEnterFast) &&
                has_call(G::MonitorExit, G::ArgNullThrowIfNull) &&
                has_call(G::MonitorExit, G::SvcMonitorExitFast),
                "invalid Monitor helpers");
        require(has_call(G::TaskNodeCtor, G::SvcTaskNodeBaseCtor), "invalid TaskNode..ctor");
        require(has_call(G::FullExCtor, G::SrFullException) && has_call(G::FullExCtor, G::SvcSystemExCtor),
                "invalid SemaphoreFullException..ctor");
    }

    void bind_all() {
        resolve_types_and_fields();
        resolve_methods();
        for (uint8_t i = 0; i < static_cast<uint8_t>(G::FirstService); ++i) {
            decode_and_verify(static_cast<G::Target>(i));
        }
        verify_contracts();
    }
};

}  // namespace sem_binding
}  // namespace

const typed::LinkedSemaphoreSlim* ManagedCalls::semaphore_slim() const {
    return index_ ? index_->semaphore_slim.get() : nullptr;
}

const typed::LinkedSemaphoreSlim* ManagedCalls::bind_semaphore_slim(
        const typed::Module& source, uint32_t token, const typed::Call& call) {
    const auto target_entry = typed::LinkedSemaphoreSlim::entry(call);
    if (target_entry == typed::LinkedSemaphoreSlim::Size) return nullptr;
    // Bare-load standalone compatibility: only activate when at least one
    // framework image is loaded in this registry. Once any framework image
    // is present, never silently downgrade to the legacy native handler.
    const bool has_framework = std::any_of(images_.begin(), images_.end(), [](const Image* img) {
        return img->assembly_name == "System.Private.CoreLib" ||
               img->assembly_name == "System.Threading" ||
               img->assembly_name == "System.Runtime";
    });
    if (!has_framework) return nullptr;
    if (!index_) index_ = std::make_unique<Index>(images_);
    auto& index = *index_;
    if (!index.by_image.count(&source.image)) throw ParseError{5, 0, "unregistered SemaphoreSlim source"};
    const auto& from = *index.by_image.at(&source.image);

    // Authenticate the caller's exact MemberRef -> System.Threading forwarder (or direct CoreLib) -> CoreLib.
    MemberIdentity ref;
    if ((token >> 24) != 10 || token != call.method ||
        metadata::read_member_identity(from.pe, from.tables, token, ref) ||
        ref.type != "System.Threading.SemaphoreSlim" ||
        (ref.assembly != typed::sync_primitive::threading && ref.assembly != core_identity))
        throw ParseError{5, 0, "invalid SemaphoreSlim member reference"};
    const auto resolved = index.catalog.resolve(ref.assembly, ref.type);
    const auto& core = *index.modules.at(resolved.module);
    if (core.module_init || core.identity != core_identity || !typed::linked_core_module(core.view()) ||
        (index.private_scope && !index.registered_framework.count(&core.image)))
        throw ParseError{5, 0, "invalid CoreLib identity for SemaphoreSlim"};
    const auto slot = metadata::resolve_method_hierarchy(from.signatures(), token, core.signatures(), index.catalog);
    if (slot.referenced_module != resolved.module || slot.declaring_module != resolved.module ||
        slot.hierarchy.size() != 1 || slot.declaring_type != (0x02000000u | resolved.type_rid) ||
        slot.target_mvid != core.image.mvid || !slot.declaring_arguments.empty() || !slot.base_arguments.empty())
        throw ParseError{5, 0, "invalid SemaphoreSlim method hierarchy"};

    if (!index.semaphore_slim) {
        auto graph = std::make_unique<typed::LinkedSemaphoreSlim>();
        graph->module = &core.view();
        sem_binding::Binder binder{core, core.tables, *graph};
        binder.bind_all();
        if (graph->sem_type != (0x02000000u | resolved.type_rid))
            throw ParseError{5, 0, "mismatched SemaphoreSlim TypeDef"};
        index.semaphore_slim = std::move(graph);
    }
    const auto* expected = index.semaphore_slim->bodies[target_entry].fn.method;
    if (!expected || slot.method_token != expected->token ||
        index.semaphore_slim->module != &core.view())
        throw ParseError{5, 0, "mismatched SemaphoreSlim target method"};
    return index.semaphore_slim.get();
}
