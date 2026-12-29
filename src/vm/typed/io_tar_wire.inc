    using Buffer = std::vector<uint8_t>;
    [[noreturn]] static void invalid() { throw StorageError{6, "System.IO.InvalidDataException"}; }
    [[noreturn]] static void unsupported() { throw StorageError{5, "unsupported TAR format or field"}; }
    [[noreturn]] static void truncated() { throw BadArgument{"System.IO.EndOfStreamException", {}}; }
    static uint32_t rounded(uint64_t size) {
        if (size > limit) throw StorageError{7, "TAR entry size limit"};
        return (static_cast<uint32_t>(size) + block - 1) & ~(block - 1);
    }
    void append(Archive& a, MemoryStreams& streams, Bytes& bytes, const Buffer& data) {
        reserve(data.size());
        auto& s = streams.get(a.stream);
        MemoryStreams::check_open(s);
        if (s.discard) return;
        const auto count = static_cast<uint32_t>(data.size());
        if (s.position > limit || count > limit - s.position) throw StorageError{7, "TAR archive size limit"};
        streams.grow(s, bytes, s.position + count, s.position > s.length);
        for (uint32_t i = 0; i < count; ++i) bytes.write(s.buffer, s.origin + s.position + i, data[i]);
        s.position += count;
    }
    static void octal(Buffer& h, size_t at, size_t width, uint64_t value) {
        for (size_t i = width - 1; i; value >>= 3)
            h[at + --i] = static_cast<uint8_t>('0' + (value & 7));
        if (value) unsupported();
    }
    static uint64_t number(const Buffer& h, size_t at, size_t width) {
        uint64_t value = 0;
        size_t i = 0;
        if (h[at] & 128) unsupported(); // GNU binary extension
        while (i < width && h[at + i] == ' ') ++i;
        for (; i < width; ++i) {
            const auto c = h[at + i];
            if (!c || c == ' ') break;
            if (c < '0' || c > '7') invalid();
            value = value * 8 + (c - '0');
        }
        return value;
    }
    static uint32_t checksum(const Buffer& h) {
        uint32_t sum = 0;
        for (uint32_t i = 0; i < block; ++i) sum += i >= 148 && i < 156 ? 32 : h[i];
        return sum;
    }
    static uint32_t seal(Buffer& h) {
        const auto sum = checksum(h);
        octal(h, 148, 7, sum);
        h[155] = ' ';
        return sum;
    }
    static void put(Buffer& h, size_t at, size_t width, const Buffer& data) {
        if (data.size() > width) throw BadArgument{"System.ArgumentException", {}};
        std::copy(data.begin(), data.end(), h.begin() + at);
    }
    static Buffer utf8(StringPool& strings, uint32_t value) {
        return encode_io_text(shared_utf8_encoding(), strings.text(value));
    }
    static std::u16string extract(const Buffer& h, size_t at, size_t width) {
        size_t count = 0;
        while (count < width && h[at + count]) ++count;
        return decode_io_text(shared_utf8_encoding(), Buffer(h.begin() + at, h.begin() + at + count), true);
    }
    static uint64_t stamp(const OffsetValues& offsets, uint64_t date) {
        const auto utc = offsets.get(date).utc_ticks();
        if (utc < epoch) unsupported();
        return utc - epoch;
    }
    static std::string decimal_time(uint64_t ticks) {
        auto value = std::to_string(ticks / second);
        if (ticks % second) {
            value += "." + std::to_string(second + ticks % second).substr(1);
            while (value.back() == '0') value.pop_back();
        }
        return value;
    }
    static void attribute(Buffer& attributes, const std::string& key, const Buffer& data) {
        const auto width = key.size() + data.size() + 3; // space, '=', and newline
        size_t size = width;
        while (size != width + std::to_string(size).size()) size = width + std::to_string(size).size();
        const auto prefix = std::to_string(size) + " " + key + "=";
        attributes.insert(attributes.end(), prefix.begin(), prefix.end());
        attributes.insert(attributes.end(), data.begin(), data.end());
        attributes.push_back('\n');
    }
    static void magic(Buffer& h, bool is_gnu) {
        const std::string_view value = is_gnu ? "ustar  " : std::string_view("ustar\0" "00", 8);
        std::copy(value.begin(), value.end(), h.begin() + 257);
    }
    static Buffer extension(const Buffer& path, const Buffer& link, uint64_t ticks) {
        Buffer attributes;
        attribute(attributes, "path", path);
        if (!link.empty()) attribute(attributes, "linkpath", link);
        const auto seconds = decimal_time(ticks);
        attribute(attributes, "mtime", Buffer(seconds.begin(), seconds.end()));
        Buffer h(block);
        // POSIX permits a synthetic local name for the extended metadata.
        const std::string_view label = "./PaxHeaders/.";
        std::copy(label.begin(), label.end(), h.begin());
        octal(h, 100, 8, 0644);
        octal(h, 108, 8, 0);
        octal(h, 116, 8, 0);
        octal(h, 124, 12, attributes.size());
        h[156] = 'x';
        magic(h, false);
        seal(h);
        attributes.resize(rounded(attributes.size()));
        h.insert(h.end(), attributes.begin(), attributes.end());
        return h;
    }
    void write(Archive& a, Entry& e, MemoryStreams& streams, Bytes& bytes, StringPool& strings,
               const OffsetValues& offsets) {
        const auto path = utf8(strings, e.name);
        const auto link = utf8(strings, e.link);
        if (linked(e.type) && link.empty()) throw BadArgument{"System.ArgumentException", u"entry"};
        if (e.stream == a.stream) unsupported();
        uint32_t count = 0;
        if (e.stream) {
            auto& input = streams.get(e.stream);
            MemoryStreams::check_open(input);
            if (input.position < input.length) count = input.length - input.position;
        }
        const auto ticks = stamp(offsets, e.modified);
        Buffer h(block + rounded(count));
        if (path.size() > 100 && e.format == ustar) {
            size_t split = std::min<size_t>(155, path.size() - 1);
            while (split && path[split] != '/') --split;
            if (!split || path.size() - split - 1 > 100) throw BadArgument{"System.ArgumentException", {}};
            put(h, 345, 155, Buffer(path.begin(), path.begin() + split));
            put(h, 0, 100, Buffer(path.begin() + split + 1, path.end()));
        } else if (path.size() <= 100 || e.format != pax) put(h, 0, 100, path);
        else h[0] = '.';
        octal(h, 100, 8, e.mode);
        octal(h, 108, 8, e.uid);
        octal(h, 116, 8, e.gid);
        octal(h, 124, 12, count);
        octal(h, 136, 12, ticks / second);
        h[156] = static_cast<uint8_t>(e.type);
        if (e.format != pax || link.size() <= 100) put(h, 157, 100, link);
        if (e.format != v7) {
            magic(h, e.format == gnu);
            put(h, 265, 32, utf8(strings, e.user));
            put(h, 297, 32, utf8(strings, e.group));
            if (device(e.type)) {
                octal(h, 329, 8, e.major);
                octal(h, 337, 8, e.minor);
            }
            if (e.format == gnu) {
                octal(h, 345, 12, stamp(offsets, e.access) / second);
                octal(h, 357, 12, stamp(offsets, e.change) / second);
            }
        }
        const auto sum = seal(h);
        if (count) {
            auto& input = streams.get(e.stream);
            streams.position_window(input, count);
            for (uint32_t i = 0; i < count; ++i)
                h[block + i] = bytes.read(input.buffer, input.origin + input.position + i);
            input.position += count;
        }
        if (e.format == pax) append(a, streams, bytes, extension(path, link, ticks));
        const auto offset = streams.get(a.stream).position + block;
        append(a, streams, bytes, h);
        e.offset = offset;
        e.checksum = sum;
        a.wrote = true;
    }

    struct Extended {
        uint32_t path = 0, link = 0;
        uint64_t modified = 0;
    };
    static uint64_t decimal(const Buffer& data, size_t& i, size_t end) {
        if (i >= end || data[i] < '0' || data[i] > '9') invalid();
        uint64_t value = 0;
        while (i < end && data[i] >= '0' && data[i] <= '9') {
            if (value > 999999999999ULL) invalid();
            value = value * 10 + data[i++] - '0';
        }
        return value;
    }
    static Extended parse_extension(const Buffer& data, StringPool& strings, OffsetValues& offsets) {
        Extended ext;
        size_t i = 0;
        while (i < data.size()) {
            const auto start = i;
            const auto length = decimal(data, i, data.size());
            if (!length || length > data.size() - start) invalid();
            const auto end = start + static_cast<size_t>(length) - 1;
            if (i >= end || data[i++] != ' ' || data[end] != '\n') invalid();
            const auto key = i;
            while (i < end && data[i] != '=') ++i;
            if (i == key || i == end) invalid();
            const std::string label(data.begin() + key, data.begin() + i);
            ++i;
            if (label == "path" || label == "linkpath") {
                const auto id = strings.create(extract(data, i, end - i));
                if (label == "path") ext.path = id;
                else ext.link = id;
            } else if (label == "mtime") {
                const auto seconds = decimal(data, i, end);
                if (seconds > 253402300799ULL) invalid();
                auto ticks = seconds * second;
                if (i < end && data[i++] != '.') invalid();
                uint64_t unit = second;
                while (i < end) {
                    if (data[i] < '0' || data[i] > '9') invalid();
                    unit /= 10;
                    ticks += unit * (data[i++] - '0');
                }
                ext.modified = offsets.add(epoch + ticks, 0).bits;
            } else unsupported();
            i = end + 1;
        }
        return ext;
    }
    Buffer take(MemoryStreams::State& s, Bytes& bytes, uint32_t n) {
        if (s.position > s.length || n > s.length - s.position) truncated();
        reserve(n);
        Buffer data(n);
        for (uint32_t i = 0; i < n; ++i) data[i] = bytes.read(s.buffer, s.origin + s.position + i);
        s.position += n;
        return data;
    }
    uint32_t next(Archive& a, MemoryStreams& streams, Bytes& bytes, StringPool& strings,
                  OffsetValues& offsets, bool copy) {
        auto& s = streams.get(a.stream);
        MemoryStreams::check_open(s);
        if (a.eof) return 0;
        if (s.parent) unsupported();
        s.position = a.cursor;
        if (!s.length) return 0;
        auto h = take(s, bytes, block);
        if (std::all_of(h.begin(), h.end(), [](uint8_t b) { return !b; })) {
            a.eof = true;
            return 0;
        }
        const bool extended = h[156] == 'x';
        Extended ext;
        if (extended) {
            if (checksum(h) != number(h, 148, 7)) invalid();
            const auto size = number(h, 124, 12);
            const auto span = rounded(size);
            auto data = take(s, bytes, span);
            data.resize(static_cast<size_t>(size));
            ext = parse_extension(data, strings, offsets);
            h = take(s, bytes, block);
        }
        Entry e;
        e.checksum = checksum(h);
        if (e.checksum != number(h, 148, 7)) invalid();
        const auto marker = extract(h, 257, 6);
        e.format = extended ? pax : marker.empty() ? v7 : marker == u"ustar" ? ustar :
                   marker == u"ustar " ? gnu : 0;
        e.type = h[156];
        if (!e.format || !supported(e.format, e.type)) unsupported();
        auto path = extract(h, 0, 100);
        if (e.format == ustar && h[345]) path = extract(h, 345, 155) + u"/" + path;
        e.name = ext.path ? ext.path : strings.create(path);
        e.link = ext.link ? ext.link : strings.create(extract(h, 157, 100));
        e.mode = static_cast<uint32_t>(number(h, 100, 8));
        e.uid = static_cast<uint32_t>(number(h, 108, 8));
        e.gid = static_cast<uint32_t>(number(h, 116, 8));
        const auto size = number(h, 124, 12);
        const auto span = rounded(size);
        if (span > s.length - s.position) truncated();
        const auto count = static_cast<uint32_t>(size);
        e.modified = ext.modified ? ext.modified : offsets.add(epoch + number(h, 136, 12) * second, 0).bits;
        e.user = strings.create(e.format == v7 ? u"" : extract(h, 265, 32));
        e.group = strings.create(e.format == v7 ? u"" : extract(h, 297, 32));
        if (device(e.type)) {
            e.major = static_cast<uint32_t>(number(h, 329, 8));
            e.minor = static_cast<uint32_t>(number(h, 337, 8));
        }
        if (e.format == gnu) {
            e.access = offsets.add(epoch + number(h, 345, 12) * second, 0).bits;
            e.change = offsets.add(epoch + number(h, 357, 12) * second, 0).bits;
        }
        e.offset = s.position;
        const auto offset = s.position;
        const auto buffer = s.buffer;
        const auto origin = s.origin;
        a.cursor = s.position += span;
        if (count) {
            if (!regular(e.type)) invalid();
            if (copy) {
                reserve(count);
                e.stream = streams.create(bytes, false, 1, {count, 0, 0, 0, 0});
                auto& dest = streams.get(e.stream);
                MemoryStreams::copy(bytes, buffer, origin + offset, dest.buffer, 0, count);
                dest.length = count;
            } else {
                e.stream = streams.create(bytes, true, 4, {buffer, origin + offset, count, 0, 0});
                auto& dest = streams.get(e.stream);
                dest.parent = a.stream;
                dest.start = offset;
            }
        }
        return save(e);
    }
