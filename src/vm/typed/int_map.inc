// Closed Int32 maps store no managed references. Each view has a distinct
// identity and shares its dictionary's slots, version and comparison rules.
struct MapEntry {
    int32_t key = 0;
    int32_t value = 0;
    bool live = true;
};
struct MapState {
    uint32_t family = 0;
    uint32_t root = 0;
    uint32_t keys = 0;
    uint32_t values = 0;
    uint32_t snapshot = 0;
    uint32_t capacity = 0;
    uint32_t version = 0;
    std::map<int32_t, uint32_t> positions;
    std::vector<MapEntry> entries;
    std::vector<uint32_t> free;
    // Dictionary's IL sees one-based bucket heads and zero-based chain
    // indices. A second link lets the existing mutation services unlink a
    // known slot without another traversal. No slot contains a native address.
    struct Link {
        uint32_t hash = 0;
        uint32_t next = UINT32_MAX;
        uint32_t previous = UINT32_MAX;
    };
    std::vector<uint32_t> buckets;
    std::vector<Link> links;
    uint64_t multiplier = 0;

    void connect(uint32_t index) {
        const auto hash = static_cast<uint32_t>(entries.at(index).key);
        auto& head = buckets.at(hash % capacity);
        if (index == links.size()) links.emplace_back();
        links.at(index) = {hash, head - 1u, UINT32_MAX};
        if (head) links.at(head - 1u).previous = index;
        head = index + 1u;
    }
    void disconnect(uint32_t index) {
        auto& link = links.at(index);
        if (link.previous == UINT32_MAX) buckets.at(link.hash % capacity) = link.next + 1u;
        else links.at(link.previous).next = link.next;
        if (link.next != UINT32_MAX) links.at(link.next).previous = link.previous;
        // Same free-list encoding as the dictionary entry field. The final
        // free slot links to -1, encoded as -2.
        link.previous = UINT32_MAX;
        link.next = 0u - 3u - (free.empty() ? UINT32_MAX : free.back());
    }
    void rebuild_buckets() {
        if (family != map_hash) return;
        buckets.assign(capacity, 0);
        multiplier = capacity ? UINT64_MAX / capacity + 1u : 0;
        links.resize(entries.size());
        // Growing an existing dictionary preserves the encoded free links.
        // Copying and trimming build a dense array in enumeration order.
        for (uint32_t i = 0; i < entries.size(); ++i)
            if (entries[i].live) connect(i);
    }

    uint32_t count() const { return static_cast<uint32_t>(positions.size()); }
    int32_t find(int32_t key) const {
        const auto it = positions.find(key);
        return it == positions.end() ? -1 : static_cast<int32_t>(it->second);
    }
    void reindex(uint32_t start) {
        for (auto i = start; i < entries.size(); ++i)
            if (entries[i].live) positions[entries[i].key] = i;
    }
};

std::deque<MapState> maps_;
std::deque<std::vector<MapEntry>> pair_arrays_;
uint32_t map_items_ = 0;

void count_map_items(uint32_t amount, Location site) {
    if (amount > (1u << 20) - map_items_) site.error(7, "dictionary element budget exhausted");
    map_items_ += amount;
}

static Value map_pair(MapEntry item) {
    Value pair{static_cast<uint32_t>(item.key), Kind::IntPair};
    pair.high = static_cast<uint32_t>(item.value);
    return pair;
}

Value new_pair_array(int32_t count, Location site) {
    if (count < 0) site.error(6, "System.OverflowException");
    if (pair_arrays_.size() >= 4096) site.error(7, "pair array count exhausted");
    count_map_items(count, site);
    pair_arrays_.emplace_back(static_cast<uint32_t>(count));
    return {static_cast<uint32_t>(pair_arrays_.size()), Kind::IntPairArray};
}

MapEntry& pair_element(uint32_t id, uint32_t index, Location site) {
    auto& data = pair_arrays_.at(id - 1);
    if (index >= data.size()) site.error(6, "System.IndexOutOfRangeException");
    return data[index];
}

Value pair_call(const Call& call, Value receiver, const std::vector<Value>& args, Location site) {
    const auto op = static_cast<MapOp>(call.id);
    const auto owner = op == MapOp::Pair ? call.signature.result : call.owner;
    if (!integer_pair(owner)) site.error(3, "invalid pair type");
    // Keep the two low words in their original positions. The extra
    // words belong to this value, never to an address or a frame.
    if (op == MapOp::Construct || op == MapOp::Pair) {
        if (args.size() != 2 || args[0].kind != integer_pair_part(owner, 0).kind ||
            args[1].kind != integer_pair_part(owner, 1).kind) site.error(3, "invalid pair elements");
        Value result{args[0].bits, Kind::IntPair};
        result.high = args[1].bits;
        if (args[0].kind == Kind::I64) result.index = args[0].high;
        if (args[1].kind == Kind::I64) result.count = args[1].high;
        return result;
    }
    if (owner.token && !receiver.frame) site.error(3, "invalid wide pair address");
    const auto pair = receiver.frame ? slot(receiver, site) : map_pair(pair_element(receiver.bits, receiver.index, site));
    if (op == MapOp::Key || op == MapOp::Value) {
        const bool item = op == MapOp::Value;
        const auto type = integer_pair_part(owner, item);
        if (pair.kind != Kind::IntPair || type != call.signature.result) site.error(3, "invalid pair projection");
        Value result{item ? pair.high : pair.bits, type.kind};
        if (type.kind == Kind::I64) result.high = item ? pair.count : pair.index;
        return result;
    }
    if (owner.token) site.error(3, "invalid wide pair operation");
    if (op == MapOp::Deconstruct) {
        write(args.at(0), {pair.bits}, site);
        write(args.at(1), {pair.high}, site);
        return {};
    }
    if (op != MapOp::Text) site.error(3, "invalid pair operation");
    auto text = "[" + std::to_string(pair.integer()) + ", " + std::to_string(interp::signed_bits(pair.high)) + "]";
    return {strings_.create(std::u16string(text.begin(), text.end())), Kind::String};
}

void map_reserve(MapState& state, uint32_t minimum, Location site) {
    if (minimum <= state.capacity) return;
    const auto capacity = map_capacity(minimum);
    count_map_items(capacity - state.capacity, site);
    state.entries.reserve(capacity);
    state.capacity = capacity;
    state.rebuild_buckets();
}

uint32_t map_insert(MapState& state, MapEntry item, uint32_t index, Location site) {
    if (state.count() == state.capacity) map_reserve(state, state.capacity * 2 + (state.capacity == 0), site);
    if (state.family == map_hash && !state.free.empty()) {
        index = state.free.back();
        state.free.pop_back();
        state.entries[index] = item;
        state.positions.emplace(item.key, index);
    } else {
        if (state.family == map_sorted) {
            const auto next = state.positions.lower_bound(item.key);
            index = next == state.positions.end() ? state.count() : next->second;
        }
        state.entries.insert(state.entries.begin() + index, item);
        state.reindex(index);
    }
    if (state.family == map_hash) state.connect(index);
    ++state.version;
    return index;
}

static void map_erase(MapState& state, uint32_t index) {
    state.positions.erase(state.entries[index].key);
    if (state.family == map_hash) {
        // Dictionary reuses removed slots in LIFO order. Existing cursors
        // can continue after Remove and Clear, but not after insertion.
        state.disconnect(index);
        state.entries[index].live = false;
        state.free.push_back(index);
    } else {
        state.entries.erase(state.entries.begin() + index);
        state.reindex(index);
        ++state.version;
    }
}

uint32_t map_owner(uint32_t family, uint32_t root, Location site) {
    if (maps_.size() >= 4096) site.error(7, "dictionary object budget exhausted");
    maps_.emplace_back();
    const auto id = static_cast<uint32_t>(maps_.size());
    maps_.back().family = family;
    maps_.back().root = root ? root : id;
    return id;
}

Value map_construct(const Call& call, const std::vector<Value>& args, Location site) {
    const auto family = call.owner.token;
    if (family > 3 && family != map_concurrent) {
        if (!args[0].bits) {
            const auto id = exception_id("System.ArgumentNullException", site);
            auto& error = exception_types_.at(id - 1);
            error.parameter = strings_.create(u"dictionary");
            error.message = exception_text(strings_, "System.ArgumentNullException", 0, error.parameter);
            throw Raised{{6, site.token, site.il, "System.ArgumentNullException", site.image}, id};
        }
        return {map_owner(family, maps_.at(args[0].bits - 1).root, site), Kind::IntMap};
    }
    if (!args.empty() && call.signature.parameters.back().kind == Kind::IntComparer &&
        args.back().bits && args.back().bits != (family == map_sorted ? 1u : 2u))
        site.error(5, "unsupported dictionary comparer");
    const auto id = map_owner(family, 0, site);
    auto& target = maps_[id - 1];
    size_t first = 0;
    if (family == map_concurrent) {
        int32_t concurrency = 1;
        int32_t capacity = 31;
        if (!args.empty() && call.signature.parameters.front().kind == Kind::I32) {
            concurrency = args[0].integer();
            if (concurrency == -1) concurrency = 1;
            if (concurrency < 1) site.error(6, "System.ArgumentOutOfRangeException");
            if (call.signature.parameters[1].kind == Kind::I32) capacity = args[1].integer();
            if (capacity < 0) site.error(6, "System.ArgumentOutOfRangeException");
            first = 1;
        }
        map_reserve(target, static_cast<uint32_t>(std::max(capacity, concurrency)), site);
        if (first && call.signature.parameters[first].kind == Kind::I32) return {id, Kind::IntMap};
    }
    if (args.empty()) return {id, Kind::IntMap};
    const auto type = call.signature.parameters[first].kind;
    if (type == Kind::I32) {
        if (args[0].integer() < 0) site.error(6, "System.ArgumentOutOfRangeException");
        map_reserve(target, args[0].bits, site);
    } else if (type == Kind::IntMap) {
        if (!args[first].bits) site.error(6, "System.ArgumentNullException");
        const bool pairs = args[first].kind == Kind::IntPairArray;
        const auto source = pairs ? args[first].bits : maps_.at(args[first].bits - 1).root;
        const auto& entries = pairs ? pair_arrays_.at(source - 1) : maps_.at(source - 1).entries;
        map_reserve(target, pairs ? static_cast<uint32_t>(entries.size()) : maps_.at(source - 1).count(), site);
        for (const auto entry : entries) {
            if (!entry.live) continue;
            if (!target.positions.emplace(entry.key, static_cast<uint32_t>(target.entries.size())).second)
                site.error(6, "System.ArgumentException");
            target.entries.push_back(entry);
        }
        target.rebuild_buckets();
        if (family == map_sorted) {
            std::sort(target.entries.begin(), target.entries.end(),
                      [](const MapEntry& a, const MapEntry& b) { return a.key < b.key; });
            target.reindex(0);
        }
    }
    return {id, Kind::IntMap};
}

Value map_cursor(MapOp op, uint32_t projection, Value receiver, Location site) {
    auto& cursor = slot(receiver, site);
    if (op == MapOp::Dispose) return {};
    if (op == MapOp::Current) {
        if (projection <= 3) return map_pair({interp::signed_bits(cursor.count), interp::signed_bits(cursor.field)});
        return {projection <= 6 ? cursor.count : cursor.field};
    }
    if (op != MapOp::Advance) site.error(3, "invalid dictionary enumerator");
    if (!cursor.bits) site.error(6, "System.NullReferenceException");
    const auto& state = maps_.at(cursor.bits - 1);
    if (state.version != cursor.high) site.error(6, "System.InvalidOperationException");
    while (cursor.index < state.entries.size()) {
        const auto item = state.entries[cursor.index++];
        if (!item.live) continue;
        cursor.count = static_cast<uint32_t>(item.key);
        cursor.field = static_cast<uint32_t>(item.value);
        return Value::number(1);
    }
    cursor.count = cursor.field = 0;
    return Value::number(0);
}

void map_copy(const MapState& state, uint32_t projection, Value dest, int32_t start, Location site) {
    if (!dest.bits) site.error(6, "System.ArgumentNullException");
    const bool pairs = dest.kind == Kind::IntPairArray;
    const auto size = pairs ? static_cast<int32_t>(pair_arrays_.at(dest.bits - 1).size()) : storage_.length(dest.bits);
    if (start < 0 || start > size) site.error(6, "System.ArgumentOutOfRangeException");
    if (static_cast<uint32_t>(size - start) < state.count()) site.error(6, "System.ArgumentException");
    for (const auto item : state.entries) {
        if (!item.live) continue;
        if (pairs) pair_element(dest.bits, start, site) = item;
        else storage_.set_element(dest.bits, start, projection <= 6 ? item.key : item.value);
        ++start;
    }
}

// ReadOnlyDictionary wraps a live map. ConcurrentDictionary is projected
// within a single invocation, with isolated copies for Keys, Values and
// ToArray. No lock or host worker crosses the interpreter boundary.
struct MapInterfaceCursor {
    uint32_t root;
    uint32_t projection;
    uint32_t version;
    uint32_t position = 0;
    MapEntry current{};
    bool valid = false;
    bool builder = false;
};
std::deque<MapInterfaceCursor> map_cursors_;
uint32_t empty_readonly_map_ = 0;

static uint32_t map_projection(uint32_t family) {
    if ((family >= 4 && family <= 6) || family == map_wrapped_keys) return 4;
    if ((family >= 7 && family <= 9) || family == map_wrapped_values) return 7;
    return 1;
}

uint32_t map_snapshot(const MapState& state, Location site) {
    const auto id = map_owner(map_hash, 0, site);
    auto& copy = maps_[id - 1];
    map_reserve(copy, state.count(), site);
    // Newer inserts appear first inside a bucket. Ordering between buckets
    // is deliberately unspecified by ConcurrentDictionary.
    for (auto it = state.entries.rbegin(); it != state.entries.rend(); ++it)
        if (it->live) copy.entries.push_back(*it);
    const auto buckets = std::max(1u, state.capacity);
    std::stable_sort(copy.entries.begin(), copy.entries.end(), [buckets](const MapEntry& a, const MapEntry& b) {
        return static_cast<uint32_t>(a.key) % buckets < static_cast<uint32_t>(b.key) % buckets;
    });
    copy.reindex(0);
    copy.rebuild_buckets();
    return id;
}

Value map_step(Value receiver, ArrayOp op, Location site) {
    site.nonnull(receiver);
    auto& cursor = map_cursors_.at(receiver.bits - 1);
    if (cursor.builder) {
        if (int_lists_.version(cursor.root) != cursor.version)
            site.error(6, "System.InvalidOperationException");
        if (op == ArrayOp::Reset) {
            cursor.valid = false;
            cursor.position = 0;
            return {};
        }
        if (op != ArrayOp::MoveNext) site.error(3, "invalid builder cursor operation");
        uint32_t current = 0;
        cursor.valid = int_lists_.move_next(cursor.root, cursor.version, cursor.position, current);
        cursor.current.key = interp::signed_bits(current);
        return Value::number(cursor.valid);
    }
    auto& source = maps_.at(cursor.root - 1);
    if (source.family == map_concurrent) {
        cursor.root = map_snapshot(source, site);
        cursor.version = 0;
    } else if (cursor.version != source.version) site.error(6, "System.InvalidOperationException");
    const auto& entries = maps_.at(cursor.root - 1).entries;
    cursor.valid = false;
    if (op == ArrayOp::Reset) {
        cursor.position = 0;
        return {};
    }
    if (op != ArrayOp::MoveNext) site.error(3, "invalid dictionary cursor operation");
    while (cursor.position < entries.size()) {
        cursor.current = entries[cursor.position++];
        if (cursor.current.live) {
            cursor.valid = true;
            return Value::number(1);
        }
    }
    return Value::number(0);
}

Value map_update(const Call& call, Value receiver, MapState& state, const std::vector<Value>& args, Location site) {
    CallbackFrame operation(callbacks_, receiver, args);
    const auto key = args[0].integer();
    const bool update = static_cast<MapOp>(call.id) == MapOp::AddOrUpdate;
    const bool factory = call.signature.parameters[1].kind != Kind::I32;
    const auto check = [&](size_t index) {
        const auto fn = args[index];
        if (!fn.bits) site.error(6, "System.ArgumentNullException");
        if (fn.kind != Kind::Delegate || delegates_.type(fn.bits) != call.signature.parameters[index].token)
            site.error(3, "invalid dictionary delegate type");
    };
    if (factory) check(1);
    if (update) check(2);
    for (;;) {
        const auto found = state.find(key);
        if (found >= 0) {
            const auto previous = state.entries[found].value;
            if (!update) return Value::number(previous);
            const auto next = invoke_delegate(args[2], {args[0], Value::number(previous)}, site).integer();
            const auto index = state.find(key);
            if (index >= 0 && state.entries[index].value == previous) {
                state.entries[index].value = next;
                return Value::number(next);
            }
        } else {
            const auto value = !factory ? args[1].integer() :
                !update && args.size() == 3 ? invoke_delegate(args[1], {args[0], args[2]}, site).integer() :
                invoke_delegate(args[1], {args[0]}, site).integer();
            const auto index = state.find(key);
            if (index < 0) {
                map_insert(state, {key, value}, state.count(), site);
                return Value::number(value);
            }
            if (!update) return Value::number(state.entries[index].value);
        }
        // A re-entrant callback changed the value. Retry against the new state.
        if (!remaining_) site.error(7, "instruction limit");
        --remaining_;
    }
}

#include "vm/typed/frozen_map_value.inc"
#include "vm/typed/immutable_map_value.inc"

Value int_map_call(const Call& call, Value receiver, const std::vector<Value>& args, Location site) {
    using Op = MapOp;
    const auto op = static_cast<Op>(call.id);
    if (call.owner.kind == Kind::IntPair || op == Op::Pair) return pair_call(call, receiver, args, site);
    const auto projection = call.owner.token;
    if (projection >= map_immutable) {
        if (call.owner.kind == Kind::MapCursor) return persistent_cursor(op, receiver, site);
        for (size_t i = 0; i < args.size(); ++i) {
            const auto type = call.signature.parameters[i];
            if (type.kind != Kind::IntComparer) continue;
            if (args[i].bits == 0 && op == Op::SetComparer) site.error(6, "System.ArgumentNullException");
            if (args[i].bits && args[i].bits != type.token + 1)
                site.error(5, "unsupported immutable dictionary comparer");
        }
        if (!call.signature.instance) return persistent_factory(call, args, site);
    }
    if (call.owner.kind == Kind::MapCursor) {
        const auto shape = projection == map_frozen_set ? 4u : projection == map_frozen_dict ? 1u : projection;
        return map_cursor(op, shape, receiver, site);
    }
    if (op == Op::Freeze || op == Op::FreezeSelect) return frozen_make(call, args, site);
    if (op == Op::Empty && (projection == map_frozen_set || projection == map_frozen_dict))
        return frozen_empty(projection, site);
    if (op == Op::Construct) return map_construct(call, args, site);
    if (op == Op::Empty) {
        if (!empty_readonly_map_) empty_readonly_map_ = map_owner(map_wrapper, map_owner(map_hash, 0, site), site);
        return {empty_readonly_map_, Kind::IntMap};
    }
    site.nonnull(receiver);
    if (op == Op::Current) {
        const auto& cursor = map_cursors_.at(receiver.bits - 1);
        if (!cursor.valid) return cursor.projection == 1 ? map_pair({}) : Value::number(0);
        if (cursor.projection == 1) return map_pair(cursor.current);
        return Value::number(cursor.projection == 4 ? cursor.current.key : cursor.current.value);
    }
    auto& handle = maps_.at(receiver.bits - 1);
    auto& state = maps_.at(handle.root - 1);
    const auto view_type = map_projection(handle.family);
    if (handle.family >= map_immutable) {
        const auto key = args.empty() ? 0 : args[0].integer();
        const auto index = state.find(key);
        switch (op) {
        case Op::Add: case Op::Remove: case Op::RemovePair: case Op::Assign:
        case Op::Clear: case Op::AddRange: case Op::RemoveRange: case Op::SetItems:
            if (projection == map_interface && handle.family <= map_immutable_sorted)
                site.error(6, "System.NotSupportedException");
            return persistent_edit(state, op, args, site);
        case Op::ToBuilder: case Op::ToImmutable: return persistent_copy(state, op == Op::ToBuilder, site);
        case Op::TryGetKey:
            write(args[1], Value::number(key), site);
            return Value::number(index >= 0);
        case Op::GetDefault:
            if (index >= 0) return Value::number(state.entries[index].value);
            return args.size() == 2 ? args[1] : Value::number(0);
        case Op::ContainsPair:
            return Value::number(index >= 0 && state.entries[index].value == interp::signed_bits(args[0].high));
        case Op::WithComparers: return receiver;
        case Op::SetComparer: return {};
        case Op::Comparer: case Op::ValueComparer: return {call.signature.result.token + 1, Kind::IntComparer};
        default: break;
        }
    }
    if ((handle.family == map_wrapper || handle.family == map_frozen_dict) &&
        (op == Op::Assign || op == Op::Add || op == Op::Remove))
        site.error(6, "System.NotSupportedException");
    const bool sorted = state.family == map_sorted;
    const auto arg = args.empty() ? 0 : args[0].integer();
    const auto found = state.find(arg);
    if (op >= Op::ProperSubset && op <= Op::SetEqual) return frozen_relation(op, state, args[0], site);
    if (op == Op::ItemRef) return frozen_item(state, found, site);
    const auto checked = [&]() -> uint32_t {
        if (arg < 0 || static_cast<uint32_t>(arg) >= state.count()) site.error(6, "System.ArgumentOutOfRangeException");
        return static_cast<uint32_t>(arg);
    };
    switch (op) {
    case Op::Readonly: return Value::number(1);
    case Op::Unsupported: site.error(6, "System.NotSupportedException");
    case Op::IsEmpty: return Value::number(!state.count());
    case Op::BoxCursor:
        if (map_cursors_.size() >= 65536) site.error(7, "dictionary cursor count exhausted");
        map_cursors_.push_back({state.root, view_type, state.version});
        return {static_cast<uint32_t>(map_cursors_.size()), Kind::IntMap};
    case Op::GetOrAdd: case Op::AddOrUpdate: return map_update(call, receiver, state, args, site);
    case Op::RemovePair:
        if (found < 0 || state.entries[found].value != interp::signed_bits(args[0].high)) return Value::number(0);
        map_erase(state, found);
        return Value::number(1);
    case Op::TryUpdate:
        if (found < 0 || state.entries[found].value != args[2].integer()) return Value::number(0);
        state.entries[found].value = args[1].integer();
        return Value::number(1);
    case Op::Snapshot: {
        const auto id = map_snapshot(state, site);
        auto output = new_pair_array(static_cast<int32_t>(state.count()), site);
        map_copy(maps_[id - 1], 1, output, 0, site);
        return output;
    }
    case Op::Count: return {state.count()};
    case Op::Capacity: return {state.capacity};
    case Op::Comparer: return {sorted ? 1u : 2u, Kind::IntComparer};
    case Op::Keys: case Op::Values: {
        auto& view = op == Op::Keys ? handle.keys : handle.values;
        const auto type = op == Op::Keys ? 4u : 7u;
        if (state.family == map_concurrent) {
            const auto copy = map_snapshot(state, site);
            return {map_owner(type, copy, site), Kind::IntMap};
        }
        if (!view) view = map_owner(type, state.root, site);
        return {view, Kind::IntMap};
    }
    case Op::Cursor: {
        Value cursor{state.root, Kind::MapCursor};
        cursor.high = state.version;
        return cursor;
    }
    case Op::Copy:
        if (args.size() == 1) {
            auto view = borrowed_view(args[0], site);
            if (view.length < state.count()) site.error(6, "System.ArgumentException");
            for (uint32_t i = 0; i < state.count(); ++i) view.set(i, state.entries[i].key);
            return {};
        }
        map_copy(state, view_type, args[0], args[1].integer(), site);
        return {};
    case Op::ContainsKey:
        if (view_type != 7) return Value::number(found >= 0);
        [[fallthrough]];
    case Op::ContainsValue:
        for (const auto& item : state.entries)
            if (item.live && item.value == arg) return Value::number(1);
        return Value::number(0);
    case Op::Index: return Value::number(found);
    case Op::Lookup:
        if (found < 0) site.error(6, "System.Collections.Generic.KeyNotFoundException");
        return Value::number(state.entries[found].value);
    case Op::TryGet:
        write(args[1], Value::number(found < 0 ? 0 : state.entries[found].value), site);
        if (args.size() == 3) write(args[2], Value::number(found), site);
        return Value::number(found >= 0);
    case Op::Remove:
        if (args.size() == 2) write(args[1], Value::number(found < 0 ? 0 : state.entries[found].value), site);
        if (found >= 0) map_erase(state, found);
        else if (sorted && state.count()) ++state.version;
        return Value::number(found >= 0);
    case Op::RemoveAt: map_erase(state, checked()); return {};
    case Op::Clear:
        if (state.family != map_hash) ++state.version;
        else if (!state.entries.empty()) {
            std::fill(state.buckets.begin(), state.buckets.end(), 0u);
            state.links.clear();
        }
        state.entries.clear();
        state.positions.clear();
        state.free.clear();
        return {};
    case Op::Add: case Op::Assign: case Op::TryAdd: {
        uint32_t index;
        if (found >= 0) {
            index = static_cast<uint32_t>(found);
            if (sorted) ++state.version;
            if (op == Op::Add) site.error(6, "System.ArgumentException");
            if (op == Op::Assign) state.entries[index].value = args[1].integer();
        } else {
            index = map_insert(state, {arg, args[1].integer()}, state.count(), site);
        }
        if (args.size() == 3) write(args[2], {index}, site);
        return Value::number(found < 0);
    }
    case Op::At: return map_pair(state.entries[checked()]);
    case Op::Insert:
        if (arg < 0 || static_cast<uint32_t>(arg) > state.count()) site.error(6, "System.ArgumentOutOfRangeException");
        if (state.find(args[1].integer()) >= 0) site.error(6, "System.ArgumentException");
        map_insert(state, {args[1].integer(), args[2].integer()}, arg, site);
        return {};
    case Op::SetAt: {
        const auto index = checked();
        auto& item = state.entries[index];
        if (args.size() == 3 && item.key != args[1].integer()) {
            if (state.find(args[1].integer()) >= 0) site.error(6, "System.ArgumentException");
            state.positions.erase(item.key);
            item.key = args[1].integer();
            state.positions.emplace(item.key, index);
            ++state.version;
        }
        item.value = args.back().integer();
        return {};
    }
    case Op::Ensure:
        if (arg < 0) site.error(6, "System.ArgumentOutOfRangeException");
        if (static_cast<uint32_t>(arg) > state.capacity) {
            map_reserve(state, arg, site);
            ++state.version;
        }
        return {state.capacity};
    case Op::Trim: {
        if (arg < 0 || (!args.empty() && static_cast<uint32_t>(arg) < state.count()))
            site.error(6, "System.ArgumentOutOfRangeException");
        const auto target = args.empty() ? state.count() : static_cast<uint32_t>(arg);
        if (target >= state.capacity) return {};
        const auto capacity = map_capacity(target);
        if (capacity >= state.capacity) return {};
        std::vector<MapEntry> compact;
        compact.reserve(capacity);
        for (const auto item : state.entries) if (item.live) compact.push_back(item);
        state.entries.swap(compact);
        state.reindex(0);
        state.free.clear();
        map_items_ -= state.capacity - capacity;
        state.capacity = capacity;
        state.rebuild_buckets();
        // OrderedDictionary preserves the same logical indices when trimming.
        if (state.family == map_hash) ++state.version;
        return {};
    }
    default: site.error(3, "invalid dictionary operation");
    }
}
