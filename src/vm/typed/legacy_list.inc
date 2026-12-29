// Included in the typed execution context. Managed object references give
// ArrayList and its views ordinary object identity. The per-call descriptors
// never store a native pointer into a managed object or into another vector.
using LegacyElement = Storage::ObjectElement;
struct LegacyListState {
    uint32_t root = 0;
    uint32_t parent = 0;
    uint32_t version = 0;
    int32_t first = 0;
    int32_t count = 0;
    uint32_t capacity = 0;
    bool range = false;
    bool fixed = false;
    bool read_only = false;
    bool synchronized = false;
    bool adapter = false;
    std::vector<LegacyElement> data;
};

struct LegacyCursor {
    uint32_t root;
    uint32_t version;
    int32_t first;
    int32_t count;
    int32_t index;
    LegacyElement current;
};

static constexpr uint32_t legacy_cursor_tag = 0x80000000u;
static constexpr uint32_t legacy_limit = 1u << 20;
std::map<uint32_t, LegacyListState> legacy_lists_;
std::vector<LegacyCursor> legacy_cursors_;
uint32_t legacy_capacity_ = 0;

void legacy_roots(std::vector<gc::Ref>& roots) const {
    const auto keep = [&](LegacyElement item) {
        if (item.bits && (item.kind == Kind::Object || item.kind == Kind::Array)) roots.push_back(item.bits);
    };
    for (const auto& entry : legacy_lists_) {
        roots.push_back(entry.first);
        for (const auto item : entry.second.data) keep(item);
    }
    for (const auto& cursor : legacy_cursors_) keep(cursor.current);
}

Value legacy_step(ArrayOp op, uint32_t id, Location site) {
    auto& cursor = legacy_cursors_.at((id ^ legacy_cursor_tag) - 1);
    const auto& list = legacy_lists_.at(cursor.root);
    if (op == ArrayOp::Current) {
        if (cursor.index < 0 || cursor.index >= cursor.count) site.error(6, "System.InvalidOperationException");
        return {cursor.current.bits, cursor.current.kind};
    }
    if (cursor.version != list.version) site.error(6, "System.InvalidOperationException");
    if (op == ArrayOp::Reset) {
        cursor.index = -1;
        cursor.current = {};
        return {};
    }
    if (op != ArrayOp::MoveNext) site.error(3, "invalid ArrayList enumerator operation");
    if (cursor.index < cursor.count) ++cursor.index;
    if (cursor.index >= cursor.count) {
        cursor.current = {};
        return Value::number(0);
    }
    cursor.current = list.data.at(cursor.first + cursor.index);
    return Value::number(1);
}

Value legacy_list(LegacyOp op, Value receiver, const std::vector<Value>& args, Location site) {
    using L = LegacyOp;
    const auto at = [&](size_t i) { return args.at(i).integer(); };
    const auto range_error = [&] { site.error(6, "System.ArgumentOutOfRangeException"); };
    const auto argument_error = [&] { site.error(6, "System.ArgumentException"); };
    const auto not_supported = [&] { site.error(6, "System.NotSupportedException"); };
    const auto element = [&](Value value) -> LegacyElement {
        if (value.kind != Kind::Object && value.kind != Kind::String && value.kind != Kind::Array &&
            !(value.kind == Kind::Null && !value.bits)) site.error(5, "unsupported ArrayList element");
        return {value.bits, value.kind};
    };
    const auto as_value = [](LegacyElement item) { return Value{item.bits, item.kind}; };
    const auto get = [&](Value value) -> LegacyListState& {
        if (!value.bits) site.error(6, "System.ArgumentNullException");
        const auto found = legacy_lists_.find(value.bits);
        if (value.kind != Kind::Object || found == legacy_lists_.end()) site.error(3, "invalid ArrayList handle");
        auto& state = found->second;
        if (state.range && state.version != legacy_lists_.at(state.root).version)
            site.error(6, "System.InvalidOperationException");
        return state;
    };
    const auto read = [&](Value source) {
        std::vector<LegacyElement> items;
        if (source.kind == Kind::ObjectArray && source.bits) {
            const auto count = storage_.length(source.bits);
            if (static_cast<uint32_t>(count) > legacy_limit) site.error(7, "ArrayList source limit");
            items.reserve(count);
            for (int32_t i = 0; i < count; ++i) items.push_back(storage_.object_element(source.bits, i));
        } else {
            const auto& state = get(source);
            const auto& data = legacy_lists_.at(state.root).data;
            const auto first = data.begin() + state.first;
            items.assign(first, state.range ? first + state.count : data.end());
        }
        return items;
    };
    const auto reserve = [&](LegacyListState& list, uint32_t capacity) {
        if (capacity > legacy_limit - legacy_capacity_ + list.capacity) site.error(7, "ArrayList element limit");
        if (capacity < list.capacity) {
            std::vector<LegacyElement> next;
            next.reserve(capacity);
            next.assign(list.data.begin(), list.data.end());
            list.data.swap(next);
        } else {
            list.data.reserve(capacity);
        }
        legacy_capacity_ = legacy_capacity_ - list.capacity + capacity;
        list.capacity = capacity;
    };
    const auto create = [&](uint32_t capacity, std::vector<LegacyElement> items) {
        if (legacy_lists_.size() >= 4096) site.error(7, "ArrayList descriptor limit");
        const auto id = storage_.object(0);
        auto& list = legacy_lists_[id];
        list.root = id;
        list.data = std::move(items);
        reserve(list, capacity);
        return Value{id, Kind::Object};
    };
    const auto wrapper = [&](Value parent, int32_t start, int32_t count) {
        const auto& state = get(parent);
        const auto result = create(0, {});
        auto& child = legacy_lists_.at(result.bits);
        child.root = state.root;
        child.parent = parent.bits;
        child.first = state.first + start;
        child.version = legacy_lists_.at(state.root).version;
        child.range = op == L::Range || state.range;
        child.count = op == L::Range ? count : state.count;
        child.fixed = state.fixed || op == L::Fixed || op == L::ReadOnly;
        child.read_only = state.read_only || op == L::ReadOnly;
        child.synchronized = state.synchronized || op == L::Synchronized;
        child.adapter = state.adapter || op == L::Adapter;
        return result;
    };
    if (op == L::Construct) {
        if (args.empty()) return create(0, {});
        if (args.front().kind == Kind::I32) {
            if (at(0) < 0) range_error();
            return create(static_cast<uint32_t>(at(0)), {});
        }
        auto items = read(args.front());
        const auto capacity = static_cast<uint32_t>(items.size());
        return create(capacity, std::move(items));
    }
    if (op == L::Repeat) {
        if (at(1) < 0) range_error();
        const auto count = static_cast<uint32_t>(at(1));
        if (count > legacy_limit) site.error(7, "ArrayList repeat limit");
        return create(std::max(4u, count), std::vector<LegacyElement>(count, element(args.front())));
    }
    if (op >= L::Adapter && op <= L::Synchronized) return wrapper(args.front(), 0, 0);

    site.nonnull(receiver);
    auto& view = get(receiver);
    auto& root = legacy_lists_.at(view.root);
    auto& data = root.data;
    const int32_t size = view.range ? view.count : static_cast<int32_t>(data.size());
    const auto first = view.first;
    const auto window = [&](int32_t start, int32_t count) {
        if (start < 0 || count < 0) range_error();
        if (start > size || count > size - start) argument_error();
    };
    const auto index = [&](int32_t i) {
        if (i < 0 || i >= size) range_error();
        return first + i;
    };
    const auto writable = [&](bool resize) {
        if (view.read_only || (view.fixed && resize)) not_supported();
    };
    const auto changed = [&](int32_t delta) {
        ++root.version;
        // A change through a range keeps that range and its ancestors valid.
        // Siblings and previously created cursors still see the old version.
        for (auto id = receiver.bits; id != view.root; id = legacy_lists_.at(id).parent) {
            auto& owner = legacy_lists_.at(id);
            if (owner.range) {
                owner.version = root.version;
                owner.count += delta;
            }
        }
    };
    const auto compare = [&](LegacyElement left, LegacyElement right) {
        if (!left.bits || !right.bits) return (left.bits != 0) - (right.bits != 0);
        if (left.kind != Kind::Object || right.kind != Kind::Object ||
            !storage_.boxed(left.bits) || !storage_.boxed(right.bits))
            site.error(5, "ArrayList ordering requires boxed Int32 or null");
        const auto a = storage_.unbox(left.bits);
        const auto b = storage_.unbox(right.bits);
        return (a > b) - (a < b);
    };
    switch (op) {
    case L::Count: return Value::number(size);
    case L::Capacity: return Value::number(view.adapter ? size : static_cast<int32_t>(root.capacity));
    case L::Reserve: case L::Trim: {
        writable(true);
        if (view.range && op == L::Trim) not_supported();
        const auto capacity = op == L::Reserve ? at(0) : size;
        if (capacity < size) range_error();
        if (!view.range && !view.adapter && static_cast<uint32_t>(capacity) != root.capacity)
            reserve(root, capacity ? static_cast<uint32_t>(capacity) : 4u);
        return {};
    }
    case L::FixedFlag: return Value::number(view.fixed);
    case L::ReadOnlyFlag: return Value::number(view.read_only);
    case L::SyncFlag: return Value::number(view.synchronized);
    case L::Root: return {view.root, Kind::Object};
    case L::Range:
        window(at(0), at(1));
        return wrapper(receiver, at(0), at(1));
    case L::Clone: {
        const auto clone = create(static_cast<uint32_t>(size), read(receiver));
        auto& target = legacy_lists_.at(clone.bits);
        target.fixed = view.fixed;
        target.read_only = view.read_only;
        target.synchronized = view.synchronized;
        return clone;
    }
    case L::Item: return as_value(data[index(at(0))]);
    case L::Assign:
        writable(false);
        data[index(at(0))] = element(args.at(1));
        changed(0);
        return {};
    case L::Add: case L::Insert: case L::AddRange: case L::InsertRange: case L::SetRange: {
        const bool overwrite = op == L::SetRange;
        writable(!overwrite);
        const auto start = op == L::Add || op == L::AddRange ? size : at(0);
        if (start < 0 || start > size) range_error();
        auto items = op == L::Add || op == L::Insert ?
            std::vector<LegacyElement>{element(args.back())} : read(args.back());
        if (items.empty()) return {};
        if (overwrite) {
            if (items.size() > static_cast<size_t>(size - start)) range_error();
            std::copy(items.begin(), items.end(), data.begin() + first + start);
            changed(0);
        } else {
            const auto count = static_cast<uint32_t>(items.size());
            if (count > legacy_limit - data.size()) site.error(7, "ArrayList element limit");
            const auto needed = static_cast<uint32_t>(data.size()) + count;
            if (needed > root.capacity) reserve(root, std::max(needed, root.capacity ? root.capacity * 2 : 4u));
            data.insert(data.begin() + first + start, items.begin(), items.end());
            changed(static_cast<int32_t>(count));
        }
        return op == L::Add ? Value::number(size) : Value{};
    }
    case L::Clear: case L::RemoveAt: case L::RemoveRange: {
        writable(true);
        const auto start = op == L::Clear ? 0 : at(0);
        const auto count = op == L::Clear ? size : op == L::RemoveAt ? 1 : at(1);
        if (op == L::RemoveAt) index(start);
        window(start, count);
        if (count || op == L::Clear) {
            data.erase(data.begin() + first + start, data.begin() + first + start + count);
            changed(-count);
        }
        return {};
    }
    case L::Remove: case L::Contains: case L::IndexOf: case L::LastIndexOf: {
        if (op == L::Remove) writable(true);
        const bool backward = op == L::LastIndexOf;
        const auto start = args.size() > 1 ? at(1) : backward ? size - 1 : 0;
        if (backward && !size) return Value::number(-1);
        if (start < 0 || start > size || (backward && start == size)) range_error();
        const auto available = backward ? start + 1 : size - start;
        const auto count = args.size() > 2 ? at(2) : available;
        if (count < 0 || count > available) range_error();
        int32_t found = -1;
        for (int32_t step = 0; step < count; ++step) {
            const auto i = backward ? start - step : start + step;
            if (object_equal(as_value(data[first + i]), args.at(0), false)) {
                found = i;
                break;
            }
        }
        if (op == L::Contains) return Value::number(found >= 0);
        if (op != L::Remove) return Value::number(found);
        if (found >= 0) {
            data.erase(data.begin() + first + found);
            changed(-1);
        }
        return {};
    }
    case L::Sort: case L::Reverse: case L::BinarySearch: {
        const bool search = op == L::BinarySearch;
        if (!search) writable(false);
        const bool ranged = args.size() >= (search ? 4u : 2u);
        const auto start = ranged ? at(0) : 0;
        const auto count = ranged ? at(1) : size;
        window(start, count);
        if (search) {
            const auto needle = element(args.at(ranged ? 2 : 0));
            auto low = start;
            auto high = low + count - 1;
            while (low <= high) {
                const auto mid = low + (high - low) / 2;
                const auto order = compare(data[first + mid], needle);
                if (!order) return Value::number(mid);
                if (order < 0) low = mid + 1;
                else high = mid - 1;
            }
            return Value::number(~low);
        }
        const auto begin = data.begin() + first + start;
        if (op == L::Reverse) {
            std::reverse(begin, begin + count);
        } else {
            // Equal boxed values may have different identities. Preserve
            // the managed array sort's permutation, including equal keys.
            std::vector<int32_t> order;
            order.reserve(count);
            for (int32_t i = 0; i < count; ++i) order.push_back(i);
            sort_with_callback(storage_, order, [&](int32_t x, int32_t y) { return compare(begin[x], begin[y]); });
            std::vector<LegacyElement> sorted;
            sorted.reserve(count);
            for (const auto i : order) sorted.push_back(begin[i]);
            std::copy(sorted.begin(), sorted.end(), begin);
        }
        changed(0);
        return {};
    }
    case L::CopyTo: case L::ToArray: {
        const bool ranged = args.size() == 4;
        const auto start = ranged ? at(0) : 0;
        const auto count = ranged ? at(3) : size;
        const auto offset = ranged ? at(2) : args.size() == 2 ? at(1) : 0;
        window(start, count);
        const bool typed = op == L::ToArray && !args.empty();
        if (typed && !args.front().bits) site.error(6, "System.ArgumentNullException");
        if (typed && args.front().bits != static_cast<uint32_t>(Kind::I32))
            site.error(5, "ArrayList typed copy requires Int32");
        const auto dest = typed ? Value{storage_.array(size), Kind::Array} :
            op == L::ToArray ? new_object_array(size, site) : args.at(ranged ? 1 : 0);
        if (!dest.bits) site.error(6, "System.ArgumentNullException");
        if (offset < 0) range_error();
        if (count > storage_.length(dest.bits) - offset) argument_error();
        for (int32_t i = 0; i < count; ++i) {
            const auto item = data[first + start + i];
            if (dest.kind == Kind::Array) {
                if (!item.bits || item.kind != Kind::Object || !storage_.boxed(item.bits))
                    site.error(6, "System.InvalidCastException");
                storage_.set_element(dest.bits, offset + i, storage_.unbox(item.bits));
            } else {
                storage_.set_object_element(dest.bits, offset + i, item);
            }
        }
        return op == L::ToArray ? dest : Value{};
    }
    case L::Enumerate: {
        const auto start = args.empty() ? 0 : at(0);
        const auto count = args.empty() ? size : at(1);
        window(start, count);
        if (legacy_cursors_.size() >= 65536) site.error(7, "ArrayList cursor limit");
        legacy_cursors_.push_back({view.root, root.version, first + start, count, -1, {}});
        return {legacy_cursor_tag | static_cast<uint32_t>(legacy_cursors_.size()), Kind::ArrayEnumerator};
    }
    default: site.error(5, "unsupported ArrayList operation");
    }
}
