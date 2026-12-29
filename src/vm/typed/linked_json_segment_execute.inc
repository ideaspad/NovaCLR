    Value json_scan_buffer(const Value& address, Location site) {
        const auto& owner = slot(address, site);
        if (owner.kind != Kind::JsonReader) site.error(3, "invalid JSON buffer owner");
        const auto& block = json_readers_.block(json_readers_.state(owner.bits));
        if (block.multi_segment || block.prefix > block.input.size())
            site.error(5, "unsupported JSON segment storage");
        const auto size = static_cast<uint32_t>(block.input.size()) - block.prefix;
        return {block.storage, Kind::ReadOnlyByteSpan, block.start, 0, true, size};
    }

    void json_scan_store(const Value& address, LinkedField field, const Value& value, Location site) {
        if (address.read_only || address.field || address.kind != Kind::JsonReaderAddress)
            site.error(3, "invalid JSON cursor write");
        auto& cursor = json_readers_.detached(slot(address, site).bits);
        const auto& src = json_readers_.block(cursor);
        const auto max = src.input.size() - src.prefix;
        switch (field) {
        case LinkedField::JsonUsed:
            if (value.bits > max) site.error(3, "invalid JSON input position");
            cursor.consumed = value.bits;
            break;
        case LinkedField::JsonLine: cursor.line = value.numeric().bits; break;
        case LinkedField::JsonBytePosition: cursor.byte_position = value.numeric().bits; break;
        case LinkedField::JsonBeforeComment: cursor.before_comment = value.bits != 0; break;
        case LinkedField::JsonStateToken:
            // The failed producer never publishes a new lexeme.
            if (value.bits != json_readers_.current(cursor).kind) site.error(3, "invalid JSON rollback token");
            break;
        case LinkedField::JsonTokenStart:
            if (value.numeric().bits > max) site.error(3, "invalid JSON token start");
            cursor.start = value.bits;
            break;
        case LinkedField::JsonValueSpan:
            if (value.kind != Kind::ReadOnlyByteSpan || value.bits || value.count || value.index)
                site.error(3, "invalid JSON value reset");
            cursor.value_available = false;
            break;
        case LinkedField::JsonStateEscaped: cursor.value_escaped = value.bits != 0; break;
        default: site.error(3, "unexpected JSON cursor field");
        }
    }

    void json_scan_load(Frame& frame, Value address, const LinkedEdge& edge, Location site) {
        const auto cursor = json_readers_.state(slot(address, site).bits);
        switch (edge.field) {
        case LinkedField::JsonBuffer:
            if (edge.signature.result == Type{Kind::ReadOnlyByteSpan}) {
                frame.stack.push_back(json_scan_buffer(address, site));
            } else {
                address.kind = Kind::ByteSpanAddress;
                address.field = static_cast<uint32_t>(edge.field);
                address.read_only = true;
                frame.stack.push_back(address);
            }
            return;
        case LinkedField::JsonUsed: frame.stack.push_back({cursor.consumed}); return;
        case LinkedField::JsonLine: frame.stack.push_back(Value::from({Kind::I64, cursor.line})); return;
        case LinkedField::JsonBytePosition:
            frame.stack.push_back(Value::from({Kind::I64, cursor.byte_position}));
            return;
        case LinkedField::JsonStateToken: frame.stack.push_back({json_readers_.current(cursor).kind}); return;
        case LinkedField::JsonContainer: frame.stack.push_back(Value::number(cursor.container)); return;
        case LinkedField::JsonBeforeComment: frame.stack.push_back(Value::number(cursor.before_comment)); return;
        case LinkedField::JsonLastSegment:
            frame.stack.push_back(Value::number(json_readers_.block(cursor).final));
            return;
        default: site.error(3, "unexpected JSON cursor read");
        }
    }

    // Plain UTF-8 and comments use the reader's current byte borrow. The
    // scanner snapshot is usable only for the exact escaped value it indexed.
    std::string json_text_source(const json_scan::Cursor& state, Value view, Location site) {
        const auto input = json_reader_input(view, site);
        if (!state.value_escaped) return input;
        const auto& token = json_readers_.current(state);
        const std::string_view block = json_readers_.block(state).input;
        if (!state.value_available || !token.escaped || block.substr(token.offset, token.length) != input)
            site.error(5, "JSON escaped text no longer matches its source");
        return input;
    }

    // The reader has checked the token and selected the appropriate helper.
    void json_string_value(Frame& frame, const Instruction& ins, const LinkedEdge& edge, Location site) {
        const auto view = frame.pop();
        const auto& self = frame.variables.at(0);
        if (!frame.linked->reader_string() || !valid_linked_internal_call(*frame.linked, ins, edge) ||
            !self.read_only || self.field || self.kind != Kind::JsonReaderAddress ||
            slot(self, site).kind != Kind::JsonReader || view.kind != Kind::ReadOnlyByteSpan ||
            !view.read_only || view.field || view.frame || view.high || view.stack_backed ||
            view.sql_present || view.list_span) site.error(3, "invalid JSON string source");
        const auto state = json_readers_.state(slot(self, site).bits);
        const auto& token = json_readers_.current(state);
        if (token.has_value_sequence) site.error(5, "unsupported JSON string sequence");
        const auto input = json_value_span(state, site);
        if (input.bits != view.bits || input.index != view.index || input.count != view.count ||
            state.value_escaped != (edge.service->name == "GetUnescapedString"))
            site.error(3, "invalid JSON string projection");
        if (!state.value_available && state.value_escaped)
            site.error(5, "JSON string requires a current escaped span");
        const auto live = json_text_source(state, view, site);
#ifdef NOVACLR_PRIORITY_TRACE
        const bool comment = frame.linked->reader_comment();
        trace_site(*frame.function->origin, *frame.function->method, ins.il,
                   0x10000u + static_cast<uint32_t>(Builtin::JsonReader),
                   static_cast<uint32_t>(comment ? json_scan::Op::Comment : json_scan::Op::Text));
#endif
        try {
            const std::string_view utf8 = state.value_escaped ? std::string_view(token.text()) : std::string_view(live);
            frame.stack.push_back({strings_.create(json_dom::utf16(utf8)), Kind::String});
        } catch (const json_dom::Error& error) {
            const auto id = exception_id(error.type, site);
            if (error.parameter) exception_types_.at(id - 1).parameter = strings_.create(error.parameter);
            throw Raised{{6, site.token, site.il, error.type}, id};
        }
    }

    // Both CopyString overloads check the token in IL. The indexed value is
    // projected only at the corresponding private CopyValue helper.
    void json_copy_value(Frame& frame, const Instruction& ins, const LinkedEdge& edge, Location site) {
        const auto dest = frame.pop();
        const auto address = frame.pop();
        const auto& self = frame.variables.at(0);
        const auto& buffer = frame.variables.at(1);
        const bool chars = dest.kind == Kind::CharSpan;
        if (!frame.linked->reader_copy() || !valid_linked_internal_call(*frame.linked, ins, edge) ||
            !address.read_only || address.field || address.kind != Kind::JsonReaderAddress ||
            address.frame != self.frame || address.index != self.index || slot(address, site).kind != Kind::JsonReader ||
            (chars ? dest.stack_backed : dest.kind != Kind::ByteSpan) || dest.kind != buffer.kind ||
            dest.read_only || dest.frame || dest.field || dest.high ||
            dest.list_span || dest.sql_present || dest.bits != buffer.bits || dest.index != buffer.index ||
            dest.count != buffer.count || dest.stack_backed != buffer.stack_backed)
            site.error(3, "invalid JSON copy arguments");
        const auto state = json_readers_.state(slot(address, site).bits);
        const auto& token = json_readers_.current(state);
        if (token.has_value_sequence) site.error(5, "unsupported JSON copy sequence");
        if (!state.value_available && state.value_escaped)
            site.error(5, "JSON copy requires a current escaped span");
        // The token index has no record of the partial writes performed by
        // TryUnescape. Do not claim an ArgumentException with untouched bytes.
        if (!chars && state.value_escaped && token.valid && dest.count < token.decoded.size())
            site.error(5, "unsupported partial JSON unescape destination");
        const auto live = chars ? json_text_source(state, json_value_span(state, site), site) : std::string{};
#ifdef NOVACLR_PRIORITY_TRACE
        trace_site(*frame.function->origin, *frame.function->method, ins.il,
                   0x10000u + static_cast<uint32_t>(Builtin::JsonReader),
                   static_cast<uint32_t>(json_scan::Op::Copy));
#endif
        try {
            if (chars) {
                const auto clear_dest = [&] {
                    for (uint32_t i = 0; i < dest.count; ++i) chars_.write(dest.bits, dest.index + i, 0);
                };
                if (state.value_escaped) {
                    const auto units = json_dom::utf16(token.text());
                    if (dest.count < units.size()) {
                        clear_dest();
                        throw json_dom::Error{"System.ArgumentException", u"chars"};
                    }
                    if (!units.empty()) chars_.copy(dest.bits, dest.index, units);
                    frame.stack.push_back({static_cast<uint32_t>(units.size())});
                    return;
                }
                if (live.empty()) {
                    frame.stack.push_back({0u});
                    return;
                }
                const size_t capacity = std::min<size_t>(dest.count, live.size());
                std::u16string units(capacity, 0);
                bcl::net10::encoding::Decoder decoder(bcl::net10::encoding::Fallback::Strict);
                const auto result = decoder.convert(reinterpret_cast<const uint8_t*>(live.data()), live.size(),
                                                    units.empty() ? nullptr : units.data(), capacity, true);
                if (result.status == bcl::net10::encoding::Status::InvalidData) {
                    if (result.written)
                        chars_.copy(dest.bits, dest.index, std::u16string_view(units.data(), result.written));
                    json_dom::invalid();
                }
                if (!result.completed) {
                    clear_dest();
                    throw json_dom::Error{"System.ArgumentException", u"chars"};
                }
                if (result.written)
                    chars_.copy(dest.bits, dest.index, std::u16string_view(units.data(), result.written));
                frame.stack.push_back({static_cast<uint32_t>(result.written)});
                return;
            }
            const auto value = state.value_available ? std::string_view(token.text()) : std::string_view{};
            if (dest.count < value.size()) throw json_dom::Error{"System.ArgumentException", u"destination"};
            for (uint32_t i = 0; i < value.size(); ++i)
                byte_write(dest, dest.index + i, static_cast<uint8_t>(value[i]));
            frame.stack.push_back({static_cast<uint32_t>(value.size())});
        } catch (const json_dom::Error& error) {
            const auto id = exception_id(error.type, site);
            if (error.parameter) exception_types_.at(id - 1).parameter = strings_.create(error.parameter);
            throw Raised{{6, site.token, site.il, error.type}, id};
        }
    }

    // The reader IL has compared the prefix and sliced both inputs at
    // the first escape. Only the decoded suffix still uses the index.
    void json_escaped_text(Frame& frame, const Instruction& ins, const LinkedEdge& edge, Location site) {
        const auto compare = frame.pop();
        const auto escaped = frame.pop();
        const auto& self = frame.variables.at(0);
        if (!frame.linked->reader_escape() || !valid_linked_internal_call(*frame.linked, ins, edge) ||
            !self.read_only || self.field || self.kind != Kind::JsonReaderAddress ||
            slot(self, site).kind != Kind::JsonReader || frame.variables.at(3).kind != Kind::I32)
            site.error(3, "invalid JSON escaped text source");
        const auto state = json_readers_.state(slot(self, site).bits);
        const auto& token = json_readers_.current(state);
        const auto start = frame.variables.at(3).bits;
        const auto suffix = [start](Value view, Value input) {
            return view.kind == Kind::ReadOnlyByteSpan && view.read_only && !view.frame && !view.field &&
                !view.high && !view.sql_present && !view.list_span && view.bits == input.bits &&
                view.stack_backed == input.stack_backed && start <= input.count &&
                view.index == input.index + start && view.count == input.count - start;
        };
        if (!state.value_available || !state.value_escaped || !token.escaped || token.has_value_sequence ||
            !suffix(escaped, json_value_span(state, site)) || !suffix(compare, frame.variables.at(1)) ||
            !escaped.count || bytes_.read(escaped.bits, escaped.index) != '\\')
            site.error(3, "invalid JSON escaped suffix");
#ifdef NOVACLR_PRIORITY_TRACE
        trace_site(*frame.function->origin, *frame.function->method, ins.il,
                   0x10000u + static_cast<uint32_t>(Builtin::JsonReader),
                   static_cast<uint32_t>(json_scan::Op::Equals));
#endif
        try {
            const auto& decoded = token.text();
            if (start > decoded.size()) site.error(3, "invalid JSON decoded suffix");
            frame.stack.push_back(Value::number(std::string_view(decoded).substr(start) ==
                                                json_reader_input(compare, site, true)));
        } catch (const json_dom::Error& error) {
            const auto id = exception_id(error.type, site);
            if (error.parameter) exception_types_.at(id - 1).parameter = strings_.create(error.parameter);
            throw Raised{{6, site.token, site.il, error.type}, id};
        }
    }

    // The existing token index provides just one producer result. It never
    // invokes Read and never retries an IL branch or a failed token.
    void json_token_service(Frame& frame, const Instruction& ins, const LinkedEdge& edge, Location site) {
        if (!edge.service || !frame.linked->reader_scan()) site.error(5, "unsupported JSON sequence reader");
        const bool marker = !edge.signature.parameters.empty();
        const auto first = marker ? frame.pop() : Value{};
        const auto address = frame.pop();
        const auto& self = frame.variables.at(0);
        if (address.read_only || address.field || address.kind != Kind::JsonReaderAddress ||
            address.frame != self.frame || address.index != self.index || slot(address, site).kind != Kind::JsonReader)
            site.error(3, "invalid JSON token owner");
        auto& cursor = json_readers_.detached(slot(address, site).bits);
        const auto& src = json_readers_.block(cursor);
        const auto& method = edge.service->name;
        const auto kind = json_readers_.current(cursor).kind;
        // The indexed producer must not turn two otherwise identical
        // signatures into interchangeable operations on a different token.
        if ((method == "ReadFirstToken" && kind) ||
            ((method == "EndObject" || method == "ConsumePropertyName") && kind != 1) ||
            (method == "EndArray" && kind != 3) ||
            (method == "ConsumeValue" && kind != 3 && kind != 5))
            site.error(3, "invalid JSON token producer");
        const auto at = src.prefix + cursor.consumed;
        if (at >= src.input.size() || (marker && (first.kind != Kind::I32 ||
            first.bits != static_cast<uint8_t>(src.input[at]))))
            site.error(3, "invalid JSON token marker");
#ifdef NOVACLR_PRIORITY_TRACE
        const auto& caller = *frame.function->method;
        trace_site(*frame.function->origin, caller, ins.il,
                       0x10000u + static_cast<uint32_t>(Builtin::JsonReader),
                       static_cast<uint32_t>(json_scan::Op::Read));
#else
        (void)ins;
#endif
        try {
            const bool ok = json_readers_.consume(cursor, true);
            if (method == "ConsumeNextToken") {
                // ConsumeTokenResult distinguishes a committed token, a
                // partial read requiring rollback, and a clean exhaustion.
                frame.stack.push_back({ok ? 0u : src.incomplete ? 1u : 2u});
            } else if (edge.signature.result == Type{}) {
                if (!ok) site.error(3, "missing JSON end token");
            } else frame.stack.push_back(Value::number(ok));
        } catch (const json_dom::Error& error) {
            const auto id = exception_id(error.type, site);
            if (error.parameter) exception_types_.at(id - 1).parameter = strings_.create(error.parameter);
            throw Raised{{6, site.token, site.il, error.type}, id};
        }
    }
