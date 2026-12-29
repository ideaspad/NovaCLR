// Restoring happens before any initializer, GC or managed instruction.
// Persisted aliases are task-table indices only within their own snapshot.
std::map<uint32_t, Value> task_fields_;

void task_static(Frame& frame, const Instruction& ins, Type type, Location site) {
    const auto field = ins.operand;
    if (!plan_.reference_statics || field >> 24 != 4)
        site.error(3, "invalid deferred task field");
    if (ins.op == 0x7f && async_result_value(type)) {
        frame.stack.push_back({1, Kind::ValueTaskAddress, 0, 0, true, 0, field});
        return;
    }
    if (ins.op == 0x7e) {
        const auto it = task_fields_.find(field);
        frame.stack.push_back(it == task_fields_.end() ? Value{0, type.kind} : it->second);
        return;
    }
    if (ins.op != 0x80) site.error(5, "unsupported deferred task address");
    const auto value = frame.pop();
    if (!value.bits && type.kind != Kind::ValueTaskInt && (value.kind == type.kind || value.kind == Kind::Null)) {
        task_fields_.erase(field);
        return;
    }
    if (value.kind != type.kind) site.error(3, "invalid deferred task value");
    if (value.kind != Kind::ValueTaskInt || value.high) (void)task_values_.get(value.bits);
    task_fields_[field] = value;
}

// Local resource IDs remain in the image's own storage. On both sides
// of a suspension validate the exact field and the live object before
// reusing it. An erased exception slot can never carry a heap ID here.
void check_deferred_class(Type owner, uint32_t token, const Value& value, Location site) const {
    const auto& field = plan_.calls.at(token);
    const auto type = field.signature.result;
    if (field.builtin != Builtin::AsyncField || field.owner != owner || field.method != token ||
        type.kind != Kind::Object || ((type.token >> 24) != 2 && type != async_disposable) ||
        value.kind != Kind::Object ||
        value.frame || value.field || value.stack_backed || value.list_span ||
        value.high || value.index || value.read_only)
        site.error(3, "invalid deferred class field");
    if (value.bits && (!storage_.alive(value.bits) || (storage_.type(value.bits) >> 24) != 2 ||
                       !instance(value, type))) site.error(3, "invalid deferred class reference");
}

void restore_deferred(Location site) {
    if (!heap_.deferred) return;
    const auto& saved = *heap_.deferred;
    task_values_ = saved.values;
    task_fields_ = saved.fields;
    for (const auto id : saved.asynchronous) source_options_[id].options = 64;
    for (const auto& error : saved.faults) {
        const auto id = exception_id(exception_catalog::hierarchy[error.framework].qualified, site);
        auto& local = exception_types_.at(id - 1);
        local.message = error.message;
        local.arity = error.arity;
        local.parameter = error.parameter;
        local.trace = error.trace_text;
        local.canceled_task = error.canceled_task;
        local.cancellation = error.cancellation;
        local.hresult = error.hresult;
        local.thrown = error.thrown;
        local.dispatch_depth = error.dispatch_depth;
        if (error.dispatch_origin) local.dispatch_origin = &plan_.methods.at(error.dispatch_origin);
        for (const auto index : error.instance_boundaries) {
            if (!trace_budget_) site.error(7, "trace frame limit");
            --trace_budget_;
            local.dispatch_boundaries.push_back({index, DispatchFrame::Instance});
        }
        for (const auto& frame : error.trace) {
            if (!trace_budget_) site.error(7, "trace frame limit");
            --trace_budget_;
            local.append_trace(&plan_.methods.at(frame.first), frame.second);
        }
    }
    for (const auto& item : saved.subscriptions) {
        if (!item.parent) {
            // Use the ordinary scheduler so every remaining input shares
            // the same ticket, including a race that unregisters its losers.
            schedule_join(item.child, site);
            continue;
        }
        const auto target = plan_.async_targets.find(item.type.token);
        if (target == plan_.async_targets.end() || !saved.methods.count(target->second))
            site.error(3, "unplanned deferred state machine");
        for (const auto& field : item.fields) {
            if (field.second.kind == Kind::Object)
                check_deferred_class(item.type, field.first, field.second, site);
        }
        const auto id = new_machine({item.type, item.fields, true}, site);
        AsyncWaiter waiter{{id, Kind::AsyncMachineAddress}, {}, item.child};
        waiter.context = item.context;
        register_async_wait(item.parent, waiter, site);
    }
}

// The only pending roots that can eventually be completed by the host's
// next entry are explicitly retained scalar TaskCompletionSource fields.
// Walk child dependencies iteratively. Reject disconnected joins, orphaned
// tasks, captured synchronization state or another scheduler before saving.
void retain_subscriptions(DeferredTasks& saved, std::set<uint32_t>& reachable, Location site) const {
    std::vector<uint32_t> queue;
    struct Group {
        uint64_t ticket;
        size_t remaining;
    };
    std::map<uint32_t, Group> groups;
    size_t registrations = 0;
    for (const auto& field : task_fields_) {
        const auto& value = field.second;
        if (value.kind == Kind::TaskSource && task_values_.get(value.bits).pending &&
            reachable.insert(value.bits).second) queue.push_back(value.bits);
    }
    for (size_t i = 0; i < queue.size(); ++i) {
        const auto parent = queue[i];
        const auto batch = async_waiters_.find(parent);
        if (batch == async_waiters_.end()) continue;
        for (const auto& ticket : batch->second) {
            const auto& waiter = ticket.second;
            ++registrations;
            if (waiter.relay || waiter.unwrap || waiter.callback.bits || waiter.cancellation ||
                waiter.posted || waiter.scheduler != 2 || waiter.context > 1)
                site.error(5, "unsupported deferred task subscription");
            if (waiter.join) {
                const auto child = waiter.child;
                const auto& inputs = task_values_.join_inputs(child);
                if (waiter.machine.bits || waiter.context || task_work_.count(child) ||
                    source_options_.count(child) || attached_groups_.count(child) ||
                    !std::binary_search(inputs.begin(), inputs.end(), parent))
                    site.error(5, "unsupported deferred task join");
                auto group = groups.emplace(child, Group{ticket.first, 0});
                auto& current = group.first->second;
                if (group.second) {
                    for (const auto input : inputs)
                        if (task_values_.get(input).pending) ++current.remaining;
                }
                if (ticket.first != current.ticket || !current.remaining)
                    site.error(3, "invalid deferred join registration");
                // A reachable sibling is not proof that all remaining
                // completion sources survived this call. Admit the child
                // only after reaching each unique live parent.
                if (--current.remaining) continue;
                if (!reachable.insert(child).second) site.error(3, "duplicate deferred task join");
                saved.subscriptions.push_back({0, child, {}, {}, 0, current.ticket});
                queue.push_back(child);
                continue;
            }
            if (waiter.machine.kind != Kind::AsyncMachineAddress || !waiter.machine.bits ||
                !reachable.insert(waiter.child).second)
                site.error(5, "unsupported deferred task subscription");
            const auto& machine = async_machines_.at(waiter.machine.bits - 1);
            if (!machine.promoted) site.error(3, "unpromoted deferred machine");
            bool builder = false;
            for (const auto& field : machine.fields) {
                if (field.second.kind != Kind::AsyncBuilder) continue;
                const auto type = plan_.calls.at(field.first).signature.result;
                // A suspended non-pooled ValueTask cleanup also has a real
                // backing Task. Its immediate-result form cannot be retained.
                if (builder || type.kind != Kind::AsyncBuilder ||
                    (!async_scalar(type) && type != Type{Kind::AsyncBuilder, 3}) ||
                    field.second.bits != waiter.child || field.second.high)
                    site.error(5, "unsupported deferred builder");
                builder = true;
            }
            if (!builder) site.error(3, "missing deferred builder");
            const auto method = plan_.async_targets.at(machine.type.token);
            saved.methods.insert(method);
            saved.subscriptions.push_back({parent, waiter.child, machine.type, machine.fields,
                                           waiter.context, ticket.first});
            queue.push_back(waiter.child);
        }
    }
    if (registrations != async_pending_ ||
        std::any_of(groups.begin(), groups.end(), [](const auto& group) { return group.second.remaining != 0; }))
        site.error(5, "pending async operation cannot leave invocation");
}

// Save only plain framework faults. Trace entries rebind to verified methods
// on the next plan. Do not carry execution-local object graphs or function
// pointers into an image after its originating plan has gone away.
void retain_task_fault(DeferredTasks& saved, uint32_t fault, Location site) const {
    const auto& error = exception_types_.at(fault - 1);
    if (error.type || error.inner || error.actual.bits || !error.children.empty() || !error.data.empty() ||
        !error.properties.empty() || error.rethrowing || error.dispatch_depth > error.trace_frames.size() ||
        error.initializer_key || error.cancellation > 1 || error.remote_trace || error.original ||
        error.number || error.topic || error.help || error.source || error.native_code || error.status ||
        error.unknown_unit || error.unknown_low || error.unknown_bytes || error.culture_name ||
        error.fallback_index || error.line || error.position || error.missing.class_name ||
        error.missing.member_name || error.missing.signature || error.target_site.method || error.target_site.image)
        site.error(5, "unsupported deferred task fault");
    // Keep a catalog index so a later diagnostic cannot borrow its reason
    // from an image snapshot that may already have been replaced.
    const auto first = std::begin(exception_catalog::hierarchy);
    const auto last = std::end(exception_catalog::hierarchy);
    const auto match = std::find_if(first, last, [&](const auto& item) {
        return std::string_view(error.reason) == item.qualified;
    });
    if (match == last) site.error(5, "unknown deferred exception type");
    DeferredTasks::Fault copy{static_cast<uint32_t>(match - first), error.message, error.arity,
                               error.parameter, error.trace, error.canceled_task,
                               error.cancellation, error.hresult, error.thrown, {}};
    const auto retain_method = [&](const Function* fn) {
        if (!fn || fn->origin || !fn->method || fn->method->token >> 24 != 6)
            site.error(5, "unsupported deferred task trace");
        // Keep the closed MoveNext body key when the fault outlives its
        // original plan. Other transient specializations remain unsupported.
        auto key = fn->method->token;
        const auto owner = closed_async::owner(*fn);
        const auto body = plan_.async_targets.find(owner);
        if (closed_async::family(owner) && body != plan_.async_targets.end() &&
            body->second == closed_async::body(owner, key)) key = body->second;
        const auto target = plan_.methods.find(key);
        if (target == plan_.methods.end() || &target->second != fn)
            site.error(5, "unsupported deferred task trace");
        saved.methods.insert(key);
        return key;
    };
    for (size_t i = 0; i < error.trace_frames.size(); ++i)
        copy.trace.emplace_back(retain_method(error.trace_frames[i]), error.trace_offsets.at(i));
    // An awaited finally rethrows via ExceptionDispatchInfo.Throw(). Only
    // keep local MethodDefs and positions of actual instance dispatches.
    for (const auto& entry : error.dispatch_boundaries) {
        if (entry.method != DispatchFrame::Instance) site.error(5, "unsupported deferred task dispatch");
        copy.instance_boundaries.push_back(entry.index);
    }
    copy.dispatch_depth = error.dispatch_depth;
    if (error.dispatch_origin) copy.dispatch_origin = retain_method(error.dispatch_origin);
    saved.faults.push_back(std::move(copy));
}

void save_deferred(Location site) {
    if (task_fields_.empty()) {
        if (async_pending_) site.error(5, "pending async operation cannot leave invocation");
        heap_.deferred.reset();
        return;
    }
    auto saved = std::make_shared<DeferredTasks>();
    std::set<uint32_t> reachable;
    retain_subscriptions(*saved, reachable, site);
    std::map<uint32_t, uint32_t> tasks, faults;
    // A faulted source and the suspended cleanup can reference the same
    // exception. Compact them through one identity map, including cancellation.
    const auto retain_fault = [&](uint32_t id) {
        if (!id) return 0u;
        auto& mapped = faults[id];
        if (!mapped) {
            retain_task_fault(*saved, id, site);
            mapped = static_cast<uint32_t>(saved->faults.size());
        }
        return mapped;
    };
    const auto retain_one = [&](uint32_t id, uint32_t winner) {
        if (!id) return 0u;
        const auto known = tasks.find(id);
        if (known != tasks.end()) return known->second;
        const auto& record = task_values_.get(id);
        if (record.pending && !reachable.count(id))
            site.error(5, "pending async operation cannot leave invocation");
        const auto source = source_options_.find(id);
        if ((source != source_options_.end() &&
             (source->second.state.bits || (source->second.options & ~64))) ||
            task_work_.count(id) || attached_groups_.count(id))
            site.error(5, "unsupported deferred task state");
        std::vector<uint32_t> causes;
        if (record.fault) {
            causes = task_values_.errors(id);
            for (auto& cause : causes) cause = retain_fault(cause);
        }
        const auto copy = task_values_.retain_task(saved->values, id, winner, causes);
        if (source != source_options_.end() && source->second.options)
            saved->asynchronous.push_back(copy);
        tasks.emplace(id, copy);
        return copy;
    };
    // A completed race owns the winning task even if no static or awaiter
    // still names it. Follow that edge without consuming native stack.
    const auto retain = [&](uint32_t id) {
        if (!id || tasks.count(id) || !task_values_.get(id).nested_result) return retain_one(id, 0);
        std::vector<uint32_t> parents;
        std::set<uint32_t> visited;
        while (!tasks.count(id) && task_values_.get(id).nested_result) {
            if (!visited.insert(id).second) site.error(3, "cyclic deferred task result");
            parents.push_back(id);
            id = task_values_.get(id).value;
            if (!id || task_values_.get(id).pending) site.error(3, "invalid deferred task winner");
        }
        auto copy = retain_one(id, 0);
        for (auto it = parents.rbegin(); it != parents.rend(); ++it) copy = retain_one(*it, copy);
        return copy;
    };
    const auto rebind = [&](Value& cell) {
        if (cell.frame || cell.field || cell.stack_backed || cell.list_span)
            site.error(5, "unsupported deferred machine address");
        switch (cell.kind) {
        case Kind::I32: case Kind::I64: case Kind::F64: case Kind::Delegate: return;
        case Kind::Exception:
            cell.bits = retain_fault(cell.bits);
            return;
        case Kind::ValueTaskInt: case Kind::ConfiguredAwaiter:
            if (!cell.high) return;
            if (cell.high != 1) site.error(5, "unsupported deferred value source");
            break;
        case Kind::TaskAwaiter:
            if (cell.high > 1) site.error(5, "unsupported deferred value source");
            if (!cell.high) {
                for (const auto& family : async_scalars)
                    if (cell.index == family.value_awaiter.token) return;
            }
            break;
        case Kind::TaskSource: case Kind::TaskValue: case Kind::AsyncBuilder: break;
        default: site.error(5, "unsupported deferred machine field");
        }
        cell.bits = retain(cell.bits);
    };
    // Reachability emitted joins after their pending predecessors. Copy the
    // entire snapshot, including completed inputs no longer held in statics.
    for (const auto& item : saved->subscriptions) {
        if (item.parent) continue;
        for (const auto input : task_values_.join_roots(item.child)) (void)retain(input);
        const auto copy = task_values_.retain_join(saved->values, item.child, tasks);
        if (!tasks.emplace(item.child, copy).second) site.error(3, "duplicate deferred task identity");
    }
    saved->fields = task_fields_;
    for (auto& field : saved->fields) rebind(field.second);
    for (auto& item : saved->subscriptions) {
        item.parent = retain(item.parent);
        item.child = retain(item.child);
        for (auto& field : item.fields) {
            if (field.second.kind == Kind::Object)
                check_deferred_class(item.type, field.first, field.second, site);
            else
                rebind(field.second);
        }
    }
    // Graph traversal and registration order can differ. Recreate tickets
    // in their original order without reusing the previous ticket values.
    std::sort(saved->subscriptions.begin(), saved->subscriptions.end(),
              [](const auto& a, const auto& b) { return a.ticket < b.ticket; });
    // Retaining a canceled task can discover another fault. Use indices
    // because the fault vector can grow while following that edge.
    for (size_t i = 0; i < saved->faults.size(); ++i) {
        const auto task = retain(saved->faults[i].canceled_task);
        saved->faults[i].canceled_task = task;
    }
    heap_.deferred = std::move(saved);
}

// Completing a source is observable even if a later instruction refuses
// to block or throws out of the entry. Never replay an already consumed
// registration. Discard the old snapshot first if the new graph cannot
// be exported (for example, a fault during the callback itself).
void preserve_completion(Location site) {
    if (!heap_.deferred) return;
    const auto saved = heap_.deferred;
    for (const auto& field : saved->fields) {
        const auto value = field.second;
        if (value.kind == Kind::TaskSource && saved->values.get(value.bits).pending &&
            !task_values_.get(value.bits).pending) {
            heap_.deferred.reset();
            save_deferred(site);
            return;
        }
    }
}
