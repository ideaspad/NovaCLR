    // This cache stores only successful scalar Task<int> handles, owned by
    // task_values_ for the same invocation as the stream and its byte buffer.
    // Its reads and writes are issued by CachedCompletedInt32Task.GetTask IL.
    std::map<uint32_t, uint32_t> stream_read_tasks_;

    void linked_task_receiver(const Frame& parent, const LinkedFunction& target, const Value& self, Location site) {
        if (!parent.linked || self.kind != target.receiver.kind || !self.bits ||
            self.field || self.stack_backed || self.list_span || self.high || self.count)
            site.error(3, "invalid task helper receiver");
        if (self.kind == Kind::CancelAddress) {
            if (self.bits != 1 || self.frame != parent.id || !self.read_only ||
                !parent.linked->token_argument(self.index) ||
                parent.variables.at(self.index).kind != Kind::CancelToken)
                site.error(3, "invalid cancellation token borrow");
        } else if (target.receiver == linked_task_cache) {
            if (!parent.linked->async_override() || self.frame != parent.id || self.read_only || self.index ||
                self.bits != parent.variables.front().bits || !memory_streams_.is_memory_instance(self.bits))
                site.error(3, "invalid cached task borrow");
        } else if (self.frame || self.index || self.read_only ||
                   (self.kind != Kind::Exception && self.kind != Kind::CancelSource))
            site.error(3, "invalid task helper reference");
    }

    void run_stream_task(Frame& frame, const Instruction& ins, const LinkedEdge& edge, Location site) {
        using Op = LinkedTaskOp;
        if (!valid_stream_task_edge(*frame.linked, ins, edge))
            site.error(3, "invalid linked task operation");
        const auto op = static_cast<Op>(edge.data.front());
        const auto& sig = edge.signature;
        const auto args = frame.take(sig.parameters.size());
        for (size_t i = 0; i < args.size(); ++i) {
            const auto& arg = args[i];
            const auto param = sig.parameters[i];
            const bool borrow = param == linked_task_cache || param.kind == Kind::CancelAddress ||
                                param.kind == Kind::ByRef;
            if (arg.kind != param.kind || arg.field || arg.list_span || arg.stack_backed ||
                arg.high || arg.count || arg.sql_present ||
                (!borrow && (arg.index || arg.frame || arg.read_only)))
                site.error(3, "invalid stream task argument");
        }
        const auto emit = [&](uint32_t bits) { frame.stack.push_back({bits, sig.result.kind}); };
        switch (op) {
        case Op::InitToken: case Op::InitResult: {
            const auto& address = args.front();
            if (address.frame != frame.id || address.read_only || address.bits != 1 ||
                address.index + 1 != frame.variables.size() || frame.function->locals.size() != 1)
                site.error(3, "invalid task default destination");
            frame.variables.back() = {0, op == Op::InitToken ? Kind::CancelToken : Kind::I32};
            return;
        }
        case Op::Source: {
            const auto& address = args.front();
            if (!address.read_only || address.bits != 1 || frames_.size() < 2)
                site.error(3, "invalid token field address");
            const auto& parent = *frames_[frames_.size() - 2];
            linked_task_receiver(parent, *frame.linked, address, site);
            return emit(parent.variables.at(address.index).bits);
        }
        case Op::State:
            // This invocation's cancellation model has a single requested
            // state. Only a volatile, nonzero test can consume the projection.
            site.nonnull(args.front());
            return emit(cancellation_requested(args.front().bits) ? 1u : 0u);
        case Op::Token:
            site.nonnull(args.front());
            return emit(cancellation_token(args.front().bits));
        case Op::Completed:
            return emit(task_values_.completed());
        case Op::CacheAddress:
            if (!args.front().bits || frame.variables.front().bits != args.front().bits ||
                !memory_streams_.is_memory_instance(args.front().bits))
                site.error(3, "invalid stream cache owner");
            frame.stack.push_back({args.front().bits, linked_task_cache.kind, 0, frame.id});
            return;
        case Op::CacheRead: case Op::CacheWrite: {
            if (frames_.size() < 2) site.error(3, "missing stream cache owner");
            linked_task_receiver(*frames_[frames_.size() - 2], *frame.linked, args.front(), site);
            auto& handle = stream_read_tasks_[args.front().bits];
            if (op == Op::CacheRead) return emit(handle);
            const auto& source = task_values_.get(args.back().bits);
            if (source.pending || source.canceled || source.fault || source.array_result ||
                source.nested_result || source.value != frame.variables.at(1).bits)
                site.error(3, "invalid read task cache value");
            handle = args.back().bits;
            return;
        }
        case Op::Result: {
            site.nonnull(args.front());
            const auto& source = task_values_.get(args.front().bits);
            if (source.pending || source.fault || source.canceled || source.array_result || source.nested_result)
                site.error(3, "invalid cached task result");
            return emit(source.value);
        }
        case Op::FromResult:
            return emit(task_values_.from_result(args.front().bits));
        case Op::Pending:
            return emit(task_values_.pending());
        case Op::Canceled: {
            const auto token = args.back().bits;
            if (args.front().bits != 1 || args[args.size() - 2].bits ||
                (args.size() == 4 && args[1].bits) || !cancellation_requested(token))
                site.error(3, "invalid canceled task construction");
            const auto handle = task_values_.pending();
            if (!task_values_.complete(handle, 0, 0, true, token)) site.error(3, "invalid task completion");
            return emit(handle);
        }
        case Op::SetCanceled: case Op::SetFault: {
            const auto error = linked_exception_value(args.back(), 0x12, site);
            if (!error.bits) site.error(3, "missing task exception");
            const bool canceled = op == Op::SetCanceled;
            // A caught OperationCanceledException, if present, remains
            // the cause seen by await, alongside the cancellation token.
            return emit(task_values_.complete(args.front().bits, 0, error.bits, canceled,
                                              canceled ? args[1].bits : 0u) ? 1u : 0u);
        }
        }
        site.error(3, "unknown stream task operation");
    }
