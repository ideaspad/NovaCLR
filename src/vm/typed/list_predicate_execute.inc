    // Predicate listeners are normal typed methods. Leave dispatch_call before
    // invoking them, so user recursion does not retain a dispatch scratch frame.
    Value list_predicate_call(Frame& frame, const Instruction& ins, Location site,
                              Value receiver, const std::vector<Value>& args) {
        const auto& list = *plan_.dependencies->list_item(*plan_.image, ins.operand);
        CallbackFrame operation(callbacks_, receiver, args);
        const auto callback = args.back();
        if (callback.bits && (callback.kind != Kind::Delegate ||
            delegates_.type(callback.bits) != list.signature().parameters.back().token))
            site.error(3, "invalid list predicate");
        interp::Options options;
        options.budget = remaining_;
        options.max_depth = depth_ - static_cast<uint32_t>(frames_.size());
        LinkedListItem::Predicate cursor{remaining_, {}, {}, {}, !callback.bits};
        cursor.invoke = [&](const Function& fn, const Instruction& call, int32_t value) {
            const SequenceServiceSite service{&list.image(), fn.method, &call};
            return invoke_delegate(callback, {Value::number(value)}, site, &service).integer();
        };
        cursor.activation = [&](const Function* fn) {
            if (fn) {
                sequence_activations_.push_back({frames_.size(), fn});
                --depth_;
            } else {
                ++depth_;
                sequence_activations_.pop_back();
            }
        };
        LinkedListItem::Trace* events = nullptr;
#ifdef NOVACLR_BCL_AUDIT
        LinkedListItem::Trace captured;
        events = &captured;
        cursor.flush = [&](LinkedListItem::Trace& trace) {
            const auto* digest = list.image().sha256.data();
            for (size_t i = 0; i < trace.used; ++i) {
                const auto& event = trace.at(i);
                const auto token = event.caller == event.callee ? 0u : event.site->operand;
                priority_linked(digest, event.caller->token, event.site->il, token,
                                digest, event.callee->token, event.callee->type.c_str(),
                                event.callee->name.c_str(), event.event);
            }
            trace.used = 0;
        };
        const auto finish = [&](const char* event, uint32_t status) {
            cursor.flush(*events);
            linked_event(frame, ins, list.image(), list.target(), event);
            priority_trace(list.target().type.c_str(), list.target().name.c_str(), site.token, ins.il, status,
                           list.target().token);
        };
        linked_event(frame, ins, list.image(), list.target(), "enter");
#else
        (void)frame;
#endif
        try {
            const int32_t start = args.size() >= 2 ? args[0].integer() : 0;
            const int32_t count = args.size() >= 3 ? args[1].integer() : 0;
            const auto outcome = list.execute_predicate(int_lists_, receiver.bits, start, count, cursor, options, events);
            if (outcome.status) {
                ir::Error failure{outcome.status, outcome.method->token, outcome.il_offset, outcome.reason,
                                  outcome.image, plan_.image, site.token, ins.il};
                if (outcome.status != 6) throw failure;
                const auto id = exception_id(outcome.reason, site);
                if (const auto* fault = list.failure(outcome.method)) {
                    auto& record = exception_types_.at(id - 1);
                    const bool null = fault->null_helper() == outcome.method;
                    record.arity = null ? 1 : 2;
                    record.parameter = strings_.create(null ? fault->null_parameter() : fault->parameter());
                    if (!null) record.original = strings_.create(fault->message());
                    record.message = exception_text(strings_, outcome.reason, record.original, record.parameter);
                }
                throw Raised{failure, id};
            }
#ifdef NOVACLR_BCL_AUDIT
            finish("return", 0x20000u);
#endif
            return Value::number(outcome.value);
        } catch (...) {
#ifdef NOVACLR_BCL_AUDIT
            finish("unwind", 0x20001u);
#endif
            throw;
        }
    }

    void list_field(Frame& frame, const Instruction& ins, Location site) {
        if (ins.op == 0x7b) {
            const auto owner = frame.pop();
            site.nonnull(owner);
            frame.stack.push_back({list_fields_.load(owner.bits, ins.operand), Kind::IntList});
            return;
        }
        if (ins.op != 0x7d) site.error(5, "unsupported list field address");
        const auto value = frame.pop();
        const auto owner = frame.pop();
        site.nonnull(owner);
        if (value.bits && value.kind != Kind::IntList) site.error(3, "invalid list field store");
        list_fields_.store(owner.bits, ins.operand, value.bits);
    }
