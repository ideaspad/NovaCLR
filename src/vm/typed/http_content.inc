// The content records own managed handles, never native buffers or stream
// pointers. Reads cache one read-only MemoryStream over the original slice.
Number UriValues::invoke_content(const Call& call, uint32_t receiver, const Arguments& args,
                                StringPool& strings, Bytes& bytes, io_record::MemoryStreams& streams,
                                uint32_t offset, uint32_t count) {
    using namespace network_option;
    using Action = http_body::Op;
    using Stream = io_record::StreamOp;
    const auto operation = static_cast<Action>(call.id & 0xffu);
    const auto owner = call.owner.token;
    const auto a = static_cast<uint32_t>(args[0].bits);
    const auto b = static_cast<uint32_t>(args[1].bits);
    const auto c = static_cast<uint32_t>(args[2].bits);
    const auto& params = call.signature.parameters;
    const auto str = [&](uint32_t id) -> Text { return id ? strings.text(id) : Text{}; };
    const auto publish_body = [&](const NetworkOption& item) {
        if (options_.size() >= 8192) throw StorageError{7, "HTTP content storage limit"};
        options_.push_back(item);
        return static_cast<uint32_t>(options_.size());
    };
    const auto entry = [&](uint32_t id) -> NetworkOption& {
        if (!id) throw StorageError{6, "System.NullReferenceException"};
        if (id > options_.size()) throw StorageError{3, "invalid HTTP content record"};
        return options_[id - 1];
    };
    const auto body = [&](uint32_t id) -> NetworkOption& {
        auto& object = entry(id);
        if (!http_content(object.owner)) throw StorageError{3, "invalid HTTP content owner"};
        return object;
    };
    const auto headers = [&](uint32_t id) {
        auto handle = body(id).values[1];
        if (!handle) {
            handle = publish_body({ContentHeaders, 0, 0, 0});
            body(id).values[1] = handle;
        }
        return handle;
    };
    const auto media_type = [&](Text media, Text charset) {
        http_record::media_type(media);
        NetworkOption value{Media, 0, 0, 0};
        value.values[0] = strings.create(media);
        if (!charset.empty()) value.values[1] = strings.create(charset);
        return publish_body(value);
    };
    const auto blank = [&](uint32_t value) {
        const auto data = str(value);
        return std::all_of(data.begin(), data.end(), method_space);
    };
    const auto require = [&](uint32_t value, Text parameter) {
        if (!value) throw UriFailure{"System.ArgumentNullException", parameter};
        if (blank(value)) throw UriFailure{"System.ArgumentException", parameter};
    };

    if (operation == Action::Create) {
        NetworkOption value{owner, 0, 0, 0};
        uint32_t media = 0;
        if (owner == BytesBody || owner == MemoryBody) {
            if (owner == BytesBody && !a) throw UriFailure{"System.ArgumentNullException", u"content"};
            const auto size = a ? bytes.size(a) : 0;
            const auto start = owner == MemoryBody ? offset : b;
            const auto length = owner == MemoryBody ? count : params.size() == 1 ? size : c;
            if (start > size) throw UriFailure{"System.ArgumentOutOfRangeException", u"offset"};
            if (length > size - start) throw UriFailure{"System.ArgumentOutOfRangeException", u"count"};
            value.first = a ? a : bytes.create(0);
            value.second = start;
            value.local = length;
        } else if (owner == TextBody) {
            if (!a) throw UriFailure{"System.ArgumentNullException", u"content"};
            const auto encoding = params.size() > 1 && params[1].kind == Kind::Encoding && b ?
                                  b : shared_utf8_encoding();
            value.first = encode_string_bytes(encoding, str(a), bytes);
            value.local = bytes.size(value.first);
            if (params.back() == http_record::record(Media)) {
                media = params.size() == 2 ? b : c;
                if (media && entry(media).owner != Media) throw StorageError{3, "invalid HTTP media type"};
            } else {
                media = media_type(c ? str(c) : u"text/plain", encoding_web_name(encoding));
            }
        } else if (owner == Multipart || owner == FormData) {
            const bool form = owner == FormData;
            if (!form && !params.empty()) require(a, u"subtype");
            const auto subtype = form ? Text(u"form-data") : a ? str(a) : Text(u"mixed");
            http_record::token(subtype);
            const bool supplied = form ? !params.empty() : params.size() == 2;
            if (supplied) require(form ? a : b, u"boundary");
            const auto boundary = supplied ? (form ? a : b) : strings.create(new_guid_text());
            const auto value_text = str(boundary);
            if (value_text.size() > 70) throw UriFailure{"System.ArgumentOutOfRangeException", u"boundary"};
            if (value_text.back() == u' ') throw UriFailure{"System.ArgumentException", u"boundary"};
            for (const auto ch : value_text) {
                if (!alpha(ch) && !digit(ch) && Text(u"'()+_,-./:=? ").find(ch) == Text::npos)
                    throw UriFailure{"System.ArgumentException", u"boundary"};
            }
            value.values[3] = boundary;
            media = media_type(std::u16string(u"multipart/").append(subtype), {});
            entry(media).values[2] = boundary;
        } else throw StorageError{3, "invalid HTTP content construction"};
        const auto id = publish_body(value);
        if (media) entry(headers(id)).values[0] = media;
        return {Kind::IoRecord, id};
    }

    const auto disposed = [&](uint32_t id) {
        if (entry(id).values[0]) throw UriFailure{"System.ObjectDisposedException", {}};
    };
    const auto message = owner == Request || owner == Reply;
    if (message && entry(receiver).owner != owner) throw StorageError{3, "invalid HTTP message owner"};
    if (!message) body(receiver);
    if (operation == Action::Dispose) {
        // Multiple references and cycles are possible. Mark visited before
        // traversing children, and never recurse on the native stack.
        std::vector<uint32_t> pending{receiver};
        while (!pending.empty()) {
            const auto current = pending.back();
            pending.pop_back();
            auto& value = entry(current);
            if (value.values[0]) continue;
            value.values[0] = 1;
            if (value.owner == Request || value.owner == Reply) {
                if (value.values[3]) pending.push_back(value.values[3]);
                continue;
            }
            const auto stream = value.values[2];
            if (stream) streams.invoke(bytes, stream, Stream::Close, 0, 0, 0);
            if (value.owner == Multipart || value.owner == FormData)
                for (const auto& item : http_items_)
                    if (item.owner == current) pending.push_back(item.value);
        }
        return {};
    }
    if (operation == Action::GetContent) {
        auto id = entry(receiver).values[3];
        if (!id && owner == Reply) {
            id = publish_body({Content, bytes.create(0), 0, 0});
            entry(receiver).values[3] = id;
        }
        return {Kind::IoRecord, id};
    }
    if (operation == Action::SetContent) {
        disposed(receiver);
        if (a) body(a);
        entry(receiver).values[3] = a;
        return {};
    }
    if (operation == Action::Headers) return {Kind::IoRecord, headers(receiver)};
    if (operation == Action::Add) {
        if (!a) throw UriFailure{"System.ArgumentNullException", u"content"};
        body(a);
        if (http_items_.size() >= 1024) throw StorageError{7, "HTTP multipart item limit"};
        if (body(receiver).owner == FormData) {
            if (params.size() > 1) require(b, u"name");
            if (params.size() > 2) require(c, u"fileName");
            const auto header = headers(a);
            if (!entry(header).values[1]) {
                NetworkOption value{Disposition, 0, 0, 0};
                value.values[0] = strings.create(u"form-data");
                const auto unquote = [&](uint32_t input) {
                    const auto name = str(input);
                    check_header_value(name, false);
                    if (name.size() >= 2 && name.front() == u'"' && name.back() == u'"')
                        return strings.create(name.substr(1, name.size() - 2));
                    if (name.find(u'"') != Text::npos) throw UriFailure{"System.ArgumentException", u"value"};
                    return input;
                };
                value.values[1] = unquote(b);
                value.values[2] = unquote(c);
                value.values[3] = c;
                const auto field = publish_body(value);
                entry(header).values[1] = field;
            }
        }
        http_items_.push_back({receiver, 0, a});
        return {};
    }

    disposed(receiver);
    auto& data = body(receiver);
    if (operation == Action::Read && data.values[2]) return {Kind::IoRecord, data.values[2]};
    if (operation == Action::Copy && !a) throw UriFailure{"System.ArgumentNullException", u"stream"};
    const bool multipart = data.owner == Multipart || data.owner == FormData;
    const auto buffer = multipart ? multipart_bytes(receiver, bytes, strings) : data.first;
    const auto length = multipart ? bytes.size(buffer) : data.local;
    try {
        if (operation == Action::Read) {
            auto& stream = data.values[2];
            stream = streams.create(bytes, true, 4, {buffer, data.second, length, 0, 0});
            return {Kind::IoRecord, stream};
        }
        if (operation == Action::Copy) {
            if (b) throw StorageError{5, "unsupported HTTP transport context"};
            streams.invoke(bytes, a, Stream::Write, buffer, data.second, length);
            return {};
        }
    } catch (const io_record::BadArgument& error) {
        throw UriFailure{error.type, error.name};
    }
    throw StorageError{3, "unknown HTTP content operation"};
}
