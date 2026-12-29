#ifndef NOVACLR_VM_TYPED_IO_ARCHIVE_H
#define NOVACLR_VM_TYPED_IO_ARCHIVE_H

#include "vm/typed/io_deflate.h"
#include "vm/typed/io_record.h"
#include "vm/typed/rune.h"

namespace novaclr::vm::typed::io_record {

// Single-disk ZIP32, in invocation-local memory. Entry names are opaque text,
// never opened as paths. End records, offsets and output sizes are checked
// before a copy or allocation. ZIP64, encryption and split files are excluded.
class ZipArchives {
    using Buffer = deflate::Buffer;
    using Op = ZipOp;
    static constexpr uint32_t archive_tag = 0x50000000u, entry_tag = 0x60000000u;
    static constexpr uint32_t read = 0, create = 1, update = 2;
    static constexpr uint32_t max_entries = 4096;
    static constexpr uint32_t local = 0x04034b50, central = 0x02014b50, end = 0x06054b50;
    struct Archive {
        uint32_t stream = 0, mode = 0, encoding = 0, comment = 0, cursor = 0;
        bool leave_open = false, closed = false;
        std::vector<uint32_t> entries;
    };
    struct Entry {
        uint32_t archive = 0, name = 0, comment = 0, stream = 0;
        uint32_t flags = 0, method = 8, level = 6, attributes = 0, crc = 0, size = 0;
        // No wall-clock dependency. New entries use the earliest DOS date.
        uint32_t date = 0x00210000, platform = 0;
        bool opened = false, deleted = false, pending_crc = false;
        Buffer packed;
    };
    std::vector<Archive> archives_;
    std::vector<Entry> entries_;
    uint32_t budget_ = 16 * 1024 * 1024;

    void charge(size_t count) {
        if (count > budget_) deflate::limit();
        budget_ -= static_cast<uint32_t>(count);
    }
    static void active(const Archive& a) {
        if (a.closed) throw BadArgument{"System.ObjectDisposedException", {}};
    }
    static void require(bool ok) {
        if (!ok) throw BadArgument{"System.NotSupportedException", {}};
    }
    Archive& archive(uint32_t id) {
        if (!id) throw BadArgument{"System.NullReferenceException", {}};
        id ^= archive_tag;
        if (!id || id > archives_.size()) throw StorageError{3, "invalid zip archive"};
        return archives_[id - 1];
    }
    Entry& entry(uint32_t id) {
        if (!id) throw BadArgument{"System.NullReferenceException", {}};
        id ^= entry_tag;
        if (!id || id > entries_.size()) throw StorageError{3, "invalid zip entry"};
        return entries_[id - 1];
    }
    uint32_t add(Archive& a, Entry e) {
        if (entries_.size() >= max_entries) deflate::limit();
        entries_.push_back(std::move(e));
        const auto id = entry_tag | static_cast<uint32_t>(entries_.size());
        a.entries.push_back(id);
        return id;
    }
    static void check(const Buffer& data, size_t pos, size_t count) {
        if (pos > data.size() || count > data.size() - pos) deflate::invalid();
    }
    static uint32_t word(const Buffer& data, size_t pos) {
        check(data, pos, 2);
        return data[pos] | (uint32_t{data[pos + 1]} << 8);
    }
    static uint32_t dword(const Buffer& data, size_t pos) {
        return word(data, pos) | (word(data, pos + 2) << 16);
    }
    static uint32_t text(StringPool& strings, uint32_t encoding,
                         const Buffer& data, size_t pos, size_t size) {
        check(data, pos, size);
        const Buffer bytes(data.begin() + pos, data.begin() + pos + size);
        return strings.create(decode_io_text(encoding ? encoding : shared_utf8_encoding(), bytes, true));
    }
    static Buffer encode(const StringPool& strings, uint32_t encoding, uint32_t value) {
        if (!value) return {};
        if (strings.text(value).size() > UINT16_MAX) deflate::limit();
        auto data = encode_io_text(encoding ? encoding : shared_utf8_encoding(), strings.text(value));
        if (data.size() > UINT16_MAX) deflate::limit();
        return data;
    }
    void parse(Archive& a, uint32_t owner, StringPool& strings, const Buffer& data) {
        if (data.size() < 22) deflate::invalid();
        size_t eocd = data.size() - 22;
        const auto low = eocd > UINT16_MAX ? eocd - UINT16_MAX : 0;
        while (dword(data, eocd) != end || eocd + 22 + word(data, eocd + 20) != data.size()) {
            if (eocd == low) deflate::invalid();
            --eocd;
        }
        const auto count = word(data, eocd + 10);
        if (dword(data, eocd + 4) || count != word(data, eocd + 8)) deflate::invalid();
        if (count == UINT16_MAX) throw StorageError{5, "ZIP64 is unsupported"};
        if (count > max_entries - entries_.size()) deflate::limit();
        const size_t directory = dword(data, eocd + 16);
        if (directory > eocd || dword(data, eocd + 12) != eocd - directory) deflate::invalid();
        a.comment = text(strings, a.encoding, data, eocd + 22, word(data, eocd + 20));
        size_t p = directory;
        for (uint32_t i = 0; i < count; ++i) {
            check(data, p, 46);
            if (dword(data, p) != central || word(data, p + 34)) deflate::invalid();
            Entry e;
            e.archive = owner;
            e.platform = word(data, p + 4) >> 8;
            e.flags = word(data, p + 8);
            e.method = word(data, p + 10);
            e.date = dword(data, p + 12);
            e.crc = dword(data, p + 16);
            const auto compressed = dword(data, p + 20);
            e.size = dword(data, p + 24);
            const auto name_size = word(data, p + 28), extra = word(data, p + 30), comment = word(data, p + 32);
            e.attributes = dword(data, p + 38);
            const size_t header = dword(data, p + 42);
            check(data, p + 46, name_size + extra + comment);
            const auto encoding = (e.flags & 2048) ? shared_utf8_encoding() : a.encoding;
            e.name = text(strings, encoding, data, p + 46, name_size);
            e.comment = text(strings, encoding, data, p + 46 + name_size + extra, comment);
            check(data, header, 30);
            if (dword(data, header) != local || word(data, header + 8) != e.method ||
                word(data, header + 6) != e.flags) deflate::invalid();
            const auto local_extra = word(data, header + 28);
            const auto body = header + 30 + word(data, header + 26) + local_extra;
            if (body > directory || compressed > directory - body) deflate::invalid();
            if (a.mode == update && (extra || local_extra || (e.flags & ~0x80eu)))
                throw StorageError{5, "zip update requires simple ZIP32 entries"};
            charge(compressed);
            e.packed.assign(data.begin() + body, data.begin() + body + compressed);
            add(a, std::move(e));
            p += 46 + name_size + extra + comment;
        }
        if (p != eocd) deflate::invalid();
    }

    static Buffer contents(const MemoryStreams::State& s, Bytes& bytes) {
        if (s.length > deflate::max_size) deflate::limit();
        Buffer data(s.length);
        for (uint32_t i = 0; i < s.length; ++i) data[i] = bytes.read(s.buffer, s.origin + i);
        return data;
    }
    uint32_t construct(MemoryStreams& streams, Bytes& bytes, StringPool& strings,
                       uint32_t base, uint32_t mode, bool leave, uint32_t encoding) {
        if (!base) throw BadArgument{"System.ArgumentNullException", u"stream"};
        if (mode > update) throw BadArgument{"System.ArgumentOutOfRangeException", u"mode"};
        if ((encoding & 7) > 3) throw BadArgument{"System.ArgumentException", u"entryNameEncoding"};
        if (!MemoryStreams::is_stream(base)) throw StorageError{5, "zip requires memory-backed stream"};
        auto& s = streams.get(base);
        if (!s.open || (mode != read && !s.writable) || (mode != create && !s.readable) ||
            (mode == update && !s.seekable)) throw BadArgument{"System.ArgumentException", {}};
        if (!s.seekable) throw StorageError{5, "zip requires seekable memory"};
        if (archives_.size() >= 1024) deflate::limit();
        const uint32_t id = archive_tag | static_cast<uint32_t>(archives_.size() + 1);
        Archive a;
        a.mode = mode;
        a.stream = base;
        a.leave_open = leave;
        a.encoding = encoding;
        a.cursor = mode == create ? s.position : 0;
        if (mode == read || (mode == update && s.length)) {
            charge(s.length);
            parse(a, id, strings, contents(s, bytes));
        } else {
            a.comment = strings.create(u"");
        }
        archives_.push_back(std::move(a));
        return id;
    }

    uint32_t find(Archive& a, StringPool& strings, uint32_t name) {
        active(a);
        if (!name) throw BadArgument{"System.ArgumentNullException", u"entryName"};
        require(a.mode != create);
        const auto& value = strings.text(name);
        for (auto id : a.entries) {
            const auto& e = entry(id);
            if (!e.deleted && strings.text(e.name) == value) return id;
        }
        return 0;
    }
    uint32_t make(Archive& a, uint32_t owner, MemoryStreams& streams, StringPool& strings,
                  uint32_t name, uint32_t level) {
        if (!name) throw BadArgument{"System.ArgumentNullException", u"entryName"};
        if (strings.text(name).empty()) throw BadArgument{"System.ArgumentException", u"entryName"};
        active(a);
        require(a.mode != read);
        if (a.mode == create && !a.entries.empty()) {
            auto& last = entry(a.entries.back());
            if (last.stream && streams.get(last.stream).open) throw BadArgument{"System.IO.IOException", {}};
        }
        if (level > 3) throw BadArgument{"System.ArgumentOutOfRangeException", u"compressionLevel"};
        Entry e;
        e.name = name;
        e.archive = owner;
        e.comment = strings.create(u"");
        e.method = level == 2 ? 0 : 8;
        e.level = level == 1 ? 1 : level == 3 ? 9 : 6;
        return add(a, std::move(e));
    }

    Buffer unpack(const Entry& e) {
        if (e.flags & 1) throw StorageError{5, "encrypted ZIP entries are unsupported"};
        if (e.size > deflate::max_size) deflate::limit();
        charge(e.size);
        Buffer data;
        if (!e.method) data = e.packed;
        else if (e.method == 8) deflate::Inflater(e.packed, data, e.size).read(deflate::Format::Raw);
        else deflate::invalid();
        if (data.size() != e.size || deflate::crc32(data, 0, data.size()) != e.crc) deflate::invalid();
        return data;
    }
    uint32_t open(uint32_t id, Entry& e, Archive& a, MemoryStreams& streams, Bytes& bytes) {
        if (e.deleted) throw BadArgument{"System.InvalidOperationException", {}};
        active(a);
        if ((a.mode == create && (id != a.entries.back() || e.opened)) ||
            (a.mode == update && e.stream && streams.get(e.stream).open))
            throw BadArgument{"System.IO.IOException", {}};
        const Buffer data = e.stream ? contents(streams.get(e.stream), bytes) : unpack(e);
        const uint32_t size = static_cast<uint32_t>(data.size());
        const auto stream = streams.create(bytes, false, 1, {size, 0, 0, 0, 0});
        auto& dest = streams.get(stream);
        dest.length = size;
        for (uint32_t i = 0; i < size; ++i) bytes.write(dest.buffer, i, data[i]);
        dest.readable = a.mode != create;
        dest.writable = a.mode != read;
        dest.seekable = a.mode == update;
        if (a.mode != read) {
            e.stream = stream;
            e.opened = true;
            e.pending_crc = true;
        }
        return stream;
    }
    static void remove(Entry& e, Archive& a, MemoryStreams& streams) {
        if (e.deleted) return;
        active(a);
        require(a.mode == update);
        if (e.stream && streams.get(e.stream).open) throw BadArgument{"System.IO.IOException", {}};
        e.deleted = true;
    }

    static void put(Buffer& data, uint32_t value, unsigned count = 2) {
        if (count > deflate::max_size - data.size()) deflate::limit();
        while (count--) {
            data.push_back(static_cast<uint8_t>(value));
            value >>= 8;
        }
    }
    static void append(Buffer& data, const Buffer& value) {
        if (value.size() > deflate::max_size - data.size()) deflate::limit();
        data.insert(data.end(), value.begin(), value.end());
    }
    static void header(Buffer& data, const Entry& e, uint32_t flags, const Buffer& name) {
        put(data, 20);
        put(data, flags);
        put(data, e.method);
        put(data, e.date, 4);
        put(data, e.crc, 4);
        put(data, static_cast<uint32_t>(e.packed.size()), 4);
        put(data, e.size, 4);
        put(data, static_cast<uint32_t>(name.size()));
        put(data, 0);
    }
    static bool non_ascii(const Buffer& bytes) {
        return std::any_of(bytes.begin(), bytes.end(), [](uint8_t c) { return c >= 128; });
    }
    Buffer serialize(Archive& a, MemoryStreams& streams, Bytes& bytes, StringPool& strings) {
        Buffer result, directory;
        uint32_t count = 0;
        for (auto id : a.entries) {
            auto& e = entry(id);
            if (e.deleted) continue;
            if (e.stream) {
                auto& s = streams.get(e.stream);
                s.open = false;
                auto data = contents(s, bytes);
                e.size = static_cast<uint32_t>(data.size());
                e.crc = deflate::crc32(data, 0, data.size());
                e.pending_crc = false;
                if (e.method && e.size)
                    e.packed = deflate::encode(deflate::Format::Raw, data, 0, true, e.level, 0);
                else e.packed = std::move(data);
                charge(e.packed.size());
            }
            if (!e.size && e.packed.empty()) e.method = 0;
            const auto name = encode(strings, a.encoding, e.name);
            const auto comment = encode(strings, a.encoding, e.comment);
            const bool utf8 = a.encoding ? (a.encoding & 7) == (shared_utf8_encoding() & 7) :
                                           non_ascii(name) || non_ascii(comment);
            const uint32_t flags = (e.flags & 6) | (utf8 ? 2048u : 0u);
            const uint32_t offset = a.cursor + static_cast<uint32_t>(result.size());
            put(result, local, 4);
            header(result, e, flags, name);
            append(result, name);
            append(result, e.packed);
            put(directory, central, 4);
            put(directory, 20 | (e.platform << 8));
            header(directory, e, flags, name);
            put(directory, static_cast<uint32_t>(comment.size()));
            put(directory, 0, 4);
            put(directory, e.attributes, 4);
            put(directory, offset, 4);
            append(directory, name);
            append(directory, comment);
            ++count;
        }
        const auto comment = encode(strings, a.encoding, a.comment);
        const auto offset = a.cursor + static_cast<uint32_t>(result.size());
        append(result, directory);
        put(result, end, 4);
        put(result, 0, 4);
        put(result, count);
        put(result, count);
        put(result, static_cast<uint32_t>(directory.size()), 4);
        put(result, offset, 4);
        put(result, static_cast<uint32_t>(comment.size()));
        append(result, comment);
        return result;
    }
    static void finish(Archive& a, MemoryStreams::State& s) {
        a.closed = true;
        if (!a.leave_open && !s.discard) s.open = false;
    }

public:
    static bool is_archive(uint32_t handle) { return (handle & 0xf0000000u) == archive_tag; }
    static bool is_entry(uint32_t handle) { return (handle & 0xf0000000u) == entry_tag; }
    uint32_t full_name(uint32_t handle) { return entry(handle).name; }

    void close(uint32_t handle, MemoryStreams& streams, Bytes& bytes, StringPool& strings) {
        auto& a = archive(handle);
        if (a.closed) return;
        auto& s = streams.get(a.stream);
        try {
            if (a.mode != read) {
                auto data = serialize(a, streams, bytes, strings);
                if (!s.discard) {
                    MemoryStreams::check_open(s);
                    const uint32_t length = static_cast<uint32_t>(data.size());
                    streams.grow(s, bytes, a.cursor + length, a.cursor > s.length);
                    for (uint32_t i = 0; i < length; ++i) bytes.write(s.buffer, s.origin + a.cursor + i, data[i]);
                    s.position = a.cursor + length;
                    if (a.mode == update) s.length = s.position;
                }
            }
        } catch (const BadArgument& error) {
            finish(a, s);
            throw StorageError{6, error.type};
        } catch (const StorageError&) {
            finish(a, s);
            throw;
        }
        finish(a, s);
    }

    template<class Args>
    Number invoke(const Call& call, MemoryStreams& streams, Bytes& bytes, StringPool& strings,
                  uint32_t handle, const Args& args) {
        const auto op = static_cast<Op>(call.id);
        const auto result = [&](uint32_t n) { return Number{call.signature.result.kind, n}; };
        const auto arg = [&](size_t index) { return index < args.size() ? args[index].bits : 0u; };
        if (op == Op::New)
            return {Kind::IoRecord, construct(streams, bytes, strings, arg(0), arg(1), arg(2) != 0, arg(3))};
        if (call.owner == zip_archive) {
            auto& a = archive(handle);
            switch (op) {
            case Op::Mode: return result(a.mode);
            case Op::Comment: return result(a.comment);
            case Op::SetComment: a.comment = arg(0) ? arg(0) : strings.create(u""); return result(0);
            case Op::Get: return result(find(a, strings, arg(0)));
            case Op::Create: return result(make(a, handle, streams, strings, arg(0), arg(1)));
            case Op::Close: close(handle, streams, bytes, strings); return result(0);
            default: throw StorageError{3, "invalid archive operation"};
            }
        }
        auto& e = entry(handle);
        auto& a = archive(e.archive);
        switch (op) {
        case Op::Comment: return result(e.comment);
        case Op::SetComment: e.comment = arg(0) ? arg(0) : strings.create(u""); return result(0);
        case Op::Open: return result(open(handle, e, a, streams, bytes));
        case Op::Delete: remove(e, a, streams); return result(0);
        case Op::FullName: return result(e.name);
        case Op::Name: {
            const auto& name = strings.text(e.name);
            const auto split = name.find_last_of(e.platform == 3 ? u"/" : u"/\\:");
            return result(split == std::u16string::npos ? e.name : strings.create(name.substr(split + 1)));
        }
        case Op::Archive: return result(e.deleted ? 0 : e.archive);
        case Op::Encrypted: return result(e.flags & 1);
        case Op::Attributes: return result(e.attributes);
        case Op::SetAttributes: e.attributes = arg(0); return result(0);
        case Op::Crc:
            if (e.pending_crc && !streams.get(e.stream).open) {
                const auto data = contents(streams.get(e.stream), bytes);
                e.crc = deflate::crc32(data, 0, data.size());
                e.pending_crc = false;
            }
            return result(e.crc);
        case Op::Length: case Op::CompressedLength:
            if (e.opened) throw BadArgument{"System.InvalidOperationException", {}};
            return result(op == Op::Length ? e.size : static_cast<uint32_t>(e.packed.size()));
        default: throw StorageError{3, "invalid zip entry operation"};
        }
    }
};

}  // namespace novaclr::vm::typed::io_record

#endif
