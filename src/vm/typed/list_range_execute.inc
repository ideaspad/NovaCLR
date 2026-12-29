    // Keep a list cursor live instead of copying the current contents.
    // The handle remains stable across growth and managed re-entry.
    linq::IntQuery list_cursor_query(uint32_t id) {
        struct Cursor final : linq::IntEnumerator {
            const IntLists& lists;
            uint32_t id, version;
            uint32_t position = 0, value = 0;
            Cursor(const IntLists& source, uint32_t handle)
                : lists(source), id(handle), version(source.version(handle)) {}
            bool move_next() override { return lists.move_next(id, version, position, value); }
            int32_t current() const override { return static_cast<int32_t>(value); }
            void dispose() override {}
        };
        return linq::IntQuery([this, id] { return std::make_unique<Cursor>(int_lists_, id); });
    }

    // Only exact collection projections may bypass the enumerator loop.
    // Resolve views on each call. Delay any query read until the CopyTo
    // instruction, after the original guards and possible capacity change.
    interp::Result list_collection_call(const LinkedListItem& list, Value receiver, int32_t index, Value source,
                                        const interp::Options& options, LinkedListItem::Trace* events,
                                        Location site) {
        using Collection = LinkedListItem::Collection;
        std::optional<Collection> projection;
        if (source.kind == Kind::ReadOnlyArray && source.bits) {
            const auto backing = sequence_source(source, site);
            projection = Collection{backing.kind, backing.bits};
        } else if (source.kind == Kind::IntEnumerable && source.bits && int_queries_.collection(source.bits)) {
            const auto count = sequence_count(source);
            if (!count || *count < 0) site.error(3, "invalid collection count");
            projection = Collection{source.kind, source.bits, *count,
                [this, source, site] { return sequence_query(source, site).to_array(); }};
        }
        return list.execute_range(int_lists_, receiver.bits, index, source.kind, source.bits, storage_,
                                  options, events, nullptr, projection ? &*projection : nullptr);
    }

    // Keep the receiver and both cursor roots alive across managed calls,
    // including filters and callbacks which recursively mutate another list.
    void list_range_call(Frame& frame, const Instruction& ins, Location site, const LinkedListItem& list,
                         Value receiver, const std::vector<Value>& args, int32_t index, const interp::Options& options,
                         LinkedListItem::Trace* events) {
        using Enumeration = LinkedListItem::Enumeration;
        CallbackFrame operation(callbacks_, receiver, args);
        const auto source = args.back();
        SequenceServiceSite active;
        std::unique_ptr<linq::IntEnumerator> iterator;
        Enumeration cursor{remaining_, {}, {}, {}};
        cursor.invoke = [&](Enumeration::Action action, const Instruction& call) -> int32_t {
            active = {&list.image(), &list.target(), &call};
            const bool query = source.kind == Kind::IntEnumerable;
            const auto fault = [&](int32_t status, const char* reason) -> int32_t {
                ir::Error error{status, list.target().token, call.il, reason, &list.image(),
                                plan_.image, site.token, ins.il};
                if (status != 6) throw error;
                throw select(Raised{error, exception_id(reason, site)});
            };
            try {
                if (action == Enumeration::Open) {
                    // An iterator is a service. Its predicates are not direct
                    // implementations of the IEnumerator.MoveNext slot.
                    iterator = query ? sequence_query(source, site, nullptr, true).enumerate()
                                     : local_int_enumerate<linq::IntEnumerator>(source, site, &active);
                    return 1;
                }
                if (!iterator) site.error(3, "unopened list enumerator");
                if (action == Enumeration::Move) return iterator->move_next() ? 1 : 0;
                if (action == Enumeration::Current) return iterator->current();
                iterator->dispose();
                return 0;
            } catch (const StorageError& error) {
                if (!query) throw;
                return fault(error.status, error.reason);
            } catch (const linq::QueryError& error) {
                return fault(6, error.type);
            }
        };
        cursor.raise = [&](const LinkedListItem& child, const interp::Result& outcome) {
            ir::Error failure{outcome.status, outcome.method->token, outcome.il_offset, outcome.reason,
                              outcome.image, plan_.image, site.token, ins.il};
            if (outcome.status != 6) throw failure;
            const auto id = exception_id(outcome.reason, site);
            if (outcome.method == child.exception_helper()) {
                auto& record = exception_types_.at(id - 1);
                record.arity = 2;
                record.parameter = strings_.create(child.parameter());
                record.original = strings_.create(child.message());
                record.message = exception_text(strings_, outcome.reason, record.original, record.parameter);
            }
            // A caller filter runs before the inner finally and may inspect
            // changes made by earlier calls to the same list.
            throw select(Raised{failure, id});
        };
#ifdef NOVACLR_BCL_AUDIT
        cursor.flush = [&](LinkedListItem::Trace& trace) {
            const auto* digest = list.image().sha256.data();
            for (size_t i = 0; i < trace.used; ++i) {
                const auto& event = trace.at(i);
                priority_linked(digest, event.caller->token, event.site->il, event.site->operand,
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
        sequence_activations_.push_back({frames_.size(), &list.function()});
        --depth_;
        struct Pop {
            Execution& vm;
            ~Pop() {
                ++vm.depth_;
                vm.sequence_activations_.pop_back();
            }
        } pop{*this};
        try {
            const auto result = list.execute_range(int_lists_, receiver.bits, index, source.kind, source.bits,
                                                   storage_, options, events, &cursor);
            if (!cursor.active) remaining_ -= result.steps;
            if (result.status) cursor.raise(list, result);
        } catch (...) {
#ifdef NOVACLR_BCL_AUDIT
            finish("unwind", 0x20001u);
#endif
            throw;
        }
#ifdef NOVACLR_BCL_AUDIT
        finish("return", 0x20000u);
#endif
    }
