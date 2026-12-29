    // Single-segment byte sequences borrow a managed byte array. Positions retain
    // the array identity and absolute offset. Copies of a reader have independent
    // cursors. No cursor, iterator or sequence contains a native pointer.
    Value byte_sequence_call(const Call& call, Value receiver, const std::vector<Value>& args, Location site) {
        using Op = byte_sequence::Op;
        const auto op = static_cast<Op>(call.id & 255u);
        const auto range_error = [&]() { site.error(6, "System.ArgumentOutOfRangeException"); };
        const auto check = [&](uint64_t length, uint32_t room) {
            if (length > room) range_error();
            return static_cast<uint32_t>(length);
        };
        const auto segment = [](Kind kind, uint32_t id, uint32_t start, uint32_t length) {
            Value value{id, kind, start};
            value.count = length;
            return value;
        };
        if (op == Op::Construct) {
            auto input = args.at(0);
            if (input.kind == Kind::BufferCursorAddress) input = slot(input, site);
            if (call.owner == byte_sequence::sequence && call.signature.parameters.front().kind == Kind::ByteArray) {
                if (!input.bits) site.error(6, "System.ArgumentNullException");
                const auto capacity = bytes_.size(input.bits);
                const auto start = args.size() == 1 ? 0u : check(args.at(1).bits, capacity);
                const auto length = args.size() == 1 ? capacity : check(args.at(2).bits, capacity - start);
                input = segment(Kind::BufferCursor, input.bits, start, length);
            }
            auto value = segment(Kind::BufferCursor, input.bits, input.index, input.count);
            if (receiver.kind == Kind::BufferCursorAddress) slot(receiver, site) = value;
            return value;
        }
        auto& self = slot(call.signature.instance ? receiver : args.at(0), site);
        if (self.kind != Kind::BufferCursor) site.error(3, "invalid byte sequence receiver");
        const auto id = self.bits;
        const auto begin = self.index;
        const auto length = self.count;
        constexpr auto cursor = Kind::BufferCursor;
        constexpr auto span = Kind::ReadOnlyByteSpan;
        constexpr auto memory = Kind::ReadOnlyByteMemory;
        const auto position = [&](uint32_t offset) { return Value{id, cursor, begin + offset}; };
        const auto relative = [&](Value location) {
            return check(location.index - begin, length);
        };
        const auto whole = [&](Kind kind) { return segment(kind, id, begin, length); };
        const auto copy = [&](uint32_t from, Value target, uint32_t size) {
            if (size > target.count || size > length - from) site.error(3, "invalid byte sequence copy");
            const bool reverse = target.bits == id && target.index > begin + from;
            for (uint32_t i = 0; i < size; ++i) {
                const auto j = reverse ? size - 1 - i : i;
                bytes_.write(target.bits, target.index + j, bytes_.read(id, begin + from + j));
            }
        };
        switch (op) {
        case Op::Length: return {length, Kind::I64};
        case Op::Empty: return Value::number(length == 0);
        case Op::Single: return Value::number(1);
        case Op::First: return whole(memory);
        case Op::FirstSpan: return whole(span);
        case Op::Start: return position(0);
        case Op::End: return position(length);
        case Op::Integer: return {begin};
        case Op::Equal: return Value::number(args.at(0).bits == id && args[0].index == begin);
        case Op::Offset:
            return {begin + relative(args.at(0)), Kind::I64};
        case Op::Position: {
            if (args.size() > 1 && args[1].bits != id)
                site.error(6, args[1].bits ? "System.InvalidCastException" : "System.NullReferenceException");
            const auto origin = args.size() > 1 ? relative(args[1]) : 0u;
            return position(origin + check(args.at(0).numeric().bits, length - origin));
        }
        case Op::Slice: {
            for (const auto& arg : args) {
                if (arg.kind == cursor && arg.bits != id)
                    site.error(6, arg.bits ? "System.InvalidCastException" : "System.ArgumentOutOfRangeException");
            }
            const auto start = args.at(0).kind == cursor ? relative(args[0]) : check(args[0].numeric().bits, length);
            uint32_t size = length - start;
            if (args.size() > 1) {
                size = args[1].kind == cursor ? check(relative(args[1]) - start, size)
                                             : check(args[1].numeric().bits, size);
            }
            return segment(cursor, id, begin + start, size);
        }
        case Op::Enumerate: return whole(cursor);
        case Op::MoveNext:
            if (!id || self.high) return Value::number(0);
            self.high = 1;
            return Value::number(1);
        case Op::Current:
            return self.high ? whole(memory) : Value{0, memory};
        case Op::TryGet: {
            auto& next = slot(args.at(0), site);
            auto& output = slot(args.at(1), site);
            if (!next.bits) {
                output = {0, memory};
                return Value::number(0);
            }
            if (next.bits != id) site.error(6, "System.InvalidOperationException");
            const auto offset = relative(next);
            output = segment(memory, id, begin + offset, length - offset);
            if (args.at(2).bits) next = {0, cursor};
            return Value::number(1);
        }
        case Op::ToArray: {
            const auto result = bytes_.create(static_cast<int32_t>(length));
            copy(0, segment(Kind::ByteSpan, result, 0, length), length);
            return {result, Kind::ByteArray};
        }
        case Op::CopyAll:
            if (args.at(1).count < length) site.error(6, "System.ArgumentOutOfRangeException");
            copy(0, args[1], length);
            return {};
        default: break;
        }
        // AdvanceToEnd explicitly drops the current span. Advancing by the
        // remaining count keeps the current span and points one past its end.
        const bool finished = self.high == UINT32_MAX;
        const auto consumed = finished ? length : self.high;
        if (consumed > length) site.error(3, "invalid byte sequence offset");
        const auto remaining = length - consumed;
        const auto item = [&](uint32_t i) { return bytes_.read(id, begin + consumed + i); };
        const auto unread = [&](Kind kind, uint32_t size) { return segment(kind, id, begin + consumed, size); };
        const auto advance = [&](uint64_t count) {
            if (count >> 63) range_error();
            if (count > remaining) {
                self.high = length;
                range_error();
            }
            if (count) self.high = consumed + static_cast<uint32_t>(count);
        };
        switch (op) {
        case Op::Sequence: return whole(cursor);
        case Op::UnreadSequence: return unread(cursor, remaining);
        case Op::CurrentSpan: return finished ? Value{0, span} : whole(span);
        case Op::CurrentIndex: return {finished ? 0u : consumed};
        case Op::UnreadSpan: return unread(span, remaining);
        case Op::Consumed: return {consumed, Kind::I64};
        case Op::Remaining: return {remaining, Kind::I64};
        case Op::AtEnd: return Value::number(remaining == 0);
        case Op::CurrentPosition: return position(consumed);
        case Op::Advance:
            advance(args.at(0).numeric().bits);
            return {};
        case Op::Rewind: {
            const auto amount = check(args.at(0).numeric().bits, consumed);
            if (amount) self.high = consumed - amount;
            return {};
        }
        case Op::Finish: self.high = UINT32_MAX; return {};
        case Op::Copy:
            if (remaining < args.at(0).count) return Value::number(0);
            copy(consumed, args[0], args[0].count);
            return Value::number(1);
        case Op::Peek:
        case Op::Read: {
            const uint64_t offset = args.size() == 1 ? 0 : args[0].numeric().bits;
            if (offset >> 63) range_error();
            const bool found = offset < remaining;
            slot(args.back(), site) = Value::number(found ? item(static_cast<uint32_t>(offset)) : 0);
            if (found && op == Op::Read) advance(1);
            return Value::number(found);
        }
        case Op::Exact: {
            if (args.at(0).integer() < 0) range_error();
            const auto count = args[0].bits;
            const bool found = count <= remaining;
            slot(args.at(1), site) = found ? unread(cursor, count) : Value{0, cursor};
            if (found) advance(count);
            return Value::number(found);
        }
        case Op::Big:
        case Op::Little: {
            const auto width = call.id >> 8;
            const bool found = remaining >= width;
            uint64_t bits = 0;
            if (found) {
                for (uint32_t i = 0; i < width; ++i) {
                    const auto index = op == Op::Big ? i : width - 1 - i;
                    bits = (bits << 8) | item(index);
                }
                if (width == 2 && (bits & 0x8000)) bits |= 0xffff0000u;
                advance(width);
            }
            slot(args.at(1), site) = Value::from({width == 8 ? Kind::I64 : Kind::I32, bits});
            return Value::number(found);
        }
        case Op::AdvancePast:
        case Op::AdvanceAny:
        case Op::Next:
        case Op::Find:
        case Op::FindAny:
        case Op::ReadTo:
        case Op::ReadAny: {
            const bool output = op == Op::ReadTo || op == Op::ReadAny;
            const bool past = op == Op::AdvancePast || op == Op::AdvanceAny;
            const bool any = op == Op::AdvanceAny || op == Op::FindAny || op == Op::ReadAny;
            const auto delimiter = args.at(output ? 1 : 0);
            const bool pattern = delimiter.kind == span;
            const uint32_t count = pattern ? delimiter.count : 1;
            const auto term = [&](uint32_t n) { return bytes_.read(delimiter.bits, delimiter.index + n); };
            std::array<bool, 256> lookup{};
            if (any) {
                if (pattern) {
                    for (uint32_t i = 0; i < count; ++i) lookup[term(i)] = true;
                } else {
                    for (const auto& arg : args) lookup[arg.bits & 255u] = true;
                }
            }
            const auto matches = [&](uint32_t start) {
                if (any) return start < remaining && lookup[item(start)];
                if (!pattern) return start < remaining && item(start) == (delimiter.bits & 255u);
                if (count > remaining - start) return false;
                for (uint32_t i = 0; i < count; ++i) {
                    if (item(start + i) != term(i)) return false;
                }
                return true;
            };
            if (past) {
                uint32_t n = 0;
                while (n < remaining && matches(n)) ++n;
                advance(n);
                return {n, Kind::I64};
            }
            if (op == Op::Next) {
                const bool found = matches(0);
                if (found && args.back().bits) advance(count);
                return Value::number(found);
            }
            if (!any && pattern && static_cast<uint64_t>(count) * remaining > (1u << 24))
                site.error(7, "delimiter search limit");
            const bool escaped_form = op == Op::ReadTo && args.size() == 4;
            bool escaped = false;
            for (uint32_t n = 0; n <= remaining; ++n) {
                if (!escaped && matches(n)) {
                    if (output) {
                        const auto kind = args[0].kind == Kind::ByteSpanAddress ? span : cursor;
                        slot(args[0], site) = unread(kind, n);
                    }
                    advance(n + (args.back().bits ? (any ? 1u : count) : 0u));
                    return Value::number(1);
                }
                escaped = escaped_form && !escaped && n < remaining && item(n) == (args[2].bits & 255u);
            }
            if (output) {
                const auto kind = args[0].kind == Kind::ByteSpanAddress ? span : cursor;
                slot(args[0], site) = {0, kind};
            }
            return Value::number(0);
        }
        default: site.error(3, "invalid byte sequence operation");
        }
    }
