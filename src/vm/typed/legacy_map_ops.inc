// The two ordered APIs enumerate differently. SortedList walks ascending
// keys. OrderedDictionary walks insertion order but CopyTo walks its table.
static uint32_t legacy_prime(uint32_t minimum, Location site) {
    constexpr uint32_t primes[] = {
        3, 7, 11, 17, 23, 29, 37, 47, 59, 71, 89, 107, 131, 163, 197, 239, 293, 353, 431, 521, 631, 761,
        919, 1103, 1327, 1597, 1931, 2333, 2801, 3371, 4049, 4861, 5839, 7013, 8419, 10103, 12143, 14591,
        17519, 21023, 25229, 30293, 36353, 43627, 52361, 62851, 75431, 90523, 108631, 130363, 156437, 187751,
        225307, 270371, 324449, 389357, 467237, 560689, 672827, 807403, 968897, 1162687, 1395263, 1674319
    };
    for (auto p : primes) if (p >= minimum) return p;
    site.error(7, "dictionary bucket limit");
}

uint32_t legacy_bucket(const LegacyMapState& state, LegacyElement key, Location site) {
    auto hash = key.bits;
    if (key.kind == Kind::String) hash = ordinal_string_hash(strings_.text(key.bits), state.ignore_case);
    if (key.kind == Kind::Object && storage_.boxed(key.bits)) hash = static_cast<uint32_t>(storage_.unbox(key.bits));
    hash &= 0x7fffffffu;
    const auto step = 1 + (hash * 101u) % (state.buckets - 1);
    auto bucket = hash % state.buckets;
    for (uint32_t i = 0; i < state.buckets; ++i) {
        if (std::none_of(state.entries.begin(), state.entries.end(),
                         [bucket](const auto& entry) { return entry.bucket == bucket; })) return bucket;
        bucket = (bucket + step) % state.buckets;
    }
    site.error(7, "dictionary bucket budget exhausted");
}

static bool legacy_hash_order(const LegacyEntryData& left, const LegacyEntryData& right) {
    return left.bucket > right.bucket;
}

void legacy_rehash(LegacyMapState& state, uint32_t minimum, Location site) {
    const auto buckets = legacy_prime(minimum, site);
    auto previous = std::move(state.entries);
    state.entries.clear();
    if (state.buckets && state.family != legacy_ordered)
        std::reverse(previous.begin(), previous.end());
    state.buckets = buckets;
    for (auto pair : previous) {
        pair.bucket = legacy_bucket(state, pair.key, site);
        state.entries.push_back(pair);
    }
    if (state.family != legacy_ordered) std::sort(state.entries.begin(), state.entries.end(), legacy_hash_order);
}

int legacy_map_compare(LegacyElement left, LegacyElement right, bool ignore_case, Location site) {
    if (left.kind == Kind::String && right.kind == Kind::String)
        return compare_char_text(strings_.text(left.bits), strings_.text(right.bits), ignore_case);
    if (left.kind == Kind::Object && right.kind == Kind::Object && storage_.boxed(left.bits) && storage_.boxed(right.bits)) {
        const auto x = storage_.unbox(left.bits);
        const auto y = storage_.unbox(right.bits);
        return (x > y) - (x < y);
    }
    site.error(6, "System.InvalidOperationException");
}

int32_t legacy_map_find(const LegacyMapState& state, Value key, bool values, Location site) {
    if (!values && !key.bits) site.error(6, "System.ArgumentNullException");
    const auto wanted = legacy_map_element(key, site);
    int32_t index = 0;
    for (const auto& item : state.entries) {
        if (!values && state.family == legacy_sorted) {
            if (!legacy_map_compare(item.key, wanted, state.ignore_case, site)) return index;
        } else if (!values && state.ignore_case && item.key.kind == Kind::String && key.kind == Kind::String) {
            if (!compare_char_text(strings_.text(item.key.bits), strings_.text(key.bits), true)) return index;
        } else if (object_equal(legacy_object(values ? item.value : item.key), key, false)) return index;
        ++index;
    }
    return -1;
}

void legacy_map_insert(LegacyMapState& state, LegacyEntryData pair, uint32_t pos, Location site) {
    if (legacy_map_count_ >= legacy_limit) site.error(7, "dictionary element limit");
    auto& entries = state.entries;
    if (state.family == legacy_sorted) {
        if (entries.size() == state.capacity) state.capacity = state.capacity ? state.capacity * 2u : 16u;
        pos = 0;
        while (pos < entries.size() && legacy_map_compare(entries[pos].key, pair.key, state.ignore_case, site) < 0) ++pos;
    } else {
        if (state.family == legacy_hybrid && !state.buckets && entries.size() >= 8)
            legacy_rehash(state, 18, site);
        if (state.buckets) {
            if (entries.size() >= static_cast<uint32_t>(static_cast<float>(state.buckets) * state.load))
                legacy_rehash(state, state.buckets * 2, site);
            pair.bucket = legacy_bucket(state, pair.key, site);
            if (state.family != legacy_ordered) {
                pos = 0;
                while (pos < entries.size() && entries[pos].bucket > pair.bucket) ++pos;
            }
        }
    }
    entries.insert(entries.begin() + pos, pair);
    ++legacy_map_count_;
}

Value legacy_map_create(const Call& call, const std::vector<Value>& args, Location site) {
    const bool insensitive = call.id == static_cast<uint32_t>(LegacyMapOp::CreateInsensitive);
    const auto family = insensitive ? call.signature.result.token : call.owner.token;
    uint32_t capacity = 0;
    uint32_t source = 0;
    bool ignore_case = insensitive;
    float load = 1.0f;
    for (size_t i = 0; i < args.size(); ++i) {
        const auto kind = call.signature.parameters[i].kind;
        if (kind == Kind::Null) {
            if (args[i].bits) site.error(5, "unsupported dictionary comparer");
        } else if (kind == Kind::ExceptionData) {
            if (!args[i].bits) site.error(6, "System.ArgumentNullException");
            if (args[i].kind != Kind::Object || !legacy_maps_.count(args[i].bits))
                site.error(5, "unsupported dictionary source");
            source = legacy_maps_.at(args[i].bits).root;
            capacity = static_cast<uint32_t>(legacy_maps_.at(source).entries.size());
        } else if (kind == Kind::F32) {
            std::memcpy(&load, &args[i].bits, sizeof(load));
            if (load < 0.1f || load > 1.0f || load != load) site.error(6, "System.ArgumentOutOfRangeException");
        } else if (family == legacy_hybrid && i + 1 == args.size() && call.id == static_cast<uint32_t>(LegacyMapOp::HybridCase)) {
            ignore_case = args[i].bits != 0;
        } else {
            if (args[i].integer() < 0 && family != legacy_hybrid && family != legacy_ordered)
                site.error(6, "System.ArgumentOutOfRangeException");
            capacity = args[i].integer() < 0 ? 0 : args[i].bits;
        }
    }
    if (capacity > legacy_limit) site.error(7, "dictionary capacity limit");
    const auto result = legacy_map_owner(family, 0, site);
    auto& state = legacy_maps_.at(result.bits);
    state.load = load * 0.72f;
    state.capacity = capacity;
    state.ignore_case = ignore_case;
    if (family == legacy_hash || family == legacy_ordered || family == legacy_strings_map ||
        (family == legacy_hybrid && capacity >= 6))
        state.buckets = legacy_prime(static_cast<uint32_t>(static_cast<float>(capacity) / state.load), site);
    if (source) {
        for (const auto& item : legacy_maps_.at(source).entries) {
            if (insensitive && legacy_map_find(state, legacy_object(item.key), false, site) >= 0)
                site.error(6, "System.ArgumentException");
            legacy_map_insert(state, item, static_cast<uint32_t>(state.entries.size()), site);
        }
    }
    return result;
}

Value legacy_map_action(LegacyMapOp op, Value receiver, const std::vector<Value>& args, Location site) {
    using Op = LegacyMapOp;
    if (!receiver.bits) site.error(6, "System.ArgumentNullException");
    if (receiver.kind != Kind::Object || !legacy_maps_.count(receiver.bits))
        site.error(5, "unsupported IDictionary receiver");
    auto& handle = legacy_maps_.at(receiver.bits);
    auto& root = legacy_maps_.at(handle.root);
    auto& entries = root.entries;
    const auto count = static_cast<int32_t>(entries.size());
    const auto checked = [&](int32_t limit) {
        const auto index = args[0].integer();
        if (index < 0 || index >= limit) site.error(6, "System.ArgumentOutOfRangeException");
        return static_cast<uint32_t>(index);
    };
    switch (op) {
    case Op::Count: return Value::number(count);
    case Op::Sync: case Op::ReadOnly: {
        const auto result = legacy_map_owner(root.family, root.root, site);
        auto& child = legacy_maps_.at(result.bits);
        child.synchronized = op == Op::Sync;
        child.read_only = op == Op::ReadOnly;
        return result;
    }
    case Op::Clone: {
        if (entries.size() > legacy_limit - legacy_map_count_) site.error(7, "dictionary clone budget");
        const auto result = legacy_map_owner(root.family, 0, site);
        auto& copy = legacy_maps_.at(result.bits);
        copy.entries = entries;
        copy.load = root.load;
        copy.ignore_case = root.ignore_case;
        copy.capacity = static_cast<uint32_t>(count);
        copy.buckets = root.buckets;
        copy.synchronized = handle.synchronized;
        legacy_map_count_ += copy.capacity;
        return result;
    }
    case Op::Capacity: return {root.capacity};
    case Op::FixedFlag: return Value::number(false);
    case Op::ReadFlag: return Value::number(handle.read_only);
    case Op::SyncFlag: return Value::number(handle.synchronized);
    case Op::Root: return {root.root, Kind::Object};
    case Op::Keys: case Op::Values: {
        auto& id = op == Op::Keys ? root.keys : root.values;
        if (!id) legacy_map_project(root, id, op == Op::Keys, site);
        return {id, Kind::Object};
    }
    case Op::Cursor:
        if (legacy_map_cursors_.size() >= 4096) site.error(7, "dictionary cursor limit");
        legacy_map_cursors_.push_back({root.root, root.version, -1, {}});
        return {legacy_map_cursor_tag | static_cast<uint32_t>(legacy_map_cursors_.size()), Kind::ArrayEnumerator};
    case Op::Copy: {
        if (!args[0].bits) site.error(6, "System.ArgumentNullException");
        if (args[0].kind != Kind::ObjectArray) site.error(6, "System.InvalidCastException");
        const auto offset = args[1].integer();
        if (offset < 0) site.error(6, "System.ArgumentOutOfRangeException");
        if (count > storage_.length(args[0].bits) - offset) site.error(6, "System.ArgumentException");
        auto items = entries;
        if (root.family == legacy_ordered) std::sort(items.begin(), items.end(), legacy_hash_order);
        for (int32_t i = 0; i < count; ++i) {
            const auto boxed = legacy_box_entry(items[i], site);
            storage_.set_object_element(args[0].bits, i + offset, {boxed.bits, Kind::Object});
        }
        return {};
    }
    case Op::At: case Op::KeyAt: {
        const auto& item = entries[checked(count)];
        return legacy_object(op == Op::At ? item.value : item.key);
    }
    case Op::IndexKey: case Op::IndexValue: case Op::Contains: case Op::ContainsValue: case Op::Lookup: {
        const auto index = legacy_map_find(root, args[0], op == Op::IndexValue || op == Op::ContainsValue, site);
        if (op == Op::IndexKey || op == Op::IndexValue) return Value::number(index);
        if (op == Op::Lookup) return index < 0 ? Value{0, Kind::Object} : legacy_object(entries[index].value);
        return Value::number(index >= 0);
    }
    default: break;
    }
    if (handle.read_only) site.error(6, "System.NotSupportedException");
    switch (op) {
    case Op::Reserve: case Op::Trim: {
        const auto size = op == Op::Trim ? count : args[0].integer();
        if (size < count) site.error(6, "System.ArgumentOutOfRangeException");
        if (static_cast<uint32_t>(size) > legacy_limit) site.error(7, "dictionary capacity limit");
        root.capacity = static_cast<uint32_t>(size);
        return {};
    }
    case Op::Remove: case Op::RemoveAt: {
        const auto pos = op == Op::Remove ? legacy_map_find(root, args[0], false, site) : static_cast<int32_t>(checked(count));
        if (pos < 0) {
            if (root.family == legacy_linked || (root.family == legacy_hybrid && !root.buckets)) legacy_map_changed(root, site);
            return {};
        }
        entries.erase(entries.begin() + pos);
        --legacy_map_count_;
        break;
    }
    case Op::Clear:
        legacy_map_count_ -= static_cast<uint32_t>(entries.size());
        entries.clear();
        if (root.family == legacy_hybrid) root.buckets = 0;
        break;
    case Op::AssignAt: entries[checked(count)].value = legacy_map_element(args[1], site); break;
    case Op::Assign: case Op::Add: case Op::Insert: {
        const auto pos = op == Op::Insert ? checked(count + 1) : static_cast<uint32_t>(count);
        const auto key = args[op == Op::Insert ? 1 : 0];
        const auto index = legacy_map_find(root, key, false, site);
        const auto value = legacy_map_element(args.back(), site);
        if (index < 0) legacy_map_insert(root, {legacy_map_element(key, site), value}, pos, site);
        else if (op == Op::Assign) entries[index].value = value;
        else site.error(6, "System.ArgumentException");
        break;
    }
    default: site.error(3, "invalid dictionary operation");
    }
    legacy_map_changed(root, site);
    return {};
}

Value legacy_string_list(LegacyMapOp op, Value receiver, const std::vector<Value>& args, Location site) {
    using Op = LegacyMapOp;
    using L = LegacyOp;
    if (op == Op::Construct) return legacy_list(L::Construct, {}, {}, site);
    if (op == Op::Next || op == Op::Reset || op == Op::Current) {
        const auto action = op == Op::Next ? ArrayOp::MoveNext : op == Op::Reset ? ArrayOp::Reset : ArrayOp::Current;
        auto result = legacy_step(action, receiver.bits, site);
        if (op == Op::Current) result.kind = Kind::String;
        return result;
    }
    if (op == Op::AddRange) {
        if (!args[0].bits) site.error(6, "System.ArgumentNullException");
        const auto& source = strings_.array(args[0].bits);
        if (source.size() > legacy_limit) site.error(7, "string collection source limit");
        for (const auto item : source) legacy_list(L::Add, receiver, {{item, Kind::String}}, site);
        return {};
    }
    if (op == Op::Copy) {
        if (!args[0].bits) site.error(6, "System.ArgumentNullException");
        const auto start = args[1].integer();
        const auto& items = legacy_lists_.at(receiver.bits).data;
        if (start < 0) site.error(6, "System.ArgumentOutOfRangeException");
        if (static_cast<int32_t>(items.size()) > strings_.array_length(args[0].bits) - start)
            site.error(6, "System.ArgumentException");
        for (int32_t i = 0; i < static_cast<int32_t>(items.size()); ++i)
            strings_.set_element(args[0].bits, start + i, items[i].bits);
        return {};
    }
    L action;
    switch (op) {
    case Op::SyncFlag: action = L::SyncFlag; break;
    case Op::ReadFlag: action = L::ReadOnlyFlag; break;
    case Op::Root: action = L::Root; break;
    case Op::At: action = L::Item; break;
    case Op::AssignAt: action = L::Assign; break;
    case Op::Count: action = L::Count; break;
    case Op::Add: action = L::Add; break;
    case Op::Clear: action = L::Clear; break;
    case Op::Insert: action = L::Insert; break;
    case Op::Contains: action = L::Contains; break;
    case Op::IndexValue: action = L::IndexOf; break;
    case Op::Remove: action = L::Remove; break;
    case Op::RemoveAt: action = L::RemoveAt; break;
    case Op::Cursor: action = L::Enumerate; break;
    default: site.error(3, "invalid StringCollection operation");
    }
    auto result = legacy_list(action, receiver, args, site);
    if (op == Op::At) result.kind = Kind::String;
    return result;
}

Value legacy_map(const Call& call, Value receiver, const std::vector<Value>& args, Location site) {
    const auto op = static_cast<LegacyMapOp>(call.id);
    if (call.owner.kind == Kind::LegacyEntry) return legacy_entry_call(op, receiver, args, site);
    if (call.owner.token == legacy_strings_list || call.owner.token == legacy_strings_cursor)
        return legacy_string_list(op, receiver, args, site);
    if (call.owner.token == legacy_strings_map && (op == LegacyMapOp::Lookup || op == LegacyMapOp::Assign ||
        op == LegacyMapOp::Add || op == LegacyMapOp::Remove || op == LegacyMapOp::Contains)) {
        if (!args[0].bits) site.error(6, "System.ArgumentNullException");
        auto normalized = args;
        normalized[0] = {strings_.invoke(Builtin::StringToLowerInvariant, args[0].bits, {}), Kind::String};
        auto result = legacy_map_action(op, receiver, normalized, site);
        if (op == LegacyMapOp::Lookup) result.kind = Kind::String;
        return result;
    }
    if (op == LegacyMapOp::Construct || op == LegacyMapOp::HybridCase || op == LegacyMapOp::CreateInsensitive)
        return legacy_map_create(call, args, site);
    if (call.owner.kind == Kind::LegacyMapCursor) return legacy_map_current(receiver.bits, op, site);
    if (op == LegacyMapOp::Sync) receiver = args[0];
    return legacy_map_action(op, receiver, args, site);
}
