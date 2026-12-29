    enum class CancelKind : uint8_t {
        Null, Int32, Int64, String, Object, Delegate, Exception, ExceptionArray, ExceptionList,
        Token, Source, Registrations, CallbackNode, Registration, ValueTask,
        ExecutionContext, SyncContext, Thread, DispatchInfo, CoreDelegate,
        MethodTable, ArgAddr, LocalAddr, FieldAddr
    };

    struct CancelCell {
        CancelKind kind = CancelKind::Null;
        uint64_t bits = 0;
        Value managed{};
        uint32_t extra = 0;
        int64_t reg_id = 0;
    };

    struct CancelFrame {
        std::vector<CancelCell> args;
        std::vector<CancelCell> locals;
        std::vector<CancelCell> stack;
    };

    struct CancelFrameGuard {
        std::vector<CancelFrame*>& frames;
        CancelFrameGuard(std::vector<CancelFrame*>& list, CancelFrame* frame) : frames(list) {
            frames.push_back(frame);
        }
        ~CancelFrameGuard() { frames.pop_back(); }
    };

    struct CancelRegistrations {
        uint32_t source = 0;
        uint32_t callbacks = 0;
        uint32_t free_list = 0;
        int64_t next_id = 0;
        int64_t executing_id = 0;
        int32_t thread_id = 0;
        int32_t locked = 0;
    };

    struct CancelNode {
        uint32_t registrations = 0;
        uint32_t prev = 0;
        uint32_t next = 0;
        int64_t id = 0;
        uint64_t ticket = 0;
        CancelCell callback{};
        CancelCell state{};
        uint32_t exec_ctx = 0;
        uint32_t sync_ctx = 0;
        int32_t hash = 0;
    };

    struct CancelRegHandle {
        int64_t id = 0;
        uint32_t node = 0;
    };

    struct CancelStatics {
        bool cts_cctor = false;
        uint32_t canceled_source = 0;
        uint32_t never_canceled_source = 0;
        bool ct_c_cctor = false;
        bool ct_c_has_9 = false;
        CancelCell ct_c_reg_cb{};
        bool linked_n_cctor = false;
        CancelCell linked_cancel_del{};
        bool linked_c_cctor = false;
        bool linked_c_has_9 = false;
        bool node_c_cctor = false;
        bool node_c_has_9 = false;
        CancelCell node_c_exec_cb{};
        bool cts_c_cctor = false;
        bool cts_c_has_9 = false;
        CancelCell cts_c_sync_cb{};
        bool ec_cctor = false;
        uint32_t ec_default = 0;
    };

    std::vector<CancelFrame*> cancel_frames_;
    std::vector<CancelRegistrations> cancel_regs_;
    std::vector<CancelNode> cancel_nodes_;
    std::vector<CancelRegHandle> cancel_reg_handles_;
    std::vector<std::vector<uint32_t>> cancel_exc_lists_;
    std::vector<std::vector<uint32_t>> cancel_exc_arrays_;
    std::vector<uint32_t> cancel_dispatches_;
    CancelStatics cancel_statics_{};

    static int32_t cancel_object_hash(uint32_t salt, uint32_t id) noexcept {
        uint32_t h = (id + 1u) * 0x9e3779b1u ^ salt;
        h ^= h >> 16;
        h *= 0x85ebca6bu;
        h ^= h >> 13;
        h *= 0xc2b2ae35u;
        h ^= h >> 16;
        const auto signed_hash = static_cast<int32_t>(h);
        return signed_hash ? signed_hash : 1;
    }

    uint32_t alloc_cancel_source(uint32_t kind, Location site) {
        if (cancel_sources_.size() >= 65536) site.error(7, "cancellation source limit");
        cancel_sources_.emplace_back();
        const auto id = static_cast<uint32_t>(cancel_sources_.size() + 1);
        auto& cs = cancel_sources_.back();
        cs.kind = kind;
        cs.hash = cancel_object_hash(0x3F940001u, id);
        return id;
    }

    CancelCell make_cancel_reg_cell(uint32_t handle) const {
        if (!handle) return {CancelKind::Registration, 0, {}, 0, 0};
        const auto& h = cancel_reg_handles_.at(handle - 1);
        return {CancelKind::Registration, 0, {}, h.node, h.id};
    }

    uint32_t publish_cancel_reg_handle(const CancelCell& cell, Location site) {
        if (!cell.extra && !cell.reg_id) return 0u;
        if (cancel_reg_handles_.size() >= 65536) site.error(7, "registration handle limit");
        cancel_reg_handles_.push_back({cell.reg_id, cell.extra});
        return static_cast<uint32_t>(cancel_reg_handles_.size());
    }

    void drain_linked_registrations(uint32_t source_id, Location site, bool first_error,
                                    std::vector<uint32_t>& failures) {
        if (source_id < 2 || source_id - 2 >= cancel_sources_.size()) return;
        const auto reg_id = cancel_sources_.at(source_id - 2).registrations;
        cancel_sources_.at(source_id - 2).registrations = 0;
        cancel_sources_.at(source_id - 2).state = 2;
        if (!reg_id) return;
        while (const auto node_id = cancel_regs_.at(reg_id - 1).callbacks) {
            if (!remaining_) site.error(7, "instruction limit");
            --remaining_;
            const auto next_id = cancel_nodes_.at(node_id - 1).next;
            if (next_id) cancel_nodes_.at(next_id - 1).prev = 0;
            cancel_regs_.at(reg_id - 1).callbacks = next_id;
            cancel_nodes_.at(node_id - 1).id = 0;
            const auto cb = cancel_nodes_.at(node_id - 1).callback;
            const auto st = cancel_nodes_.at(node_id - 1).state;
            const auto ec = cancel_nodes_.at(node_id - 1).exec_ctx;
            const auto sc = cancel_nodes_.at(node_id - 1).sync_ctx;
            std::optional<TaskAmbientScope> scope;
            if (ec) scope.emplace(*this, ec, false);
            const auto prev_sync = ambient_sync_;
            if (sc) ambient_sync_ = sc;
            const auto restore = [&] { if (sc) ambient_sync_ = prev_sync; };
            try {
                if (cb.kind == CancelKind::CoreDelegate && cb.bits == 0x06003F82u) {
                    if (st.kind == CancelKind::Delegate && st.managed.bits)
                        invoke_delegate(st.managed, {}, site);
                } else if (cb.kind == CancelKind::CoreDelegate && cb.bits == 0x06003FB6u) {
                    if (st.kind == CancelKind::Source && st.bits >= 2)
                        cancel_source(static_cast<uint32_t>(st.bits), site, false);
                } else if (cb.kind == CancelKind::Delegate && cb.managed.bits) {
                    Value arg = st.managed;
                    if (st.kind == CancelKind::Null) arg = {0, Kind::Null};
                    invoke_delegate(cb.managed, {arg}, site);
                }
            } catch (const Raised& fault) {
                restore();
                if (first_error) throw;
                failures.push_back(fault.id);
                continue;
            } catch (...) {
                restore();
                throw;
            }
            restore();
        }
    }

    // Merge the VM task subscriptions with the CoreLib callback stack.
    // A resumed continuation may remove another waiter or unregister a node.
    void cancel_notify_task_waiters(uint32_t id, Location site, uint32_t registrations) {
        for (;;) {
            const auto batch = cancellation_waiters_.find(id);
            if (batch == cancellation_waiters_.end() || batch->second.empty()) return;
            const auto ticket = batch->second.rbegin()->first;
            if (registrations) {
                const auto head = cancel_regs_.at(registrations - 1).callbacks;
                if (head && cancel_nodes_.at(head - 1).ticket > ticket) return;
            }
            if (!remaining_) site.error(7, "instruction limit");
            --remaining_;
            const auto wait = batch->second.rbegin()->second;
            batch->second.erase(ticket);
            if (batch->second.empty()) cancellation_waiters_.erase(batch);
            if (wait.registration) {
                run_ambient_callback(wait.registration, site);
            } else if (wait.link) {
                auto& child = cancel_sources_.at(wait.child - 2);
                if (!child.disposed && !child.requested) cancel_source(wait.child, site);
            } else {
                cancel_registered_task(id, ticket, wait, site);
            }
        }
    }

    static bool cancel_cell_truthy(const CancelCell& c) noexcept {
        switch (c.kind) {
        case CancelKind::Null: return false;
        case CancelKind::Int32: return static_cast<uint32_t>(c.bits) != 0;
        case CancelKind::Int64: return c.bits != 0;
        case CancelKind::String:
        case CancelKind::Object:
        case CancelKind::Delegate:
        case CancelKind::Exception:
            return c.managed.bits != 0 || c.bits != 0;
        case CancelKind::Token:
        case CancelKind::Source:
        case CancelKind::Registrations:
        case CancelKind::CallbackNode:
        case CancelKind::ExceptionArray:
        case CancelKind::ExceptionList:
        case CancelKind::ExecutionContext:
        case CancelKind::SyncContext:
        case CancelKind::Thread:
        case CancelKind::DispatchInfo:
        case CancelKind::CoreDelegate:
        case CancelKind::MethodTable:
            return c.bits != 0;
        default:
            return c.bits != 0 || c.extra != 0 || c.reg_id != 0;
        }
    }

    static bool cancel_cell_equal(const CancelCell& a, const CancelCell& b) noexcept {
        if (!cancel_cell_truthy(a) && !cancel_cell_truthy(b)) return true;
        if (a.kind == CancelKind::Int32 && b.kind == CancelKind::Int32)
            return static_cast<uint32_t>(a.bits) == static_cast<uint32_t>(b.bits);
        if (a.kind == CancelKind::Int64 && b.kind == CancelKind::Int64)
            return a.bits == b.bits;
        if (a.kind != b.kind) return false;
        if (a.kind == CancelKind::Registration) return a.reg_id == b.reg_id && a.extra == b.extra;
        return a.bits == b.bits && a.managed.bits == b.managed.bits && a.extra == b.extra;
    }

    void cancel_finalize_aggregate(uint32_t exc_id, Location site) {
        auto& error = exception_types_.at(exc_id - 1);
        const auto base = error.original ? strings_.text(error.original) : std::u16string(u"One or more errors occurred.");
        std::u16string text = base;
        Call getter{};
        getter.builtin = Builtin::ExceptionMessage;
        for (const auto inner : error.children) {
            if (!inner) continue;
            const auto part = builtin(getter, {inner, Kind::Exception}, {}, site);
            text += u" (";
            text += strings_.text(part.bits);
            text += u")";
            if (text.size() > 1048576) site.error(7, "aggregate message limit");
        }
        error.message = strings_.create(text);
    }

    CancelCell cancel_read_field(const CancelCell& obj, uint32_t field, Location site) {
        const auto deref = [&](const CancelCell& cell) -> const CancelCell& {
            if (cell.kind == CancelKind::ArgAddr) return cancel_frames_.at(cell.extra)->args.at(static_cast<size_t>(cell.bits));
            if (cell.kind == CancelKind::LocalAddr) return cancel_frames_.at(cell.extra)->locals.at(static_cast<size_t>(cell.bits));
            return cell;
        };
        const auto& base = deref(obj);
        switch (field) {
        case 0x04000CD2u: { // CancellationToken._source
            if (base.kind != CancelKind::Token) site.error(3, "invalid CancellationToken._source read");
            return base.bits ? CancelCell{CancelKind::Source, base.bits} : CancelCell{};
        }
        case 0x04000CD5u: { // CancellationTokenRegistration._id
            if (base.kind != CancelKind::Registration) site.error(3, "invalid CTR._id read");
            return {CancelKind::Int64, static_cast<uint64_t>(base.reg_id)};
        }
        case 0x04000CD6u: { // CancellationTokenRegistration._node
            if (base.kind != CancelKind::Registration) site.error(3, "invalid CTR._node read");
            return base.extra ? CancelCell{CancelKind::CallbackNode, base.extra} : CancelCell{};
        }
        case 0x04000CDAu: { // CTS._state
            if (base.kind != CancelKind::Source || !base.bits) site.error(6, "System.NullReferenceException");
            if (base.bits == 1) return {CancelKind::Int32, 2};
            const auto& cs = cancel_sources_.at(static_cast<size_t>(base.bits - 2));
            const int32_t st = cs.state ? cs.state : (cs.requested ? 2 : 0);
            return {CancelKind::Int32, static_cast<uint32_t>(st)};
        }
        case 0x04000CDBu: { // CTS._disposed
            if (base.kind != CancelKind::Source || !base.bits) site.error(6, "System.NullReferenceException");
            if (base.bits == 1) return {CancelKind::Int32, 0};
            return {CancelKind::Int32, cancel_sources_.at(static_cast<size_t>(base.bits - 2)).disposed ? 1u : 0u};
        }
        case 0x04000CDCu: // CTS._timer
        case 0x04000CDDu: // CTS._kernelEvent
            return {};
        case 0x04000CDEu: { // CTS._registrations
            if (base.kind != CancelKind::Source || !base.bits) site.error(6, "System.NullReferenceException");
            if (base.bits == 1) return {};
            const auto r = cancel_sources_.at(static_cast<size_t>(base.bits - 2)).registrations;
            return r ? CancelCell{CancelKind::Registrations, r} : CancelCell{};
        }
        case 0x04000CE9u: { // Registrations.Source
            if (base.kind != CancelKind::Registrations || !base.bits) site.error(6, "System.NullReferenceException");
            const auto s = cancel_regs_.at(static_cast<size_t>(base.bits - 1)).source;
            return s ? CancelCell{CancelKind::Source, s} : CancelCell{};
        }
        case 0x04000CEAu: { // Registrations.Callbacks
            if (base.kind != CancelKind::Registrations || !base.bits) site.error(6, "System.NullReferenceException");
            const auto n = cancel_regs_.at(static_cast<size_t>(base.bits - 1)).callbacks;
            return n ? CancelCell{CancelKind::CallbackNode, n} : CancelCell{};
        }
        case 0x04000CEBu: { // Registrations.FreeNodeList
            if (base.kind != CancelKind::Registrations || !base.bits) site.error(6, "System.NullReferenceException");
            const auto n = cancel_regs_.at(static_cast<size_t>(base.bits - 1)).free_list;
            return n ? CancelCell{CancelKind::CallbackNode, n} : CancelCell{};
        }
        case 0x04000CECu: { // Registrations.NextAvailableId
            if (base.kind != CancelKind::Registrations || !base.bits) site.error(6, "System.NullReferenceException");
            return {CancelKind::Int64, static_cast<uint64_t>(cancel_regs_.at(static_cast<size_t>(base.bits - 1)).next_id)};
        }
        case 0x04000CEDu: { // Registrations.ExecutingCallbackId
            if (base.kind != CancelKind::Registrations || !base.bits) site.error(6, "System.NullReferenceException");
            return {CancelKind::Int64, static_cast<uint64_t>(cancel_regs_.at(static_cast<size_t>(base.bits - 1)).executing_id)};
        }
        case 0x04000CEEu: { // Registrations.ThreadIDExecutingCallbacks
            if (base.kind != CancelKind::Registrations || !base.bits) site.error(6, "System.NullReferenceException");
            return {CancelKind::Int32, static_cast<uint32_t>(cancel_regs_.at(static_cast<size_t>(base.bits - 1)).thread_id)};
        }
        case 0x04000CEFu: { // Registrations._locked
            if (base.kind != CancelKind::Registrations || !base.bits) site.error(6, "System.NullReferenceException");
            return {CancelKind::Int32, static_cast<uint32_t>(cancel_regs_.at(static_cast<size_t>(base.bits - 1)).locked)};
        }
        case 0x04000CF5u: { // CallbackNode.Registrations
            if (base.kind != CancelKind::CallbackNode || !base.bits) site.error(6, "System.NullReferenceException");
            const auto r = cancel_nodes_.at(static_cast<size_t>(base.bits - 1)).registrations;
            return r ? CancelCell{CancelKind::Registrations, r} : CancelCell{};
        }
        case 0x04000CF6u: { // CallbackNode.Prev
            if (base.kind != CancelKind::CallbackNode || !base.bits) site.error(6, "System.NullReferenceException");
            const auto n = cancel_nodes_.at(static_cast<size_t>(base.bits - 1)).prev;
            return n ? CancelCell{CancelKind::CallbackNode, n} : CancelCell{};
        }
        case 0x04000CF7u: { // CallbackNode.Next
            if (base.kind != CancelKind::CallbackNode || !base.bits) site.error(6, "System.NullReferenceException");
            const auto n = cancel_nodes_.at(static_cast<size_t>(base.bits - 1)).next;
            return n ? CancelCell{CancelKind::CallbackNode, n} : CancelCell{};
        }
        case 0x04000CF8u: { // CallbackNode.Id
            if (base.kind != CancelKind::CallbackNode || !base.bits) site.error(6, "System.NullReferenceException");
            return {CancelKind::Int64, static_cast<uint64_t>(cancel_nodes_.at(static_cast<size_t>(base.bits - 1)).id)};
        }
        case 0x04000CF9u: { // CallbackNode.Callback
            if (base.kind != CancelKind::CallbackNode || !base.bits) site.error(6, "System.NullReferenceException");
            return cancel_nodes_.at(static_cast<size_t>(base.bits - 1)).callback;
        }
        case 0x04000CFAu: { // CallbackNode.CallbackState
            if (base.kind != CancelKind::CallbackNode || !base.bits) site.error(6, "System.NullReferenceException");
            return cancel_nodes_.at(static_cast<size_t>(base.bits - 1)).state;
        }
        case 0x04000CFBu: { // CallbackNode.ExecutionContext
            if (base.kind != CancelKind::CallbackNode || !base.bits) site.error(6, "System.NullReferenceException");
            const auto ec = cancel_nodes_.at(static_cast<size_t>(base.bits - 1)).exec_ctx;
            return ec ? CancelCell{CancelKind::ExecutionContext, ec} : CancelCell{};
        }
        case 0x04000CFCu: { // CallbackNode.SynchronizationContext
            if (base.kind != CancelKind::CallbackNode || !base.bits) site.error(6, "System.NullReferenceException");
            const auto sc = cancel_nodes_.at(static_cast<size_t>(base.bits - 1)).sync_ctx;
            return sc ? CancelCell{CancelKind::SyncContext, sc} : CancelCell{};
        }
        case 0x040005C6u: { // OperationCanceledException._cancellationToken
            if (base.kind != CancelKind::Exception || !base.bits) site.error(6, "System.NullReferenceException");
            return {CancelKind::Token, exception_types_.at(static_cast<size_t>(base.bits - 1)).cancellation};
        }
        case 0x0400039Fu: { // AggregateException._innerExceptions
            if (base.kind != CancelKind::Exception || !base.bits) site.error(6, "System.NullReferenceException");
            return base.extra ? CancelCell{CancelKind::ExceptionArray, base.extra} : CancelCell{};
        }
        case 0x04000C9Cu: { // Thread._executionContext
            if (ambient_suppressed_) return {CancelKind::ExecutionContext, 0x80000000u};
            if (ambient_context_ <= 1 && !ambient_payloads_.at(0)) return {};
            return {CancelKind::ExecutionContext, ambient_context_};
        }
        case 0x04000C9Du: { // Thread._synchronizationContext
            return ambient_sync_ ? CancelCell{CancelKind::SyncContext, ambient_sync_} : CancelCell{};
        }
        case 0x04000D0Eu: // ExecutionContext.m_localChangeNotifications
            return {};
        case 0x04000D0Fu: { // ExecutionContext.m_isFlowSuppressed
            return {CancelKind::Int32, base.bits == 0x80000000u ? 1u : 0u};
        }
        case 0x04000D10u: { // ExecutionContext.m_isDefault
            return {CancelKind::Int32, base.bits == 1u ? 1u : 0u};
        }
        case 0x040015D8u: { // ExceptionDispatchInfo._exception
            if (base.kind != CancelKind::DispatchInfo || !base.bits) site.error(6, "System.NullReferenceException");
            const auto id = cancel_dispatches_.at(static_cast<size_t>(base.bits - 1));
            return {CancelKind::Exception, id, {id, Kind::Exception}};
        }
        case 0x040015D9u: // ExceptionDispatchInfo._dispatchState
            return {CancelKind::Int32, 0};
        case 0x04001607u: // MethodTable.Flags (CTS has no finalizer -> 0)
            return {CancelKind::Int32, 0};
        case 0x04000E49u: // TimerQueueTimer._everQueued
            return {CancelKind::Int32, 0};
        default:
            site.error(5, "unsupported cancellation ldfld");
        }
    }

    void cancel_write_field(const CancelCell& obj, uint32_t field, const CancelCell& val, Location site) {
        auto deref = [&](const CancelCell& cell) -> CancelCell* {
            if (cell.kind == CancelKind::ArgAddr) return &cancel_frames_.at(cell.extra)->args.at(static_cast<size_t>(cell.bits));
            if (cell.kind == CancelKind::LocalAddr) return &cancel_frames_.at(cell.extra)->locals.at(static_cast<size_t>(cell.bits));
            return nullptr;
        };
        switch (field) {
        case 0x04000CD2u: { // CancellationToken._source
            auto* dst = deref(obj);
            if (!dst) site.error(3, "invalid CancellationToken._source write");
            dst->kind = CancelKind::Token;
            dst->bits = val.kind == CancelKind::Source ? val.bits : 0u;
            return;
        }
        case 0x04000CD5u: { // CancellationTokenRegistration._id
            auto* dst = deref(obj);
            if (!dst) site.error(3, "invalid CTR._id write");
            dst->kind = CancelKind::Registration;
            dst->reg_id = static_cast<int64_t>(val.bits);
            return;
        }
        case 0x04000CD6u: { // CancellationTokenRegistration._node
            auto* dst = deref(obj);
            if (!dst) site.error(3, "invalid CTR._node write");
            dst->kind = CancelKind::Registration;
            dst->extra = val.kind == CancelKind::CallbackNode ? static_cast<uint32_t>(val.bits) : 0u;
            return;
        }
        case 0x04000CDAu: { // CTS._state
            if (obj.kind != CancelKind::Source || obj.bits < 2) site.error(6, "System.NullReferenceException");
            auto& cs = cancel_sources_.at(static_cast<size_t>(obj.bits - 2));
            cs.state = static_cast<int32_t>(static_cast<uint32_t>(val.bits));
            cs.requested = cs.state > 0;
            return;
        }
        case 0x04000CDBu: { // CTS._disposed
            if (obj.kind != CancelKind::Source || obj.bits < 2) site.error(6, "System.NullReferenceException");
            const bool disposed = (static_cast<uint32_t>(val.bits) & 255u) != 0;
            cancel_sources_.at(static_cast<size_t>(obj.bits - 2)).disposed = disposed;
            if (disposed) {
                const auto sid = static_cast<uint32_t>(obj.bits);
                cancellation_timers_.erase(sid);
                detach_ambient_callbacks(sid);
                cancellation_waiters_.erase(sid);
            }
            return;
        }
        case 0x04000CDCu: // CTS._timer
            return;
        case 0x04000CDEu: { // CTS._registrations
            if (obj.kind != CancelKind::Source || obj.bits < 2) site.error(6, "System.NullReferenceException");
            cancel_sources_.at(static_cast<size_t>(obj.bits - 2)).registrations =
                val.kind == CancelKind::Registrations ? static_cast<uint32_t>(val.bits) : 0u;
            return;
        }
        case 0x04000CE3u: // Linked1CTS._reg1
        case 0x04000CE4u: { // Linked2CTS._reg1
            if (obj.kind != CancelKind::Source || obj.bits < 2) site.error(6, "System.NullReferenceException");
            auto& cs = cancel_sources_.at(static_cast<size_t>(obj.bits - 2));
            cs.link_reg1_id = val.reg_id;
            cs.link_reg1_node = val.extra;
            return;
        }
        case 0x04000CE5u: { // Linked2CTS._reg2
            if (obj.kind != CancelKind::Source || obj.bits < 2) site.error(6, "System.NullReferenceException");
            auto& cs = cancel_sources_.at(static_cast<size_t>(obj.bits - 2));
            cs.link_reg2_id = val.reg_id;
            cs.link_reg2_node = val.extra;
            return;
        }
        case 0x04000CE9u: { // Registrations.Source
            if (obj.kind != CancelKind::Registrations || !obj.bits) site.error(6, "System.NullReferenceException");
            cancel_regs_.at(static_cast<size_t>(obj.bits - 1)).source =
                val.kind == CancelKind::Source ? static_cast<uint32_t>(val.bits) : 0u;
            return;
        }
        case 0x04000CEAu: { // Registrations.Callbacks
            if (obj.kind != CancelKind::Registrations || !obj.bits) site.error(6, "System.NullReferenceException");
            cancel_regs_.at(static_cast<size_t>(obj.bits - 1)).callbacks =
                val.kind == CancelKind::CallbackNode ? static_cast<uint32_t>(val.bits) : 0u;
            return;
        }
        case 0x04000CEBu: { // Registrations.FreeNodeList
            if (obj.kind != CancelKind::Registrations || !obj.bits) site.error(6, "System.NullReferenceException");
            cancel_regs_.at(static_cast<size_t>(obj.bits - 1)).free_list =
                val.kind == CancelKind::CallbackNode ? static_cast<uint32_t>(val.bits) : 0u;
            return;
        }
        case 0x04000CECu: { // Registrations.NextAvailableId
            if (obj.kind != CancelKind::Registrations || !obj.bits) site.error(6, "System.NullReferenceException");
            cancel_regs_.at(static_cast<size_t>(obj.bits - 1)).next_id = static_cast<int64_t>(val.bits);
            return;
        }
        case 0x04000CEDu: { // Registrations.ExecutingCallbackId
            if (obj.kind != CancelKind::Registrations || !obj.bits) site.error(6, "System.NullReferenceException");
            cancel_regs_.at(static_cast<size_t>(obj.bits - 1)).executing_id = static_cast<int64_t>(val.bits);
            return;
        }
        case 0x04000CEEu: { // Registrations.ThreadIDExecutingCallbacks
            if (obj.kind != CancelKind::Registrations || !obj.bits) site.error(6, "System.NullReferenceException");
            cancel_regs_.at(static_cast<size_t>(obj.bits - 1)).thread_id =
                static_cast<int32_t>(static_cast<uint32_t>(val.bits));
            return;
        }
        case 0x04000CEFu: { // Registrations._locked
            if (obj.kind != CancelKind::Registrations || !obj.bits) site.error(6, "System.NullReferenceException");
            cancel_regs_.at(static_cast<size_t>(obj.bits - 1)).locked =
                static_cast<int32_t>(static_cast<uint32_t>(val.bits) & 255u);
            return;
        }
        case 0x04000CF5u: { // CallbackNode.Registrations
            if (obj.kind != CancelKind::CallbackNode || !obj.bits) site.error(6, "System.NullReferenceException");
            cancel_nodes_.at(static_cast<size_t>(obj.bits - 1)).registrations =
                val.kind == CancelKind::Registrations ? static_cast<uint32_t>(val.bits) : 0u;
            return;
        }
        case 0x04000CF6u: { // CallbackNode.Prev
            if (obj.kind != CancelKind::CallbackNode || !obj.bits) site.error(6, "System.NullReferenceException");
            cancel_nodes_.at(static_cast<size_t>(obj.bits - 1)).prev =
                val.kind == CancelKind::CallbackNode ? static_cast<uint32_t>(val.bits) : 0u;
            return;
        }
        case 0x04000CF7u: { // CallbackNode.Next
            if (obj.kind != CancelKind::CallbackNode || !obj.bits) site.error(6, "System.NullReferenceException");
            cancel_nodes_.at(static_cast<size_t>(obj.bits - 1)).next =
                val.kind == CancelKind::CallbackNode ? static_cast<uint32_t>(val.bits) : 0u;
            return;
        }
        case 0x04000CF8u: { // CallbackNode.Id
            if (obj.kind != CancelKind::CallbackNode || !obj.bits) site.error(6, "System.NullReferenceException");
            auto& node = cancel_nodes_.at(static_cast<size_t>(obj.bits - 1));
            node.id = static_cast<int64_t>(val.bits);
            // Reused nodes are new registrations, just like a new WaitAsync.
            if (node.id) node.ticket = ++next_ticket_;
            return;
        }
        case 0x04000CF9u: { // CallbackNode.Callback
            if (obj.kind != CancelKind::CallbackNode || !obj.bits) site.error(6, "System.NullReferenceException");
            cancel_nodes_.at(static_cast<size_t>(obj.bits - 1)).callback = val;
            return;
        }
        case 0x04000CFAu: { // CallbackNode.CallbackState
            if (obj.kind != CancelKind::CallbackNode || !obj.bits) site.error(6, "System.NullReferenceException");
            cancel_nodes_.at(static_cast<size_t>(obj.bits - 1)).state = val;
            return;
        }
        case 0x04000CFBu: { // CallbackNode.ExecutionContext
            if (obj.kind != CancelKind::CallbackNode || !obj.bits) site.error(6, "System.NullReferenceException");
            cancel_nodes_.at(static_cast<size_t>(obj.bits - 1)).exec_ctx =
                val.kind == CancelKind::ExecutionContext ? static_cast<uint32_t>(val.bits) : 0u;
            return;
        }
        case 0x04000CFCu: { // CallbackNode.SynchronizationContext
            if (obj.kind != CancelKind::CallbackNode || !obj.bits) site.error(6, "System.NullReferenceException");
            cancel_nodes_.at(static_cast<size_t>(obj.bits - 1)).sync_ctx =
                val.kind == CancelKind::SyncContext ? static_cast<uint32_t>(val.bits) : 0u;
            return;
        }
        case 0x040002AEu: // Exception._xcode
            return;
        case 0x040002AFu: { // Exception._HResult
            if (obj.kind != CancelKind::Exception || !obj.bits) site.error(6, "System.NullReferenceException");
            exception_types_.at(static_cast<size_t>(obj.bits - 1)).hresult = static_cast<uint32_t>(val.bits);
            return;
        }
        case 0x040002A3u: { // Exception._message
            if (obj.kind != CancelKind::Exception || !obj.bits) site.error(6, "System.NullReferenceException");
            auto& err = exception_types_.at(static_cast<size_t>(obj.bits - 1));
            const auto msg = val.kind == CancelKind::String ? val.managed.bits : 0u;
            err.original = msg;
            err.message = msg;
            return;
        }
        case 0x040002A5u: { // Exception._innerException
            if (obj.kind != CancelKind::Exception || !obj.bits) site.error(6, "System.NullReferenceException");
            exception_types_.at(static_cast<size_t>(obj.bits - 1)).inner =
                val.kind == CancelKind::Exception ? static_cast<uint32_t>(val.bits) : 0u;
            return;
        }
        case 0x040003B1u: { // ArgumentException._paramName
            if (obj.kind != CancelKind::Exception || !obj.bits) site.error(6, "System.NullReferenceException");
            auto& err = exception_types_.at(static_cast<size_t>(obj.bits - 1));
            err.parameter = val.kind == CancelKind::String ? val.managed.bits : 0u;
            err.message = exception_text(strings_, err.reason, err.original, err.parameter);
            return;
        }
        case 0x040005BDu: { // ObjectDisposedException._objectName
            if (obj.kind != CancelKind::Exception || !obj.bits) site.error(6, "System.NullReferenceException");
            auto& err = exception_types_.at(static_cast<size_t>(obj.bits - 1));
            err.parameter = val.kind == CancelKind::String ? val.managed.bits : 0u;
            if (err.parameter && !strings_.text(err.parameter).empty()) {
                err.message = exception_text(strings_, err.reason, err.original, err.parameter);
            }
            return;
        }
        case 0x040005C6u: { // OperationCanceledException._cancellationToken
            if (obj.kind != CancelKind::Exception || !obj.bits) site.error(6, "System.NullReferenceException");
            exception_types_.at(static_cast<size_t>(obj.bits - 1)).cancellation =
                val.kind == CancelKind::Token ? static_cast<uint32_t>(val.bits) : 0u;
            return;
        }
        case 0x0400039Fu: { // AggregateException._innerExceptions
            if (obj.kind != CancelKind::Exception || !obj.bits) site.error(6, "System.NullReferenceException");
            // Remember the array handle on the frame's `this` argument cell (or sync directly).
            if (val.kind == CancelKind::ExceptionArray && val.bits) {
                exception_types_.at(static_cast<size_t>(obj.bits - 1)).children =
                    cancel_exc_arrays_.at(static_cast<size_t>(val.bits - 1));
            }
            return;
        }
        case 0x04000C9Cu: { // Thread._executionContext
            if (val.kind == CancelKind::ExecutionContext && val.bits == 0x80000000u) {
                ambient_suppressed_ = true;
            } else if (val.kind == CancelKind::ExecutionContext && val.bits > 1) {
                ambient_context_ = static_cast<uint32_t>(val.bits);
                ambient_suppressed_ = false;
            } else {
                ambient_context_ = 1u;
                ambient_suppressed_ = false;
            }
            return;
        }
        case 0x04000C9Du: { // Thread._synchronizationContext
            ambient_sync_ = (val.kind == CancelKind::SyncContext) ? static_cast<uint32_t>(val.bits) : 0u;
            return;
        }
        case 0x04000D10u: // ExecutionContext.m_isDefault (set during Default ctor)
            return;
        case 0x040015D8u: { // ExceptionDispatchInfo._exception
            if (obj.kind != CancelKind::DispatchInfo || !obj.bits) site.error(6, "System.NullReferenceException");
            cancel_dispatches_.at(static_cast<size_t>(obj.bits - 1)) =
                val.kind == CancelKind::Exception ? static_cast<uint32_t>(val.bits) : 0u;
            return;
        }
        case 0x040015D9u: // ExceptionDispatchInfo._dispatchState
            return;
        default:
            site.error(5, "unsupported cancellation stfld");
        }
    }

    CancelCell run_cancel_body(const LinkedCancellation::Graph& graph, const LinkedCancellation::Body& body,
                               std::vector<CancelCell> args, Location site, uint32_t depth) {
        if (!depth) site.error(7, "cancellation call depth limit");
        CancelFrame frame;
        frame.args = std::move(args);
        frame.locals.resize(body.local_count);
        const auto frame_idx = static_cast<uint32_t>(cancel_frames_.size());
        CancelFrameGuard guard(cancel_frames_, &frame);
        const auto& code = body.code;
        const size_t n = code.size();
        const auto caller_tok = body.token;
        const auto* core_img = &graph.core->image;
#ifdef NOVACLR_BCL_AUDIT
        const auto emit = [&](uint32_t il, uint32_t operand, const Method& callee, const char* ev) {
            const auto* hash = core_img->sha256.data();
            priority_linked(hash, caller_tok, il, operand, hash, callee.token,
                            callee.type.c_str(), callee.name.c_str(), ev);
        };
        const auto emit_throw = [&](uint32_t il) {
            const auto* hash = core_img->sha256.data();
            priority_linked(hash, caller_tok, il, 0u, hash, caller_tok,
                            body.method->type.c_str(), body.method->name.c_str(), "throw");
        };
#else
        const auto emit = [&](uint32_t, uint32_t, const Method&, const char*) {};
        const auto emit_throw = [&](uint32_t) {};
#endif
        const auto run_nested = [&](uint32_t il, uint32_t operand, uint32_t target_tok,
                                    std::vector<CancelCell> call_args) -> CancelCell {
            const auto* callee = graph.find(target_tok);
            if (!callee) site.error(5, "missing cancellation nested body");
            emit(il, operand, *callee->method, "enter");
            try {
                auto r = run_cancel_body(graph, *callee, std::move(call_args), site, depth - 1);
                emit(il, operand, *callee->method, "return");
                return r;
            } catch (...) {
                emit(il, operand, *callee->method, "unwind");
                throw;
            }
        };
        const auto ensure_cctor = [&](uint32_t il, uint32_t field_tok, bool& done, uint32_t cctor_tok) {
            if (done) return;
            done = true;
            try {
                (void)run_nested(il, field_tok, cctor_tok, {});
            } catch (...) {
                done = false;
                throw;
            }
        };
        const auto pop = [&]() -> CancelCell {
            if (frame.stack.empty()) site.error(3, "cancellation stack underflow");
            auto v = frame.stack.back();
            frame.stack.pop_back();
            return v;
        };
        const auto read_u32 = [&](size_t pos) -> uint32_t {
            return static_cast<uint32_t>(code[pos]) | (static_cast<uint32_t>(code[pos + 1]) << 8) |
                   (static_cast<uint32_t>(code[pos + 2]) << 16) | (static_cast<uint32_t>(code[pos + 3]) << 24);
        };

        // Track exception array stored onto AggregateException._innerExceptions in 06000BF7
        uint32_t agg_array_id = 0;

        // Structured EH state for try/catch/filter/finally inside CoreLib bodies
        struct FinallyTask {
            size_t handler_index = 0;
            bool for_fault = false;
            uint32_t leave_target = 0;
            uint32_t leave_origin = 0;
        };
        std::vector<FinallyTask> active_finally;
        std::optional<Raised> active_fault;
        uint32_t fault_pc = 0;
        size_t fault_search_idx = 0;
        bool in_filter = false;
        size_t filter_handler_idx = 0;

        const auto enter_leave = [&](uint32_t origin, uint32_t target) -> uint32_t {
            frame.stack.clear();
            for (size_t hi = 0; hi < body.handlers.size(); ++hi) {
                const auto& h = body.handlers[hi];
                if (h.flags == 2 && origin >= h.try_start && origin < h.try_end &&
                    (target < h.try_start || target >= h.try_end)) {
                    active_finally.push_back({hi, false, target, origin});
                    return h.handler_start;
                }
            }
            return target;
        };

        const auto dispatch_fault = [&](const Raised& fault, uint32_t at_pc, size_t start_idx) -> std::optional<uint32_t> {
            frame.stack.clear();
            for (size_t hi = start_idx; hi < body.handlers.size(); ++hi) {
                const auto& h = body.handlers[hi];
                if (at_pc < h.try_start || at_pc >= h.try_end) continue;
                if (h.flags == 2) {
                    active_fault = fault;
                    fault_pc = at_pc;
                    fault_search_idx = hi + 1;
                    active_finally.push_back({hi, true, 0, at_pc});
                    return h.handler_start;
                }
                if (h.flags == 0 && h.filter_or_type == 0x02000093u) {
                    active_fault.reset();
                    frame.stack.push_back({CancelKind::Exception, fault.id, {fault.id, Kind::Exception}});
                    return h.handler_start;
                }
                if (h.flags == 1) {
                    active_fault = fault;
                    fault_pc = at_pc;
                    fault_search_idx = hi + 1;
                    in_filter = true;
                    filter_handler_idx = hi;
                    frame.stack.push_back({CancelKind::Exception, fault.id, {fault.id, Kind::Exception}});
                    return h.filter_or_type;
                }
            }
            return std::nullopt;
        };

        size_t pc = 0;
        while (pc < n) {
            if (!remaining_) site.error(7, "instruction limit");
            --remaining_;
            const uint32_t il = static_cast<uint32_t>(pc);
            try {
                uint16_t op = code[pc++];
                if (op == 0xFEu) op = static_cast<uint16_t>(0xFE00u | code[pc++]);
                if (op == 0xFE13u) continue; // volatile. prefix

                switch (op) {
                case 0x00: break; // nop
                case 0x02: case 0x03: case 0x04: case 0x05:
                    frame.stack.push_back(frame.args.at(op - 0x02u));
                    break;
                case 0x0E: {
                    const auto idx = code[pc++];
                    frame.stack.push_back(frame.args.at(idx));
                    break;
                }
                case 0x0F: {
                    const auto idx = code[pc++];
                    frame.stack.push_back({CancelKind::ArgAddr, idx, {}, frame_idx});
                    break;
                }
                case 0x10: {
                    const auto idx = code[pc++];
                    frame.args.at(idx) = pop();
                    break;
                }
                case 0x06: case 0x07: case 0x08: case 0x09:
                    frame.stack.push_back(frame.locals.at(op - 0x06u));
                    break;
                case 0x0A: case 0x0B: case 0x0C: case 0x0D:
                    frame.locals.at(op - 0x0Au) = pop();
                    break;
                case 0x11: {
                    const auto idx = code[pc++];
                    frame.stack.push_back(frame.locals.at(idx));
                    break;
                }
                case 0x12: {
                    const auto idx = code[pc++];
                    frame.stack.push_back({CancelKind::LocalAddr, idx, {}, frame_idx});
                    break;
                }
                case 0x13: {
                    const auto idx = code[pc++];
                    frame.locals.at(idx) = pop();
                    break;
                }
                case 0x14: frame.stack.push_back({}); break;
                case 0x15: frame.stack.push_back({CancelKind::Int32, 0xffffffffu}); break;
                case 0x16: frame.stack.push_back({CancelKind::Int32, 0}); break;
                case 0x17: frame.stack.push_back({CancelKind::Int32, 1}); break;
                case 0x18: frame.stack.push_back({CancelKind::Int32, 2}); break;
                case 0x1F: {
                    const int8_t v = static_cast<int8_t>(code[pc++]);
                    frame.stack.push_back({CancelKind::Int32, static_cast<uint32_t>(static_cast<int32_t>(v))});
                    break;
                }
                case 0x20: {
                    const uint32_t v = read_u32(pc);
                    pc += 4;
                    frame.stack.push_back({CancelKind::Int32, v});
                    break;
                }
                case 0x25: {
                    if (frame.stack.empty()) site.error(3, "cancellation dup underflow");
                    frame.stack.push_back(frame.stack.back());
                    break;
                }
                case 0x26: (void)pop(); break;
                case 0x2A: {
                    if (caller_tok == 0x06000BF7u && !frame.args.empty() &&
                        frame.args[0].kind == CancelKind::Exception && frame.args[0].bits) {
                        cancel_finalize_aggregate(static_cast<uint32_t>(frame.args[0].bits), site);
                    }
                    if (!frame.stack.empty()) return pop();
                    return {};
                }
                case 0x2B: {
                    const int8_t rel = static_cast<int8_t>(code[pc++]);
                    pc = static_cast<size_t>(static_cast<int64_t>(pc) + rel);
                    break;
                }
                case 0x38: {
                    const int32_t rel = static_cast<int32_t>(read_u32(pc));
                    pc += 4;
                    pc = static_cast<size_t>(static_cast<int64_t>(pc) + rel);
                    break;
                }
                case 0x2C: case 0x2D: {
                    const int8_t rel = static_cast<int8_t>(code[pc++]);
                    const bool truthy = cancel_cell_truthy(pop());
                    if (truthy == (op == 0x2Du)) pc = static_cast<size_t>(static_cast<int64_t>(pc) + rel);
                    break;
                }
                case 0x39: case 0x3A: {
                    const int32_t rel = static_cast<int32_t>(read_u32(pc));
                    pc += 4;
                    const bool truthy = cancel_cell_truthy(pop());
                    if (truthy == (op == 0x3Au)) pc = static_cast<size_t>(static_cast<int64_t>(pc) + rel);
                    break;
                }
                case 0x2E: case 0x33: {
                    const int8_t rel = static_cast<int8_t>(code[pc++]);
                    const auto b = pop();
                    const auto a = pop();
                    const bool eq = cancel_cell_equal(a, b);
                    if (eq == (op == 0x2Eu)) pc = static_cast<size_t>(static_cast<int64_t>(pc) + rel);
                    break;
                }
                case 0x32: { // blt.s
                    const int8_t rel = static_cast<int8_t>(code[pc++]);
                    const auto b = static_cast<int32_t>(static_cast<uint32_t>(pop().bits));
                    const auto a = static_cast<int32_t>(static_cast<uint32_t>(pop().bits));
                    if (a < b) pc = static_cast<size_t>(static_cast<int64_t>(pc) + rel);
                    break;
                }
                case 0x45: { // switch
                    const uint32_t count = read_u32(pc);
                    pc += 4;
                    const size_t table = pc;
                    pc += count * 4u;
                    const uint32_t idx = static_cast<uint32_t>(pop().bits);
                    if (idx < count) {
                        const int32_t rel = static_cast<int32_t>(read_u32(table + idx * 4u));
                        pc = static_cast<size_t>(static_cast<int64_t>(pc) + rel);
                    }
                    break;
                }
                case 0x4C: { // ldind.i8
                    const auto addr = pop();
                    if (addr.kind == CancelKind::FieldAddr && addr.extra == 0x04000CD5u) {
                        const bool is_local = (addr.bits >> 63) != 0;
                        const auto fidx = static_cast<uint32_t>((addr.bits >> 32) & 0x7fffffffu);
                        const auto slot_idx = static_cast<size_t>(addr.bits & 0xffffffffu);
                        const auto& reg = is_local ? cancel_frames_.at(fidx)->locals.at(slot_idx)
                                                   : cancel_frames_.at(fidx)->args.at(slot_idx);
                        frame.stack.push_back({CancelKind::Int64, static_cast<uint64_t>(reg.reg_id)});
                    } else {
                        site.error(5, "unsupported cancellation ldind.i8");
                    }
                    break;
                }
                case 0x58: { // add
                    const auto b = pop();
                    const auto a = pop();
                    if (a.kind == CancelKind::Int64 || b.kind == CancelKind::Int64)
                        frame.stack.push_back({CancelKind::Int64, a.bits + b.bits});
                    else
                        frame.stack.push_back({CancelKind::Int32, static_cast<uint32_t>(a.bits) + static_cast<uint32_t>(b.bits)});
                    break;
                }
                case 0x5F: { // and
                    const auto b = pop();
                    const auto a = pop();
                    frame.stack.push_back({CancelKind::Int32, static_cast<uint32_t>(a.bits) & static_cast<uint32_t>(b.bits)});
                    break;
                }
                case 0x61: { // xor
                    const auto b = pop();
                    const auto a = pop();
                    frame.stack.push_back({CancelKind::Int32, static_cast<uint32_t>(a.bits) ^ static_cast<uint32_t>(b.bits)});
                    break;
                }
                case 0x63: { // shr (arithmetic)
                    const auto sh = static_cast<uint32_t>(pop().bits);
                    const auto a = pop();
                    if (a.kind == CancelKind::Int64)
                        frame.stack.push_back({CancelKind::Int64, static_cast<uint64_t>(static_cast<int64_t>(a.bits) >> (sh & 63u))});
                    else
                        frame.stack.push_back({CancelKind::Int32, static_cast<uint32_t>(static_cast<int32_t>(static_cast<uint32_t>(a.bits)) >> (sh & 31u))});
                    break;
                }
                case 0x69: { // conv.i4
                    const auto a = pop();
                    frame.stack.push_back({CancelKind::Int32, static_cast<uint32_t>(a.bits)});
                    break;
                }
                case 0x6A: { // conv.i8
                    const auto a = pop();
                    const int64_t v = a.kind == CancelKind::Int64
                        ? static_cast<int64_t>(a.bits)
                        : static_cast<int64_t>(static_cast<int32_t>(static_cast<uint32_t>(a.bits)));
                    frame.stack.push_back({CancelKind::Int64, static_cast<uint64_t>(v)});
                    break;
                }
                case 0xFE01u: { // ceq
                    const auto b = pop();
                    const auto a = pop();
                    frame.stack.push_back({CancelKind::Int32, cancel_cell_equal(a, b) ? 1u : 0u});
                    break;
                }
                case 0xFE03u: { // cgt.un
                    const auto b = pop();
                    const auto a = pop();
                    bool gt = false;
                    if (a.kind == CancelKind::Int32 && b.kind == CancelKind::Int32)
                        gt = static_cast<uint32_t>(a.bits) > static_cast<uint32_t>(b.bits);
                    else if (a.kind == CancelKind::Int64 && b.kind == CancelKind::Int64)
                        gt = a.bits > b.bits;
                    else
                        gt = cancel_cell_truthy(a) && !cancel_cell_truthy(b);
                    frame.stack.push_back({CancelKind::Int32, gt ? 1u : 0u});
                    break;
                }
                case 0xFE06u: { // ldftn
                    const uint32_t tok = read_u32(pc);
                    pc += 4;
                    frame.stack.push_back({CancelKind::CoreDelegate, tok});
                    break;
                }
                case 0xFE15u: { // initobj
                    const uint32_t type_tok = read_u32(pc);
                    pc += 4;
                    const auto addr = pop();
                    CancelCell* dst = nullptr;
                    if (addr.kind == CancelKind::ArgAddr) dst = &cancel_frames_.at(addr.extra)->args.at(static_cast<size_t>(addr.bits));
                    else if (addr.kind == CancelKind::LocalAddr) dst = &cancel_frames_.at(addr.extra)->locals.at(static_cast<size_t>(addr.bits));
                    else site.error(3, "invalid cancellation initobj target");
                    if (type_tok == 0x020003ACu) *dst = {CancelKind::Token, 0};
                    else if (type_tok == 0x020003AEu) *dst = {CancelKind::Registration, 0, {}, 0, 0};
                    else if (type_tok == 0x020004BBu) *dst = {CancelKind::ValueTask, 0};
                    else site.error(5, "unsupported cancellation initobj type");
                    break;
                }
                case 0x71: { // ldobj
                    const uint32_t type_tok = read_u32(pc);
                    pc += 4;
                    const auto addr = pop();
                    if (type_tok != 0x020003ACu) site.error(5, "unsupported cancellation ldobj");
                    if (addr.kind == CancelKind::ArgAddr)
                        frame.stack.push_back(cancel_frames_.at(addr.extra)->args.at(static_cast<size_t>(addr.bits)));
                    else if (addr.kind == CancelKind::LocalAddr)
                        frame.stack.push_back(cancel_frames_.at(addr.extra)->locals.at(static_cast<size_t>(addr.bits)));
                    else
                        frame.stack.push_back(addr);
                    break;
                }
                case 0x72: { // ldstr
                    const uint32_t tok = read_u32(pc);
                    pc += 4;
                    const auto found = graph.literals.find(tok);
                    if (found == graph.literals.end())
                        site.error(3, "invalid cancellation string literal");
                    const auto sid = strings_.create(found->second);
                    frame.stack.push_back({CancelKind::String, sid, {sid, Kind::String}});
                    break;
                }
                case 0x74: { // castclass
                    const uint32_t type_tok = read_u32(pc);
                    pc += 4;
                    const auto v = pop();
                    if (type_tok == 0x020000D8u) { // System.Action
                        if (v.kind != CancelKind::Null && v.kind != CancelKind::Delegate)
                            site.error(6, "System.InvalidCastException");
                    } else if (type_tok == 0x020003AFu) { // CTS
                        if (v.kind != CancelKind::Null && v.kind != CancelKind::Source)
                            site.error(6, "System.InvalidCastException");
                    } else if (type_tok == 0x020003B7u) { // CallbackNode
                        if (v.kind != CancelKind::Null && v.kind != CancelKind::CallbackNode)
                            site.error(6, "System.InvalidCastException");
                    } else {
                        site.error(5, "unsupported cancellation castclass");
                    }
                    frame.stack.push_back(v);
                    break;
                }
                case 0x75: { // isinst
                    const uint32_t type_tok = read_u32(pc);
                    pc += 4;
                    const auto v = pop();
                    bool match = false;
                    if (type_tok == 0x1B000524u) { // Action<object>
                        match = (v.kind == CancelKind::Delegate && v.managed.bits != 0) ||
                                (v.kind == CancelKind::CoreDelegate &&
                                 (v.bits == 0x06003F82u || v.bits == 0x06003FB6u));
                    } else if (type_tok == 0x02000093u) { // System.Exception
                        match = v.kind == CancelKind::Exception && v.bits != 0;
                    } else if (type_tok == 0x0200041Fu) { // TimerQueueTimer
                        match = false;
                    }
                    frame.stack.push_back(match ? v : CancelCell{});
                    break;
                }
                case 0x7B: { // ldfld
                    const uint32_t field = read_u32(pc);
                    pc += 4;
                    const auto obj = pop();
                    if (field == 0x0400039Fu && caller_tok == 0x06000BF7u) {
                        frame.stack.push_back({CancelKind::ExceptionArray, agg_array_id});
                    } else {
                        frame.stack.push_back(cancel_read_field(obj, field, site));
                    }
                    break;
                }
                case 0x7C: { // ldflda
                    const uint32_t field = read_u32(pc);
                    pc += 4;
                    const auto obj = pop();
                    if (field == 0x04000CD5u) {
                        if (obj.kind != CancelKind::ArgAddr && obj.kind != CancelKind::LocalAddr)
                            site.error(3, "invalid CTR._id address");
                        const uint64_t tag = obj.kind == CancelKind::LocalAddr ? (1ull << 63) : 0ull;
                        frame.stack.push_back({CancelKind::FieldAddr,
                            tag | (static_cast<uint64_t>(obj.extra) << 32) | (obj.bits & 0xffffffffu), {}, field});
                    } else {
                        frame.stack.push_back({CancelKind::FieldAddr, obj.bits, obj.managed, field});
                    }
                    break;
                }
                case 0x7D: { // stfld
                    const uint32_t field = read_u32(pc);
                    pc += 4;
                    const auto val = pop();
                    const auto obj = pop();
                    if (field == 0x0400039Fu && caller_tok == 0x06000BF7u) {
                        agg_array_id = static_cast<uint32_t>(val.bits);
                    }
                    cancel_write_field(obj, field, val, site);
                    break;
                }
                case 0x7E: { // ldsfld
                    const uint32_t field = read_u32(pc);
                    pc += 4;
                    switch (field) {
                    case 0x04000CD7u: // CTS.s_canceledSource
                        ensure_cctor(il, field, cancel_statics_.cts_cctor, 0x06003FACu);
                        frame.stack.push_back({CancelKind::Source, cancel_statics_.canceled_source});
                        break;
                    case 0x04000CD8u: // CTS.s_neverCanceledSource
                        ensure_cctor(il, field, cancel_statics_.cts_cctor, 0x06003FACu);
                        frame.stack.push_back({CancelKind::Source, cancel_statics_.never_canceled_source});
                        break;
                    case 0x04000CD3u: // CancellationToken+<>c.<>9
                        ensure_cctor(il, field, cancel_statics_.ct_c_cctor, 0x06003F80u);
                        frame.stack.push_back({CancelKind::Object, cancel_statics_.ct_c_has_9 ? 1u : 0u});
                        break;
                    case 0x04000CD4u: // CancellationToken+<>c.<>9__12_0
                        ensure_cctor(il, field, cancel_statics_.ct_c_cctor, 0x06003F80u);
                        frame.stack.push_back(cancel_statics_.ct_c_reg_cb);
                        break;
                    case 0x04000CE6u: // LinkedNCancellationTokenSource.s_linkedTokenCancelDelegate
                        ensure_cctor(il, field, cancel_statics_.linked_n_cctor, 0x06003FB3u);
                        frame.stack.push_back(cancel_statics_.linked_cancel_del);
                        break;
                    case 0x04000CE8u: // LinkedNCancellationTokenSource+<>c.<>9
                        ensure_cctor(il, field, cancel_statics_.linked_c_cctor, 0x06003FB4u);
                        frame.stack.push_back({CancelKind::Object, cancel_statics_.linked_c_has_9 ? 1u : 0u});
                        break;
                    case 0x04000CFDu: // CallbackNode+<>c.<>9
                        ensure_cctor(il, field, cancel_statics_.node_c_cctor, 0x06003FC4u);
                        frame.stack.push_back({CancelKind::Object, cancel_statics_.node_c_has_9 ? 1u : 0u});
                        break;
                    case 0x04000CFEu: // CallbackNode+<>c.<>9__9_0
                        ensure_cctor(il, field, cancel_statics_.node_c_cctor, 0x06003FC4u);
                        frame.stack.push_back(cancel_statics_.node_c_exec_cb);
                        break;
                    case 0x04000CFFu: // CTS+<>c.<>9
                        ensure_cctor(il, field, cancel_statics_.cts_c_cctor, 0x06003FC7u);
                        frame.stack.push_back({CancelKind::Object, cancel_statics_.cts_c_has_9 ? 1u : 0u});
                        break;
                    case 0x04000D01u: // CTS+<>c.<>9__36_0
                        ensure_cctor(il, field, cancel_statics_.cts_c_cctor, 0x06003FC7u);
                        frame.stack.push_back(cancel_statics_.cts_c_sync_cb);
                        break;
                    case 0x04000D0Bu: // ExecutionContext.Default
                        ensure_cctor(il, field, cancel_statics_.ec_cctor, 0x06004004u);
                        frame.stack.push_back({CancelKind::ExecutionContext, cancel_statics_.ec_default});
                        break;
                    default:
                        site.error(5, "unsupported cancellation ldsfld");
                    }
                    break;
                }
                case 0x80: { // stsfld
                    const uint32_t field = read_u32(pc);
                    pc += 4;
                    const auto val = pop();
                    switch (field) {
                    case 0x04000CD7u: cancel_statics_.canceled_source = static_cast<uint32_t>(val.bits); break;
                    case 0x04000CD8u: cancel_statics_.never_canceled_source = static_cast<uint32_t>(val.bits); break;
                    case 0x04000CD9u: break; // s_timerCallback
                    case 0x04000CD3u: cancel_statics_.ct_c_has_9 = true; break;
                    case 0x04000CD4u: cancel_statics_.ct_c_reg_cb = val; break;
                    case 0x04000CE6u: cancel_statics_.linked_cancel_del = val; break;
                    case 0x04000CE8u: cancel_statics_.linked_c_has_9 = true; break;
                    case 0x04000CFDu: cancel_statics_.node_c_has_9 = true; break;
                    case 0x04000CFEu: cancel_statics_.node_c_exec_cb = val; break;
                    case 0x04000CFFu: cancel_statics_.cts_c_has_9 = true; break;
                    case 0x04000D01u: cancel_statics_.cts_c_sync_cb = val; break;
                    case 0x04000D0Bu: cancel_statics_.ec_default = 1u; break;
                    default: site.error(5, "unsupported cancellation stsfld");
                    }
                    break;
                }
                case 0x8D: { // newarr
                    const uint32_t type_tok = read_u32(pc);
                    pc += 4;
                    const auto len = static_cast<int32_t>(static_cast<uint32_t>(pop().bits));
                    if (type_tok != 0x02000093u || len < 0 || len > 65536)
                        site.error(5, "unsupported cancellation newarr");
                    cancel_exc_arrays_.emplace_back(static_cast<size_t>(len), 0u);
                    frame.stack.push_back({CancelKind::ExceptionArray, cancel_exc_arrays_.size()});
                    break;
                }
                case 0x8E: { // ldlen
                    const auto arr = pop();
                    if (arr.kind != CancelKind::ExceptionArray || !arr.bits)
                        site.error(6, "System.NullReferenceException");
                    frame.stack.push_back({CancelKind::Int32,
                        static_cast<uint32_t>(cancel_exc_arrays_.at(static_cast<size_t>(arr.bits - 1)).size())});
                    break;
                }
                case 0x9A: { // ldelem.ref
                    const auto idx = static_cast<uint32_t>(pop().bits);
                    const auto arr = pop();
                    if (arr.kind != CancelKind::ExceptionArray || !arr.bits)
                        site.error(6, "System.NullReferenceException");
                    const auto id = cancel_exc_arrays_.at(static_cast<size_t>(arr.bits - 1)).at(idx);
                    frame.stack.push_back(id ? CancelCell{CancelKind::Exception, id, {id, Kind::Exception}} : CancelCell{});
                    break;
                }
                case 0xA2: { // stelem.ref
                    const auto val = pop();
                    const auto idx = static_cast<uint32_t>(pop().bits);
                    const auto arr = pop();
                    if (arr.kind != CancelKind::ExceptionArray || !arr.bits)
                        site.error(6, "System.NullReferenceException");
                    const auto id = val.kind == CancelKind::Exception ? static_cast<uint32_t>(val.bits) : 0u;
                    cancel_exc_arrays_.at(static_cast<size_t>(arr.bits - 1)).at(idx) = id;
                    if (caller_tok == 0x06000BF7u && arr.bits == agg_array_id &&
                        !frame.args.empty() && frame.args[0].kind == CancelKind::Exception && frame.args[0].bits) {
                        auto& ch = exception_types_.at(static_cast<size_t>(frame.args[0].bits - 1)).children;
                        if (idx < ch.size()) ch[idx] = id;
                    }
                    break;
                }
                case 0x7A: { // throw
                    const auto exc = pop();
                    if (exc.kind != CancelKind::Exception || !exc.bits)
                        site.error(6, "System.NullReferenceException");
                    emit_throw(il);
                    const auto id = static_cast<uint32_t>(exc.bits);
                    const auto* reason = exception_types_.at(id - 1).reason;
                    throw Raised{{6, caller_tok, il, reason, core_img}, id};
                }
                case 0xDE: { // leave.s
                    const int8_t rel = static_cast<int8_t>(code[pc++]);
                    const auto target = static_cast<uint32_t>(static_cast<int64_t>(pc) + rel);
                    pc = enter_leave(il, target);
                    break;
                }
                case 0xDD: { // leave
                    const int32_t rel = static_cast<int32_t>(read_u32(pc));
                    pc += 4;
                    const auto target = static_cast<uint32_t>(static_cast<int64_t>(pc) + rel);
                    pc = enter_leave(il, target);
                    break;
                }
                case 0xDC: { // endfinally
                    if (active_finally.empty()) site.error(3, "unexpected cancellation endfinally");
                    const auto task = active_finally.back();
                    active_finally.pop_back();
                    if (task.for_fault) {
                        const auto saved = *active_fault;
                        if (const auto next_pc = dispatch_fault(saved, fault_pc, fault_search_idx)) {
                            pc = *next_pc;
                        } else {
                            active_fault.reset();
                            throw saved;
                        }
                    } else {
                        // Look for any outer finally blocks still exited by leave_target
                        bool found_outer = false;
                        for (size_t hi = task.handler_index + 1; hi < body.handlers.size(); ++hi) {
                            const auto& h = body.handlers[hi];
                            if (h.flags == 2 && task.leave_origin >= h.try_start && task.leave_origin < h.try_end &&
                                (task.leave_target < h.try_start || task.leave_target >= h.try_end)) {
                                active_finally.push_back({hi, false, task.leave_target, task.leave_origin});
                                pc = h.handler_start;
                                found_outer = true;
                                break;
                            }
                        }
                        if (!found_outer) pc = task.leave_target;
                    }
                    break;
                }
                case 0xFE11u: { // endfilter
                    if (!in_filter || !active_fault) site.error(3, "unexpected cancellation endfilter");
                    const bool take_catch = cancel_cell_truthy(pop());
                    in_filter = false;
                    const auto saved = *active_fault;
                    if (take_catch) {
                        active_fault.reset();
                        frame.stack.clear();
                        frame.stack.push_back({CancelKind::Exception, saved.id, {saved.id, Kind::Exception}});
                        pc = body.handlers[filter_handler_idx].handler_start;
                    } else {
                        if (const auto next_pc = dispatch_fault(saved, fault_pc, fault_search_idx)) {
                            pc = *next_pc;
                        } else {
                            active_fault.reset();
                            throw saved;
                        }
                    }
                    break;
                }
                case 0x73: { // newobj
                    const uint32_t tok = read_u32(pc);
                    pc += 4;
                    if (tok == 0x06003F6Fu) { // CancellationToken..ctor(CTS)
                        const auto src = pop();
                        CancelCell tok_val{CancelKind::Token, 0};
                        const auto saved = frame.locals.size();
                        frame.locals.push_back(tok_val);
                        (void)run_nested(il, tok, tok, {{CancelKind::LocalAddr, saved, {}, frame_idx}, src});
                        tok_val = frame.locals.back();
                        frame.locals.pop_back();
                        frame.stack.push_back(tok_val);
                    } else if (tok == 0x06003F83u) { // CancellationTokenRegistration..ctor(long, CallbackNode)
                        const auto node = pop();
                        const auto id = pop();
                        CancelCell reg_val{CancelKind::Registration, 0, {}, 0, 0};
                        const auto saved = frame.locals.size();
                        frame.locals.push_back(reg_val);
                        (void)run_nested(il, tok, tok, {{CancelKind::LocalAddr, saved, {}, frame_idx}, id, node});
                        reg_val = frame.locals.back();
                        frame.locals.pop_back();
                        frame.stack.push_back(reg_val);
                    } else if (tok == 0x06003F94u) { // CTS..ctor()
                        const auto id = alloc_cancel_source(0u, site);
                        CancelCell self{CancelKind::Source, id};
                        (void)run_nested(il, tok, tok, {self});
                        frame.stack.push_back(self);
                    } else if (tok == 0x06003FADu) { // Linked1CTS..ctor(CT)
                        const auto t1 = pop();
                        const auto id = alloc_cancel_source(1u, site);
                        CancelCell self{CancelKind::Source, id};
                        (void)run_nested(il, tok, tok, {self, t1});
                        frame.stack.push_back(self);
                    } else if (tok == 0x06003FAFu) { // Linked2CTS..ctor(CT, CT)
                        const auto t2 = pop();
                        const auto t1 = pop();
                        const auto id = alloc_cancel_source(2u, site);
                        CancelCell self{CancelKind::Source, id};
                        (void)run_nested(il, tok, tok, {self, t1, t2});
                        frame.stack.push_back(self);
                    } else if (tok == 0x06003FB7u) { // Registrations..ctor(CTS)
                        const auto src = pop();
                        if (cancel_regs_.size() >= 65536) site.error(7, "cancellation registrations limit");
                        cancel_regs_.emplace_back();
                        CancelCell self{CancelKind::Registrations, cancel_regs_.size()};
                        (void)run_nested(il, tok, tok, {self, src});
                        frame.stack.push_back(self);
                    } else if (tok == 0x06003FC2u) { // CallbackNode..ctor(Registrations)
                        const auto regs = pop();
                        if (cancel_nodes_.size() >= 65536) site.error(7, "cancellation node limit");
                        cancel_nodes_.emplace_back();
                        const auto nid = static_cast<uint32_t>(cancel_nodes_.size());
                        cancel_nodes_.back().hash = cancel_object_hash(0x3FC20003u, nid);
                        CancelCell self{CancelKind::CallbackNode, nid};
                        (void)run_nested(il, tok, tok, {self, regs});
                        frame.stack.push_back(self);
                    } else if (tok == 0x06003F81u || tok == 0x06003FB5u || tok == 0x06003FC5u || tok == 0x06003FC8u) {
                        CancelCell self{CancelKind::Object, 1};
                        (void)run_nested(il, tok, tok, {self});
                        frame.stack.push_back(self);
                    } else if (tok == 0x06003FEBu) { // ExecutionContext..ctor() (Default)
                        CancelCell self{CancelKind::ExecutionContext, 1};
                        (void)run_nested(il, tok, tok, {self});
                        frame.stack.push_back(self);
                    } else if (tok == 0x0600807Eu) { // ExceptionDispatchInfo..ctor(Exception)
                        const auto ex = pop();
                        if (cancel_dispatches_.size() >= 65536) site.error(7, "dispatch info limit");
                        cancel_dispatches_.push_back(0u);
                        CancelCell self{CancelKind::DispatchInfo, cancel_dispatches_.size()};
                        (void)run_nested(il, tok, tok, {self, ex});
                        frame.stack.push_back(self);
                    } else if (tok == 0x06001C27u) { // OperationCanceledException..ctor(string, CT)
                        const auto ct = pop();
                        const auto msg = pop();
                        const auto eid = exception_id("System.OperationCanceledException", site);
                        CancelCell self{CancelKind::Exception, eid, {eid, Kind::Exception}};
                        (void)run_nested(il, tok, tok, {self, msg, ct});
                        frame.stack.push_back(self);
                    } else if (tok == 0x06001BF1u) { // ObjectDisposedException..ctor(string, string)
                        const auto msg = pop();
                        const auto obj_name = pop();
                        const auto eid = exception_id("System.ObjectDisposedException", site);
                        CancelCell self{CancelKind::Exception, eid, {eid, Kind::Exception}};
                        (void)run_nested(il, tok, tok, {self, obj_name, msg});
                        frame.stack.push_back(self);
                    } else if (tok == 0x06000C95u) { // ArgumentNullException..ctor(string)
                        const auto param = pop();
                        const auto eid = exception_id("System.ArgumentNullException", site);
                        CancelCell self{CancelKind::Exception, eid, {eid, Kind::Exception}};
                        (void)run_nested(il, tok, tok, {self, param});
                        frame.stack.push_back(self);
                    } else if (tok == 0x06000C87u) { // ArgumentException..ctor(string)
                        const auto msg = pop();
                        const auto eid = exception_id("System.ArgumentException", site);
                        CancelCell self{CancelKind::Exception, eid, {eid, Kind::Exception}};
                        (void)run_nested(il, tok, tok, {self, msg});
                        frame.stack.push_back(self);
                    } else if (tok == 0x06000BF3u) { // AggregateException..ctor(IEnumerable<Exception>)
                        const auto list = pop();
                        const auto eid = exception_id("System.AggregateException", site);
                        CancelCell self{CancelKind::Exception, eid, {eid, Kind::Exception}};
                        (void)run_nested(il, tok, tok, {self, list});
                        frame.stack.push_back(self);
                    } else if (tok == 0x0A00022Cu) { // List<Exception>..ctor()
                        emit(il, tok, *graph.service(0x0600A440u), "service");
                        cancel_exc_lists_.emplace_back();
                        frame.stack.push_back({CancelKind::ExceptionList, cancel_exc_lists_.size()});
                    } else if (tok == 0x0A000225u) { // List<Exception>..ctor(IEnumerable<Exception>)
                        const auto src = pop();
                        emit(il, tok, *graph.service(0x0600A442u), "service");
                        std::vector<uint32_t> copy;
                        if (src.kind == CancelKind::ExceptionList && src.bits)
                            copy = cancel_exc_lists_.at(static_cast<size_t>(src.bits - 1));
                        cancel_exc_lists_.push_back(std::move(copy));
                        frame.stack.push_back({CancelKind::ExceptionList, cancel_exc_lists_.size()});
                    } else if (tok == 0x0A001281u || tok == 0x0600426Eu || tok == 0x06003FE7u || tok == 0x06004155u) {
                        const auto fn = pop();
                        (void)pop(); // target
                        const uint32_t svc = tok == 0x0A001281u ? 0x06000B94u : tok;
                        emit(il, tok, *graph.service(svc), "service");
                        frame.stack.push_back({CancelKind::CoreDelegate, fn.bits});
                    } else {
                        site.error(5, "unsupported cancellation newobj");
                    }
                    break;
                }
                case 0x28: case 0x6F: { // call / callvirt
                    const uint32_t tok = read_u32(pc);
                    pc += 4;
                    // Handle MethodSpecs (Interlocked / Volatile)
                    if (tok == 0x2B000A81u) { // Volatile.Read<Registrations>(ref _registrations)
                        const auto addr = pop();
                        emit(il, tok, *graph.service(0x060042DBu), "service");
                        frame.stack.push_back(cancel_read_field({CancelKind::Source, addr.bits}, addr.extra, site));
                        break;
                    }
                    if (tok == 0x2B000A85u) { // Interlocked.CompareExchange<States>(ref _state, 1, 0)
                        const auto comparand = static_cast<int32_t>(static_cast<uint32_t>(pop().bits));
                        const auto value = static_cast<int32_t>(static_cast<uint32_t>(pop().bits));
                        const auto addr = pop();
                        emit(il, tok, *graph.service(0x06003E21u), "service");
                        auto& cs = cancel_sources_.at(static_cast<size_t>(addr.bits - 2));
                        const int32_t cur = cs.state ? cs.state : (cs.requested ? 2 : 0);
                        if (cur == comparand) {
                            cs.state = value;
                            cs.requested = value > 0;
                        }
                        frame.stack.push_back({CancelKind::Int32, static_cast<uint32_t>(cur)});
                        break;
                    }
                    if (tok == 0x2B000A87u) { // Interlocked.Exchange<States>(ref _state, 2)
                        const auto value = static_cast<int32_t>(static_cast<uint32_t>(pop().bits));
                        const auto addr = pop();
                        emit(il, tok, *graph.service(0x06003E16u), "service");
                        auto& cs = cancel_sources_.at(static_cast<size_t>(addr.bits - 2));
                        const int32_t cur = cs.state;
                        cs.state = value;
                        cs.requested = value > 0;
                        frame.stack.push_back({CancelKind::Int32, static_cast<uint32_t>(cur)});
                        break;
                    }
                    if (tok == 0x2B000A86u) { // Interlocked.Exchange<Registrations>(ref _registrations, null)
                        const auto val = pop();
                        const auto addr = pop();
                        emit(il, tok, *graph.service(0x06003E16u), "service");
                        auto& cs = cancel_sources_.at(static_cast<size_t>(addr.bits - 2));
                        const auto prev = cs.registrations;
                        cs.registrations = val.kind == CancelKind::Registrations ? static_cast<uint32_t>(val.bits) : 0u;
                        if (!prev && caller_tok == 0x06003FA6u)
                            cancel_notify_task_waiters(static_cast<uint32_t>(addr.bits), site, 0);
                        frame.stack.push_back(prev ? CancelCell{CancelKind::Registrations, prev} : CancelCell{});
                        break;
                    }
                    if (tok == 0x2B000A84u) { // Interlocked.CompareExchange<Registrations>(ref _registrations, value, null)
                        const auto cmp = pop();
                        const auto val = pop();
                        const auto addr = pop();
                        emit(il, tok, *graph.service(0x06003E21u), "service");
                        auto& cs = cancel_sources_.at(static_cast<size_t>(addr.bits - 2));
                        const auto cur = cs.registrations;
                        const auto cmp_id = cmp.kind == CancelKind::Registrations ? static_cast<uint32_t>(cmp.bits) : 0u;
                        if (cur == cmp_id)
                            cs.registrations = val.kind == CancelKind::Registrations ? static_cast<uint32_t>(val.bits) : 0u;
                        frame.stack.push_back(cur ? CancelCell{CancelKind::Registrations, cur} : CancelCell{});
                        break;
                    }
                    if (tok == 0x2B000A83u) { // Interlocked.Exchange<ManualResetEvent>(ref _kernelEvent, null)
                        (void)pop();
                        (void)pop();
                        emit(il, tok, *graph.service(0x06003E16u), "service");
                        frame.stack.push_back({});
                        break;
                    }
                    if (tok == 0x2B00088Du) { // Interlocked.Exchange<bool>(ref _locked, true)
                        const auto val = static_cast<int32_t>(static_cast<uint32_t>(pop().bits) & 255u);
                        const auto addr = pop();
                        emit(il, tok, *graph.service(0x06003E16u), "service");
                        auto& regs = cancel_regs_.at(static_cast<size_t>(addr.bits - 1));
                        const int32_t prev = regs.locked;
                        regs.locked = val;
                        frame.stack.push_back({CancelKind::Int32, static_cast<uint32_t>(prev)});
                        break;
                    }
                    // MemberRefs
                    if (tok == 0x0A00022Du) { // List<Exception>.Add(Exception)
                        const auto item = pop();
                        const auto list = pop();
                        emit(il, tok, *graph.service(0x0600A450u), "service");
                        cancel_exc_lists_.at(static_cast<size_t>(list.bits - 1)).push_back(
                            item.kind == CancelKind::Exception ? static_cast<uint32_t>(item.bits) : 0u);
                        break;
                    }
                    if (tok == 0x0A000226u) { // List<Exception>.ToArray()
                        const auto list = pop();
                        emit(il, tok, *graph.service(0x0600A489u), "service");
                        cancel_exc_arrays_.push_back(cancel_exc_lists_.at(static_cast<size_t>(list.bits - 1)));
                        frame.stack.push_back({CancelKind::ExceptionArray, cancel_exc_arrays_.size()});
                        break;
                    }
                    if (tok == 0x0A001285u) { // Action<object>.Invoke(object) inside CTS::Invoke (06003FAB)
                        const auto state_arg = pop();
                        const auto del = pop();
                        if (del.kind == CancelKind::CoreDelegate && del.bits == 0x06003FB6u) {
                            // LinkedNCancellationTokenSource+<>c::<.cctor>b__4_0
                            (void)run_nested(il, tok, 0x06003FB6u, {{CancelKind::Object, 1}, state_arg});
                            break;
                        }
                        Value target_del{};
                        std::vector<Value> user_args;
                        if (del.kind == CancelKind::CoreDelegate && del.bits == 0x06003F82u) {
                            // Action wrapped by CancellationToken.Register(Action)
                            if (state_arg.kind != CancelKind::Delegate || !state_arg.managed.bits)
                                site.error(6, "System.InvalidCastException");
                            target_del = state_arg.managed;
                        } else if (del.kind == CancelKind::Delegate && del.managed.bits) {
                            target_del = del.managed;
                            Value arg_val = state_arg.managed;
                            if (state_arg.kind == CancelKind::Null) arg_val = {0, Kind::Null};
                            else if (state_arg.kind == CancelKind::Int32)
                                arg_val = {storage_.box(static_cast<int32_t>(static_cast<uint32_t>(state_arg.bits))), Kind::Object};
                            user_args.push_back(arg_val);
                        } else {
                            site.error(6, "System.NullReferenceException");
                        }
                        const auto& svc_method = *graph.service(0x06000B95u);
                        Instruction svc_ins{};
                        svc_ins.op = 0x6Fu;
                        svc_ins.il = il;
                        svc_ins.operand = tok;
                        const SequenceServiceSite svc_site{core_img, body.method, &svc_ins};
                        const auto count = delegates_.invocation_count(target_del.bits);
                        if (count <= 1) {
                            emit(il, tok, svc_method, "service");
                            bool audited = false;
                            if (count == 1) {
                                const auto listener = delegates_.listener_at(target_del.bits, 0);
                                if (!listener.program && !PrivateImages::method(listener.method) &&
                                    (listener.method >> 24) != 10) {
                                    const auto& fn = plan_.methods.at(listener.method);
                                    if ((fn.origin ? fn.origin : plan_.image) == plan_.image) audited = true;
                                }
                            }
                            (void)invoke_delegate(target_del, user_args, site, audited ? &svc_site : nullptr);
                        } else {
                            for (uint32_t li = 0; li < count; ++li) {
                                emit(il, tok, svc_method, "service");
                                const auto listener = delegates_.listener_at(target_del.bits, li);
                                auto params = user_args;
                                for (auto& p : params) p = load(p);
                                if (listener.program) {
                                    std::vector<int32_t> ints;
                                    for (const auto& p : params) ints.push_back(p.integer());
                                    (void)delegates_.program(listener.program).run(ints, remaining_, site.token, site.il);
                                    continue;
                                }
                                if (PrivateImages::method(listener.method)) {
                                    (void)invoke_private(listener.method, std::move(params), site);
                                    continue;
                                }
                                const auto& fn = plan_.methods.at(listener.method);
                                const auto& sig = fn.signature;
                                const bool open_inst = sig.instance && user_args.size() == sig.parameters.size() + 1;
                                if (!open_inst && (sig.instance || sig.parameters.size() == user_args.size() + 1)) {
                                    params.insert(params.begin(), sig.instance
                                        ? Value{listener.object, Kind::Object}
                                        : delegate_target(listener.object));
                                }
                                const bool local = (fn.origin ? fn.origin : plan_.image) == plan_.image;
                                (void)(local ? sequence_callback(listener.method, std::move(params), site, &svc_site)
                                             : enter(listener.method, std::move(params), site));
                            }
                        }
                        break;
                    }
                    // Leaf CoreLib MethodDef services
                    if (tok == 0x06001F56u) { // System.SR::GetResourceString
                        const auto key = pop();
                        emit(il, tok, *graph.service(tok), "service");
                        const auto sid = linked_resource_id(*graph.core, *core_img, key.managed.bits, site);
                        frame.stack.push_back({CancelKind::String, sid, {sid, Kind::String}});
                        break;
                    }
                    if (tok == 0x06008108u) { // RuntimeHelpers::GetHashCode
                        const auto obj = pop();
                        emit(il, tok, *graph.service(tok), "service");
                        int32_t h = 0;
                        if (obj.kind == CancelKind::Source && obj.bits >= 2)
                            h = cancel_sources_.at(static_cast<size_t>(obj.bits - 2)).hash;
                        else if (obj.kind == CancelKind::Source && obj.bits == 1)
                            h = cancel_object_hash(0x3F940001u, 1u);
                        else if (obj.kind == CancelKind::CallbackNode && obj.bits)
                            h = cancel_nodes_.at(static_cast<size_t>(obj.bits - 1)).hash;
                        else if (obj.bits)
                            h = cancel_object_hash(0x81080005u, static_cast<uint32_t>(obj.bits));
                        frame.stack.push_back({CancelKind::Int32, static_cast<uint32_t>(h)});
                        break;
                    }
                    if (tok == 0x0600811Bu) { // RuntimeHelpers::GetMethodTable
                        (void)pop();
                        emit(il, tok, *graph.service(tok), "service");
                        frame.stack.push_back({CancelKind::MethodTable, 1});
                        break;
                    }
                    if (tok == 0x060005E7u) { // GC::SuppressFinalizeInternal
                        (void)pop();
                        emit(il, tok, *graph.service(tok), "service");
                        break;
                    }
                    if (tok == 0x06000548u) { // Environment::get_CurrentManagedThreadId
                        emit(il, tok, *graph.service(tok), "service");
                        frame.stack.push_back({CancelKind::Int32, 1});
                        break;
                    }
                    if (tok == 0x06003EA9u) { // Thread::get_CurrentThread
                        emit(il, tok, *graph.service(tok), "service");
                        frame.stack.push_back({CancelKind::Thread, 1});
                        break;
                    }
                    if (tok == 0x060005A7u) { // Exception::CaptureDispatchState
                        (void)pop();
                        emit(il, tok, *graph.service(tok), "service");
                        frame.stack.push_back({CancelKind::Int32, 0});
                        break;
                    }
                    if (tok == 0x060005A1u) { // Exception::RestoreDispatchState
                        (void)pop();
                        (void)pop();
                        emit(il, tok, *graph.service(tok), "service");
                        break;
                    }
                    if (tok == 0x06003DFAu) { // Interlocked.Exchange(ref long, long)
                        const auto val = static_cast<int64_t>(pop().bits);
                        const auto addr = pop();
                        emit(il, tok, *graph.service(tok), "service");
                        auto& regs = cancel_regs_.at(static_cast<size_t>(addr.bits - 1));
                        const int64_t prev = regs.executing_id;
                        regs.executing_id = val;
                        frame.stack.push_back({CancelKind::Int64, static_cast<uint64_t>(prev)});
                        break;
                    }
                    if (tok == 0x060042CBu) { // Volatile.Read(ref long)
                        const auto addr = pop();
                        emit(il, tok, *graph.service(tok), "service");
                        const auto v = cancel_regs_.at(static_cast<size_t>(addr.bits - 1)).executing_id;
                        frame.stack.push_back({CancelKind::Int64, static_cast<uint64_t>(v)});
                        break;
                    }
                    if (tok == 0x06003FE8u) { // ContextCallback::Invoke (inside ExecutionContext::RunInternal)
                        const auto state_arg = pop();
                        const auto cb = pop();
                        if (cb.kind != CancelKind::CoreDelegate || cb.bits != 0x06003FC6u)
                            site.error(5, "unsupported cancellation ContextCallback");
                        (void)run_nested(il, tok, 0x06003FC6u, {{CancelKind::Object, 1}, state_arg});
                        break;
                    }
                    if (tok == 0x06004156u) { // SendOrPostCallback::Invoke (inside SynchronizationContext::Send)
                        const auto state_arg = pop();
                        const auto cb = pop();
                        if (cb.kind != CancelKind::CoreDelegate || cb.bits != 0x06003FCAu)
                            site.error(5, "unsupported cancellation SendOrPostCallback");
                        (void)run_nested(il, tok, 0x06003FCAu, {{CancelKind::Object, 1}, state_arg});
                        break;
                    }

                    // Nested CoreLib IL body call
                    uint32_t target_tok = tok;
                    const auto* target_body = graph.find(tok);
                    if (!target_body) site.error(5, "unsupported cancellation call target");
                    const auto& tm = *target_body->method;
                    const bool is_inst = (tm.calling_convention & 0x20u) != 0;
                    const size_t total = tm.parameter_count + (is_inst ? 1u : 0u);
                    if (frame.stack.size() < total) site.error(3, "cancellation call stack underflow");
                    std::vector<CancelCell> cargs(total);
                    for (size_t k = total; k > 0; --k) cargs[k - 1] = pop();
                    if (op == 0x6Fu && is_inst && !cancel_cell_truthy(cargs[0]))
                        site.error(6, "System.NullReferenceException");
                    // ExecuteCallbackHandlers enters this lock before each pop,
                    // including the final empty pop. Resume tasks outside the lock.
                    if (caller_tok == 0x06003FA6u && tok == 0x06003FBDu &&
                        cargs.at(0).kind == CancelKind::Registrations && cargs[0].bits) {
                        const auto regs = static_cast<uint32_t>(cargs[0].bits);
                        cancel_notify_task_waiters(cancel_regs_.at(regs - 1).source, site, regs);
                    }
                    // Virtual Dispose(bool) dispatch on Linked1/Linked2 CTS
                    if (op == 0x6Fu && tok == 0x06003FA1u && cargs[0].kind == CancelKind::Source && cargs[0].bits >= 2) {
                        const auto kind = cancel_sources_.at(static_cast<size_t>(cargs[0].bits - 2)).kind;
                        if (kind == 1) target_tok = 0x06003FAEu;
                        else if (kind == 2) target_tok = 0x06003FB0u;
                    }
                    // Value-type `this` pass for Linked1/Linked2 Dispose calling CTR.Dispose on FieldAddr
                    if (tok == 0x06003F84u && cargs[0].kind == CancelKind::FieldAddr) {
                        const auto sid = static_cast<uint32_t>(cargs[0].bits);
                        const auto& cs = cancel_sources_.at(sid - 2);
                        const bool second = cargs[0].extra == 0x04000CE5u;
                        CancelCell reg_val{CancelKind::Registration, 0, {},
                            second ? cs.link_reg2_node : cs.link_reg1_node,
                            second ? cs.link_reg2_id : cs.link_reg1_id};
                        const auto slot_idx = frame.locals.size();
                        frame.locals.push_back(reg_val);
                        cargs[0] = {CancelKind::LocalAddr, slot_idx, {}, frame_idx};
                        (void)run_nested(il, tok, target_tok, std::move(cargs));
                        frame.locals.pop_back();
                        break;
                    }
                    // CancellationTokenSource.TryReset clears cooperative timers too when returning true
                    const auto res = run_nested(il, tok, target_tok, std::move(cargs));
                    if (target_tok == 0x06003F9Fu && cancel_cell_truthy(res)) {
                        // handled at root or here
                    }
                    // Check if callee returns non-void (signature return type != 0x01)
                    const uint8_t ret_tag = core_img->bytes[tm.signature_offset + 2];
                    if (ret_tag != 0x01u) frame.stack.push_back(res);
                    break;
                }
                default:
                    site.error(5, "unsupported cancellation opcode at runtime");
                }
            } catch (const Raised& fault) {
                if (in_filter) throw;
                if (const auto next_pc = dispatch_fault(fault, il, 0)) {
                    pc = *next_pc;
                } else {
                    throw;
                }
            }
        }
        site.error(3, "cancellation CoreLib method fell off end");
    }

    void cancellation_call(Frame& frame, const Instruction& ins, const Call& bound, Location site,
                           const LinkedCancellation& linked) {
        const auto& graph = linked.graph();
        const auto* root_body = graph.find(linked.target_token());
        if (!root_body || !linked.matches(bound)) site.error(3, "invalid cancellation dispatch");
        const auto arity = bound.signature.parameters.size();
        const bool is_newobj = ins.op == 0x73;
        const bool has_receiver = bound.signature.instance && !is_newobj;
        const size_t pop_count = arity + (has_receiver ? 1u : 0u);
        if (frame.stack.size() < pop_count) site.error(3, "cancellation operand underflow");
        if (frames_.size() >= depth_ || !remaining_) site.error(7, "cancellation depth or fuel limit");
        const auto available = depth_ - static_cast<uint32_t>(frames_.size());

        const size_t first = frame.stack.size() - pop_count;
        const Value receiver = has_receiver ? frame.stack[first] : Value{};
        if (ins.op == 0x6Fu && !ins.constraint && has_receiver) site.nonnull(receiver);

        // Keep arguments on caller stack for GC safety while preparing entry args
        std::vector<Value> raw_args(arity);
        for (size_t i = 0; i < arity; ++i) raw_args[i] = frame.stack[first + (has_receiver ? 1u : 0u) + i];

        // Prepare CancelCell arguments for CoreLib IL entry
        const auto entry = linked.entry();
        if (entry == LinkedCancellation::Entry::TokenIsCancellationRequested ||
            entry == LinkedCancellation::Entry::SourceGetToken ||
            entry == LinkedCancellation::Entry::SourceIsCancellationRequested ||
            entry == LinkedCancellation::Entry::SourceCancel ||
            entry == LinkedCancellation::Entry::SourceCancelThrow ||
            entry == LinkedCancellation::Entry::SourceDispose ||
            entry == LinkedCancellation::Entry::SourceTryReset) {
            while (deliver_task_timer(site)) {}
        }
        const bool value_receiver = bound.owner == ambient::cancel || bound.owner == ambient::registration;
        CancelFrame root_holder;
        CancelFrameGuard holder_guard(cancel_frames_, &root_holder);
        const auto holder_idx = static_cast<uint32_t>(cancel_frames_.size() - 1);

        std::vector<CancelCell> cargs;
        uint32_t created_id = 0;
        if (is_newobj) {
            if (entry == LinkedCancellation::Entry::SourceCtor) {
                created_id = alloc_cancel_source(0u, site);
                cargs.push_back({CancelKind::Source, created_id});
            } else if (entry == LinkedCancellation::Entry::TokenCtorBool) {
                root_holder.locals.push_back({CancelKind::Token, 0});
                cargs.push_back({CancelKind::LocalAddr, 0, {}, holder_idx});
            } else {
                // OperationCanceledException..ctor(...)
                created_id = exception_id("System.OperationCanceledException", site);
                cargs.push_back({CancelKind::Exception, created_id, {created_id, Kind::Exception}});
            }
        } else if (has_receiver) {
            if (value_receiver) {
                const auto current = slot(receiver, site);
                if (bound.owner == ambient::cancel) {
                    root_holder.locals.push_back({CancelKind::Token, current.bits});
                } else {
                    root_holder.locals.push_back(make_cancel_reg_cell(current.bits));
                }
                cargs.push_back({CancelKind::LocalAddr, 0, {}, holder_idx});
            } else if (bound.owner == ambient::source) {
                site.nonnull(receiver);
                cargs.push_back({CancelKind::Source, receiver.bits});
            } else if (bound.owner.kind == Kind::Exception) {
                site.nonnull(receiver);
                cargs.push_back({CancelKind::Exception, receiver.bits, receiver});
            } else {
                site.error(3, "invalid cancellation receiver");
            }
        }

        const auto to_cell = [&](const Type& pt, const Value& v) -> CancelCell {
            if (pt.kind == Kind::I32) return {CancelKind::Int32, v.bits};
            if (pt.kind == Kind::CancelToken) return {CancelKind::Token, v.bits};
            if (pt == ambient::registration) return make_cancel_reg_cell(v.bits);
            if (pt.kind == Kind::String) return v.bits ? CancelCell{CancelKind::String, v.bits, v} : CancelCell{};
            if (pt.kind == Kind::Exception) return v.bits ? CancelCell{CancelKind::Exception, v.bits, v} : CancelCell{};
            if (pt.kind == Kind::Delegate) return v.bits ? CancelCell{CancelKind::Delegate, v.bits, v} : CancelCell{};
            if (pt.kind == Kind::Object) return v.bits ? CancelCell{CancelKind::Object, v.bits, v} : CancelCell{};
            site.error(3, "invalid cancellation parameter kind");
        };
        for (size_t i = 0; i < arity; ++i) {
            cargs.push_back(to_cell(bound.signature.parameters[i], raw_args[i]));
        }

#ifdef NOVACLR_BCL_AUDIT
        const auto& target = linked.target();
        const auto leave = [&](bool failed) {
            linked_event(frame, ins, linked.image(), target, failed ? "unwind" : "return");
            priority_trace(target.type.c_str(), target.name.c_str(), frame.function->method->token,
                           ins.il, failed ? 0x20001u : 0x20000u, target.token);
        };
        linked_event(frame, ins, linked.image(), target, "enter");
#endif
        CancelCell result{};
        try {
            result = run_cancel_body(graph, *root_body, std::move(cargs), site, available);
        } catch (const Raised&) {
#ifdef NOVACLR_BCL_AUDIT
            leave(true);
#endif
            throw;
        } catch (const ir::Error& error) {
#ifdef NOVACLR_BCL_AUDIT
            leave(true);
#endif
            if (error.image != &linked.image() || error.caller_image) throw;
            throw ir::Error{error.status, error.token, error.il_offset, error.reason, error.image,
                            plan_.image, frame.function->method->token, ins.il};
        }
#ifdef NOVACLR_BCL_AUDIT
        catch (...) {
            leave(true);
            throw;
        }
        leave(false);
#endif

        // Post-effects for TryReset returning true: clear cooperative timers/waiters
        if (entry == LinkedCancellation::Entry::SourceTryReset && cancel_cell_truthy(result)) {
            cancellation_timers_.erase(receiver.bits);
            detach_ambient_callbacks(receiver.bits, true);
            cancellation_waiters_.erase(receiver.bits);
        }
        // Write back value-type receiver if modified by in-place CancellationToken..ctor(bool)
        if (!is_newobj && entry == LinkedCancellation::Entry::TokenCtorBool && has_receiver) {
            slot(receiver, site) = {static_cast<uint32_t>(root_holder.locals[0].bits), Kind::CancelToken};
        }

        frame.stack.resize(first);
        if (is_newobj) {
            if (entry == LinkedCancellation::Entry::SourceCtor) {
                frame.stack.push_back({created_id, Kind::CancelSource});
            } else if (entry == LinkedCancellation::Entry::TokenCtorBool) {
                frame.stack.push_back({static_cast<uint32_t>(root_holder.locals[0].bits), Kind::CancelToken});
            } else {
                frame.stack.push_back({created_id, Kind::Exception});
            }
            return;
        }
        const auto rt = bound.signature.result;
        if (rt.kind == Kind::Void) return;
        if (rt.kind == Kind::I32) {
            frame.stack.push_back({static_cast<uint32_t>(result.bits)});
        } else if (rt.kind == Kind::CancelToken) {
            frame.stack.push_back({static_cast<uint32_t>(result.bits), Kind::CancelToken});
        } else if (rt.kind == Kind::CancelSource) {
            frame.stack.push_back({static_cast<uint32_t>(result.bits), Kind::CancelSource});
        } else if (rt == ambient::registration) {
            frame.stack.push_back({publish_cancel_reg_handle(result, site), Kind::AmbientValue, 1});
        } else if (rt == Type{Kind::ValueTaskInt, 1}) {
            frame.stack.push_back({0, Kind::ValueTaskInt, 1});
        } else {
            site.error(3, "invalid cancellation return kind");
        }
    }

    void cancellation_dispose_source(Frame& frame, const Instruction& ins, Value receiver, Location site,
                                     const LinkedCancellation& linked) {
        const auto& graph = linked.graph();
        const auto* root_body = graph.find(linked.target_token());
        if (!root_body || receiver.kind != Kind::CancelSource) site.error(3, "invalid cancellation dispose");
        site.nonnull(receiver);
        if (frames_.size() >= depth_ || !remaining_) site.error(7, "cancellation depth or fuel limit");
        const auto available = depth_ - static_cast<uint32_t>(frames_.size());
#ifdef NOVACLR_BCL_AUDIT
        const auto& target = linked.target();
        const auto leave = [&](bool failed) {
            linked_event(frame, ins, linked.image(), target, failed ? "unwind" : "return");
            priority_trace(target.type.c_str(), target.name.c_str(), frame.function->method->token,
                           ins.il, failed ? 0x20001u : 0x20000u, target.token);
        };
        linked_event(frame, ins, linked.image(), target, "enter");
#else
        (void)frame;
        (void)ins;
#endif
        try {
            (void)run_cancel_body(graph, *root_body, {{CancelKind::Source, receiver.bits}}, site, available);
        } catch (const Raised&) {
#ifdef NOVACLR_BCL_AUDIT
            leave(true);
#endif
            throw;
        } catch (const ir::Error& error) {
#ifdef NOVACLR_BCL_AUDIT
            leave(true);
#endif
            if (error.image != &linked.image() || error.caller_image) throw;
            throw ir::Error{error.status, error.token, error.il_offset, error.reason, error.image,
                            plan_.image, frame.function->method->token, ins.il};
        }
#ifdef NOVACLR_BCL_AUDIT
        catch (...) {
            leave(true);
            throw;
        }
        leave(false);
#endif
    }
