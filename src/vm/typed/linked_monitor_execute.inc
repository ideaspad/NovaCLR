    // Keep an acquisition private until stind.i1 (or the value-returning
    // wrapper's ret). A budget failure between the InternalCall and publication
    // must remove exactly this acquisition, preserving any earlier recursion.
    struct LinkedAcquisition {
        const Frame* frame;
        ImageHeap::Monitors* table;
        ImageHeap::Monitors::iterator lock;
    };
    std::optional<LinkedAcquisition> linked_acquisition_;

    void rollback_acquisition(const Frame* frame) noexcept {
        if (!linked_acquisition_ || linked_acquisition_->frame != frame) return;
        const auto& pending = *linked_acquisition_;
        std::atomic_thread_fence(std::memory_order_release);
        if (--pending.lock->second.depth == 0) pending.table->erase(pending.lock);
        linked_acquisition_.reset();
    }

    void monitor_fast_path(Frame& frame, const LinkedEdge& edge, Location site) {
        if (linked_acquisition_ || !edge.service || edge.service->il_size ||
            edge.service->impl_flags != 0x1000 || !frame.linked->monitor())
            site.error(3, "invalid linked Monitor service");
        // The managed wrapper sends invalid timeouts directly to the guard.
        if (edge.kind == LinkedKind::MonitorTry && frame.pop().integer() < -1)
            site.error(3, "invalid timeout at Monitor fast path");
        const auto gate = frame.pop();
        site.nonnull(gate);
        if (edge.kind == LinkedKind::MonitorExit) {
            // With one executor there are no native waiters to signal. Return
            // the checked LeaveHelperAction and let CoreLib route any error.
            const bool owned = owns_monitor(gate);
            if (owned) release_monitor(gate, site);
            frame.stack.push_back(Value::number(owned ? 0 : 4));
            return;
        }
        if (edge.kind == LinkedKind::MonitorOwned) {
            frame.stack.push_back(Value::number(owns_monitor(gate)));
            return;
        }
        // Both native probes are immediate. The managed branch decides
        // whether to return false, publish success or request a slow path.
        auto& table = monitor_table(gate);
        const bool held = acquire_monitor(gate, true, site);
        if (held) linked_acquisition_ = LinkedAcquisition{&frame, &table, table.find({gate.kind, gate.bits})};
        frame.stack.push_back(Value::number(held));
    }

    Value monitor_gate(const Frame& owner, Value address, Location site) {
        if (address.kind != Kind::ReadOnlyObjectAddress || address.bits || !address.read_only ||
            address.frame != owner.id || !owner.linked || !owner.linked->monitor_object_slot(address.index) ||
            address.field || address.stack_backed || address.list_span || address.high || address.count ||
            address.index >= owner.variables.size()) site.error(3, "invalid Monitor handle origin");
        const auto gate = owner.variables[address.index];
        site.nonnull(gate);
        return gate;
    }

    void monitor_transition(Frame& frame, const LinkedEdge& edge, Location site) {
        if (!edge.service || !frame.linked->monitor() || linked_acquisition_)
            site.error(3, "invalid Monitor handle service");
        if (edge.kind == LinkedKind::MonitorWait) {
            // Only the live, direct caller may lend its object slot to the
            // managed Boolean conversion. Never carry a raw native address.
            const auto timeout = frame.pop();
            if (timeout.kind != Kind::I32 || !frame.linked->monitor_wait_bridge() ||
                frames_.size() < 2 || frames_.back() != &frame) site.error(3, "invalid Monitor wait call");
            const auto& parent = *frames_[frames_.size() - 2];
            if (!parent.linked || !parent.linked->monitor_wait_wrapper() ||
                parent.linked->module != frame.linked->module || parent.function->owner != frame.function->owner)
                site.error(3, "invalid Monitor wait owner");
            const auto gate = monitor_gate(parent, frame.pop(), site);
            frame.stack.push_back(monitor_condition(gate, AtomicOp::Wait, timeout.integer(), site));
            return;
        }
        if (edge.kind == LinkedKind::MonitorLeave && frame.pop().integer() != 4)
            site.error(3, "invalid Monitor leave action");
        const auto address = frame.pop();
        const auto gate = monitor_gate(frame, address, site);
        if (edge.kind == LinkedKind::MonitorPulse || edge.kind == LinkedKind::MonitorPulseAll) {
            const auto op = edge.kind == LinkedKind::MonitorPulse ? AtomicOp::Pulse : AtomicOp::PulseAll;
            (void)monitor_condition(gate, op, 0, site);
            return;
        }
        if (edge.kind == LinkedKind::MonitorHandle) {
            // Keep the same reference under the verified ObjectHandleOnStack
            // type. Nothing can export its address or extend its lifetime.
            frame.stack.push_back(address);
            return;
        }
        if (owns_monitor(gate)) site.error(3, "unexpected Monitor owner on error path");
        release_monitor(gate, site);
    }

    void publish_monitor(Frame& frame, Location site) {
        const auto value = frame.pop();
        const auto flag = frame.pop();
        if (!linked_acquisition_ || linked_acquisition_->frame != &frame ||
            flag.kind != Kind::ByRef || flag.read_only || value.kind != Kind::I32 || value.bits != 1)
            site.error(3, "invalid linked Monitor publication");
        write(flag, value, site);
        linked_acquisition_.reset();
    }
