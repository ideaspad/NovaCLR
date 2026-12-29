// With the default Int32 comparers insertion order is immaterial to both
// immutable maps. Int32.GetHashCode is the signed key itself, so hash tree
// traversal and sorted tree traversal share the same key ordering.
uint32_t persistent_hash_empty_ = 0;
uint32_t persistent_sorted_empty_ = 0;

Value persistent_empty(uint32_t family, Location site) {
    auto& id = family == map_immutable_sorted ? persistent_sorted_empty_ : persistent_hash_empty_;
    if (!id) id = map_owner(family, 0, site);
    return {id, Kind::IntMap};
}

Value persistent_copy(MapState& source, bool builder, Location site) {
    if (!builder) {
        if (!source.count()) return persistent_empty(source.family - 2, site);
        if (source.snapshot) return {source.snapshot, Kind::IntMap};
    }
    const auto family = builder ? source.family + 2 : source.family - 2;
    const auto id = map_owner(family, 0, site);
    auto& copy = maps_[id - 1];
    map_reserve(copy, source.count(), site);
    copy.entries = source.entries;
    copy.reindex(0);
    if (builder) copy.snapshot = source.root;
    else source.snapshot = id;
    return {id, Kind::IntMap};
}

Value persistent_cursor(MapOp op, Value receiver, Location site) {
    auto& cursor = slot(receiver, site);
    if (op == MapOp::Dispose) {
        cursor.bits = 0;
        cursor.index = UINT32_MAX;
        return {};
    }
    if (!cursor.bits) site.error(6, "System.ObjectDisposedException");
    auto& state = maps_.at(cursor.bits - 1);
    if (op == MapOp::Reset) {
        cursor.high = state.version;
        cursor.index = 0;
        return {};
    }
    if (op == MapOp::Current) {
        if (!cursor.index || cursor.index > state.count()) site.error(6, "System.InvalidOperationException");
        return map_pair(state.entries[cursor.index - 1]);
    }
    if (cursor.high != state.version) site.error(6, "System.InvalidOperationException");
    if (cursor.index <= state.count()) ++cursor.index;
    return Value::number(cursor.index <= state.count());
}

using PersistentItems = std::map<int32_t, int32_t>;

static bool persistent_put(PersistentItems& items, int32_t key, int32_t value, bool replace, Location site) {
    auto entry = items.emplace(key, value);
    if (entry.second) return true;
    if (entry.first->second == value) return false;
    if (!replace) site.error(6, "System.ArgumentException");
    entry.first->second = value;
    return true;
}

void persistent_fill(MapState& target, const PersistentItems& items, Location site) {
    map_reserve(target, static_cast<uint32_t>(items.size()), site);
    target.entries.clear();
    target.positions.clear();
    for (const auto& item : items) target.entries.push_back({item.first, item.second});
    target.reindex(0);
    target.snapshot = 0;
    // Existing readonly references point at the old, independently rooted
    // backing array. Later ValueRef calls must observe the new snapshot.
    frozen_arrays_.erase(target.root);
}

Value persistent_edit(MapState& state, MapOp op, const std::vector<Value>& args, Location site) {
    using Op = MapOp;
    const bool builder = state.family == map_immutable_builder || state.family == map_sorted_builder;
    PersistentItems items;
    for (const auto& item : state.entries) items.emplace(item.key, item.value);
    bool changed = false;
    if (op == Op::Clear) {
        changed = !items.empty();
        items.clear();
    } else if (op == Op::AddRange || op == Op::SetItems) {
        const auto input = args.at(0);
        if (!input.bits) site.error(6, "System.ArgumentNullException");
        const auto& entries = input.kind == Kind::IntPairArray ? pair_arrays_.at(input.bits - 1) :
            maps_.at(maps_.at(input.bits - 1).root - 1).entries;
        for (const auto& pair : entries) {
            if (!pair.live) continue;
            // Sorted builders add one element at a time, while hash builders
            // publish only after the entire input has been accepted.
            if (state.family == map_sorted_builder && changed) {
                const auto previous = items.find(pair.key);
                if (previous != items.end() && previous->second != pair.value) {
                    persistent_fill(state, items, site);
                    ++state.version;
                    site.error(6, "System.ArgumentException");
                }
            }
            changed |= persistent_put(items, pair.key, pair.value, op == Op::SetItems, site);
        }
    } else if (op == Op::RemoveRange) {
        for (const auto key : frozen_source(args.at(0), site)) changed |= items.erase(key) != 0;
    } else if (op == Op::Remove || op == Op::RemovePair) {
        const auto it = items.find(args[0].integer());
        if (it != items.end() && (op == Op::Remove || it->second == interp::signed_bits(args[0].high))) {
            items.erase(it);
            changed = true;
        }
    } else {
        const auto value = args.size() == 2 ? args[1].integer() : interp::signed_bits(args[0].high);
        changed = persistent_put(items, args[0].integer(), value, op == Op::Assign, site);
    }
    if (builder) {
        if (changed) persistent_fill(state, items, site);
        if (op != Op::RemovePair || changed) ++state.version;
        return Value::number(changed);
    }
    if (!changed) return {state.root, Kind::IntMap};
    if (items.empty()) return persistent_empty(state.family, site);
    const auto id = map_owner(state.family, 0, site);
    persistent_fill(maps_[id - 1], items, site);
    return {id, Kind::IntMap};
}

Value persistent_factory(const Call& call, const std::vector<Value>& args, Location site) {
    using Op = MapOp;
    const auto family = call.owner.token;
    const auto op = static_cast<Op>(call.id);
    if (op == Op::Empty) return persistent_empty(family, site);
    if (op == Op::CreateBuilder) return {map_owner(family + 2, 0, site), Kind::IntMap};
    if (!args[0].bits && call.signature.parameters[0].kind != Kind::IntComparer)
        site.error(6, "System.ArgumentNullException");
    if (op == Op::FreezeSelect) {
        CallbackFrame operation(callbacks_, {}, args);
        const bool project = args.size() > 2 && call.signature.parameters[2].kind != Kind::IntComparer;
        for (size_t i = 1; i < (project ? 3u : 2u); ++i) {
            if (!args[i].bits) site.error(6, "System.ArgumentNullException");
            if (args[i].kind != Kind::Delegate || delegates_.type(args[i].bits) != call.signature.parameters[i].token)
                site.error(3, "invalid immutable dictionary selector");
        }
        PersistentItems items;
        const auto values = frozen_source(args[0], site);
        if (values.size() > (1u << 20)) site.error(7, "immutable dictionary sequence budget exhausted");
        for (const auto value : values) {
            const auto key = invoke_delegate(args[1], {Value::number(value)}, site).integer();
            const auto mapped = project ? invoke_delegate(args[2], {Value::number(value)}, site).integer() : value;
            persistent_put(items, key, mapped, false, site);
        }
        if (items.empty()) return persistent_empty(family, site);
        const auto id = map_owner(family, 0, site);
        persistent_fill(maps_[id - 1], items, site);
        return {id, Kind::IntMap};
    }
    if (op == Op::CreateRange) {
        const auto source = call.signature.parameters.front().kind == Kind::IntComparer ? args.back() : args.front();
        if (!source.bits) site.error(6, "System.ArgumentNullException");
        if (source.kind == Kind::IntMap) {
            auto& existing = maps_.at(source.bits - 1);
            if (existing.family == family) return source;
            if (existing.family == family + 2) return persistent_copy(existing, false, site);
        }
        const auto empty = persistent_empty(family, site);
        return persistent_edit(maps_.at(empty.bits - 1), Op::AddRange, {source}, site);
    }
    auto& state = maps_.at(args[0].bits - 1);
    if (op == Op::ToImmutable) return persistent_copy(state, false, site);
    const auto index = state.find(args[1].integer());
    if (op == Op::ContainsPair) return Value::number(index >= 0 && state.entries[index].value == args[2].integer());
    return index < 0 ? (args.size() == 3 ? args[2] : Value::number(0)) : Value::number(state.entries[index].value);
}
