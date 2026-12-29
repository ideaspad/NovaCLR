    const SpanView& list_projection(const Value& value, Location site) const {
        if (!list_spans_) site.error(3, "missing projected list storage");
        return list_spans_->view({value.list_span, value.bits});
    }

    void collect_list_spans() {
        const auto retain = [&](const Value& value) {
            if (value.list_span) list_spans_->retain({value.list_span, value.bits});
            // An outstanding ldloca / ldarga can be the only remaining
            // consumer, suspended while evaluating the next argument.
            if ((value.kind == Kind::SpanAddress || value.kind == Kind::LinkedU32SpanAddress) && value.frame) {
                for (const auto* owner : frames_) {
                    if (owner->id != value.frame) continue;
                    const auto& target = owner->variables.at(value.index);
                    if (target.list_span) list_spans_->retain({target.list_span, target.bits});
                    break;
                }
            }
        };
        for (const auto* frame : frames_) {
            for (size_t i = 0; i < frame->variables.size(); ++i) {
                const auto& value = frame->variables[i];
                if (value.list_span && !frame->linked && frame->function &&
                    !list_spans_->may_read(*frame->function, frame->index, frame->variables.size(), i))
                    continue;
                retain(value);
            }
            for (const auto& value : frame->stack) retain(value);
        }
        for (auto* active = callbacks_; active; active = active->outer) {
            retain(active->receiver);
            for (const auto& arg : active->arguments) retain(arg);
        }
        for (auto* saved = interrupted_; saved; saved = saved->outer)
            for (const auto& value : saved->values) retain(value);
        list_spans_->sweep();
    }

    void list_span_call(Frame& frame, const Instruction& ins, Location site, const Call& bound,
                        const std::vector<Value>& args) {
        const auto* plan = plan_.dependencies ? plan_.dependencies->list_span(*plan_.image, ins.operand) : nullptr;
        if (!plan || ins.op != 0x28 || bound.method != ins.operand || args.size() != 1 ||
            (args[0].kind != Kind::IntList && !(args[0].kind == Kind::Null && !args[0].bits)))
            site.error(3, "invalid linked AsSpan site");
        if (frames_.size() >= depth_) site.error(7, "AsSpan call depth");
        SpanView projection;
        try {
            projection = plan->execute(int_lists_, args[0].bits, remaining_);
        } catch (const ir::Error& error) {
            throw ir::Error{error.status, error.token, error.il_offset, error.reason, error.image,
                            plan_.image, frame.function->method->token, ins.il};
        }
        Value result{args[0].bits, Kind::Span};
        result.count = projection.length;
        if (args[0].bits) {
            if (!list_spans_) list_spans_ = std::make_unique<ListSpanSlots>();
            const auto handle = list_spans_->add(std::move(projection));
            result.bits = handle.ticket;
            result.list_span = handle.slot;
        }
#ifdef NOVACLR_BCL_AUDIT
        linked_event(frame, ins, plan->image(), plan->target(), "enter");
        linked_event(frame, ins, plan->image(), plan->target(), "return");
        priority_trace(plan->target().type.c_str(), plan->target().name.c_str(),
                       frame.function->method->token, ins.il, 0x20000u, plan->target().token);
#endif
        frame.stack.push_back(std::move(result));
    }

    // Do not let a list ID be reinterpreted as an array, a pinned object
    // or an unmanaged pointer in a service that only understands heap spans.
    void check_list_span(const Call& bound, const Value& receiver, const std::vector<Value>& args,
                         Location site) {
        if (receiver.kind == Kind::SpanAddress && slot(receiver, site).list_span) {
            switch (bound.builtin) {
            case Builtin::SpanLength: case Builtin::SpanIsEmpty:
            case Builtin::SpanItem: case Builtin::SpanSlice: break;
            default: site.error(5, "unsupported projected span receiver");
            }
        }
        if (bound.builtin == Builtin::SpanToReadOnlySpan ||
            std::none_of(args.begin(), args.end(), [](const Value& arg) { return arg.list_span != 0; }))
            return;

        // A direct managed call transfers the complete value into the next
        // scanned frame. A native service might project bits into a heap ID.
        const auto method = plan_.methods.find(bound.method);
        if (bound.builtin != Builtin::None || bound.signature.instance || bound.specialization ||
            method == plan_.methods.end() || method->second.signature.instance ||
            method->second.signature.parameters != bound.signature.parameters ||
            args.size() != bound.signature.parameters.size())
            site.error(5, "unsupported projected span argument");
        for (size_t i = 0; i < args.size(); ++i) {
            const auto& arg = args[i];
            if (!arg.list_span) continue;
            const auto formal = bound.signature.parameters[i];
            const auto& projection = list_projection(arg, site);
            const bool item = formal == Type{Kind::ByRef};
            if ((!item && formal != Type{Kind::Span} && formal != Type{Kind::ReadOnlySpan}) ||
                arg.kind != formal.kind || arg.frame || arg.field || arg.high || arg.stack_backed ||
                arg.index > projection.length ||
                (item ? arg.index == projection.length : arg.count > projection.length - arg.index))
                site.error(3, "invalid projected argument");
        }
    }
