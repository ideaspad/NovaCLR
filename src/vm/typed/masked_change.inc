// Stage both the inserted characters and any displaced suffix. A later
// incompatible edit position must leave the original buffer untouched.
Outcome Provider::change(Op op, std::u16string_view input, int32_t start, int32_t end, bool range, bool single) {
    const auto last = find(Op::AssignedRange, 0, size() - 1, false);
    if (op == Op::Remove) {
        if (last < 0) return {};
        cells[last].assigned = false;
        return {last, Success};
    }
    if (op == Op::Clear || (op == Op::Set && input.empty())) {
        for (auto& cell : cells) cell.assigned = false;
        return {0, last < 0 ? NoEffect : Success};
    }
    if (op == Op::Add) {
        start = last + 1;
        if (single) {
            start = find(Op::EditFrom, start, size() - 1, true);
            if (start < 0) return {size(), Unavailable};
        }
    }
    if (op == Op::Insert || op == Op::Replace || op == Op::Delete) {
        if (range && end >= size()) return {end, Range};
        if (start >= size() || start < 0 || (range && start > end)) return {start, Range};
        if (input.empty() && op == Op::Replace) op = Op::Delete;
    }
    if (op == Op::Delete && !range) end = start;
    if (input.empty() && op != Op::Delete) return {start, NoEffect};
    auto pending = cells;
    const auto assign = [&](Cell& cell, char16_t c) {
        cell.assigned = true;
        cell.value = cell.shift == u'|' ? c : static_cast<char16_t>(char_case(c, cell.shift == u'>'));
    };
    int32_t cursor = start;
    int32_t hint = Escaped;
    int32_t consumed = 0;
    for (char16_t c : input) {
        if (cursor >= size()) return {size(), Unavailable};
        // A one-cell selection addresses that exact cell. Without a
        // selection the scalar overload can advance past a literal.
        if (!(single && range && start == end) && !escape(c, cells[cursor])) {
            cursor = find(Op::EditFrom, cursor, size() - 1, true);
            if (cursor < 0) return {single && op == Op::Replace && !range ? start : size(), Unavailable};
        }
        const auto result = test(c, cells[cursor]);
        if (result < 0) return {cursor, result};
        hint = std::max(hint, result);
        auto& dest = pending[cursor++];
        if (dest.editable) {
            ++consumed;
            if (escape(c, dest)) dest.assigned = false;
            else assign(dest, c);
        }
    }
    if (op == Op::Verify) return {cursor - 1, hint};
    if (op == Op::Set) {
        for (auto i = cursor; i <= last; ++i) pending[i].assigned = false;
    }
    if (op == Op::Insert || op == Op::Delete || (op == Op::Replace && range)) {
        std::vector<int32_t> positions;
        int32_t removed = 0;
        bool changed = false;
        for (auto i = start; i < size(); ++i) {
            if (!cells[i].editable) continue;
            positions.push_back(i);
            if (i <= end && op != Op::Insert) {
                ++removed;
                changed = changed || cells[i].assigned;
            }
        }
        const auto delta = consumed - removed;
        const auto count = static_cast<int32_t>(positions.size());
        if (op == Op::Delete) hint = changed ? Success : NoEffect;
        const bool insert = op == Op::Insert;
        // Expanding a range in a nonempty provider needs an assigned suffix
        // to displace. A simple overwrite is not subject to this rule.
        if (!insert && delta > 0 && last >= 0 && last <= end) return {size(), Unavailable};
        const bool shift = !insert || find(Op::AssignedRange, start, cursor - 1, true) >= 0;
        if (shift && delta) {
            for (auto j = consumed; j < count; ++j) pending[positions[j]].assigned = false;
            for (auto j = removed; j < count && positions[j] <= last; ++j) {
                if (!cells[positions[j]].assigned) continue;
                if (j + delta >= count) return {size(), Unavailable};
                auto& dest = pending[positions[j + delta]];
                const auto c = cells[positions[j]].value;
                const auto result = test(c, dest);
                if (result < 0) return {positions[j + delta], result};
                assign(dest, c);
                changed = true;
            }
            if (insert || (delta > 0 && changed)) hint = Success;
            else if (changed && hint != Success) hint = SideEffect;
        }
    }
    cells.swap(pending);
    return {op == Op::Delete ? start : cursor - 1, hint};
}
