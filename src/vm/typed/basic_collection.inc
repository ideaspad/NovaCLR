// VB Collection is one-based for numeric access. A key and a numeric
// string are both names, never ordinal indices. Keep original VM values
// so retrieval and enumeration preserve box identity.
struct VbItem {
    Value value;
    uint32_t key;
};
struct VbIteration {
    uint32_t owner;
    size_t next = 0;
    bool finished = false;
    Value current{0, Kind::Object};
};
std::vector<std::vector<VbItem>> vb_collections_;
std::vector<VbIteration> vb_cursors_;
size_t vb_entries_ = 0;

Value vb_iteration(const Call& call, Value receiver, Location site) {
    auto& cursor = vb_cursors_.at(receiver.bits - 1);
    const auto& entries = vb_collections_.at(cursor.owner - 1);
    switch (static_cast<ArrayOp>(call.id)) {
    case ArrayOp::Current: return cursor.current;
    case ArrayOp::Reset:
        cursor = {cursor.owner};
        return {};
    case ArrayOp::MoveNext:
        if (!cursor.finished && cursor.next < entries.size()) {
            cursor.current = entries[cursor.next++].value;
            return Value::number(1);
        }
        cursor.finished = true;
        cursor.current = {0, Kind::Object};
        return Value::number(0);
    default: site.error(3, "invalid VB collection cursor operation");
    }
}

[[noreturn]] void vb_collection_argument(const char16_t* name, Location site,
                                        const char* reason = "System.ArgumentException") {
    const auto id = exception_id(reason, site);
    auto& error = exception_types_.at(id - 1);
    error.parameter = strings_.create(name);
    error.message = exception_text(strings_, reason, 0, error.parameter, 0);
    throw Raised{{6, site.token, site.il, reason}, id};
}

Value vb_collection(const Call& call, Value receiver, const std::vector<Value>& args, Location site) {
    using Action = basic_runtime::CollectionOp;
    const auto op = static_cast<Action>(call.id);
    if (op == Action::Create) {
        if (vb_collections_.size() >= 4096) site.error(7, "VB collection limit");
        vb_collections_.emplace_back();
        return {static_cast<uint32_t>(vb_collections_.size()), Kind::VbCollection};
    }
    site.nonnull(receiver);
    auto& entries = vb_collections_.at(receiver.bits - 1);
    const auto count = entries.size();
    if (op == Action::Count) return Value::number(static_cast<uint32_t>(count));
    if (op == Action::Enumerate) {
        if (vb_cursors_.size() >= 4096) site.error(7, "VB collection cursor limit");
        vb_cursors_.push_back({receiver.bits});
        return {static_cast<uint32_t>(vb_cursors_.size()), Kind::VbCursor};
    }
    if (op == Action::Clear) {
        vb_entries_ -= count;
        entries.clear();
        for (auto& cursor : vb_cursors_)
            if (cursor.owner == receiver.bits && cursor.next) cursor.finished = true;
        return {};
    }
    const auto find_key = [&](std::u16string_view name) {
        for (size_t i = 0; i < count; ++i) {
            const auto id = entries[i].key;
            if (id && compare_char_text(strings_.text(id), name, true) == 0) return i;
        }
        return count;
    };
    const auto normalized = [&](uint32_t id) { return normalize_text(strings_.text(id), 1); };
    const auto locate = [&](Value input, const char16_t* parameter, bool before, bool after) -> size_t {
        const bool boxed_char = input.bits && input.kind == Kind::Object && storage_.boxed(input.bits, Kind::Character);
        if (input.bits && (input.kind == Kind::String || boxed_char)) {
            const auto key = boxed_char
                ? std::u16string(1, static_cast<char16_t>(storage_.unbox(input.bits, Kind::Character)))
                : normalized(input.bits);
            const auto index = find_key(key);
            if (index == count) vb_collection_argument(parameter, site);
            return index + (after ? 1u : 0u);
        }
        int32_t index = 0;
        if (input.kind == Kind::I32) index = input.integer();
        else if (input.bits) {
            try {
                const auto converted = basic_runtime::convert(storage_, strings_, bytes_, chars_, decimals_,
                                                              input.numeric(), 8, false);
                index = interp::signed_bits(static_cast<uint32_t>(converted.bits));
            } catch (const StorageError& error) {
                if (error.status != 6 || before || after) throw;
                vb_collection_argument(u"Index", site);
            }
        }
        const auto position = static_cast<int64_t>(index) - (after ? 0 : 1);
        if (position < 0 || position > static_cast<int64_t>(count) ||
            (!before && !after && position == static_cast<int64_t>(count))) {
            if (before || after) vb_collection_argument(u"Index", site, "System.ArgumentOutOfRangeException");
            site.error(6, "System.IndexOutOfRangeException");
        }
        return static_cast<size_t>(position);
    };
    if (op == Action::Add) {
        if (args[2].bits && args[3].bits) site.error(6, "System.ArgumentException");
        uint32_t key = args[1].bits;
        if (key) {
            const auto folded = normalized(key);
            if (find_key(folded) != count) site.error(6, "System.ArgumentException");
            if (folded != strings_.text(key)) key = strings_.create(folded);
        }
        size_t position = count;
        if (args[2].bits) position = locate(args[2], u"Before", true, false);
        if (args[3].bits) position = locate(args[3], u"After", false, true);
        if (vb_entries_ >= 65536) site.error(7, "VB collection item limit");
        entries.insert(entries.begin() + static_cast<ptrdiff_t>(position), {args[0], key});
        ++vb_entries_;
        for (auto& cursor : vb_cursors_)
            if (cursor.owner == receiver.bits && position < cursor.next) ++cursor.next;
        return {};
    }
    if (op == Action::Contains) {
        if (!args[0].bits) vb_collection_argument(u"Key", site);
        return Value::number(find_key(normalized(args[0].bits)) != count);
    }
    if (op == Action::RemoveKey && !args[0].bits)
        vb_collection_argument(u"key", site, "System.ArgumentNullException");
    const auto position = locate(args.at(0), u"Key", false, false);
    if (op == Action::RemoveKey || op == Action::RemoveIndex) {
        entries.erase(entries.begin() + static_cast<ptrdiff_t>(position));
        --vb_entries_;
        for (auto& cursor : vb_cursors_)
            if (cursor.owner == receiver.bits && position < cursor.next) --cursor.next;
        return {};
    }
    return entries[position].value;
}
