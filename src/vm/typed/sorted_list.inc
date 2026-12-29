// Included in list_value.cpp. The key and value buffers are always resized
// together. Int32 keys use signed ordering and never compare by subtraction.
Number IntLists::sorted_list(ListOp op, uint32_t receiver, const std::vector<Number>& args) {
    const auto at = [&](size_t i) { return interp::signed_bits(static_cast<uint32_t>(args.at(i).bits)); };
    if (op == Op::Construct || op == Op::CapacityCtor) {
        const auto capacity = op == Op::Construct ? 0 : at(0);
        if (capacity < 0) range_error();
        if (args.size() > (op == Op::Construct ? 0u : 1u) && args.back().bits &&
            (args.back().kind != Kind::IntComparer || args.back().bits != 1))
            throw StorageError{5, "unsupported sorted list comparer"};
        auto result = create({}, static_cast<uint32_t>(capacity));
        lists_.back().mapped.reserve(capacity);
        result.kind = Kind::IntSortedList;
        return result;
    }
    if (!receiver) no_instance();
    auto& list = lists_.at(receiver - 1);
    auto& keys = list.data;
    auto& values = list.mapped;
    const auto size = static_cast<int32_t>(keys.size());
    const auto change_capacity = [&](int32_t requested) {
        if (requested < size) range_error();
        if (requested == static_cast<int32_t>(list.capacity)) return;
        reserve(list, static_cast<uint32_t>(requested));
        std::vector<int32_t> next;
        next.reserve(requested);
        next.assign(values.begin(), values.end());
        values.swap(next);
    };
    const auto checked_index = [&](int32_t index) {
        if (index < 0 || index >= size) range_error();
        return index;
    };
    const auto erase = [&](int32_t index) {
        keys.erase(keys.begin() + index);
        values.erase(values.begin() + index);
        ++list.version;
    };
    switch (op) {
    case Op::Comparer: return {Kind::IntComparer, 1};
    case Op::Count: return integer(size);
    case Op::Capacity: return integer(list.capacity);
    case Op::SetCapacity: change_capacity(at(0)); return {};
    case Op::Trim:
        if (keys.size() < list.capacity * 9 / 10) change_capacity(size);
        return {};
    case Op::Clear:
        keys.clear();
        values.clear();
        ++list.version;
        return {};
    case Op::KeyAt: return integer(keys[checked_index(at(0))]);
    case Op::ValueAt: return integer(values[checked_index(at(0))]);
    case Op::SetValueAt:
        values[checked_index(at(0))] = at(1);
        ++list.version;
        return {};
    case Op::RemoveAt:
        erase(checked_index(at(0)));
        return {};
    case Op::ContainsValue: case Op::IndexOfValue: {
        const auto it = std::find(values.begin(), values.end(), at(0));
        if (op == Op::ContainsValue) return integer(it != values.end());
        return integer(it == values.end() ? -1 : static_cast<int32_t>(it - values.begin()));
    }
    default: break;
    }
    const auto key = at(0);
    const auto it = std::lower_bound(keys.begin(), keys.end(), key);
    const auto index = static_cast<int32_t>(it - keys.begin());
    const bool found = it != keys.end() && *it == key;
    switch (op) {
    case Op::ContainsKey: return integer(found);
    case Op::IndexOfKey: return integer(found ? index : -1);
    case Op::Remove:
        if (found) erase(index);
        return integer(found);
    case Op::TryGetValue:
        return found ? integer(values[index]) : Number{Kind::Null, 0};
    case Op::Item:
        if (!found) throw StorageError{6, "System.Collections.Generic.KeyNotFoundException"};
        return integer(values[index]);
    case Op::SetItem: case Op::Add:
        if (found) {
            if (op == Op::Add) argument_error();
            values[index] = at(1);
        } else {
            ensure(list, static_cast<uint32_t>(size + 1));
            values.reserve(list.capacity);
            keys.insert(keys.begin() + index, key);
            values.insert(values.begin() + index, at(1));
        }
        ++list.version;
        return {};
    default: throw StorageError{5, "unsupported sorted list operation"};
    }
}
