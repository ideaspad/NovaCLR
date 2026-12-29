// Encode a detached multipart snapshot from the current child handles. Keep
// repeated children legal but reject cycles, deeply nested parts and excessive
// work even when every body has length zero.
uint32_t UriValues::multipart_bytes(uint32_t root, Bytes& bytes, StringPool& strings) {
    constexpr size_t limit = 1024u * 1024u;
    std::vector<uint8_t> buffer;
    std::array<uint32_t, 32> path{};
    uint32_t visits = 0;
    const auto item = [&](uint32_t id) -> const NetworkOption& {
        if (!id || id > options_.size()) throw StorageError{3, "invalid multipart reference"};
        return options_[id - 1];
    };
    const auto put = [&](Text piece) {
        if (piece.size() > limit - buffer.size()) throw StorageError{7, "multipart output limit"};
        for (auto ch : piece) {
            if (ch > 127) throw StorageError{5, "non-ASCII multipart header"};
            buffer.push_back(static_cast<uint8_t>(ch));
        }
    };
    const auto parameter = [&](Text key, uint32_t value, bool quote) {
        if (!value) return;
        const auto& piece = strings.text(value);
        const bool wrap = quote || !http_token(piece);
        put(u"; ");
        put(key);
        put(u"=");
        if (wrap) put(u"\"");
        put(piece);
        if (wrap) put(u"\"");
    };
    const auto write_headers = [&](uint32_t id) {
        if (!id) return;
        const auto& h = item(id).values;
        if (h[0]) {
            const auto& media = item(h[0]).values;
            put(u"Content-Type: ");
            put(strings.text(media[0]));
            parameter(u"charset", media[1], false);
            parameter(u"boundary", media[2], true);
            put(u"\r\n");
        }
        if (h[1]) {
            const auto& disposition = item(h[1]).values;
            put(u"Content-Disposition: ");
            put(strings.text(disposition[0]));
            parameter(u"name", disposition[1], false);
            parameter(u"filename", disposition[2], false);
            if (disposition[3]) {
                const auto& file = strings.text(disposition[3]);
                if (!http_token(file) || file.find_first_of(u"'*%") != Text::npos)
                    throw StorageError{5, "encoded multipart filename"};
                put(u"; filename*=utf-8''");
                put(file);
            }
            put(u"\r\n");
        }
        if (h[2] || h[3] || h[4]) throw StorageError{5, "unserialized multipart content header"};
        for (const auto& raw : http_items_) {
            if (raw.owner != id) continue;
            put(strings.text(raw.name));
            put(u": ");
            const auto& piece = strings.text(raw.value);
            check_header_value(piece, false);
            put(piece);
            put(u"\r\n");
        }
    };
    const auto write_part = [&](const auto& self, uint32_t current, size_t depth) -> void {
        if (depth == path.size() || ++visits > 4096) throw StorageError{7, "multipart traversal limit"};
        for (size_t i = 0; i < depth; ++i)
            if (path[i] == current) throw StorageError{5, "recursive multipart content"};
        path[depth] = current;
        const auto& value = item(current);
        if (value.values[0]) throw UriFailure{"System.ObjectDisposedException", {}};
        if (value.owner != network_option::Multipart && value.owner != network_option::FormData) {
            if (value.local > limit - buffer.size()) throw StorageError{7, "multipart output limit"};
            for (uint32_t i = 0; i < value.local; ++i)
                buffer.push_back(bytes.read(value.first, value.second + i));
            return;
        }
        const auto& boundary = strings.text(value.values[3]);
        put(u"--");
        put(boundary);
        put(u"\r\n");
        bool first = true;
        for (const auto& child : http_items_) {
            if (child.owner != current) continue;
            if (!first) {
                put(u"\r\n--");
                put(boundary);
                put(u"\r\n");
            }
            first = false;
            write_headers(item(child.value).values[1]);
            put(u"\r\n");
            self(self, child.value, depth + 1);
        }
        put(u"\r\n--");
        put(boundary);
        put(u"--\r\n");
    };
    write_part(write_part, root, 0);
    const auto array = bytes.create(static_cast<int32_t>(buffer.size()));
    for (uint32_t i = 0; i < buffer.size(); ++i) bytes.write(array, i, buffer[i]);
    return array;
}
