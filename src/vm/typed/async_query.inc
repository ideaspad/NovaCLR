    // Only the closed Int32 producers in async_query_bind.inc reach this
    // path. Their MoveNextAsync completes inline, including when passed a
    // pre-canceled token. External async sources are rejected by the verifier.
    Value async_query(const Call& call, LinqOp op, const std::vector<Value>& args, Location site) {
        for (size_t i = 0; i < args.size(); ++i) {
            const auto kind = call.signature.parameters[i].kind;
            if (kind == Kind::IntEnumerable && !args[i].bits) {
                if (op >= LinqOp::Join && op <= LinqOp::RightJoin)
                    null_serialization_argument(i ? "inner" : "outer", site);
                const bool pair = args.size() > 1 && call.signature.parameters[1].kind == Kind::IntEnumerable;
                null_serialization_argument(pair ? (i ? "second" : "first") : "source", site);
            }
            // A null literal can be emitted without a Func TypeSpec. In
            // that case terminal_part binds the parameter as null-only.
            const bool join = op >= LinqOp::Join && op <= LinqOp::RightJoin;
            const bool by = op >= LinqOp::DistinctBy && op <= LinqOp::ExceptBy;
            const bool comparer = op == LinqOp::Min || op == LinqOp::Max || op == LinqOp::Distinct ||
                op == LinqOp::SequenceEqual || op == LinqOp::Contains ||
                op == LinqOp::Order || op == LinqOp::OrderDescending ||
                (op >= LinqOp::Union && op <= LinqOp::Except) ||
                (i == 2 && (op == LinqOp::MinBy || op == LinqOp::MaxBy || op == LinqOp::DistinctBy ||
                            op >= LinqOp::OrderBy)) ||
                (by && i == 3) || (join && i == 5);
            if ((kind == Kind::Delegate || (kind == Kind::Null && !comparer)) && !args[i].bits) {
                if (op == LinqOp::Aggregate || op == LinqOp::AggregateSeed || op == LinqOp::AggregateResult)
                    null_serialization_argument(i == 3 ? "resultSelector" : "func", site);
                if (op == LinqOp::MinBy || op == LinqOp::MaxBy ||
                    (op >= LinqOp::DistinctBy && op <= LinqOp::ExceptBy) || op >= LinqOp::OrderBy)
                    null_serialization_argument("keySelector", site);
                if (op >= LinqOp::Join && op <= LinqOp::RightJoin)
                    null_serialization_argument(i == 2 ? "outerKeySelector" : i == 3 ? "innerKeySelector" : "resultSelector", site);
                if (op == LinqOp::Zip) null_serialization_argument("resultSelector", site);
                const bool select = op == LinqOp::Select || op == LinqOp::SelectIndexed;
                null_serialization_argument(select ? "selector" : "predicate", site);
            }
        }
        if (op == LinqOp::Range || op == LinqOp::Repeat || op == LinqOp::Sequence) {
            const auto start = args[0].integer();
            const auto count = args[1].integer();
            const char16_t* key = nullptr;
            if (op == LinqOp::Sequence) {
                const auto step = args[2].integer();
                if (start != count && step == 0) key = u"step";
                else if (start != count && ((start < count) != (step > 0))) key = u"endInclusive";
            } else if (count < 0 || (op == LinqOp::Range && int64_t{start} + count - 1 > INT32_MAX)) {
                key = u"count";
            }
            if (key) {
                constexpr auto reason = "System.ArgumentOutOfRangeException";
                const auto id = exception_id(reason, site);
                auto& record = exception_types_.at(id - 1);
                record.parameter = strings_.create(key);
                record.message = exception_text(strings_, reason, 0, record.parameter);
                throw Raised{{6, site.token, site.il, reason}, id};
            }
        }
        if (call.signature.result.kind != Kind::ValueTaskInt)
            return query_array(call, args, site, true);
        return run_async_query(op, call.signature.result, site, [&] {
            const std::vector<Value> inputs(args.begin(), args.end() - 1);
            return query_array(call, inputs, site, true).bits;
        });
    }

    template<class Pull>
    Value run_async_query(LinqOp op, Type output, Location site, Pull pull) {
        // Asynchronous terminals validate arguments synchronously but store
        // enumeration failures in the returned ValueTask. Caller filters
        // must not see those failures until the result is observed.
        struct Restore {
            size_t& floor;
            size_t& visible;
            size_t prior;
            size_t prior_visible;
            ~Restore() { floor = prior; visible = prior_visible; }
        } restore{search_floor_, comparison_floor_, search_floor_, comparison_floor_};
        if (search_floor_ == comparison_floor_) comparison_floor_ = frames_.size();
        search_floor_ = frames_.size();
        uint32_t fault = 0;
        try {
            return {pull(), Kind::ValueTaskInt, output.token};
        } catch (const Raised& raised) {
            fault = raised.id;
        } catch (const linq::QueryError& error) {
            fault = exception_id(error.type, site);
        } catch (const StorageError& error) {
            if (error.status != 6) throw;
            fault = exception_id(error.reason, site);
        } catch (const ir::Error& error) {
            if (error.status != 6) throw;
            fault = exception_id(error.reason, site);
            if (op == LinqOp::ElementAt && std::string_view(error.reason) == "System.ArgumentOutOfRangeException") {
                auto& record = exception_types_.at(fault - 1);
                record.parameter = strings_.create(u"index");
                record.message = exception_text(strings_, error.reason, 0, record.parameter);
            }
        }
        const bool canceled = is_cancellation_error(fault);
        const auto child = task_values_.pending();
        if (!task_values_.complete(child, 0, fault, canceled, canceled ? cancellation_token(fault) : 0))
            site.error(3, "invalid asynchronous query completion");
        Value result{child, Kind::ValueTaskInt, output.token};
        result.high = 1;
        return result;
    }

    struct AsyncCursor {
        Value source;
        std::unique_ptr<linq::IntEnumerator> elements;
        int32_t current = 0;
        bool busy = false;
        bool finished = false;

        void close() {
            current = 0;
            finished = true;
            source = {};
            if (auto active = std::move(elements)) active->dispose();
        }
    };

    Value async_cursor(const Call& call, Value receiver, const std::vector<Value>& args, Location site) {
        site.nonnull(receiver);
        const auto op = static_cast<LinqOp>(call.id);
        if (op == LinqOp::AsyncOpen) {
            if (async_cursors_.size() >= 65536) site.error(7, "async cursor limit");
            // Open only captures the source. Enumerating a live collection
            // and all user callbacks are deferred to the first MoveNextAsync.
            const auto source = sequence_source(receiver, site);
            async_cursors_.emplace_back();
            async_cursors_.back().source = source;
            return {static_cast<uint32_t>(async_cursors_.size()), Kind::AsyncCursor};
        }
        if (receiver.kind != Kind::AsyncCursor || receiver.bits > async_cursors_.size())
            site.error(3, "invalid async cursor");
        auto& cursor = async_cursors_.at(receiver.bits - 1);
        if (op == LinqOp::AsyncCurrent) return Value::number(cursor.current);
        if (cursor.busy) site.error(6, "System.NotSupportedException");
        CallbackFrame operation(callbacks_, receiver, args);
        struct Restore {
            bool& busy;
            ~Restore() { busy = false; }
        } restore{cursor.busy};
        cursor.busy = true;
        return run_async_query(op, call.signature.result, site, [&]() -> uint32_t {
            if (cursor.finished) return 0;
            if (op == LinqOp::AsyncDispose) {
                cursor.close();
                return 0;
            }
            try {
                if (!cursor.elements) cursor.elements = sequence_query(cursor.source, site).enumerate();
                if (cursor.elements->move_next()) {
                    cursor.current = cursor.elements->current();
                    return 1;
                }
            } catch (...) {
                cursor.close();
                throw;
            }
            cursor.close();
            return 0;
        });
    }
