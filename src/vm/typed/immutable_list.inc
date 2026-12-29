// Included by list_value.cpp. Only Int32 leaves are supported. Published
// lists never share a mutable backing vector with a builder.
Number IntLists::immutable(Storage& storage, const Call& call, uint32_t receiver, const std::vector<Number>& args,
                           const std::function<std::vector<int32_t>(size_t)>& sequence,
                           const std::function<int32_t(int32_t, int32_t)>& callback) {
    const auto op = static_cast<Op>(call.id);
    constexpr auto frozen = Kind::IntImmutableList;
    constexpr auto mutable_list = Kind::IntImmutableBuilder;
    const auto at = [&](size_t i) { return interp::signed_bits(static_cast<uint32_t>(args.at(i).bits)); };
    const auto publish = [&](Number value) {
        auto& result = lists_.at(static_cast<uint32_t>(value.bits) - 1);
        result.count = static_cast<uint32_t>(result.data.size());
        if (!result.count) {
            if (!immutable_empty_) immutable_empty_ = static_cast<uint32_t>(value.bits);
            return Number{frozen, immutable_empty_};
        }
        return Number{frozen, value.bits};
    };
    const auto freeze = [&](std::vector<int32_t> values) {
        if (values.empty() && immutable_empty_) return Number{frozen, immutable_empty_};
        return publish(materialize(std::move(values)));
    };
    if (!call.signature.instance) {
        if (op == Op::IndexOf || op == Op::LastIndexOf) {
            receiver = static_cast<uint32_t>(args.front().bits);
            if (!receiver) null_argument();
            std::vector<Number> input(args.begin() + 1, args.end());
            if (call.signature.parameters.back() == equality_comparer) input.pop_back();
            return invoke(storage, call, receiver, input);
        }
        if (op == Op::Construct) {
            if (call.signature.result.kind == mutable_list) return {mutable_list, create({}, 0).bits};
            return freeze({});
        }
        if (op == Op::SingleItem) return freeze({at(0)});
        if (op == Op::SourceCtor) {
            if (args.front().kind == frozen && args.front().bits) return args.front();
            return freeze(sequence(0));
        }
        if (op != Op::Snapshot) throw StorageError{5, "unsupported immutable list factory"};
        receiver = static_cast<uint32_t>(args.front().bits);
        if (!receiver) null_argument();
    }
    if (!receiver) no_instance();
    auto& list = lists_.at(receiver - 1);
    const auto& data = list.data;
    const auto size = static_cast<int32_t>(data.size());
    const bool builder = call.owner.kind == mutable_list;
    const auto window = [&](int32_t index, int32_t count) {
        if (index < 0 || count < 0 || index > size || count > size - index) range_error();
    };
    switch (op) {
    case Op::Snapshot:
        if (!list.snapshot || list.snapshot_version != list.version) {
            list.snapshot = static_cast<uint32_t>(freeze(data).bits);
            list.snapshot_version = list.version;
        }
        return {frozen, list.snapshot};
    case Op::ToBuilder: {
        const auto id = materialize(data).bits;
        lists_.back().count = list.count;
        lists_.back().snapshot = receiver;
        return {mutable_list, id};
    }
    case Op::IsEmpty: return integer(data.empty());
    case Op::Count: case Op::Item: case Op::Contains:
        return invoke(storage, call, receiver, args);
    case Op::CopyTo: {
        const bool ranged = args.size() == 4;
        const auto dest = static_cast<uint32_t>(args.at(ranged ? 1 : 0).bits);
        if (!dest) null_argument();
        const auto index = ranged ? at(0) : 0;
        const auto offset = ranged ? at(2) : args.size() == 2 ? at(1) : 0;
        const auto count = ranged ? at(3) : size;
        window(index, count);
        if (offset < 0 || count > storage.length(dest) - offset) range_error();
        for (int32_t i = 0; i < count; ++i) storage.set_element(dest, offset + i, data[index + i]);
        return {};
    }
    case Op::IndexOf: case Op::LastIndexOf: {
        auto input = args;
        if (input.size() == 4) input.pop_back();
        if (op == Op::IndexOf && input.size() == 3) window(at(1), at(2));
        return invoke(storage, call, receiver, input);
    }
    case Op::GetRange:
        window(at(0), at(1));
        return freeze({data.begin() + at(0), data.begin() + at(0) + at(1)});
    case Op::BinarySearch:
        if (args.size() == 4) window(at(0), at(1));
        return invoke(storage, call, receiver, args);
    case Op::FindAll: case Op::ConvertAll:
        return publish(invoke_callback(storage, receiver, op, args, callback));
    case Op::Exists: case Op::Find: case Op::FindLast: case Op::FindIndex:
    case Op::FindLastIndex: case Op::TrueForAll: case Op::ForEach:
        return invoke_callback(storage, receiver, op, args, callback);
    default: break;
    }

    // Validate before allocating a private copy. Changes that require managed
    // callbacks also use a private copy on a builder, so an exception cannot
    // leave a partially filtered or partially sorted sequence.
    const Number original{frozen, receiver};
    if (op == Op::Clear && !builder) return freeze({});
    if (op == Op::RemoveRange || ((op == Op::Reverse || op == Op::Sort) && args.size() >= 2)) {
        window(at(0), at(1));
        if (!builder && op == Op::RemoveRange && !at(1)) return original;
    }
    if (op == Op::Insert || op == Op::InsertRange) window(at(0), 0);
    if (op == Op::RemoveAt || op == Op::SetItem) window(at(0), 1);
    if (!builder && op == Op::Remove && std::find(data.begin(), data.end(), at(0)) == data.end()) return original;
    if (!builder && op == Op::Reverse && (args.empty() ? size : at(1)) < 2) return original;

    const auto version_before = list.version;
    std::vector<int32_t> items;
    if (op == Op::InsertRange || op == Op::AddRange || op == Op::RemoveSequence) {
        items = sequence(op == Op::InsertRange ? 1 : 0);
        if (version_before != list.version) throw StorageError{5, "builder mutated during enumeration"};
        if (items.empty() && op == Op::RemoveSequence) return builder ? Number{} : original;
    }
    const bool delegated = op == Op::CompareSort || op == Op::RemoveAll;
    const auto id = builder && !delegated ? receiver : static_cast<uint32_t>(materialize(data).bits);
    auto& target = lists_.at(id - 1);
    Number result{};
    if (op == Op::Replace) {
        const auto it = std::find(target.data.begin(), target.data.end(), at(0));
        if (it == target.data.end()) argument_error();
        *it = at(1);
        ++target.version;
    } else if (op == Op::InsertRange || op == Op::AddRange) {
        insert_range(id, op == Op::InsertRange ? at(0) : size, items);
    } else if (op == Op::RemoveSequence) {
        // Remove one occurrence per operand in source order without
        // repeatedly shifting the suffix of a large list.
        std::map<int32_t, size_t> pending;
        for (auto value : items) ++pending[value];
        auto end = std::remove_if(target.data.begin(), target.data.end(), [&](int32_t value) {
            auto it = pending.find(value);
            if (it == pending.end() || !it->second) return false;
            --it->second;
            return true;
        });
        if (end != target.data.end()) {
            target.data.erase(end, target.data.end());
            ++target.version;
        }
        if (!builder && !target.version) return original;
    } else if (delegated) {
        result = invoke_callback(storage, id, op, args, callback);
        if (version_before != list.version) throw StorageError{5, "builder mutated during callback"};
        if (!builder && op == Op::RemoveAll && !result.bits) return original;
        if (builder && target.version) {
            list.data.swap(target.data);
            std::swap(list.capacity, target.capacity);
            ++list.version;
        }
    } else {
        result = invoke(storage, call, id, args);
    }
    if (!builder) return publish({frozen, id});
    list.count = static_cast<uint32_t>(list.data.size());
    return result;
}
