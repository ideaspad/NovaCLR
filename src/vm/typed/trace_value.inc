    bool same_trace_value(uint32_t type, uint32_t a, uint32_t b) const {
        if (type == trace_value::symbol.token) return a == b;
        if (type == trace_value::context.token || type == trace_value::link.token) {
            const auto& left = heap_.trace_contexts.at(a);
            const auto& right = heap_.trace_contexts.at(b);
            return left.flags == right.flags && left.remote == right.remote &&
                   strings_.equal(left.trace_id, right.trace_id) && strings_.equal(left.span_id, right.span_id) &&
                   strings_.equal(left.state, right.state);
        }
        return strings_.equal(a, b);
    }

    Value trace_value_call(const Call& call, Value receiver, const std::vector<Value>& args, Location site) {
        using Op = trace_value::Op;
        using trace_value::digit;
        const auto op = static_cast<Op>(call.id & 255u);
        const auto self = call.signature.instance && op != Op::Create ? slot(receiver, site).bits : 0u;
        if (op == Op::GetOption || op == Op::SetOption) {
            const auto index = call.id >> 8;
            if (index >= 5) site.error(3, "invalid event option index");
            auto& options = heap_.event_options;
            auto snapshot = options.at(self);
            if (op == Op::GetOption)
                return Value::from({call.signature.result.kind, snapshot.values[index]});
            const auto bits = args.at(0).numeric().bits;
            if (index < 2 && bits > 255) site.error(6, "System.OverflowException");
            if (options.size() >= 65536) site.error(7, "event option limit");
            snapshot.values[index] = bits;
            options.push_back(snapshot);
            slot(receiver, site) = {static_cast<uint32_t>(options.size() - 1), Kind::TraceValue};
            return {};
        }
        if (op == Op::LinkContext) return {self, Kind::TraceValue};
        if (op == Op::Token) return {self};
        const uint32_t width = call.owner == trace_value::trace ? 32u : 16u;
        const auto invalid_id = [&] {
            constexpr auto reason = "System.ArgumentOutOfRangeException";
            const auto id = exception_id(reason, site);
            auto& error = exception_types_.at(id - 1);
            error.parameter = strings_.create(u"idData");
            error.message = exception_text(strings_, reason, 0, error.parameter);
            throw Raised{{6, site.token, site.il, reason}, id};
        };
        const auto save = [&](trace_value::Context value) {
            auto& contexts = heap_.trace_contexts;
            if (contexts.size() >= 65536) site.error(7, "activity context limit");
            contexts.push_back(value);
            return Value{static_cast<uint32_t>(contexts.size() - 1), Kind::TraceValue};
        };
        if (op == Op::ReadText) {
            const auto input = args.at(0);
            if (input.count != width) invalid_id();
            const auto text = chars_.view(input.bits, input.index, input.count, strings_);
            if (!trace_value::valid_id(text)) invalid_id();
            return {strings_.create(text), Kind::TraceValue};
        }
        if (op == Op::ReadBytes || op == Op::ReadUtf8) {
            const auto input = args.at(0);
            const bool bytes = op == Op::ReadBytes;
            if (input.count != (bytes ? width / 2 : width)) invalid_id();
            std::u16string text;
            constexpr auto hex = u"0123456789abcdef";
            for (uint32_t i = 0; i < input.count; ++i) {
                const auto value = bytes_.read(input.bits, input.index + i);
                if (bytes) {
                    text += hex[value >> 4];
                    text += hex[value & 15];
                } else {
                    const auto ch = static_cast<char16_t>(value >= 'A' && value <= 'F' ? value + 32 : value);
                    // Malformed UTF-8 can take a nondeterministic fallback path.
                    if (digit(ch) < 0) site.error(5, "unsupported non-hex UTF-8 activity ID");
                    text += ch;
                }
            }
            return {strings_.create(text), Kind::TraceValue};
        }
        if (op == Op::Text) {
            return {self ? self : strings_.create(std::u16string(width, u'0')), Kind::String};
        }
        if (op == Op::Copy) {
            const auto target = args.at(0);
            if (target.read_only) site.error(3, "readonly activity ID destination");
            const auto source = self ? strings_.text(self) : std::u16string_view{};
            // CopyTo consumes exactly the requested number of bytes, writing
            // the available prefix before an oversized target fails.
            for (uint32_t i = 0; i < target.count; ++i) {
                if (i >= width / 2) site.error(6, "System.IndexOutOfRangeException");
                const auto byte = self ? digit(source[2 * i]) * 16 + digit(source[2 * i + 1]) : 0;
                bytes_.write(target.bits, target.index + i, static_cast<uint8_t>(byte));
            }
            return {};
        }
        if (op == Op::Equal || op == Op::Different) {
            const auto a = call.signature.instance ? self : args.at(0).bits;
            const auto b = args.back().bits;
            const bool equal = same_trace_value(call.owner.token, a, b);
            return Value::number(op == Op::Equal ? equal : !equal);
        }
        if (op == Op::EqualObject) {
            if (!args.at(0).bits || !instance(args.at(0), call.owner)) return Value::number(0);
            const auto boxed = storage_.unbox_i64(args.at(0).bits, Kind::TraceValue);
            return Value::number(same_trace_value(call.owner.token, self, static_cast<uint32_t>(boxed)));
        }
        if (op == Op::Create) {
            Value value{args.at(0).bits, Kind::TraceValue};
            if (call.owner == trace_value::context)
                value = save({args.at(0).bits, args.at(1).bits, args.at(2).bits, args.at(3).bits,
                              args.at(4).bits != 0});
            if (call.owner == trace_value::link && args.at(1).bits) site.error(5, "unsupported link tags");
            if (receiver.kind == Kind::TraceAddress) slot(receiver, site) = value;
            return value;
        }
        if (op == Op::Parse || op == Op::TryParse) {
            const auto id = args.at(0).bits;
            const auto text = id ? strings_.text(id) : std::u16string_view{};
            // The .NET parser uses fixed offsets and validates the component
            // digits, but does not require a particular separator character.
            const bool valid = text.size() == 55 && digit(text[0]) >= 0 && digit(text[1]) >= 0 &&
                text.substr(0, 2) != u"ff" && trace_value::valid_id(text.substr(3, 32)) &&
                trace_value::valid_id(text.substr(36, 16)) && digit(text[53]) >= 0 && digit(text[54]) >= 0;
            Value parsed{0, Kind::TraceValue};
            if (valid) {
                const auto flags = static_cast<uint32_t>(digit(text[53]) * 16 + digit(text[54]));
                parsed = save({strings_.create(text.substr(3, 32)), strings_.create(text.substr(36, 16)),
                               flags, args.at(1).bits, args.size() == 4 && args.at(2).bits != 0});
            }
            if (op == Op::TryParse) {
                slot(args.back(), site) = parsed;
                return Value::number(valid);
            }
            if (!id) null_serialization_argument("traceParent", site);
            if (!valid) {
                constexpr auto reason = "System.ArgumentException";
                const auto error = exception_id(reason, site);
                exception_types_.at(error - 1).message = strings_.create(u"\"Invalid trace parent.\"");
                throw Raised{{6, site.token, site.il, reason}, error};
            }
            return parsed;
        }
        const auto& context = heap_.trace_contexts.at(self);
        switch (op) {
        case Op::TraceId: return {context.trace_id, Kind::TraceValue};
        case Op::SpanId: return {context.span_id, Kind::TraceValue};
        case Op::State: return {context.state, Kind::String};
        case Op::Flags: return {context.flags};
        case Op::Remote: return {context.remote};
        default: site.error(3, "unknown activity value operation");
        }
    }
