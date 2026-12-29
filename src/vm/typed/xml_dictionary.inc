uint32_t XmlSettingsValues::unwrap(uint32_t id, uint32_t wrapper) const {
    if (!id || id > values_.size() || values_[id - 1].owner != wrapper) return id;
    return static_cast<uint32_t>(values_[id - 1].fields[0]);
}

// Dictionary adapters retain a reference to the original cursor or sink. All
// base-class operations share its position, buffered output and close state.
uint64_t XmlSettingsValues::dictionary(const Call& call, uint32_t id, uint64_t first, uint32_t b,
                                       uint32_t c, uint32_t d, StringPool& strings, XmlInput input) {
    using namespace xml_settings;
    using Id = uint32_t;
    using Op = xml_dictionary::Op;
    using StreamOp = io_record::StreamOp;
    const auto op = static_cast<Op>(call.id);
    const auto tag = call.owner.token;
    const auto count = call.signature.parameters.size();
    Id a = static_cast<Id>(first);
    const auto required = [](Id value) {
        if (!value) throw StorageError{6, "System.ArgumentNullException"};
        return value;
    };
    const auto range = [](Id size, Id index, Id length) {
        if (index > size || length > size - index)
            throw StorageError{6, "System.ArgumentOutOfRangeException"};
    };
    const auto stream = [&](Id target, StreamOp code, Id data = 0, Id length = 0, Id offset = 0) {
        try {
            return input.streams.invoke(input.bytes, required(target), code, data, offset, length);
        } catch (const io_record::BadArgument& problem) {
            throw StorageError{6, problem.type};
        }
    };
    const auto max_limits = [&]() {
        Call request{};
        request.owner = {Kind::XmlSettings, Quotas};
        request.id = Max;
        return static_cast<Id>(invoke(request, 0, 0, 0, strings, 0, 0, input));
    };
    if (op == Op::WrapReader || op == Op::WrapWriter) {
        const auto underlying = op == Op::WrapReader ? XmlReader : XmlWriter;
        if (required(a) > values_.size()) throw StorageError{3, "invalid XML adapter source"};
        const auto actual = values_[a - 1].owner;
        if (actual == tag) return a;
        if (actual != underlying && !xml_settings_assignable(underlying, actual))
            throw StorageError{3, "invalid XML adapter source"};
        const auto limits = op == Op::WrapReader ? max_limits() : 0;
        return add({tag, {a, limits}});
    }
    if (op == Op::WriteStream || op == Op::TextOutput || (op == Op::Ctor && tag == XmlTextWriter)) {
        const bool compact = op == Op::TextOutput;
        const bool legacy = op == Op::Ctor;
        required(a);
        auto options = op == Op::WriteStream && b ? get(b, Writer) : defaults(Writer, strings);
        if (legacy || compact) {
            if (compact && count >= 2) required(b);
            options.fields[14] = b ? b : shared_utf8_encoding();
            options.fields[2] = count < 3 || c;
            options.fields[6] = 1;
        }
        const auto encoding = static_cast<Id>(options.fields[14]);
        xml_encoding_name(encoding);
        Call request{};
        request.owner = {Kind::XmlSettings, legacy ? XmlTextWriter : XmlWriter};
        request.id = xml_output::Open;
        request.signature.parameters = {io_record::stream_type, {Kind::XmlSettings, Writer}};
        Output output(*this, strings, input);
        const auto sink = output.invoke(request, 0, a, add(options), 0, 0);
        auto& state = outputs_.back();
        state.stream = true;
        state.compact = compact;
        state.preamble = (!compact || xml_encoding_name(encoding) != u"utf-8") &&
                         stream(a, StreamOp::Position) == 0;
        get(state.settings, Writer).fields[14] = encoding;
        return compact ? add({DictionaryWriter, {sink, 0, 1}}) : sink;
    }
    if (op == Op::ReadStream || op == Op::TextInput || op == Op::BytesInput ||
        op == Op::BytesSlice || op == Op::Ctor) {
        const bool legacy = op == Op::Ctor;
        const bool named = legacy && call.signature.parameters[0].kind == Kind::String;
        const bool buffer = op == Op::BytesInput || op == Op::BytesSlice;
        const auto channel = buffer ? 0 : required(named ? b : a);
        const Id limits_id = tag == DictionaryReader ? required(op == Op::BytesSlice ? d : b) : 0;
        Id limits = 0;
        if (limits_id) {
            auto copy = get(limits_id, Quotas);
            copy.fields[23] = 1;
            limits = add(copy);
        }
        Id data = a, index = 0, length = 0;
        if (buffer) {
            const auto size = input.bytes.size(required(a));
            index = op == Op::BytesSlice ? b : 0;
            length = op == Op::BytesSlice ? c : size;
            range(size, index, length);
        } else {
            const auto size = stream(channel, StreamOp::Length);
            const auto pos = stream(channel, StreamOp::Position);
            length = size > pos ? size - pos : 0;
            if (length > 0x400000) throw StorageError{7, "XML byte limit"};
            data = input.bytes.create(static_cast<int32_t>(length));
            const auto block = limits ? static_cast<Id>(get(limits, Quotas).fields[3]) : length;
            if (length && !block) throw StorageError{6, "System.Xml.XmlException"};
            for (Id offset = 0; offset < length;) {
                const auto chunk = std::min(block, length - offset);
                stream(channel, StreamOp::Exact, data, chunk, offset);
                offset += chunk;
            }
        }
        const auto source = input.readers.create(xml_decode_text(input.bytes, data, index, length, strings));
        Call request{};
        request.owner = {Kind::XmlSettings, legacy ? XmlTextReader : XmlReader};
        request.id = legacy ? xml_cursor::Ctor : xml_cursor::Open;
        request.signature.parameters = {named ? Type{Kind::String} : io_record::reader};
        Id options = b;
        if (tag == DictionaryReader) {
            auto defaults_copy = defaults(Reader, strings);
            defaults_copy.fields[2] = channel != 0;
            options = add(defaults_copy);
        }
        const auto reader = static_cast<Id>(Tree(*this, strings).reader(request, 0, named ? a : source,
            named ? source : options, tag == DictionaryReader ? 0 : c, input));
        if (sources_.size() < reader) sources_.resize(reader);
        sources_[reader - 1] = {reader, channel, limits};
        if (tag == DictionaryReader) return add({DictionaryReader, {reader, limits, 1}});
        return reader;
    }
    const auto adapter = get(id, tag);
    const auto underlying = static_cast<Id>(adapter.fields[0]);
    const auto limits = static_cast<Id>(adapter.fields[1]);
    if (op == Op::Limits) return limits;
    if (op == Op::Canonical) return adapter.fields[2];
    const auto string_arg = [&](size_t slot, Id value) {
        if (!value || call.signature.parameters[slot] != Type{Kind::XmlSettings, DictionaryString}) return value;
        return static_cast<Id>(get(value, DictionaryString).fields[0]);
    };
    if (count) a = string_arg(0, a);
    if (count > 1) b = string_arg(1, b);
    if (count > 2) c = string_arg(2, c);
    if (tag == DictionaryWriter) {
        Output output(*this, strings, input);
        const auto write = [&](Id action, size_t n, uint64_t arg = 0, Id y = 0, Id z = 0, Id last = 0) {
            Call request{};
            request.owner = {Kind::XmlSettings, XmlWriter};
            request.id = action;
            request.signature.parameters.resize(n);
            return output.invoke(request, underlying, arg, y, z, last);
        };
        switch (op) {
        case Op::StringValue: return write(xml_output::TextContent, 1, a);
        case Op::GuidValue: {
            char16_t chars[36];
            size_t size = 0;
            if (input.guids.get(a).try_format(u"D", chars, 36, size) != bcl::net10::GuidStatus::Success)
                throw StorageError{6, "System.FormatException"};
            return write(xml_output::TextContent, 1, strings.create(std::u16string_view(chars, size)));
        }
        case Op::DurationValue: return write(xml_output::TextContent, 1, strings.create(format_duration(first)));
        case Op::StartElement: return write(xml_output::StartElement, count, a, b, c);
        case Op::StartField: return write(xml_output::StartAttribute, count, a, b, c);
        case Op::Field: return write(xml_output::Attribute, count, a, b, c, d);
        case Op::Element: return write(xml_output::Element, count, a, b, c, d);
        case Op::QualifiedName: return write(xml_output::QualifiedText, 2, a, b);
        case Op::XmlField:
            return write(xml_output::Attribute, 4, strings.create(u"xml"), a,
                         strings.create(u"http://www.w3.org/XML/1998/namespace"), b);
        case Op::XmlnsField: {
            if (!a) {
                if (write(xml_output::Lookup, 1, required(b))) return 0;
                a = output.new_prefix(underlying);
            }
            const auto xmlns = strings.create(u"xmlns");
            const bool empty = strings.text(a).empty();
            return write(xml_output::Attribute, 4, empty ? 0 : xmlns, empty ? xmlns : a,
                         strings.create(u"http://www.w3.org/2000/xmlns/"), b);
        }
        case Op::CopyNode: return write(xml_output::CopyNode, 2, unwrap(a, DictionaryReader), b);
        case Op::Write32: case Op::Write64: {
            const bool wide = op == Op::Write64;
            required(d);
            const auto size = wide ? input.arrays.long_length(d) : static_cast<Id>(input.storage.length(d));
            range(size, input.fifth, input.sixth);
            for (Id i = 0; i < input.sixth; ++i) {
                const auto pos = input.fifth + i;
                write(xml_output::StartElement, 3, a, b, c);
                const auto bits = wide ? input.arrays.read_long(d, pos) :
                    static_cast<Id>(input.storage.element(d, static_cast<int32_t>(pos)));
                write(xml_output::Scalar + (wide ? 10u : 8u), 1, bits);
                write(xml_output::EndElement, 0);
            }
            return 0;
        }
        default: throw StorageError{3, "invalid XML dictionary writer operation"};
        }
    }
    Tree tree(*this, strings);
    const auto read = [&](Id action, size_t n = 0, Id x = 0, Id y = 0, Id z = 0) {
        Call request{};
        request.owner = {Kind::XmlSettings, XmlReader};
        request.id = action;
        request.signature.parameters.resize(n);
        return tree.reader(request, underlying, x, y, z, input);
    };
    const auto name = [&](Id action) { return static_cast<Id>(read(action)); };
    const auto malformed = []() { throw StorageError{6, "System.Xml.XmlException"}; };
    const auto max_array = get(limits, Quotas).fields[2];
    switch (op) {
    case Op::Local: case Op::Uri:
        return strings.equal(name(op == Op::Local ? xml_cursor::LocalName : xml_cursor::Namespace), required(a));
    case Op::Lookup: {
        const auto& names_to_test = strings.array(required(a));
        if (!strings.equal(name(xml_cursor::Namespace), required(b))) return UINT32_MAX;
        const Id local = name(xml_cursor::LocalName);
        for (Id i = 0; i < names_to_test.size(); ++i) if (strings.equal(local, names_to_test[i])) return i;
        return UINT32_MAX;
    }
    case Op::AttributeValue: return read(xml_cursor::AttributeByName, 2, a, b);
    case Op::AtStart: return read(xml_cursor::AtStart, count, a, b);
    case Op::Start: return read(xml_cursor::Start, count, a, b);
    case Op::Require: case Op::Full:
        if (!read(xml_cursor::AtStart, count, a, b)) malformed();
        if (op == Op::Require) return 0;
        if (read(xml_cursor::IsEmpty)) malformed();
        return read(xml_cursor::Start, count, a, b);
    case Op::ContentChars: return read(xml_cursor::CharChunk, 3, a, b, c);
    case Op::ValueBytes:
        if (!adapter.fields[2]) throw StorageError{6, "System.NotSupportedException"};
        return read(xml_cursor::ContentBase64, 3, a, b, c);
    case Op::ContentGuid: case Op::ElementGuid: {
        const auto token = name(op == Op::ContentGuid ? xml_cursor::ContentText : xml_cursor::ElementText);
        GuidValues::Guid parsed;
        if (!GuidValues::Guid::try_parse(std::u16string_view(strings.text(token)), parsed)) malformed();
        return input.guids.add(parsed);
    }
    case Op::ContentDuration: case Op::ElementDuration:
        return parse_duration(strings.text(name(op == Op::ContentDuration ?
                                                 xml_cursor::ContentText : xml_cursor::ElementText)));
    case Op::Element64: case Op::Content64: case Op::ElementHex: case Op::ContentHex: {
        const Id action = op == Op::Element64 ? xml_cursor::ElementBase64 :
            op == Op::ElementHex ? xml_cursor::ElementBinHex :
            op == Op::Content64 ? xml_cursor::ContentBase64 : xml_cursor::ContentBinHex;
        const auto buffer = input.bytes.create(256);
        std::vector<uint8_t> result;
        while (const auto used = read(action, 3, buffer, 0, 256)) {
            if (result.size() + used > max_array) malformed();
            if (result.size() + used > 0x100000) throw StorageError{7, "XML byte limit"};
            for (Id i = 0; i < used; ++i) result.push_back(input.bytes.read(buffer, i));
        }
        const auto array = input.bytes.create(static_cast<int32_t>(result.size()));
        for (Id i = 0; i < result.size(); ++i) input.bytes.write(array, i, result[i]);
        return array;
    }
    case Op::Read32: case Op::Read64: case Op::Return32: case Op::Return64: {
        const bool wide = op == Op::Read64 || op == Op::Return64;
        const bool existing = op == Op::Read32 || op == Op::Read64;
        if (existing) {
            required(c);
            const auto size = wide ? input.arrays.long_length(c) : static_cast<Id>(input.storage.length(c));
            range(size, d, input.fifth);
        }
        std::vector<uint64_t> values;
        while ((!existing || values.size() < input.fifth) && read(xml_cursor::AtStart, 2, a, b)) {
            if (values.size() >= max_array) malformed();
            if (values.size() >= 4096) throw StorageError{7, "XML item limit"};
            values.push_back(read(xml_cursor::NumericElement + (wide ? 10u : 8u)));
        }
        const auto size = static_cast<int32_t>(values.size());
        if (!existing) c = wide ? input.arrays.create_long(size) : input.storage.array(size);
        for (Id i = 0; i < values.size(); ++i) {
            if (wide) input.arrays.write_long(c, d + i, values[i]);
            else input.storage.set_element(c, static_cast<int32_t>(d + i), static_cast<int32_t>(values[i]));
        }
        return existing ? values.size() : c;
    }
    default: throw StorageError{3, "invalid XML dictionary reader operation"};
    }
}
