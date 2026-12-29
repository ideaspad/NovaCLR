    struct SequenceActivation {
        size_t caller_depth;
        const Function* function;
    };
    // Each registered sequence has actual IL and a stable defining image.
    // Its slots never hold independent managed roots. The typed caller owns
    // the input, cursor and the borrow for the duration of the invocation.
    std::vector<SequenceActivation> sequence_activations_;
    // The Int32 query keeps its existing identity, source and delegate roots
    // for other consumers. Only this invocation owns its linked iterator.
    std::map<uint32_t, std::shared_ptr<SequenceProjection>> int_projections_;
#ifdef NOVACLR_BCL_AUDIT
    mutable const ir::Error* sequence_fault_ = nullptr;
#endif

    static OptionalInteger optional_bits(Value value, bool wide, Location site) {
        if (wide) {
            if (value.kind != Kind::NullableNumeric) site.error(3, "invalid nullable Int64 value");
            if (!value.index) return {};
            value.kind = Kind::I64;
            value.index = 0;
            return value.numeric().bits;
        }
        if (value.kind != Kind::NullableInt) site.error(3, "invalid nullable Int32 value");
        if (!value.high) return {};
        return value.bits;
    }

    static Value optional_value(OptionalInteger bits, bool wide) {
        if (!bits) return {0, wide ? Kind::NullableNumeric : Kind::NullableInt};
        return optional_number(Value::from({wide ? Kind::I64 : Kind::I32, *bits}));
    }

    // Nullable integers have no GC references. A deque keeps each array
    // stable if a callback allocates another array during enumeration.
    struct OptionalArray {
        Type type;
        std::vector<OptionalInteger> values;
    };
    std::deque<OptionalArray> optional_arrays_;
    uint32_t optional_count_ = 0;

    Value new_optional_array(Type type, int32_t count, Location site) {
        if (count < 0) site.error(6, "System.OverflowException");
        const auto length = static_cast<uint32_t>(count);
        if (optional_arrays_.size() >= 65536 || length > 1048576 - optional_count_)
            site.error(7, "nullable array storage exhausted");
        optional_arrays_.push_back({type, std::vector<OptionalInteger>(length)});
        optional_count_ += length;
        return {static_cast<uint32_t>(optional_arrays_.size()), Kind::NullableIntegerArray};
    }

    OptionalArray& optional_array(Value array, Location site) {
        if (!array.bits || array.bits > optional_arrays_.size()) site.error(3, "invalid nullable array");
        return optional_arrays_[array.bits - 1];
    }

    OptionalInteger& optional_element(Value array, Type type, uint32_t index, Location site) {
        auto& storage = optional_array(array, site);
        if (storage.type != nullable_integer_array(type)) site.error(3, "wrong nullable array type");
        if (index >= storage.values.size()) site.error(6, "System.IndexOutOfRangeException");
        return storage.values[index];
    }

    struct ArrayIntegers final : OptionalSequenceEnumerator {
        const std::vector<OptionalInteger>& values;
        size_t index = 0;
        explicit ArrayIntegers(const OptionalArray& array) : values(array.values) {}
        bool move_next() override {
            if (index >= values.size()) return false;
            ++index;
            return true;
        }
        OptionalInteger current() const override { return values.at(index - 1); }
        void dispose() override {}
    };

    // The query plan holds the source and delegate roots. Copy handles
    // before any callback, which may append another projection or collect.
    struct ProjectedIntegers final : OptionalSequenceEnumerator {
        std::unique_ptr<linq::IntEnumerator> source;
        std::function<OptionalInteger(int32_t)> selector;
        OptionalInteger item;

        bool move_next() override {
            if (!source->move_next()) return false;
            item = selector(source->current());
            return true;
        }
        OptionalInteger current() const override { return item; }
        void dispose() override { source->dispose(); }
    };

    std::optional<bool> lookup_switch(const std::u16string& name) {
        auto enabled = heap_.switches.find(name);
        if (!enabled.has_value()) {
            const auto data = heap_.domain.data_string(name);
            if (data) enabled = DomainSwitches::parse(strings_.text(data));
        }
        return enabled;
    }

    void attach_sequence_list(SequenceInput& input, uint32_t id) {
        input.list.identity = id;
        input.list.storage = &int_lists_;
        input.list.version = [this, id] { return int_lists_.version(id); };
        input.list.count = [this, id] { return int_lists_.length(id); };
        input.list.item = [this, id](int32_t index) { return int_lists_.item(id, index); };
    }

    void sequence_services(SequenceInput& input, Location site) {
        input.activation = [this, site](const Function* body) {
            if (body) {
                if (frames_.size() >= depth_) site.error(7, "sequence call depth limit");
                sequence_activations_.push_back({frames_.size(), body});
                --depth_;
            } else {
                ++depth_;
                sequence_activations_.pop_back();
            }
        };
        input.raise = [this, site](const SequenceException& fault) {
            auto error = fault.error;
            error.caller_image = site.image ? site.image : plan_.image;
            error.caller_token = site.token;
            error.caller_il = site.il;
            const auto id = exception_id(error.reason, site);
            if (!fault.message.empty() || !fault.parameter.empty()) {
                auto& record = exception_types_.at(id - 1);
                if (!fault.message.empty()) {
                    record.arity = fault.parameter.empty() ? 1 : 2;
                    record.original = strings_.create(fault.message);
                }
                if (!fault.parameter.empty()) record.parameter = strings_.create(fault.parameter);
                record.message = fault.parameter.empty() ? record.original :
                    exception_text(strings_, error.reason, record.original, record.parameter);
            }
#ifdef NOVACLR_BCL_AUDIT
            struct RestoreFault {
                const ir::Error*& current;
                const ir::Error* saved;
                ~RestoreFault() { current = saved; }
            } restore{sequence_fault_, sequence_fault_};
            sequence_fault_ = &error;
#endif
            // A filter observes the live enumerator. Only after selecting
            // the handler can the IL finally dispose or replace the fault.
            throw select(Raised{error, id});
        };
    }

#ifdef NOVACLR_BCL_AUDIT
    static void sequence_edge(const Image& from, const Method& caller, uint32_t il, uint32_t member,
                              const Image& to, const Method& method, const char* event) {
        priority_linked(from.sha256.data(), caller.token, il, member, to.sha256.data(),
                        method.token, method.type.c_str(), method.name.c_str(), event);
    }
#endif

    // A local address names the caller's mutable value, including when a
    // constrained call has been projected into an imported finally block.
    void list_cursor_call(Frame& frame, const Instruction& ins, Location site, const Call& call,
                          const LinkedListCursor& graph, Value receiver) {
        const auto op = static_cast<ListOp>(call.id);
        const bool open = op == ListOp::GetEnumerator;
        if (frames_.size() >= depth_) site.error(7, "list cursor depth limit");
        if (open ? (receiver.kind != Kind::IntList && receiver.kind != Kind::Null) || ins.constraint ||
                   (ins.op != 0x28 && ins.op != 0x6f)
                 : receiver.kind != Kind::IntListEnumeratorAddress || !receiver.frame ||
                   ins.op != (ins.constraint ? 0x6fu : 0x28u) || (ins.constraint && op != ListOp::Dispose))
            site.error(3, "invalid linked list cursor receiver");
        if (op == ListOp::MoveNext && receiver.read_only) site.error(5, "readonly list cursor");
        Value created{receiver.bits, Kind::IntListEnumerator};
        auto& value = open ? created : slot(receiver, site);
        if (value.kind != Kind::IntListEnumerator) site.error(3, "invalid list cursor value");
        LinkedListCursor::Fields fields{value.high, value.index, value.count, value.bits != 0};
        SequenceInput input;
        input.source = SpanSource::List;
        attach_sequence_list(input, value.bits);
        sequence_services(input, site);
        LinkedSequence::Audit audit = nullptr;
#ifdef NOVACLR_BCL_AUDIT
        audit = sequence_edge;
        const auto& method = graph.entry(call.id);
        // The actual callvirt follows the constrained prefix. Projection
        // keys in the execution plan never identify a metadata operand.
        auto original = ins;
        original.operand = call.method;
        if (ins.constraint) original.il += 6;
        linked_event(frame, original, graph.image(), method, "enter");
        const auto finish = [&](bool failed) {
            linked_event(frame, original, graph.image(), method, failed ? "unwind" : "return");
            priority_trace(method.type.c_str(), method.name.c_str(), site.token, original.il,
                           failed ? 0x20001u : 0x20000u, method.token);
        };
        try {
#endif
            const auto depth = depth_ - static_cast<uint32_t>(frames_.size());
            const auto result = graph.invoke(call.id, fields, input, remaining_, depth, audit);
            if (open || op == ListOp::MoveNext) {
                value.high = fields.version;
                value.index = fields.index;
                value.count = fields.current;
            }
            if (open) frame.stack.push_back(created);
            else if (op != ListOp::Dispose) frame.stack.push_back({result});
#ifdef NOVACLR_BCL_AUDIT
        } catch (...) {
            finish(true);
            throw;
        }
        finish(false);
#endif
    }

    bool sequence_receiver(const LinkedSequence& graph, const std::vector<Value>& args,
                           std::optional<SequencePartition>& partition, Location site) {
        const auto source = args.at(0);
        if (!source.bits || source.kind == Kind::Array) return true;
        // The verifier has checked the complete local interface set. Other
        // deferred queries may implement Iterator<T>.GetCount overrides.
        if (graph.counts() && !graph.checks_presence())
            return source.kind == Kind::Object || source.kind == Kind::IntList;
        const bool element = graph.index_kind() != Kind::Void;
        if ((element || graph.is_contains() || graph.is_slice()) && source.kind == Kind::Object) return true;
        if (graph.projects()) {
            if (source.kind == Kind::IntList) return true;
            if (source.kind != Kind::IntEnumerable) return false;
            const auto parent = int_projections_.find(source.bits);
            if (parent != int_projections_.end()) return graph.accepts_filter(*parent->second);
            if (!graph.is_slice()) return false;
            const auto node = int_queries_.get(source.bits);
            const bool repeat = node.op == LinqOp::Repeat;
            if (!repeat && node.op != LinqOp::Range) return false;
            const auto count = Value::from(node.argument);
            const auto first = Value::from(node.source);
            if (first.kind != Kind::I32 || count.kind != Kind::I32 || !count.bits)
                site.error(3, "invalid generated sequence");
            partition = SequencePartition{repeat, first.bits, repeat ? count.bits : first.bits + count.bits};
            return true;
        }
        // TryGetLast tests OrderedIterator and IList before enumeration.
        // Admit only receivers whose actual interface set is represented.
        if (!graph.indexed() && !graph.is_contains()) return true;
        if (source.kind == Kind::Object || source.kind == Kind::IntList) return true;
        if (source.kind != Kind::IntEnumerable) return false;
        const auto projection = int_projections_.find(source.bits);
        if (projection != int_projections_.end()) {
            if (graph.is_contains()) return graph.accepts_contains(*projection->second);
            return !element && (graph.has_predicate() || graph.accepts_first(*projection->second) ||
                                graph.accepts_single(*projection->second));
        }
        if (!element && !graph.has_predicate() && !graph.checks_presence() &&
            !graph.single_lookup() && !graph.is_contains()) return false;
        const auto node = int_queries_.get(source.bits);
        const bool repeat = node.op == LinqOp::Repeat;
        if (!repeat && node.op != LinqOp::Range) return false;
        const auto count = Value::from(node.argument);
        const auto first = Value::from(node.source);
        if (first.kind != Kind::I32 || count.kind != Kind::I32 || !count.bits)
            site.error(3, "invalid generated sequence");
        // Any and Contains can inspect a generator without walking it.
        if (count.bits > (1u << 20) && (element || graph.single_lookup() ||
                                       (graph.has_predicate() && args.at(1).bits)))
            site.error(7, "generated sequence limit");
        // The end of a range containing Int32.MaxValue wraps in the CLI field.
        partition = SequencePartition{repeat, first.bits, repeat ? count.bits : first.bits + count.bits};
        return true;
    }

    // Own all managed roots and the revocable read-only view on the host
    // frame. No address escapes the lifetime of the original argument.
    void sequence_call(Frame& frame, const Instruction& ins, Location site, const LinkedSequence& graph,
                       const std::vector<Value>& args, const std::optional<SequencePartition>& partition) {
        if (frames_.size() >= depth_) site.error(7, "sequence call depth limit");
        if (args.size() != graph.entry().parameter_count || args.empty()) site.error(3, "invalid sequence call");
        CallbackFrame operation(callbacks_, {}, args);
        const auto arg = args.front();
        std::optional<IntReadSpan> view;
        std::optional<SpanView> list_window;
        LongSequenceView long_view;
        SequenceInput input;
        input.partition = partition;
        input.list_store = &int_lists_;
        input.array_store = &storage_;
        input.caller_plan = &plan_;
        input.array_statics = state_.arrays.get();
        if (graph.is_contains() || graph.is_slice()) {
            if (args.at(1).kind != Kind::I32) site.error(3, "wrong sequence integer argument");
            input.argument = args[1].integer();
        }
        if (graph.index_kind() != Kind::Void) {
            if (args.at(1).kind != graph.index_kind()) site.error(3, "wrong sequence index");
            input.index = args[1].bits;
        }
        if (graph.takes_default()) {
            if (args.back().kind != Kind::I32) site.error(3, "invalid sequence default value");
            input.default_value = args.back().integer();
        }
#ifdef NOVACLR_BCL_AUDIT
        SequenceServiceSite callback_site;
        if (arg.kind == Kind::Object || arg.kind == Kind::IntEnumerable || arg.kind == Kind::QueryNumbers ||
            graph.has_selector() || graph.nullable() || graph.is_contains() || graph.is_slice())
            input.callback_site = &callback_site;
#endif
        if (graph.writes_count()) {
            const auto address = args.at(1);
            if (address.kind != Kind::ByRef || address.read_only) site.error(3, "invalid count result address");
            input.store_count = [&, address](int32_t count) { write(address, Value::number(count), site); };
        }
        const auto attach_user_object = [&](Value obj, bool want_contains, bool want_indexed) {
            const auto* slots = local_cursor::find(plan_, storage_.type(obj.bits));
            if (!slots) site.error(3, "unbound element cursor");
            if (want_contains && slots->count(local_cursor::Contains)) {
                const auto target = slots->at(local_cursor::Contains);
                input.collection_contains = [&, obj, target](int32_t needle) {
                    Storage::CallbackRoot root(storage_, obj.bits);
                    const auto value = sequence_callback(target, {obj, Value::number(needle)}, site,
                                                         input.callback_site);
                    if (value.kind != Kind::I32) site.error(3, "wrong collection contains");
                    return value.integer();
                };
            }
            if (want_indexed && slots->count(local_cursor::Count) &&
                (!graph.single_lookup() || slots->count(local_cursor::Item))) {
                const auto getter = slots->at(local_cursor::Count);
                input.collection_count = [&, obj, getter] {
                    Storage::CallbackRoot root(storage_, obj.bits);
                    const auto value = sequence_callback(getter, {obj}, site, input.callback_site);
                    if (value.kind != Kind::I32) site.error(3, "wrong collection count");
                    return value.integer();
                };
            }
            if (want_indexed && !graph.counts() && slots->count(local_cursor::Item)) {
                const auto getter = slots->at(local_cursor::Item);
                input.collection_item = [&, obj, getter](int32_t index) {
                    Storage::CallbackRoot root(storage_, obj.bits);
                    const auto value = sequence_callback(getter, {obj, Value::number(index)}, site,
                                                         input.callback_site);
                    if (value.kind != Kind::I32) site.error(3, "wrong list item");
                    return value.integer();
                };
            }
        };
        if (arg.kind == Kind::Object && arg.bits) {
            if (graph.is_contains()) {
                attach_user_object(arg, true, false);
            } else if (graph.is_slice()) {
                attach_user_object(arg, false, true);
            } else if (graph.index_kind() != Kind::Void || graph.counts() || graph.single_lookup()) {
                attach_user_object(arg, false, true);
            }
        }
        // All three delegates enter through the actual Func.Invoke site. Copy
        // only handles so a nested query or GC cannot invalidate the caller.
        const auto listener = [&](Value fn) {
            if (fn.kind != Kind::Delegate || !fn.bits) site.error(3, "invalid sequence delegate");
            return [&, fn](int32_t item) {
                return invoke_delegate(fn, {Value::number(item)}, site, input.callback_site);
            };
        };
        const auto scalar = [&](Value fn) {
            return [&, call = listener(fn)](int32_t item) {
                const auto result = call(item);
                if (result.kind != Kind::I32) site.error(3, "invalid sequence delegate result");
                return result.integer();
            };
        };
        const auto projector = [&](Value fn) {
            return [&, call = listener(fn)](int32_t item) -> OptionalInteger {
                const auto result = call(item);
                if (graph.nullable()) return optional_bits(result, graph.wide(), site);
                const auto floating = graph.floating_selector();
                const auto expected = floating != Kind::Void ? floating : graph.wide() ? Kind::I64 : Kind::I32;
                if (result.kind != expected) site.error(3, "wrong projection element");
                return result.numeric().bits;
            };
        };
        // Keep handles in the projection table, never in the immutable IL
        // graph. Rebuild the borrowed accessors on each call and reentry.
        const auto attach_array = [&](Value array) {
            if (array.kind != Kind::Array || !array.bits) site.error(3, "invalid projection array");
            input.array_id = array.bits;
            input.array_length = static_cast<uint32_t>(storage_.length(array.bits));
            input.array_item = [this, array](uint32_t index) {
                return storage_.element(array.bits, static_cast<int32_t>(index));
            };
        };
        input.statics = &heap_.sequence_statics;
        input.thread_id = [] { return AppDomainState::managed_thread_id(); };
        input.lookup_switch = [this](const std::u16string& name) { return lookup_switch(name); };
        Value backing_root{};
        const auto attach_source = [&](Value source) {
            while (source.kind == Kind::IntEnumerable) {
                const auto found = int_projections_.find(source.bits);
                if (found == int_projections_.end()) site.error(3, "invalid upstream sequence");
                if (graph.projects() && !input.upstream) input.upstream = found->second;
                const auto node = int_queries_.get(source.bits);
                if (node.op == LinqOp::Where || node.op == LinqOp::Select) {
                    input.listeners.push_back({node.op == LinqOp::Where, scalar(Value::from(node.argument))});
                } else if (node.op != LinqOp::Skip && node.op != LinqOp::Take) {
                    site.error(3, "unexpected projection");
                }
                const auto parent = Value::from(node.source);
                if (parent.kind == Kind::IntEnumerable && parent.bits >= source.bits)
                    site.error(3, "cyclic projection");
                source = parent;
            }
            std::reverse(input.listeners.begin(), input.listeners.end());
            backing_root = source;
            if (source.kind == Kind::IntList && source.bits) {
                // Preserve list identity and obtain fresh storage at the actual
                // field loads. Nothing borrowed here survives a callback or GC.
                const uint32_t id = source.bits;
                attach_sequence_list(input, id);
                input.enumerate = [&, source] { return sequence_query(source, site).enumerate(); };
            } else if (source.kind == Kind::Object && source.bits) {
                attach_user_object(source, false, true);
                if (!input.collection_item) {
                    input.enumerate = [&, source] {
                        return local_int_enumerate<linq::IntEnumerator>(source, site, input.callback_site, true);
                    };
                }
            } else {
                attach_array(source);
                input.enumerate = [&, source] { return sequence_query(source, site).enumerate(); };
            }
        };
        if (graph.projects()) {
            if (arg.bits && !partition) attach_source(arg);
            if (!graph.is_slice() && args[1].bits) {
                if (graph.has_predicate()) input.predicate = scalar(args[1]);
                else input.optional_selector = projector(args[1]);
            }
        } else if ((!graph.has_selector() || !graph.nullable() || graph.returns_double()) && arg.bits) {
            if (arg.kind == Kind::Array && (graph.indexed() || graph.is_contains())) {
                attach_array(arg);
            } else if (arg.kind == Kind::IntList &&
                       (graph.has_selector() || graph.indexed() || graph.long_count() || graph.is_contains())) {
                attach_source(arg);
            } else if (arg.kind == Kind::QueryNumbers) {
                if (arg.bits > numeric_projections_.size()) site.error(3, "invalid numeric sequence");
                const auto& item = numeric_projections_[arg.bits - 1];
                if (item.projection) {
                    input.projection = item.projection;
                    attach_source(item.source);
                    input.optional_selector = projector(item.selector);
                } else if (!graph.nullable()) site.error(3, "unbound wide projection");
            } else if (arg.kind == Kind::IntEnumerable) {
                const auto found = int_projections_.find(arg.bits);
                if (found != int_projections_.end()) {
                    input.projection = found->second;
                    attach_source(arg);
                    if (LinkedSequence::projection_empty(*input.projection) && !input.array_id) {
                        input.array_id = storage_.empty_array();
                    }
                }
            }
        }
        if (graph.nullable() && !graph.has_selector()) {
            if (!input.projection) input.enumerate_optional = [&]() -> std::unique_ptr<OptionalSequenceEnumerator> {
                if (arg.kind == Kind::NullableIntegerArray) {
                    const auto& array = optional_array(arg, site);
                    if (array.type.token != (graph.wide() ? 10u : 8u)) site.error(3, "wrong nullable sequence width");
                    return std::make_unique<ArrayIntegers>(array);
                }
                if (arg.kind != Kind::QueryNumbers || !arg.bits || arg.bits > numeric_projections_.size())
                    site.error(3, "invalid nullable sequence");
                const auto projection = numeric_projections_[arg.bits - 1];
                auto values = std::make_unique<ProjectedIntegers>();
                values->source = sequence_query(projection.source, site).enumerate();
                values->selector = projector(projection.selector);
                return values;
            };
        } else if (!graph.projects() && graph.has_selector() && args[1].bits) {
            // LongCount returns Int64 but still calls a Boolean predicate.
            if (graph.nullable() || graph.floating_selector() != Kind::Void ||
                (graph.wide() && !graph.has_predicate()))
                input.optional_selector = projector(args[1]);
            else input.selector = scalar(args[1]);
        }
        input.is_null = !arg.bits;
        const Value span_target = backing_root.bits ? backing_root : arg;
        if (span_target.kind == Kind::Array || span_target.kind == Kind::LongArray) input.source = SpanSource::Array;
        if (span_target.kind == Kind::IntList) input.source = SpanSource::List;
        input.borrow = [&](SpanSource kind) -> const SpanView& {
            if (view || list_window) site.error(3, "duplicate sequence borrow");
            if (kind == SpanSource::List && input.projection && input.list.identity &&
                input.list.storage == &int_lists_ &&
                (graph.accepts_first(*input.projection) || graph.accepts_contains(*input.projection))) {
                list_window = LinkedSequence::projection_skip_take_list(*input.projection)
                    ? int_lists_.array_span(input.list.identity, 0, int_lists_.length(input.list.identity), true)
                    : graph.list_filter_span(int_lists_, input.list.identity, remaining_);
                return *list_window;
            }
            if (kind != input.source) site.error(3, "invalid sequence borrow");
            if (kind == SpanSource::List && graph.has_predicate()) {
                // TryGetSpan over a concrete List<T> exposes the current
                // array and length. In-place writes remain visible. On
                // growth, the existing array view retains the original storage.
                if (span_target.kind != Kind::IntList || !span_target.bits) site.error(3, "invalid predicate source");
                list_window = int_lists_.array_span(span_target.bits, 0, int_lists_.length(span_target.bits), true);
                return *list_window;
            }
            view.emplace(storage_, int_lists_, span_target.kind, span_target.bits);
            return view->view();
        };
        input.borrow_long = [&](SpanSource kind) -> const LongSequenceView& {
            if (long_view.get || kind != SpanSource::Array || arg.kind != Kind::LongArray)
                site.error(3, "invalid wide sequence borrow");
            long_view.length = array_views_.long_length(arg.bits);
            long_view.get = [&](uint32_t index) { return array_views_.read_long(arg.bits, index); };
            return long_view;
        };
        input.enumerate_long = [&] {
            return local_int_enumerate<LongSequenceEnumerator>(arg, site, input.callback_site);
        };
        if (!input.enumerate && !input.collection_item && !(graph.counts() && input.collection_count)) input.enumerate = [&] {
            if (arg.kind == Kind::Object)
                return local_int_enumerate<linq::IntEnumerator>(arg, site, input.callback_site, true);
            return sequence_query(sequence_source(arg, site), site, input.callback_site).enumerate();
        };
        sequence_services(input, site);
        LinkedSequence::Audit audit = nullptr;
#ifdef NOVACLR_BCL_AUDIT
        const auto& root = graph.entry();
        linked_event(frame, ins, graph.image(), root, "enter");
        audit = sequence_edge;
        const auto finish = [&](const char* event, uint32_t status) {
            linked_event(frame, ins, graph.image(), root, event);
            priority_trace(root.type.c_str(), root.name.c_str(), site.token, ins.il, status, root.token);
        };
#else
        (void)ins;
#endif
        OptionalInteger value;
        std::shared_ptr<SequenceProjection> projection;
        try {
            const auto depth = depth_ - static_cast<uint32_t>(frames_.size());
            if (graph.projects()) {
                if ((graph.nullable() || graph.wide()) && numeric_projections_.size() >= 65536)
                    site.error(7, "numeric projection limit");
                projection = graph.project(input, remaining_, depth, audit);
            } else value = graph.invoke_optional(input, remaining_, depth, audit);
        } catch (const linq::QueryError& error) {
#ifdef NOVACLR_BCL_AUDIT
            finish("unwind", 0x20001u);
#endif
            site.error(6, error.type);
        } catch (...) {
#ifdef NOVACLR_BCL_AUDIT
            finish("unwind", 0x20001u);
#endif
            throw;
        }
#ifdef NOVACLR_BCL_AUDIT
        finish("return", 0x20000u);
#endif
        if (projection && graph.is_slice()) {
            SequencePartition created{};
            if (LinkedSequence::projection_empty(*projection)) {
                frame.stack.push_back({storage_.empty_array(), Kind::Array});
            } else if (LinkedSequence::projection_passthrough(*projection)) {
                frame.stack.push_back(arg);
            } else if (LinkedSequence::projection_partition(*projection, created)) {
                const auto count = created.repeat ? created.end_or_count : (created.end_or_count - created.first);
                const auto id = int_queries_.create(created.repeat ? LinqOp::Repeat : LinqOp::Range,
                                                    Value::number(static_cast<int32_t>(created.first)).numeric(),
                                                    Value::number(static_cast<int32_t>(count)).numeric());
                frame.stack.push_back({id, Kind::IntEnumerable});
            } else {
                const auto op = graph.is_skip() ? LinqOp::Skip : LinqOp::Take;
                const auto id = int_queries_.create(op, arg.numeric(), args[1].numeric());
                int_projections_.emplace(id, std::move(projection));
                frame.stack.push_back({id, Kind::IntEnumerable});
            }
        } else if (projection && !graph.nullable() && !graph.wide()) {
            const auto op = graph.has_predicate() ? LinqOp::Where : LinqOp::Select;
            const auto id = int_queries_.create(op, arg.numeric(), args[1].numeric());
            int_projections_.emplace(id, std::move(projection));
            frame.stack.push_back({id, Kind::IntEnumerable});
        } else if (projection) {
            numeric_projections_.push_back({arg, args[1], std::move(projection)});
            frame.stack.push_back({static_cast<uint32_t>(numeric_projections_.size()), Kind::QueryNumbers});
        } else if (graph.nullable() && graph.returns_double()) {
            frame.stack.push_back(value ? optional_number(Value::from({Kind::F64, *value}))
                                        : Value{0, Kind::NullableNumeric});
        } else if (graph.nullable()) frame.stack.push_back(optional_value(value, graph.wide()));
        else if (graph.floating_selector() != Kind::Void)
            frame.stack.push_back(Value::from({graph.floating_selector(), value.value()}));
        else if (graph.returns_double()) frame.stack.push_back(Value::from({Kind::F64, value.value()}));
        else frame.stack.push_back(Value::from({graph.wide() ? Kind::I64 : Kind::I32, value.value()}));
    }
