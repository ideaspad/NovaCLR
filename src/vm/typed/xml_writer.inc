// In-memory text sinks only. Buffered UTF-16 output, names, open elements,
// and pending Base64 input belong to a single XML writer in this invocation.
class XmlSettingsValues::Output {
    using Id = uint32_t;
    enum Phase : Id { Initial, Prolog, InElement, InAttribute, Content, Closed, Error };
    static constexpr Text xml_uri = u"http://www.w3.org/XML/1998/namespace";
    static constexpr Text xmlns_uri = u"http://www.w3.org/2000/xmlns/";
    static constexpr Text alphabet = u"ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    static constexpr Text hex_digits = u"0123456789ABCDEF";
    XmlSettingsValues& arena_;
    StringPool& strings_;
    XmlInput io_;

    [[noreturn]] static void invalid() { throw StorageError{6, "System.ArgumentException"}; }
    [[noreturn]] static void bad_state() { throw StorageError{6, "System.InvalidOperationException"}; }
    [[noreturn]] static void malformed() { throw StorageError{6, "System.Xml.XmlException"}; }
    [[noreturn]] static void outside() { throw StorageError{6, "System.ArgumentOutOfRangeException"}; }
    [[noreturn]] static void exhausted() { throw StorageError{7, "XML output limit"}; }
    static Id required(Id id) {
        if (!id) throw StorageError{6, "System.ArgumentNullException"};
        return id;
    }
    Id str(Text value) { return strings_.create(value); }
    Text read(Id id) const { return id ? Text(strings_.text(id)) : Text{}; }
    Id option(const OutputState& state, size_t slot) {
        return static_cast<Id>(arena_.get(state.settings, xml_settings::Writer).fields[slot]);
    }
    void set_option(const OutputState& state, size_t slot, Id value) {
        arena_.get(state.settings, xml_settings::Writer).fields[slot] = value;
    }
    OutputState& output(Id id) {
        id = arena_.unwrap(id, xml_settings::DictionaryWriter);
        if (!id) throw StorageError{6, "System.NullReferenceException"};
        if (id > arena_.values_.size()) throw StorageError{3, "invalid XML writer"};
        const auto& entry = arena_.values_[id - 1];
        if ((entry.owner != xml_settings::XmlWriter && entry.owner != xml_settings::XmlTextWriter) ||
            !entry.fields[0] || entry.fields[0] > arena_.outputs_.size())
            throw StorageError{3, "invalid XML writer target"};
        return arena_.outputs_[static_cast<size_t>(entry.fields[0] - 1)];
    }
    Id open(const Call& call, Id target, Id settings) {
        using namespace xml_settings;
        OutputState state;
        state.builder = call.signature.parameters[0].kind == Kind::Builder;
        state.target = required(target);
        state.legacy = call.owner.token == XmlTextWriter;
        auto options = settings ? arena_.get(settings, Writer) : arena_.defaults(Writer, strings_);
        options.fields[14] = shared_utf16_encoding();
        options.fields[23] = 1;
        if (state.legacy) {
            options.fields[2] = 1;
            options.fields[8] = 0;
        }
        if (options.fields[1] && options.fields[5]) {
            for (const size_t slot : {12u, 13u}) {
                const auto value = read(static_cast<Id>(options.fields[slot]));
                if (!std::all_of(value.begin(), value.end(), whitespace)) invalid();
            }
        }
        state.settings = arena_.add(options);
        arena_.outputs_.push_back(std::move(state));
        return arena_.add({call.owner.token, {arena_.outputs_.size()}});
    }
    void append(OutputState& state, Text value) {
        if (value.size() > arena_.remaining_output_) exhausted();
        state.pending.append(value);
        arena_.remaining_output_ -= value.size();
    }
    void unit(OutputState& state, char16_t value) { append(state, Text(&value, 1)); }
    void sink(OutputState& state, Id operation, Id input = 0) {
        io_.writers.invoke(state.target, operation, io_.builders, strings_, io_.chars, input, 0, 0, {});
    }
    void flush(OutputState& state) {
        if (state.stream) {
            if (state.pending.empty() && !state.preamble) return;
            const Id encoded = xml_encode_text(io_.bytes, state.pending, option(state, 14), state.preamble);
            try {
                io_.streams.invoke(io_.bytes, state.target, io_record::StreamOp::Write,
                                   encoded, 0, io_.bytes.size(encoded));
            } catch (const io_record::BadArgument& error) {
                throw StorageError{6, error.type};
            }
            state.pending.clear();
            state.preamble = false;
            return;
        }
        if (!state.pending.empty()) {
            if (state.builder) io_.builders.append_text(state.target, state.pending);
            else sink(state, io_record::WriteString, str(state.pending));
            state.pending.clear();
        }
        if (!state.builder) sink(state, io_record::WriterFlush);
    }
    static void validate_name(Text value, bool colon = false, bool token = false) {
        if (value.empty()) invalid();
        for (size_t i = 0; i < value.size(); ++i)
            if (!(colon && value[i] == u':') && name_class(value[i]) < (!i && !token ? 2 : 1)) invalid();
    }
    static void validate_chars(Text value) {
        for (size_t i = 0; i < value.size(); ++i) {
            if (i + 1 < value.size() && pair(value[i], value[i + 1])) { ++i; continue; }
            if (!xml_char(value[i])) invalid();
        }
    }
    void entity(OutputState& state, uint32_t point) {
        char16_t digits[8]{};
        size_t index = std::size(digits);
        do {
            digits[--index] = hex_digits[point & 15];
            point >>= 4;
        } while (point);
        append(state, u"&#x");
        append(state, Text(digits + index, std::size(digits) - index));
        unit(state, u';');
    }
    void escape_text(OutputState& state, Text value, bool attribute) {
        const auto newline = option(state, 10);
        if (option(state, 1)) validate_chars(value);
        for (size_t i = 0; i < value.size(); ++i) {
            const auto c = value[i];
            if (c == u'<') append(state, u"&lt;");
            else if (c == u'>') append(state, u"&gt;");
            else if (c == u'&') append(state, u"&amp;");
            else if (attribute && c == state.quote) append(state, c == u'"' ? u"&quot;" : u"&apos;");
            else if (attribute && newline != 2 && (c == 13 || c == 10 || (c == 9 && !state.legacy)))
                entity(state, c);
            else if (!attribute && newline == 1 && c == 13) entity(state, c);
            else if (!attribute && !state.legacy && !newline && (c == 13 || c == 10)) {
                if (c == 13 && i + 1 < value.size() && value[i + 1] == 10) ++i;
                append(state, read(option(state, 13)));
            } else if (!xml_char(c) && (c < 0xd800 || c > 0xdfff)) entity(state, c);
            else unit(state, c);
        }
    }
    void indent(OutputState& state, size_t depth) {
        if (!option(state, 4)) return;
        append(state, read(option(state, 13)));
        for (size_t i = 0; i < depth; ++i) {
            if (state.legacy) {
                if (state.indent > arena_.remaining_output_) exhausted();
                append(state, std::u16string(state.indent, state.indent_char));
            } else append(state, read(option(state, 12)));
        }
    }
    void write_name(OutputState& state, Id prefix, Id local) {
        if (!read(prefix).empty()) {
            append(state, read(prefix));
            unit(state, u':');
        }
        append(state, read(local));
    }
    Id lookup_uri(const OutputState& state, Text prefix) {
        if (prefix == u"xml") return str(xml_uri);
        if (prefix == u"xmlns") return str(xmlns_uri);
        for (auto i = state.elements.rbegin(); i != state.elements.rend(); ++i)
            for (const auto& item : i->bindings)
                if (read(item.prefix) == prefix) return item.uri;
        return prefix.empty() ? str(u"") : 0;
    }
    Id lookup_prefix(const OutputState& state, Text uri) {
        if (uri == xml_uri) return str(u"xml");
        if (uri == xmlns_uri) return str(u"xmlns");
        for (auto i = state.elements.rbegin(); i != state.elements.rend(); ++i) {
            for (auto it = i->bindings.rbegin(); it != i->bindings.rend(); ++it) {
                if (read(it->uri) == uri && read(lookup_uri(state, read(it->prefix))) == uri)
                    return it->prefix;
            }
        }
        return uri.empty() && read(lookup_uri(state, u"")).empty() ? str(u"") : 0;
    }
    void bind_prefix(OutputState& state, Id prefix_id, Id uri_id, bool pending) {
        const Text prefix = read(prefix_id), uri = read(uri_id);
        if (prefix == u"xmlns" || uri == xmlns_uri || (prefix == u"xml") != (uri == xml_uri) ||
            (!prefix.empty() && uri.empty())) invalid();
        auto& bindings = state.elements.back().bindings;
        for (auto& item : bindings) {
            if (read(item.prefix) != prefix) continue;
            if (read(item.uri) != uri) malformed();
            if (!pending) item.pending = false;
            return;
        }
        if (pending && read(lookup_uri(state, prefix)) == uri) return;
        bindings.push_back({prefix_id ? prefix_id : str(u""), uri_id ? uri_id : str(u""), pending});
    }
    void separator(OutputState& state) {
        if (option(state, 4) && option(state, 5)) indent(state, state.elements.size());
        else unit(state, u' ');
    }
    void declarations(OutputState& state) {
        auto& bindings = state.elements.back().bindings;
        for (auto it = bindings.rbegin(); it != bindings.rend(); ++it) {
            if (!it->pending) continue;
            separator(state);
            append(state, u"xmlns");
            if (!read(it->prefix).empty()) {
                unit(state, u':');
                append(state, read(it->prefix));
            }
            unit(state, u'=');
            unit(state, state.quote);
            escape_text(state, read(it->uri), true);
            unit(state, state.quote);
            it->pending = false;
        }
    }
    void header(OutputState& state, bool explicit_start, Id standalone) {
        if (state.phase != Initial) {
            if (explicit_start) bad_state();
            return;
        }
        if (explicit_start && option(state, 8) == 1) bad_state();
        state.in_document = explicit_start || option(state, 8) == 2;
        if (state.in_document && (!option(state, 6) || (state.compact && explicit_start))) {
            append(state, u"<?xml version=\"1.0\" encoding=\"");
            append(state, xml_encoding_name(option(state, 14)));
            unit(state, u'"');
            if (standalone) append(state, standalone == 1 ? u" standalone=\"no\"" : u" standalone=\"yes\"");
            append(state, u"?>");
            state.declared = true;
        }
        state.phase = Prolog;
    }
    void end_attribute(OutputState& state) {
        if (state.phase != InAttribute) bad_state();
        const auto prefix = read(state.attr_prefix), local = read(state.attr_name);
        if (prefix == u"xmlns" || (prefix.empty() && local == u"xmlns")) {
            bind_prefix(state, prefix.empty() ? str(u"") : state.attr_name, str(state.special), false);
        } else if (prefix == u"xml") {
            if (local == u"lang") state.elements.back().lang = str(state.special);
            if (local == u"space") {
                if (state.special != u"preserve" && state.special != u"default") invalid();
                state.elements.back().space = state.special == u"preserve" ? 2 : 1;
            }
        }
        unit(state, state.quote);
        state.special.clear();
        state.phase = InElement;
    }
    void begin_content(OutputState& state, bool mixed) {
        if (state.phase == InElement) {
            declarations(state);
            unit(state, u'>');
        }
        if (!state.elements.empty() && mixed) state.elements.back().mixed = true;
        state.phase = Content;
    }
    void before_node(OutputState& state) {
        if (state.ended) bad_state();
        if (state.phase == InAttribute) end_attribute(state);
        header(state, false, 0);
        if (!state.elements.empty()) {
            begin_content(state, false);
            if (!state.elements.back().mixed) indent(state, state.elements.size());
        } else if (state.declared || state.roots) indent(state, 0);
    }
    void start_element(OutputState& state, Id prefix, Id local, Id uri) {
        validate_name(read(local));
        if (!read(prefix).empty()) validate_name(read(prefix));
        if (state.elements.size() >= 64) exhausted();
        if (state.elements.empty() && state.in_document && state.roots) bad_state();
        before_node(state);
        if (!uri) uri = lookup_uri(state, read(prefix));
        if (!prefix && uri) prefix = lookup_prefix(state, read(uri));
        if (!read(prefix).empty() && read(uri).empty()) invalid();
        Frame frame;
        frame.local = local;
        frame.prefix = prefix;
        if (state.elements.empty()) ++state.roots;
        else {
            const auto& parent = state.elements.back();
            frame.space = parent.space;
            frame.lang = parent.lang;
            frame.mixed = parent.mixed;
        }
        state.elements.push_back(std::move(frame));
        bind_prefix(state, prefix, uri, true);
        unit(state, u'<');
        write_name(state, prefix, local);
        state.phase = InElement;
    }
    void end_element(OutputState& state, bool full) {
        if (state.elements.empty()) bad_state();
        if (state.phase == InAttribute) end_attribute(state);
        const auto& frame = state.elements.back();
        if (state.phase == InElement && !full) {
            declarations(state);
            append(state, state.compact ? u"/>" : u" />");
        } else {
            if (state.phase == InElement) begin_content(state, false);
            else if (!frame.mixed) indent(state, state.elements.size() - 1);
            append(state, u"</");
            write_name(state, frame.prefix, frame.local);
            unit(state, u'>');
        }
        state.elements.pop_back();
        state.phase = Content;
    }
    void start_attribute(OutputState& state, Id prefix, Id local, Id uri) {
        if (state.phase == InAttribute) end_attribute(state);
        if (state.phase != InElement) bad_state();
        if (!arena_.remaining_attributes_) exhausted();
        --arena_.remaining_attributes_;
        if (read(prefix) == u"xmlns" && read(local).empty()) {
            prefix = 0;
            local = str(u"xmlns");
        }
        validate_name(read(local));
        if (!read(prefix).empty()) validate_name(read(prefix));
        if (read(prefix) == u"xmlns" || (read(prefix).empty() && read(local) == u"xmlns")) {
            if (uri && read(uri) != xmlns_uri) invalid();
            uri = str(xmlns_uri);
        } else {
            if (!uri && !read(prefix).empty()) uri = lookup_uri(state, read(prefix));
            if (!read(uri).empty() && read(prefix).empty()) {
                prefix = lookup_prefix(state, read(uri));
                if (read(prefix).empty()) {
                    Id index = 0;
                    do {
                        const auto digits = std::to_string(++index);
                        prefix = str(u"p" + std::u16string(digits.begin(), digits.end()));
                    } while (lookup_uri(state, read(prefix)));
                }
            }
            if (!read(prefix).empty()) bind_prefix(state, prefix, uri, true);
        }
        auto& keys = state.elements.back().keys;
        if (!state.legacy) {
            for (const auto& key : keys)
                if (read(key.first) == read(uri) && read(key.second) == read(local)) malformed();
        }
        keys.emplace_back(uri, local);
        state.attr_prefix = prefix;
        state.attr_name = local;
        state.special.clear();
        separator(state);
        write_name(state, prefix, local);
        unit(state, u'=');
        unit(state, state.quote);
        state.phase = InAttribute;
    }
    void text_value(OutputState& state, Text value, bool raw, bool space = false) {
        if (state.phase == InAttribute) {
            const auto prefix = read(state.attr_prefix);
            if (prefix == u"xml" || prefix == u"xmlns" || read(state.attr_name) == u"xmlns") {
                if (value.size() > arena_.remaining_output_) exhausted();
                state.special.append(value);
            }
        } else {
            if (state.elements.empty() && !space && !raw && (state.in_document || option(state, 8) == 2))
                bad_state();
            header(state, false, 0);
            begin_content(state, true);
        }
        if (raw) append(state, value);
        else escape_text(state, value, state.phase == InAttribute);
    }
    void special_node(OutputState& state, Id op, Id a, Id b) {
        const bool comment = op == xml_output::Comment;
        const bool data = op == xml_output::CData;
        const auto value = read(comment || data ? a : b);
        if (option(state, 1)) validate_chars(value);
        if (data) {
            if (state.phase == InAttribute || (state.elements.empty() && option(state, 8) == 2)) bad_state();
            begin_content(state, true);
            append(state, u"<![CDATA[");
        } else {
            before_node(state);
            if (comment) append(state, u"<!--");
            else {
                validate_name(read(a), true);
                append(state, u"<?");
                append(state, read(a));
                if (!value.empty()) unit(state, u' ');
            }
        }
        for (size_t i = 0; i < value.size(); ++i) {
            const auto c = value[i];
            if (comment && i && c == u'-' && value[i - 1] == u'-') {
                if (state.legacy) invalid();
                unit(state, u' ');
            }
            if (!comment && !data && i && c == u'>' && value[i - 1] == u'?') unit(state, u' ');
            if (data && i > 1 && c == u'>' && value.substr(i - 2, 2) == u"]]")
                append(state, u"]]><![CDATA[");
            if (!state.legacy && !option(state, 10) && (c == 10 || c == 13)) {
                if (c == 13 && i + 1 < value.size() && value[i + 1] == 10) ++i;
                append(state, read(option(state, 13)));
            } else unit(state, c);
        }
        if (comment && !value.empty() && value.back() == u'-') {
            if (state.legacy) invalid();
            unit(state, u' ');
        }
        append(state, data ? u"]]>" : comment ? u"-->" : u"?>");
        if (state.elements.empty()) state.declared = true;
    }
    void write_group(OutputState& state) {
        if (!state.carry_bytes) return;
        const Id value = state.carry << (8u * (3u - state.carry_bytes));
        unit(state, alphabet[value >> 18]);
        unit(state, alphabet[(value >> 12) & 63]);
        unit(state, state.carry_bytes < 2 ? u'=' : alphabet[(value >> 6) & 63]);
        unit(state, state.carry_bytes < 3 ? u'=' : alphabet[value & 63]);
        state.carry_bytes = 0;
        state.carry = 0;
    }
    static void range(Id size, Id index, Id count) {
        if (index > size || count > size - index) outside();
    }
    void bytes(OutputState& state, bool hex, Id id, Id index, Id count) {
        range(io_.bytes.size(required(id)), index, count);
        text_value(state, {}, false);
        for (Id i = 0; i < count; ++i) {
            const auto byte = io_.bytes.read(id, index + i);
            if (hex) {
                unit(state, hex_digits[byte >> 4]);
                unit(state, hex_digits[byte & 15]);
            } else {
                state.carry = (state.carry << 8) | byte;
                if (++state.carry_bytes == 3) write_group(state);
            }
        }
    }
    void scalar(OutputState& state, Id tag, uint64_t value) {
        Call conversion{};
        conversion.id = xml_value_base + (uint32_t{text} << 8) + tag;
        const ConvertArgument arg{{project(static_cast<uint8_t>(tag)).kind, value}, 0, 0};
        const auto result = convert_value(conversion, &arg, strings_, io_.bytes, io_.chars,
                                          io_.storage, io_.decimals);
        text_value(state, read(static_cast<Id>(result.bits)), false);
    }
    void close(OutputState& state) {
        if (state.phase == Closed) return;
        if (state.phase != Error) {
            write_group(state);
            if (option(state, 7)) {
                while (!state.elements.empty()) end_element(state, false);
            } else if (state.phase == InAttribute) end_attribute(state);
        }
        flush(state);
        if (state.stream && option(state, 2))
            io_.streams.invoke(io_.bytes, state.target, io_record::StreamOp::Close, 0, 0, 0);
        else if (!state.stream && !state.builder && option(state, 2)) sink(state, io_record::WriterClose);
        state.phase = Closed;
    }
    // The memory reader exposes its current node without handing out native
    // pointers. Transfer through the same writer operations as individual calls
    // so the destination controls escaping, scope and indentation.
    Id cursor(Id id, Id operation, Id operand = 0) {
        Call call{};
        call.owner = {Kind::XmlSettings, xml_settings::XmlReader};
        call.id = operation;
        return static_cast<Id>(Tree(arena_, strings_).reader(call, id, operand, 0, 0, io_));
    }
    void transfer_attributes(OutputState& state, Id reader) {
        const auto type = cursor(reader, xml_cursor::NodeType);
        if (type != 1 && type != 2 && type != 17) throw StorageError{6, "System.Xml.XmlException"};
        if (type != 2 && !cursor(reader, xml_cursor::ToFirst)) return;
        do {
            const auto prefix = cursor(reader, xml_cursor::Prefix);
            const auto local = cursor(reader, xml_cursor::LocalName);
            const auto uri = cursor(reader, xml_cursor::Namespace);
            start_attribute(state, prefix, local, uri);
            text_value(state, read(cursor(reader, xml_cursor::Value)), false);
            end_attribute(state);
        } while (cursor(reader, xml_cursor::ToNext));
        if (type != 2) cursor(reader, xml_cursor::ToElement);
    }
    void transfer(OutputState& state, Id reader) {
        const bool all = cursor(reader, xml_cursor::State) == 0;
        if (all && !cursor(reader, xml_cursor::Read)) return;
        const auto base = cursor(reader, xml_cursor::Depth);
        for (;;) {
            const auto type = cursor(reader, xml_cursor::NodeType);
            if (!type) return;
            const auto depth = cursor(reader, xml_cursor::Depth);
            bool descend = false;
            switch (type) {
            case 1: {
                const auto prefix = cursor(reader, xml_cursor::Prefix);
                const auto local = cursor(reader, xml_cursor::LocalName);
                const auto uri = cursor(reader, xml_cursor::Namespace);
                start_element(state, prefix, local, uri);
                transfer_attributes(state, reader);
                descend = !cursor(reader, xml_cursor::IsEmpty);
                if (!descend) end_element(state, false);
                break;
            }
            case 2: return;
            case 3: case 13: case 14:
                text_value(state, read(cursor(reader, xml_cursor::Value)), false, type != 3);
                break;
            case 4: case 8:
                special_node(state, type == 4 ? xml_output::CData : xml_output::Comment,
                             cursor(reader, xml_cursor::Value), 0);
                break;
            case 7: {
                const auto target = cursor(reader, xml_cursor::Qualified);
                special_node(state, xml_output::Instruction, target, cursor(reader, xml_cursor::Value));
                break;
            }
            case 15: end_element(state, true); break;
            case 17:
                if (state.phase != Initial) bad_state();
                if (!option(state, 6)) {
                    append(state, u"<?xml ");
                    append(state, read(cursor(reader, xml_cursor::Value)));
                    append(state, u"?>");
                    state.declared = true;
                }
                state.in_document = true;
                state.phase = Prolog;
                break;
            default: throw StorageError{5, "unsupported XML transfer node"};
            }
            if (!cursor(reader, xml_cursor::Read)) return;
            if (!all && depth == base && !descend) return;
        }
    }
    void transfer_tree(OutputState& state, Id node, bool save) {
        const auto reader = cursor(node, xml_cursor::FromNode);
        const auto document = arena_.values_[node - 1].owner == xml_settings::XDocument;
        if (save || document) {
            Id standalone = 0;
            if (document) {
                const auto flag = Tree(arena_, strings_).standalone(node);
                if (read(flag) == u"yes") standalone = 2;
                if (read(flag) == u"no") standalone = 1;
            }
            header(state, true, standalone);
        }
        transfer(state, reader);
        if (save || document) {
            if (!state.roots || !state.elements.empty()) bad_state();
            state.ended = true;
        }
    }
    void write(OutputState& state, Id op, size_t count, uint64_t bits, Id b, Id c, Id d) {
        using namespace xml_output;
        const Id a = static_cast<Id>(bits);
        if (op == Finish) return close(state);
        if (op == Flush) {
            if (state.phase != Closed) flush(state);
            return;
        }
        if (state.phase == Error || state.phase == Closed) bad_state();
        if (op != Base64) write_group(state);
        if (op == TreeWrite || op == TreeSave) return transfer_tree(state, a, op == TreeSave);
        if (op >= Scalar) return scalar(state, op - Scalar, bits);
        switch (op) {
        case CopyAttributes: transfer_attributes(state, required(a)); return;
        case CopyNode: transfer(state, required(a)); return;
        case Document: header(state, true, count ? 1 + (a != 0) : 0); return;
        case EndDocument:
            if (!state.roots || state.ended) bad_state();
            while (!state.elements.empty()) end_element(state, false);
            state.ended = true;
            return;
        case StartElement: case StartAttribute: case Element: case Attribute: {
            const bool field = op == Attribute || op == StartAttribute;
            const bool complete = op == Element || op == Attribute;
            const size_t name_count = count - (complete ? 1 : 0);
            const auto prefix = name_count == 3 ? a : 0;
            const auto local = name_count == 3 ? b : a;
            const auto uri = name_count == 3 ? c : name_count == 2 ? b : 0;
            if (field) start_attribute(state, prefix, local, uri);
            else start_element(state, prefix, local, uri);
            if (complete) {
                const auto value = name_count == 3 ? d : name_count == 2 ? c : b;
                if (!read(value).empty()) text_value(state, read(value), false);
                if (field) end_attribute(state);
                else end_element(state, false);
            }
            return;
        }
        case EndElement: case FullEndElement: end_element(state, op == FullEndElement); return;
        case EndAttribute: end_attribute(state); return;
        case TextContent: case Raw:
            if (a && (op != Raw || !read(a).empty())) text_value(state, read(a), op == Raw);
            return;
        case White: {
            const auto data = read(a);
            if (!std::all_of(data.begin(), data.end(), whitespace)) invalid();
            text_value(state, data, false, true);
            return;
        }
        case CData: case Comment: case xml_output::Instruction: special_node(state, op, a, b); return;
        case NamedEntity:
            validate_name(read(a), true);
            text_value(state, u"&", true);
            append(state, read(a));
            unit(state, u';');
            return;
        case Character: case Pair: {
            const auto low = static_cast<char16_t>(a);
            const auto high = static_cast<char16_t>(b);
            if (op == Character && !xml_char(low)) invalid();
            if (op == Pair && !pair(high, low)) invalid();
            text_value(state, {}, true);
            entity(state, op == Character ? static_cast<Id>(low) :
                   0x10000u + ((high - 0xd800u) << 10) + (low - 0xdc00u));
            return;
        }
        case Name: case Token:
            validate_name(read(a), true, op == Token);
            text_value(state, read(a), false);
            return;
        case QualifiedText: {
            validate_name(read(a));
            const auto prefix = read(b).empty() ? 0 : lookup_prefix(state, read(b));
            if (!prefix && !read(b).empty()) invalid();
            text_value(state, {}, false);
            write_name(state, prefix, a);
            return;
        }
        case DocType:
            if (state.roots || state.doc_type || option(state, 8) == 1) bad_state();
            validate_name(read(a), true);
            before_node(state);
            append(state, u"<!DOCTYPE ");
            append(state, read(a));
            if (b) {
                check(CheckPublic, read(b));
                append(state, u" PUBLIC \"");
                append(state, read(b));
                unit(state, u'"');
            } else if (c) append(state, u" SYSTEM");
            unit(state, u' ');
            if (b || c) {
                unit(state, u'"');
                append(state, read(c));
                unit(state, u'"');
            }
            if (d) {
                unit(state, u'[');
                append(state, read(d));
                unit(state, u']');
            }
            unit(state, u'>');
            state.doc_type = state.declared = true;
            return;
        case CharsRaw: case CharsContent:
            range(io_.chars.size(required(a)), b, c);
            text_value(state, io_.chars.array(a).substr(b, c), op == CharsRaw);
            return;
        case BinHex: case Base64: bytes(state, op == BinHex, a, b, c); return;
        default: throw StorageError{3, "invalid XML writer operation"};
        }
    }
public:
    Output(XmlSettingsValues& arena, StringPool& strings, XmlInput input)
        : arena_(arena), strings_(strings), io_(input) {}

    Id new_prefix(Id id) {
        auto& state = output(id);
        if (state.compact) {
            for (char16_t ch = u'a'; ch <= u'z'; ++ch)
                if (!lookup_uri(state, Text(&ch, 1))) return str(Text(&ch, 1));
        }
        const auto level = std::to_string(state.elements.size());
        for (size_t index = 1; index <= 4096; ++index) {
            const auto prefix = "d" + level + "p" + std::to_string(index);
            const std::u16string name(prefix.begin(), prefix.end());
            if (!lookup_uri(state, name)) return str(name);
        }
        exhausted();
    }

    uint32_t invoke(const Call& call, Id receiver, uint64_t bits, Id b, Id c, Id d) {
        using namespace xml_output;
        const auto op = call.id;
        const Id a = static_cast<Id>(bits);
        if (op == Ctor || op == Open) return open(call, a, b);
        if (op == TreeWrite || op == TreeSave) {
            bits = receiver;
            receiver = required(a);
        }
        auto& state = output(receiver);
        const size_t count = call.signature.parameters.size();
        switch (op) {
        case State: return state.phase;
        case Settings: return state.legacy ? 0 : state.settings;
        case Lang: return state.elements.empty() ? 0 : state.elements.back().lang;
        case Space: return state.elements.empty() ? 0 : state.elements.back().space;
        case Lookup: return lookup_prefix(state, read(required(a)));
        case Format:
            if (!count) return option(state, 4);
            if (a > 1) invalid();
            set_option(state, 4, a);
            return 0;
        case Indentation:
            if (!count) return state.indent;
            if (a > INT32_MAX) invalid();
            state.indent = a;
            return 0;
        case IndentChar:
            if (!count) return state.indent_char;
            state.indent_char = static_cast<char16_t>(a);
            return 0;
        case Quote:
            if (!count) return state.quote;
            if (a != 34 && a != 39) invalid();
            state.quote = static_cast<char16_t>(a);
            return 0;
        case Namespaces:
            if (!count) return state.namespaces;
            if (state.phase != Initial) bad_state();
            state.namespaces = a != 0;
            return 0;
        default: break;
        }
        if (!state.namespaces && op != Finish && op != Flush)
            throw StorageError{5, "non-namespace XML writer"};
        try {
            write(state, op, count, bits, b, c, d);
        } catch (const StorageError&) {
            state.phase = Error;
            throw;
        }
        return 0;
    }
};

void XmlSettingsValues::dispose_xml(uint32_t id, StringPool& strings, XmlInput input) {
    id = unwrap(unwrap(id, xml_settings::DictionaryReader), xml_settings::DictionaryWriter);
    if (!id || id > values_.size()) throw StorageError{3, "invalid XML disposal handle"};
    Call close{};
    if (values_[id - 1].owner == xml_settings::XmlWriter || values_[id - 1].owner == xml_settings::XmlTextWriter) {
        close.owner = {Kind::XmlSettings, xml_settings::XmlWriter};
        close.id = xml_output::Finish;
        Output(*this, strings, input).invoke(close, id, 0, 0, 0, 0);
        return;
    }
    close.owner = {Kind::XmlSettings, xml_settings::XmlReader};
    close.id = xml_cursor::Finish;
    Tree(*this, strings).reader(close, id, 0, 0, 0, input);
}
