// Included by list_value.cpp alongside the common per-invocation list storage.
namespace {

// Growth steps measured by successive EnsureCapacity(previous + 1) calls on
// .NET 10.0.14. The interpreter stops at its aggregate element limit.
uint32_t hash_capacity(uint32_t minimum) {
    static constexpr uint32_t steps[] = {
        3, 7, 11, 17, 23, 29, 37, 47, 59, 71, 89, 107, 131, 163, 197, 239, 293, 353,
        431, 521, 631, 761, 919, 1103, 1327, 1597, 1931, 2333, 2801, 3371, 4049, 4861,
        5839, 7013, 8419, 10103, 12143, 14591, 17519, 21023, 25229, 30293, 36353, 43627,
        52361, 62851, 75431, 90523, 108631, 130363, 156437, 187751, 225307, 270371, 324449,
        389357, 467237, 560689, 672827, 807403, 968897
    };
    for (const auto size : steps) if (size >= minimum) return size;
    exhausted();
}

}  // namespace

bool IntLists::set_add(List& list, bool hash, int32_t value) {
    auto& data = list.data;
    if (hash) {
        if (list.positions.count(value)) return false;
        if (list.count == list.capacity) reserve(list, hash_capacity(list.capacity * 2));
        const auto slot = list.free_slots.empty() ? list.count : list.free_slots.back();
        if (!list.free_slots.empty()) list.free_slots.pop_back();
        const auto it = std::lower_bound(list.slots.begin(), list.slots.end(), slot);
        data.insert(data.begin() + (it - list.slots.begin()), value);
        list.slots.insert(it, slot);
        list.positions.emplace(value, slot);
        ++list.version;
    } else {
        // SortedSet bumps its enumerator version even on duplicate inserts.
        ++list.version;
        const auto it = std::lower_bound(data.begin(), data.end(), value);
        if (it != data.end() && *it == value) return false;
        const auto index = it - data.begin();
        ensure(list, list.count + 1);
        data.insert(data.begin() + index, value);
    }
    ++list.count;
    return true;
}

bool IntLists::set_remove(List& list, bool hash, int32_t value) {
    auto& data = list.data;
    if (hash) {
        const auto found = list.positions.find(value);
        if (found == list.positions.end()) return false;
        const auto slot = found->second;
        const auto it = std::lower_bound(list.slots.begin(), list.slots.end(), slot);
        data.erase(data.begin() + (it - list.slots.begin()));
        list.slots.erase(it);
        list.free_slots.push_back(slot);
        list.positions.erase(found);
    } else {
        if (data.empty()) return false;
        ++list.version;
        const auto it = std::lower_bound(data.begin(), data.end(), value);
        if (it == data.end() || *it != value) return false;
        data.erase(it);
    }
    --list.count;
    return true;
}

void IntLists::set_trim(List& list, uint32_t capacity) {
    if (capacity < list.count) range_error();
    if (capacity >= list.capacity) return;
    const auto size = hash_capacity(capacity);
    if (size >= list.capacity) return;
    reserve(list, size);
    ++list.version;
    list.free_slots.clear();
    for (uint32_t i = 0; i < list.count; ++i) {
        list.slots[i] = i;
        list.positions.at(list.data[i]) = i;
    }
}

Number IntLists::set_member(Kind kind, ListOp op, Storage& storage, uint32_t receiver,
                            const std::vector<Number>& args) {
    const bool hash = kind == Kind::IntHashSet;
    const auto at = [&](size_t i) { return interp::signed_bits(static_cast<uint32_t>(args.at(i).bits)); };
    if (op == Op::Construct || op == Op::CapacityCtor) {
        const int32_t capacity = op == Op::Construct ? 0 : at(0);
        if (capacity < 0) range_error();
        auto result = create({}, capacity ? hash_capacity(static_cast<uint32_t>(capacity)) : 0);
        result.kind = kind;
        return result;
    }
    if (!receiver) no_instance();
    auto& list = lists_.at(receiver - 1);
    const auto& data = list.data;
    switch (op) {
    case Op::Count: return integer(list.count);
    case Op::Comparer: return {Kind::IntComparer, hash ? equality_identity : 1u};
    case Op::Minimum: return integer(data.empty() ? 0 : data.front());
    case Op::Maximum: return integer(data.empty() ? 0 : data.back());
    case Op::Capacity: return integer(list.capacity);
    case Op::EnsureCapacity:
        if (at(0) < 0) range_error();
        if (static_cast<uint32_t>(at(0)) > list.capacity) reserve(list, hash_capacity(at(0)));
        return integer(list.capacity);
    case Op::Trim: case Op::SetCapacity:
        if (op == Op::SetCapacity && at(0) < 0) range_error();
        set_trim(list, op == Op::Trim ? list.count : static_cast<uint32_t>(at(0)));
        return {};
    case Op::Add: return integer(set_add(list, hash, at(0)));
    case Op::Remove: return integer(set_remove(list, hash, at(0)));
    case Op::Contains: case Op::TryGetValue: {
        const auto value = at(0);
        const bool found = hash ? list.positions.count(value) != 0 :
            std::binary_search(data.begin(), data.end(), value);
        if (op == Op::Contains) return integer(found);
        return found ? integer(value) : Number{Kind::Null, 0};
    }
    case Op::CopyTo: {
        const auto id = static_cast<uint32_t>(args.at(0).bits);
        if (!id) null_argument();
        const auto start = args.size() >= 2 ? at(1) : 0;
        const auto count = args.size() == 3 ? at(2) : static_cast<int32_t>(list.count);
        if (start < 0 || count < 0) range_error();
        if (storage.length(id) - start < count) argument_error();
        const auto used = std::min(count, static_cast<int32_t>(list.count));
        for (int32_t i = 0; i < used; ++i) storage.set_element(id, start + i, data[i]);
        return {};
    }
    case Op::Clear:
        list.data.clear();
        list.positions.clear();
        list.slots.clear();
        list.free_slots.clear();
        list.count = 0;
        if (!hash) ++list.version;
        return {};
    default: throw StorageError{5, "unsupported integer set operation"};
    }
}

Number IntLists::copy_hash(uint32_t source) {
    const auto& original = lists_.at(source - 1);
    // Dense copies preserve free slots, including the order of reuse. Sparse
    // copies reinsert only live elements into a table sized for the count.
    const auto bound = 2 * (original.count + 1);
    if (!original.count || (bound < original.capacity && hash_capacity(bound) < original.capacity))
        return from_sequence(Kind::IntHashSet, original.data, true);
    auto result = create({}, original.capacity);
    lists_.back() = original;
    lists_.back().version = 0;
    result.kind = Kind::IntHashSet;
    return result;
}

Number IntLists::set_operation(Kind kind, ListOp op, uint32_t receiver, const std::vector<int32_t>& values,
                               uint32_t hash_source, uint32_t sorted_source) {
    if (!receiver) no_instance();
    if (values.size() > item_limit) exhausted();
    auto& list = lists_.at(receiver - 1);
    const bool hash = kind == Kind::IntHashSet;
    if (!hash) {
        // SortedSet's bulk paths can replace a tree even when the result
        // contains exactly the same elements. A self-intersection is a no-op.
        if (op == Op::Intersect) {
            if (!list.count || sorted_source == receiver) return {};
            ++list.version;
        }
        if (op == Op::Union) {
            const bool rebuild = sorted_source && (!list.count || values.size() > list.count / 2);
            if (rebuild) ++list.version;
            for (const auto value : values) {
                if (!std::binary_search(list.data.begin(), list.data.end(), value))
                    set_add(list, false, value);
            }
            return {};
        }
        if (op == Op::Except) {
            if (!list.count) return {};
            const auto low = list.data.front();
            const auto high = list.data.back();
            // The ordered path attempts every removal in the original
            // bounds. Other sequences check membership before removing.
            for (const auto value : values) {
                if (value < low || value > high) continue;
                if (sorted_source || std::binary_search(list.data.begin(), list.data.end(), value))
                    set_remove(list, false, value);
            }
            return {};
        }
    }
    if (hash && hash_source == receiver && (op == Op::SymmetricExcept || op == Op::Except)) {
        list.data.clear();
        list.positions.clear();
        list.slots.clear();
        list.free_slots.clear();
        list.count = 0;
        return {};
    }
    if (hash && hash_source && op == Op::SymmetricExcept) {
        // A same-comparer hash source is unique, so each removed slot is
        // immediately available to a later element in this operation.
        for (const auto value : values) {
            if (!set_remove(list, true, value)) set_add(list, true, value);
        }
        return {};
    }
    if (op == Op::Union || op == Op::Except) {
        for (const auto value : values) {
            if (op == Op::Union) set_add(list, hash, value);
            else set_remove(list, hash, value);
        }
        return {};
    }
    std::unordered_set<int32_t> other(values.begin(), values.end());
    if (op == Op::Intersect || op == Op::SymmetricExcept) {
        // Snapshot both operands before changing the receiver. For the
        // symmetric difference, allocate new slots before releasing old ones.
        const auto previous = list.data;
        if (op == Op::SymmetricExcept) {
            for (const auto value : values) set_add(list, hash, value);
        }
        for (const auto value : previous) {
            if ((other.count(value) != 0) == (op == Op::SymmetricExcept)) set_remove(list, hash, value);
        }
        return {};
    }
    size_t common = 0;
    for (const auto value : list.data) if (other.count(value)) ++common;
    const auto count = list.data.size();
    switch (op) {
    case Op::IsSubset: return integer(common == count);
    case Op::IsSuperset: return integer(common == other.size());
    case Op::IsProperSubset: return integer(common == count && count < other.size());
    case Op::IsProperSuperset: return integer(common == other.size() && count > other.size());
    case Op::Overlaps: return integer(common != 0);
    case Op::SetEquals: return integer(common == count && count == other.size());
    default: throw StorageError{5, "unsupported integer set comparison"};
    }
}
