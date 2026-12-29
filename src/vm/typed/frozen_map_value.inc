uint32_t empty_frozen_set_ = 0;
uint32_t empty_frozen_map_ = 0;
std::map<uint32_t, uint32_t> frozen_arrays_;

Value frozen_empty(uint32_t family, Location site) {
    auto& id = family == map_frozen_set ? empty_frozen_set_ : empty_frozen_map_;
    if (!id) id = map_owner(family, 0, site);
    return {id, Kind::IntMap};
}

std::vector<int32_t> frozen_source(Value source, Location site) {
    if (source.kind == Kind::ReadOnlySpan || source.kind == Kind::Span) {
        const auto view = borrowed_view(source, site);
        if (view.length > (1u << 20)) site.error(7, "frozen span element budget exhausted");
        std::vector<int32_t> result;
        result.reserve(view.length);
        for (uint32_t i = 0; i < view.length; ++i) result.push_back(view.get(i));
        return result;
    }
    if (!source.bits) site.error(6, "System.ArgumentNullException");
    if (source.kind == Kind::IntMap) {
        const auto& handle = maps_.at(source.bits - 1);
        const auto& state = maps_.at(handle.root - 1);
        const bool values = map_projection(handle.family) == 7;
        std::vector<int32_t> result;
        result.reserve(state.count());
        for (const auto& item : state.entries)
            if (item.live) result.push_back(values ? item.value : item.key);
        return result;
    }
    try {
        return sequence_query(sequence_source(source, site), site).to_array();
    } catch (const linq::QueryError& error) {
        site.error(6, error.type);
    }
}

Value frozen_make(const Call& call, const std::vector<Value>& args, Location site) {
    CallbackFrame operation(callbacks_, {}, args);
    const auto family = call.owner.token;
    const bool set = family == map_frozen_set;
    const auto input = args[call.signature.parameters.front().kind == Kind::IntComparer ? 1 : 0];
    for (size_t i = 0; i < args.size(); ++i) {
        const auto type = call.signature.parameters[i];
        const auto value = args[i];
        if (type.kind == Kind::IntComparer && value.bits && value.bits != 2)
            site.error(5, "unsupported frozen collection comparer");
        if (type.kind == Kind::Delegate || type.kind == Kind::Null) {
            if (!value.bits) site.error(6, "System.ArgumentNullException");
            if (value.kind != Kind::Delegate || delegates_.type(value.bits) != type.token)
                site.error(3, "invalid frozen dictionary selector");
        }
    }
    const bool select = static_cast<MapOp>(call.id) == MapOp::FreezeSelect;
    if (!select && input.kind == Kind::IntMap && input.bits && maps_.at(input.bits - 1).family == family)
        return input;
    std::map<int32_t, int32_t> items;
    if (set || select) {
        const auto values = frozen_source(input, site);
        if (values.size() > (1u << 20)) site.error(7, "frozen sequence budget exhausted");
        for (const auto value : values) {
            const auto key = set ? value : invoke_delegate(args[1], {Value::number(value)}, site).integer();
            const auto mapped = select && args.size() == 4 ?
                invoke_delegate(args[2], {Value::number(value)}, site).integer() : value;
            if (!items.emplace(key, mapped).second && !set) site.error(6, "System.ArgumentException");
        }
    } else {
        if (!input.bits) site.error(6, "System.ArgumentNullException");
        const auto& entries = input.kind == Kind::IntPairArray ? pair_arrays_.at(input.bits - 1) :
            maps_.at(maps_.at(input.bits - 1).root - 1).entries;
        // The pair overload keeps the last value for a repeated key.
        for (const auto& pair : entries) if (pair.live) items[pair.key] = pair.value;
    }
    if (items.empty()) return frozen_empty(family, site);
    const auto id = map_owner(family, 0, site);
    auto& state = maps_.at(id - 1);
    map_reserve(state, static_cast<uint32_t>(items.size()), site);
    for (const auto& item : items) state.entries.push_back({item.first, item.second});
    state.reindex(0);
    return {id, Kind::IntMap};
}

Value frozen_relation(MapOp op, const MapState& state, Value source, Location site) {
    const auto values = frozen_source(source, site);
    if (values.size() > (1u << 20)) site.error(7, "frozen sequence budget exhausted");
    std::map<int32_t, bool> seen;
    uint32_t common = 0;
    for (const auto value : values)
        if (seen.emplace(value, true).second && state.find(value) >= 0) ++common;
    const bool subset = common == state.count();
    const bool superset = common == seen.size();
    switch (op) {
    case MapOp::Subset: return Value::number(subset);
    case MapOp::Superset: return Value::number(superset);
    case MapOp::ProperSubset: return Value::number(subset && !superset);
    case MapOp::ProperSuperset: return Value::number(superset && !subset);
    case MapOp::SetEqual: return Value::number(subset && superset);
    case MapOp::Overlaps: return Value::number(common != 0);
    default: site.error(3, "invalid frozen set comparison");
    }
}

Value frozen_item(const MapState& state, int32_t index, Location site) {
    if (index < 0) site.error(6, "System.Collections.Generic.KeyNotFoundException");
    auto& array = frozen_arrays_[state.root];
    if (!array) {
        array = storage_.array(static_cast<int32_t>(state.count()));
        for (int32_t i = 0; i < static_cast<int32_t>(state.count()); ++i)
            storage_.set_element(array, i, state.entries[i].value);
    }
    return {array, Kind::ByRef, static_cast<uint32_t>(index), 0, true};
}
