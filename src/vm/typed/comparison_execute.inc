// Included in the typed machine. The descriptor is frame-local like the
// checked comparer slots. Its high bit separates fresh object identities
// from every encoded singleton. Only live slots trace the delegate field.
    uint32_t comparison_count_ = 0;

    Value comparison_call(Frame& frame, const Instruction& ins, Location site, const LinkedTimeDefault& factory,
                          Value receiver, const std::vector<Value>& args) {
        const bool create = ins.op == 0x28;
        const auto origin = create ? ins.operand : receiver.high;
        const auto found = plan_.calls.find(origin);
        if (!factory.factory() || factory.type() != Type{Kind::IntComparer} || found == plan_.calls.end() ||
            found->second.builtin != Builtin::LinkedTimeDefault || found->second.method != origin ||
            !indirect::equal(found->second.signature, factory.call(origin).signature) || ins.constraint || ins.tail)
            site.error(3, "invalid comparison factory binding");
        const auto type = found->second.signature.parameters.at(0);
        if (create) {
            if (args.size() != 1 || args[0].frame || args[0].field ||
                (args[0].bits && args[0].kind != Kind::Delegate))
                site.error(3, "invalid comparison factory argument");
        } else if (ins.op != 0x6f || args.size() != 2 || receiver.kind != Kind::IntComparer ||
                   receiver.bits <= 0x80000000u || (receiver.bits & 0x7fffffffu) > comparison_count_ ||
                   !receiver.index || receiver.frame || receiver.field) {
            site.error(3, "invalid comparison receiver");
        }
        const auto callback = create ? args[0].bits : receiver.index;
        if (callback && (type.kind != Kind::Delegate || delegates_.type(callback) != type.token))
            site.error(3, "invalid comparison delegate identity");
        const auto depth = depth_ - static_cast<uint32_t>(frames_.size());
        LinkedTimeDefault::Trace* events = nullptr;
#ifdef NOVACLR_BCL_AUDIT
        const auto& entry = create ? factory.getter() : factory.override_method();
        LinkedTimeDefault::Trace trace;
        events = &trace;
        const auto flush = [&] {
            const auto* digest = factory.image().sha256.data();
            for (const auto& event : trace)
                priority_linked(digest, event.caller->token, event.site->il, event.site->operand,
                    digest, event.callee->token, event.callee->type.c_str(), event.callee->name.c_str(), event.kind);
            trace.clear();
        };
        linked_event(frame, ins, factory.image(), entry, "enter");
        try {
#endif
            Value result;
            try {
                if (create) {
                    const auto field = factory.create(plan_, callback, remaining_, depth, events);
                    if (comparison_count_ == 0x7fffffffu) site.error(7, "comparison identity limit");
                    result = {0x80000000u | ++comparison_count_, Kind::IntComparer, field};
                    result.high = origin;
                } else {
                    const auto invoke = [&](uint32_t handle, uint32_t x, uint32_t y) {
                        SequenceServiceSite service{&factory.image(), &factory.override_method(), nullptr};
#ifdef NOVACLR_BCL_AUDIT
                        service.instruction = trace.back().site;
                        flush();
#endif
                        // Count the managed Compare wrapper during reentry.
                        struct Wrapper {
                            uint32_t& limit;
                            ~Wrapper() { ++limit; }
                        } guard{depth_};
                        --depth_;
                        const auto value = invoke_delegate({handle, Kind::Delegate}, {{x}, {y}}, site, &service, &frame);
                        if (value.kind != Kind::I32 || value.frame || value.field)
                            site.error(3, "invalid comparison delegate result");
                        return value.bits;
                    };
                    result.bits = factory.compare(plan_, callback, args[0].bits, args[1].bits, invoke,
                                                  remaining_, depth, events);
                }
            } catch (const LinkedTimeDefault::NullComparison& error) {
                constexpr auto reason = "System.ArgumentNullException";
                Call ctor{};
                ctor.builtin = Builtin::ExceptionCtor;
                ctor.id = static_cast<uint32_t>(ExceptionOp::Name);
                const Value name{strings_.create(error.parameter), Kind::String};
                const auto exception = exception_extra(ctor, {}, {name}, site, reason);
                throw Raised{{6, site.token, site.il, reason, site.image}, exception.bits};
            } catch (const metadata::ParseError& error) {
                site.error(error.status, error.reason);
            }
#ifdef NOVACLR_BCL_AUDIT
            flush();
            linked_event(frame, ins, factory.image(), entry, "return");
            priority_trace(entry.type.c_str(), entry.name.c_str(), frame.function->method->token,
                           ins.il, 0x20000u, entry.token);
#endif
            return result;
#ifdef NOVACLR_BCL_AUDIT
        } catch (...) {
            flush();
            linked_event(frame, ins, factory.image(), entry, "unwind");
            throw;
        }
#endif
    }
