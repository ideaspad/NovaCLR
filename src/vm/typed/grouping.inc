    // Keep materialized Int32 groups in the ordinary query arena. The query
    // handle is their reference identity; its argument holds the key.
    struct GroupSet {
        std::map<int32_t, size_t> positions;
        std::vector<uint32_t> entries;
    };
    std::map<uint32_t, GroupSet> lookup_groups_;

    GroupSet build_groups(Value source, Value key, Value selector, Location site) try {
        GroupSet groups;
        std::vector<std::vector<int32_t>> values;
        auto query = sequence_query(source, site);
        uint32_t total = 0;
        query.for_each([&](int32_t n) {
            if (++total > (1u << 20)) site.error(7, "grouped sequence limit");
            const auto k = invoke_delegate(key, {Value::number(n)}, site).integer();
            const auto position = groups.positions.emplace(k, values.size());
            if (position.second) {
                if (values.size() >= 4096) site.error(7, "group count limit");
                values.emplace_back();
            }
            const auto item = selector.bits ? invoke_delegate(selector, {Value::number(n)}, site).integer() : n;
            values[position.first->second].push_back(item);
            return true;
        });
        // Key order and element order both follow the first enumeration.
        groups.entries.resize(values.size());
        for (const auto& entry : groups.positions) {
            const auto data = int_lists_.materialize(std::move(values[entry.second]));
            groups.entries[entry.second] =
                int_queries_.create(LinqOp::AsEnumerable, data, Value::number(entry.first).numeric());
        }
        return groups;
    } catch (const linq::QueryError& error) {
        site.error(6, error.type);
    }

    Value grouping_call(const Call& call, Value receiver, const std::vector<Value>& args, Location site) {
        CallbackFrame frame(callbacks_, receiver, args);
        const auto op = static_cast<grouping::Op>(call.id);
        if (call.signature.instance) {
            site.nonnull(receiver);
            if (op == grouping::Key) return Value::from(int_queries_.get(receiver.bits).argument);
            const auto& lookup = lookup_groups_.at(receiver.bits);
            if (op == grouping::Count) return Value::number(static_cast<int32_t>(lookup.entries.size()));
            const auto it = lookup.positions.find(args.at(0).integer());
            if (op == grouping::Contains) return Value::number(it != lookup.positions.end());
            if (it == lookup.positions.end()) return {storage_.empty_array(), Kind::Array};
            return {lookup.entries[it->second], Kind::IntEnumerable};
        }
        const auto source = sequence_source(args.at(0), site);
        if (op <= grouping::DeferredProjected) {
            const bool project = op == grouping::CreateProjected || op == grouping::DeferredProjected;
            for (size_t i = 1; i <= (project ? 2u : 1u); ++i) {
                const auto callback = args.at(i);
                if (!callback.bits) site.error(6, "System.ArgumentNullException");
                if (callback.kind != Kind::Delegate || delegates_.type(callback.bits) != call.signature.parameters[i].token)
                    site.error(3, "invalid grouping delegate");
            }
            const auto key = args.at(1);
            const auto selector = project ? args.at(2) : Value{};
            if (op == grouping::Deferred || op == grouping::DeferredProjected)
                return {int_queries_.create(LinqOp::AsEnumerable, source.numeric(), key.numeric(), selector.numeric()),
                        Kind::IntEnumerable};
            auto groups = build_groups(source, key, selector, site);
            const auto id = int_queries_.create(LinqOp::AsEnumerable, {}, {});
            lookup_groups_.emplace(id, std::move(groups));
            return {id, Kind::IntEnumerable};
        }
        const auto lookup = lookup_groups_.find(source.bits);
        GroupSet current;
        if (lookup == lookup_groups_.end()) {
            const auto node = int_queries_.get(source.bits);
            current = build_groups(Value::from(node.source), Value::from(node.argument), Value::from(node.second), site);
        }
        const auto& entries = lookup == lookup_groups_.end() ? current.entries : lookup->second.entries;
        if (op == grouping::Any) return Value::number(!entries.empty());
        if (op == grouping::GroupCount) return Value::number(static_cast<int32_t>(entries.size()));
        if (op == grouping::ElementAt || op == grouping::ElementAtOrDefault) {
            const auto index = args.at(1).bits;
            if (index < entries.size()) return {entries[index], Kind::IntEnumerable};
            if (op == grouping::ElementAt) site.error(6, "System.ArgumentOutOfRangeException");
            return {0, Kind::IntEnumerable};
        }
        if (entries.empty()) {
            if (op < grouping::FirstOrDefault) site.error(6, "System.InvalidOperationException");
            return {0, Kind::IntEnumerable};
        }
        if ((op == grouping::Single || op == grouping::SingleOrDefault) && entries.size() != 1)
            site.error(6, "System.InvalidOperationException");
        const bool last = op == grouping::Last || op == grouping::LastOrDefault;
        return {last ? entries.back() : entries.front(), Kind::IntEnumerable};
    }
