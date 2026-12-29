// Included by list_value.cpp. A value holds the identity of its immutable
// buffer, not the address of a builder. Zero denotes default, not Empty.
uint32_t IntLists::immutable_empty() {
    if (!immutable_array_empty_) immutable_array_empty_ = static_cast<uint32_t>(create({}, 0).bits);
    return immutable_array_empty_;
}

uint32_t IntLists::immutable_storage(Storage& storage, uint32_t id) {
    if (!id) return 0;
    const auto found = immutable_views_.find(id);
    if (found != immutable_views_.end()) return found->second;
    const auto size = length(id);
    // ImmutableArray<T>.Empty has its own zero-length array, distinct from
    // Array.Empty<T>(). Their identities are visible through AsArray.
    const auto data = storage.array(size);
    for (int32_t i = 0; i < size; ++i) storage.set_element(data, i, item(id, i));
    immutable_views_.emplace(id, data);
    return data;
}

int32_t IntLists::immutable_item(Storage& storage, uint32_t id, int32_t index) const {
    const auto found = immutable_views_.find(id);
    return found == immutable_views_.end() ? item(id, index) : storage.element(found->second, index);
}

Number IntLists::immutable_array(Storage& storage, const Call& call, uint32_t receiver,
                                 const std::vector<Number>& args,
                                 const std::function<std::vector<int32_t>(size_t)>& source,
                                 const std::function<SpanView(size_t)>& span,
                                 const std::function<int32_t(size_t, int32_t, int32_t)>& callback) {
    using A = IAOp;
    constexpr auto frozen = Kind::IntImmutableArray;
    constexpr auto mutable_array = Kind::IntArrayBuilder;
    const auto op = static_cast<A>(call.id);
    const auto& params = call.signature.parameters;
    const bool builder = call.owner.kind == mutable_array;
    const auto at = [&](size_t i) { return interp::signed_bits(static_cast<uint32_t>(args.at(i).bits)); };
    const auto id_at = [&](size_t i) { return static_cast<uint32_t>(args.at(i).bits); };
    const auto window = [](int32_t index, int32_t count, int32_t size) {
        if (index < 0 || count < 0 || index > size || count > size - index) range_error();
    };
    const auto freeze = [&](std::vector<int32_t> values) {
        if (values.empty()) return Number{frozen, immutable_empty()};
        return Number{frozen, materialize(std::move(values)).bits};
    };
    // MemoryMarshal.TryGetArray may have exposed the same managed array to
    // another method. Bulk operations must read its current contents too.
    const auto refresh = [&](uint32_t id) {
        const auto it = immutable_views_.find(id);
        if (it == immutable_views_.end()) return;
        auto& values = lists_.at(id - 1).data;
        for (int32_t i = 0; i < static_cast<int32_t>(values.size()); ++i)
            values[i] = storage.element(it->second, i);
    };
    const auto read_source = [&](size_t index) -> std::vector<int32_t> {
        const auto type = params.at(index).kind;
        if (type == Kind::Span || type == Kind::ReadOnlySpan) {
            const auto view = span(index);
            if (view.length > item_limit) exhausted();
            std::vector<int32_t> values;
            values.reserve(view.length);
            for (uint32_t i = 0; i < view.length; ++i) values.push_back(view.get(i));
            return values;
        }
        if (type == frozen || type == mutable_array) {
            const auto id = id_at(index);
            if (!id) {
                if (type == mutable_array) null_argument();
                no_instance();
            }
            if (type == frozen) refresh(id);
            return lists_.at(id - 1).data;
        }
        return source(index);
    };

    if (op == A::GetArray) return {Kind::Array, immutable_storage(storage, id_at(0))};
    if (op == A::WrapArray) {
        const auto array = id_at(0);
        if (!array) return {frozen, 0};
        for (const auto& view : immutable_views_)
            if (view.second == array) return {frozen, view.first};
        const auto size = storage.length(array);
        if (static_cast<uint32_t>(size) > item_limit) exhausted();
        std::vector<int32_t> values;
        values.reserve(size);
        for (int32_t i = 0; i < size; ++i) values.push_back(storage.element(array, i));
        const auto id = static_cast<uint32_t>(materialize(std::move(values)).bits);
        immutable_views_.emplace(id, array);
        return {frozen, id};
    }
    if (op == A::Create) {
        std::vector<int32_t> values;
        for (size_t i = 0; i < args.size(); ++i) values.push_back(at(i));
        return freeze(std::move(values));
    }
    if (op == A::CreateBuilder) {
        const auto capacity = args.empty() ? 8 : at(0);
        if (capacity < 0) range_error();
        return {mutable_array, create({}, static_cast<uint32_t>(capacity)).bits};
    }
    if (op == A::CreateSource) {
        if (args.size() == 1 && params.front().kind == Kind::Array && !id_at(0)) return freeze({});
        auto values = read_source(0);
        if (args.size() == 1) return freeze(std::move(values));
        const auto size = static_cast<int32_t>(values.size());
        window(at(1), at(2), size);
        if (params.front().kind == frozen && at(2) == size) return args.front();
        return freeze({values.begin() + at(1), values.begin() + at(1) + at(2)});
    }
    if (op == A::Project) {
        auto values = read_source(0);
        const bool ranged = args.size() >= 4;
        const auto selector = ranged ? 3u : 1u;
        const auto size = static_cast<int32_t>(values.size());
        const auto first = ranged ? at(1) : 0;
        const auto count = ranged ? at(2) : size;
        window(first, count, size);
        if (!id_at(selector)) null_argument();
        const auto extra = selector + 1 < args.size() ? at(selector + 1) : 0;
        std::vector<int32_t> output;
        output.reserve(count);
        for (int32_t i = 0; i < count; ++i) output.push_back(callback(selector, values[first + i], extra));
        return freeze(std::move(output));
    }
    // Projection re-enters the interpreter. Keep unrelated builder and
    // element-operation temporaries out of that recursive path.
    const auto operate = [&]() -> Number {
        if (op == A::Equal || op == A::NotEqual) {
            const auto left = call.signature.instance ? receiver : id_at(0);
            return integer((left == id_at(args.size() - 1)) == (op == A::Equal));
        }
        if (op == A::IsDefault) return integer(!receiver);
        if (op == A::DefaultOrEmpty) return integer(!receiver || !length(receiver));
        if (op == A::Clear && !builder) return freeze({});
        if (op == A::Search) receiver = id_at(0);
        if (!receiver) no_instance();
        if (!builder && op != A::Item && op != A::Count && op != A::IsEmpty && op != A::GetEnumerator)
            refresh(receiver);
        auto& list = lists_.at(receiver - 1);
        const auto& data = list.data;
        const auto size = static_cast<int32_t>(data.size());
        const auto initial_version = list.version;
        const auto unchanged = [&] {
            if (list.version != initial_version) throw StorageError{5, "builder mutated during projection"};
        };
        const auto checked_index = [&](int32_t index) {
            if (index < 0 || index >= size) throw StorageError{6, "System.IndexOutOfRangeException"};
            return index;
        };
        const auto grow = [&](uint32_t requested) {
            if (requested > list.capacity) reserve(list, std::max(requested, list.capacity * 2));
        };
        switch (op) {
        case A::IsEmpty: return integer(!size);
        case A::Count: return integer(size);
        case A::Capacity: return integer(list.capacity);
        case A::Reserve:
            if (at(0) < size) argument_error();
            reserve(list, static_cast<uint32_t>(at(0)));
            return {};
        case A::Resize:
            if (at(0) < 0) range_error();
            grow(static_cast<uint32_t>(at(0)));
            list.data.resize(at(0));
            ++list.version;
            return {};
        case A::Item: return integer(immutable_item(storage, receiver, checked_index(at(0))));
        case A::GetEnumerator: return {Kind::IntArrayIterator, receiver};
        case A::ToBuilder:
            return {mutable_array, create(data, size ? static_cast<uint32_t>(size) : 8u).bits};
        case A::ToArray: return invoke(storage, Call{{}, {}, 0, Builtin::IntList, static_cast<uint32_t>(Op::ToArray)},
                                       receiver, {});
        case A::Snapshot: return freeze(data);
        case A::Move: case A::Drain: {
            if (op == A::Move && static_cast<uint32_t>(size) != list.capacity)
                throw StorageError{6, "System.InvalidOperationException"};
            const bool full = static_cast<uint32_t>(size) == list.capacity;
            // A moved builder relinquishes ownership. Release its element budget
            // before publishing the array to avoid charging both allocations.
            auto values = std::move(list.data);
            list.data.clear();
            reserve(list, 0);
            ++list.version;
            if (full && !size) return {frozen, create({}, 0).bits};
            if (values.capacity() > values.size()) values = std::vector<int32_t>(values.begin(), values.end());
            return freeze(std::move(values));
        }
        case A::Contains: return integer(std::find(data.begin(), data.end(), at(0)) != data.end());
        case A::IndexOf: case A::LastIndexOf: {
            const bool reverse = op == A::LastIndexOf;
            const auto n = params.size() - (params.back() == equality_comparer ? 1u : 0u);
            const auto start = n > 1 ? at(1) : reverse ? size - 1 : 0;
            if (n > 1 && (start < 0 || start > size)) range_error();
            const auto count = n > 2 ? at(2) : reverse ? start + 1 : size - start;
            if (!size && !count && (start == 0 || start == -1)) return integer(-1);
            if (reverse) {
                if (start < 0 || start >= size || count < 0 || count > start + 1) range_error();
            } else {
                window(start, count, size);
            }
            for (int32_t i = 0; i < count; ++i) {
                const auto index = reverse ? start - i : start + i;
                if (data[index] == at(0)) return integer(index);
            }
            return integer(-1);
        }
        case A::Search: {
            const bool ranged = args.size() >= 4;
            auto low = ranged ? at(1) : 0;
            const auto count = ranged ? at(2) : size;
            if (low < 0 || count < 0) range_error();
            if (low > size || count > size - low) argument_error();
            auto high = low + count - 1;
            const auto needle = ranged ? at(3) : at(1);
            while (low <= high) {
                const auto mid = low + (high - low) / 2;
                if (data[mid] == needle) return integer(mid);
                if (data[mid] < needle) low = mid + 1;
                else high = mid - 1;
            }
            return integer(~low);
        }
        case A::CopyTo: {
            if (params.front().kind == Kind::Span) {
                const auto view = span(0);
                if (data.size() > view.length) range_error();
                for (uint32_t i = 0; i < data.size(); ++i) view.set(i, data[i]);
                return {};
            }
            const bool ranged = args.size() == 4;
            const auto dest = id_at(ranged ? 1 : 0);
            if (!dest) null_argument();
            const auto first = ranged ? at(0) : 0;
            const auto offset = ranged ? at(2) : args.size() == 2 ? at(1) : 0;
            const auto count = ranged ? at(3) : size;
            if (first < 0 || offset < 0 || count < 0) range_error();
            if (count > size - first || count > storage.length(dest) - offset) argument_error();
            for (int32_t i = 0; i < count; ++i) storage.set_element(dest, offset + i, data[first + i]);
            return {};
        }
        case A::Slice:
            window(at(0), at(1), size);
            if (at(1) == size) return {frozen, receiver};
            return freeze({data.begin() + at(0), data.begin() + at(0) + at(1)});
        default: break;
        }

        const Number original{frozen, receiver};
        std::vector<int32_t> copy;
        const bool detached = !builder || op == A::CompareSort || op == A::RemoveAll;
        if (detached) copy = data;
        auto& target = detached ? copy : list.data;
        Number result{};
        switch (op) {
        case A::Clear:
            target.clear();
            break;
        case A::SetItem:
            if (!builder) window(at(0), 1, size);
            target[checked_index(at(0))] = at(1);
            break;
        case A::Add: case A::Insert: {
            const auto index = op == A::Add ? size : at(0);
            window(index, 0, size);
            if (target.size() == item_limit) exhausted();
            if (builder) grow(static_cast<uint32_t>(size + 1));
            target.insert(target.begin() + index, at(args.size() - 1));
            break;
        }
        case A::InsertRange: case A::AddRange: {
            const auto index = op == A::AddRange ? size : at(0);
            window(index, 0, size);
            auto items = read_source(op == A::AddRange ? 0 : 1);
            unchanged();
            if (op == A::AddRange && args.size() == 2) {
                window(0, at(1), static_cast<int32_t>(items.size()));
                items.resize(at(1));
            }
            if (items.empty()) return builder ? Number{} : original;
            if (items.size() > item_limit - target.size()) exhausted();
            if (builder) grow(static_cast<uint32_t>(target.size() + items.size()));
            target.insert(target.begin() + index, items.begin(), items.end());
            break;
        }
        case A::RemoveAt: case A::RemoveRange: {
            const auto count = op == A::RemoveAt ? 1 : at(1);
            window(at(0), count, size);
            if (!count) return builder ? Number{} : original;
            target.erase(target.begin() + at(0), target.begin() + at(0) + count);
            break;
        }
        case A::Remove: case A::Replace: {
            const auto it = std::find(target.begin(), target.end(), at(0));
            if (it == target.end()) {
                if (op == A::Replace && !builder) argument_error();
                if (!builder) return original;
                return op == A::Remove ? integer(0) : Number{};
            }
            if (op == A::Replace) *it = at(1);
            else {
                target.erase(it);
                result = integer(1);
            }
            break;
        }
        case A::RemoveSequence: {
            const auto items = read_source(0);
            unchanged();
            std::map<int32_t, size_t> remaining;
            for (auto value : items) ++remaining[value];
            const auto end = std::remove_if(target.begin(), target.end(), [&](int32_t value) {
                const auto it = remaining.find(value);
                if (it == remaining.end() || !it->second) return false;
                --it->second;
                return true;
            });
            if (end == target.end()) return builder ? Number{} : original;
            target.erase(end, target.end());
            break;
        }
        case A::Reverse:
            std::reverse(target.begin(), target.end());
            break;
        case A::Sort: {
            const auto start = args.size() == 3 ? at(0) : 0;
            const auto count = args.size() == 3 ? at(1) : size;
            window(start, count, size);
            const auto first = target.begin() + start;
            if (!builder && std::is_sorted(first, first + count)) return original;
            std::sort(first, first + count);
            break;
        }
        case A::CompareSort:
            if (!id_at(0)) null_argument();
            sort_with_callback(storage, target, [&](int32_t x, int32_t y) {
                return callback(0, x, y);
            });
            unchanged();
            break;
        case A::RemoveAll: {
            if (!id_at(0)) null_argument();
            const auto end = std::remove_if(target.begin(), target.end(), [&](int32_t value) {
                return callback(0, value, 0) != 0;
            });
            unchanged();
            if (end == target.end()) return builder ? Number{} : original;
            target.erase(end, target.end());
            break;
        }
        default: throw StorageError{5, "unsupported immutable array operation"};
        }
        // Removing the last element allocates a distinct zero-length buffer.
        // Clear and empty factory results use the shared empty identity.
        if (!builder) return {frozen, materialize(std::move(target)).bits};
        if (detached) list.data.assign(target.begin(), target.end());
        ++list.version;
        return result;
    };
    return operate();
}
