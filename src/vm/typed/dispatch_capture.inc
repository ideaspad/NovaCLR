    // A frozen trace is separate from the exception's cached TargetSite.
    // Reading or saving one must never cause the other to be evaluated.
    Value save_dispatch(Location site, uint32_t id, uint32_t saved, uint32_t remote) {
        if (exception_dispatch_.size() >= 65536) site.error(7, "exception dispatch limit");
        const auto& source = exception_types_.at(id - 1);
        const auto cost = source.trace_frames.size() + source.dispatch_boundaries.size();
        if (cost > trace_budget_) site.error(7, "trace frame limit");
        trace_budget_ -= static_cast<uint32_t>(cost);
        exception_dispatch_.push_back({id, saved, remote, source.trace_origin(),
                                       source.trace_frames, source.trace_offsets, source.dispatch_boundaries});
        return {static_cast<uint32_t>(exception_dispatch_.size()), Kind::ExceptionDispatch};
    }

    std::unique_ptr<DispatchCapture> capture_code_;
    Value run_capture(Location site, const Image& core, uint32_t id) {
        using Program = DispatchCapture;
        if (!capture_code_) {
            try {
                uint32_t owner = 0;
                const auto& module = plan_.dependencies->core_definition(
                    "System.Runtime.ExceptionServices.ExceptionDispatchInfo", owner);
                const auto capture = dispatch_builtin(site, DispatchFrame::Capture).method;
                const auto reject = dispatch_builtin(site, DispatchFrame::NullArgument).method;
                if (&module.image != &core || module.owners.at(capture) != owner)
                    site.error(5, "invalid dispatch capture image");
                try {
                    capture_code_ = std::make_unique<Program>(Program::bind(module, capture, reject));
                } catch (const ir::Error& failure) {
                    if (failure.image) throw;
                    auto error = failure;
                    error.image = &core;
                    throw error;
                }
            } catch (const metadata::ParseError& error) {
                site.error(error.status, error.reason);
            }
        }
        const auto& program = *capture_code_;
        if (program.image != &core) site.error(5, "changed dispatch capture image");

        // The new EDI and its DispatchState are private until both
        // constructors have returned. Handles are invocation-local indices.
        // No managed callback is reachable between the QCall and publication.
        struct Pending {
            std::vector<CapturedException>& items;
            size_t count;
            uint32_t source = 0;
            uint32_t state = 0;
            uint32_t handle = 0;
            bool published = false;
            ~Pending() {
                if (!published) items.resize(count);
            }
        } pending{exception_dispatch_, exception_dispatch_.size()};
        using Args = std::array<uint32_t, 5>;
        const auto run = [&](auto&& self, Program::Body which, Args args, size_t level) -> uint32_t {
            const auto& code = program.code[which];
            const auto& method = *code.method;
            if (level > depth_) Location{method.token, 0, &core}.error(7, "typed call depth");
            std::array<uint32_t, 4> values{};
            std::array<uint32_t, 2> locals{};
            size_t depth = 0;
            for (size_t pc = 0; pc < code.instructions.size();) {
                const auto& ins = code.instructions[pc++];
                const Location here{method.token, ins.il, &core};
                if (!remaining_) here.error(7, "typed instruction budget");
                --remaining_;
#ifdef NOVACLR_PRIORITY_TRACE
                if (ins.op == 0x28 || ins.op == 0x6f || ins.op == 0x73)
                    trace_site(core, method, ins.il, ins.op, ins.operand);
#endif
                switch (ins.op) {
                case 0x02: case 0x03: case 0x04: case 0x05: case 0x0e:
                    values[depth++] = args[ins.operand];
                    break;
                case 0x07: values[depth++] = locals[ins.operand]; break;
                case 0x0a: case 0x0b: locals[ins.operand] = values[--depth]; break;
                case 0x12: values[depth++] = ins.operand; break;
                case 0x14: values[depth++] = 0; break;
                case 0x2d:
                    if (values[--depth]) pc = ins.target;
                    break;
                case 0x72:
                    values[depth++] = strings_.create(program.parameter);
                    break;
                case 0x28:
                    if (which == Program::Capture) {
                        depth -= 2;
                        try {
                            self(self, Program::Guard, {values[depth], values[depth + 1]}, level + 1);
                        } catch (Raised& fault) {
                            if (fault.dispatch == Raised::Dispatch::NullCapture) fault.capture_il = ins.il;
                            throw;
                        }
                    } else if (which == Program::Guard) {
                        self(self, Program::Reject, {values[--depth]}, level + 1);
                    } else if (which == Program::Constructor) {
                        self(self, Program::Base, {values[--depth]}, level + 1);
                    } else if (ins.operand >> 24 == 43) {
                        // Create<T> keeps the verified local index in place.
                        // No address is materialized or retained by the QCall.
                    } else {
                        const auto destination = values[--depth];
                        const auto source = locals.at(values[--depth]);
                        if (!source || source != id || destination != 1 || locals[1])
                            here.error(3, "invalid frozen stack arguments");
                        const auto& error = exception_types_.at(source - 1);
                        const auto saved = exception_stack(error.trace, error.trace_frames, true, error.dispatch_depth);
                        locals[destination] = save_dispatch(here, source, saved, 0).bits;
                    }
                    break;
                case 0x6f:
                    values[depth - 1] = self(self, Program::Freeze, {values[depth - 1]}, level + 1);
                    break;
                case 0x73:
                    if (which == Program::Capture) {
                        self(self, Program::Constructor, {1, values[depth - 1]}, level + 1);
                        values[depth - 1] = pending.handle;
                    } else if (which == Program::Reject) {
                        if (trace_budget_ < 2) here.error(7, "trace frame limit");
                        trace_budget_ -= 2;
                        Call ctor{};
                        ctor.builtin = Builtin::ExceptionCtor;
                        ctor.id = static_cast<uint32_t>(ExceptionOp::Name);
                        ctor.method = ins.operand;
                        values[depth - 1] = exception_extra(ctor, {}, {{values[depth - 1], Kind::String}},
                                                            here, "System.ArgumentNullException").bits;
                    } else {
                        self(self, Program::State, {1, values[0], values[1], values[2], values[3]}, level + 1);
                        depth = 1;
                        values[0] = pending.state;
                    }
                    break;
                case 0x7b:
                    // This execution tier has no Watson buckets or native
                    // report address. Both fields start at their CLR defaults.
                    if (values[depth - 1] != id) here.error(3, "invalid capture receiver");
                    values[depth - 1] = ins.operand == code.instructions[11].operand
                        ? exception_types_.at(id - 1).remote_trace : 0u;
                    break;
                case 0x7d: {
                    const auto value = values[--depth];
                    if (values[--depth] != 1) here.error(3, "invalid dispatch constructor receiver");
                    if (which == Program::Constructor) {
                        if (ins.operand == code.instructions[4].operand) pending.source = value;
                        else pending.handle = value;
                    } else if (ins.operand == code.instructions[2].operand) {
                        pending.state = value;
                    } else if (ins.operand == code.instructions[5].operand) {
                        exception_dispatch_.at(pending.state - 1).remote_trace = value;
                    } else if (value) {
                        here.error(5, "unsupported Watson exception state");
                    }
                    break;
                }
                case 0x7a: {
                    const auto raised = values[--depth];
                    auto& error = exception_types_.at(raised - 1);
                    error.append_dispatch(DispatchFrame::NullArgument, ins.il);
                    Raised fault{{6, method.token, ins.il, error.reason, &core}, raised};
                    fault.dispatch = Raised::Dispatch::NullCapture;
                    throw fault;
                }
                case 0x2a: return depth ? values[depth - 1] : 0;
                default: here.error(3, "unexpected capture instruction");
                }
            }
            Location{method.token, 0, &core}.error(3, "capture IL falls through");
        };
        const auto wrapper = site.image == &core && site.token == dispatch_code_[1].token;
        const auto handle = run(run, Program::Capture, {id}, frames_.size() + (wrapper ? 2u : 1u));
        if (!handle || pending.source != id || pending.state != handle || handle != pending.count + 1 ||
            exception_dispatch_.at(handle - 1).id != id) site.error(3, "invalid captured state");
        pending.published = true;
        return {handle, Kind::ExceptionDispatch};
    }
