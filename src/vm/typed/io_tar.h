#ifndef NOVACLR_VM_TYPED_IO_TAR_H
#define NOVACLR_VM_TYPED_IO_TAR_H

#include "vm/typed/date_value.h"
#include "vm/typed/io_record.h"
#include "vm/typed/rune.h"

#include <chrono>

namespace novaclr::vm::typed::io_record::tar {

// Names are opaque strings. Neither inspecting an entry nor writing a TAR
// record resolves paths, links, devices or owners against the host machine.
class Archives {
    static constexpr uint32_t entry_tag = 0x0e000000u, archive_tag = 0x0f000000u;
    static constexpr uint32_t v7 = 1, ustar = 2, pax = 3, gnu = 4;
    static constexpr uint64_t epoch = 621355968000000000ULL, second = 10000000ULL;
    static constexpr uint32_t block = 512, limit = 4u * 1024u * 1024u;
    struct Entry {
        uint32_t format = 0, type = 0, name = 0, link = 0, user = 0, group = 0;
        uint32_t mode = 0644, uid = 0, gid = 0, major = 0, minor = 0, checksum = 0, stream = 0;
        uint64_t offset = UINT64_MAX, modified = 0, access = 0, change = 0;
    };
    struct Archive {
        uint32_t stream = 0, format = 0;
        bool leave = false, closed = false, wrote = false, eof = false;
        uint32_t cursor = 0;
    };
    std::vector<Entry> entries_;
    std::vector<Archive> archives_;
    uint32_t budget_ = 16u * 1024u * 1024u;

    static void require(bool ok) {
        if (!ok) throw BadArgument{"System.InvalidOperationException", {}};
    }
    static void range(bool ok) {
        if (!ok) throw BadArgument{"System.ArgumentOutOfRangeException", u"value"};
    }
    static void nonnull(uint32_t id, std::u16string_view param) {
        if (!id) throw BadArgument{"System.ArgumentNullException", param};
    }
    static void required(StringPool& strings, uint32_t id, std::u16string_view param) {
        nonnull(id, param);
        if (strings.text(id).empty()) throw BadArgument{"System.ArgumentException", param};
    }
    void reserve(size_t count) {
        if (count > budget_) throw StorageError{7, "TAR data budget exhausted"};
        budget_ -= static_cast<uint32_t>(count);
    }
    static bool regular(uint32_t t) { return t == 0 || t == '0'; }
    static bool linked(uint32_t t) { return t == '1' || t == '2'; }
    static bool device(uint32_t t) { return t == '3' || t == '4'; }
    static bool supported(uint32_t format, uint32_t t) {
        if (format == v7) return t == 0 || linked(t) || t == '5';
        return t >= '0' && t <= '6';
    }
    Entry& get(uint32_t id) {
        if (!id) throw BadArgument{"System.NullReferenceException", {}};
        const auto index = id - entry_tag - 1;
        if (index >= entries_.size()) throw StorageError{3, "invalid TAR entry handle"};
        return entries_[index];
    }
    Archive& archive(uint32_t id) {
        if (!id) throw BadArgument{"System.NullReferenceException", {}};
        const auto index = id - archive_tag - 1;
        if (index >= archives_.size()) throw StorageError{3, "invalid TAR archive handle"};
        return archives_[index];
    }
    uint32_t save(const Entry& e) {
        if (entries_.size() >= 4096) throw StorageError{7, "TAR entry budget exhausted"};
        entries_.push_back(e);
        return entry_tag + static_cast<uint32_t>(entries_.size());
    }
    static uint64_t now(OffsetValues& offsets) {
        const auto duration = std::chrono::system_clock::now().time_since_epoch();
        const auto ticks = std::chrono::duration_cast<std::chrono::nanoseconds>(duration).count() / 100;
        return offsets.add(epoch + static_cast<uint64_t>(ticks), 0).bits;
    }
    uint32_t create(uint32_t format, bool copy, uint32_t value, uint32_t name_id,
                    StringPool& strings, OffsetValues& offsets) {
        if (copy) {
            nonnull(value, u"other");
            Entry e = get(value);
            if (regular(e.type)) e.type = format == v7 ? 0 : '0';
            if (!supported(format, e.type)) throw BadArgument{"System.ArgumentException", u"other"};
            if (format == v7) e.user = e.group = strings.create(u"");
            if (format == gnu && e.format != gnu) e.access = e.change = now(offsets);
            e.format = format;
            return save(e);
        }
        if (!supported(format, value)) throw BadArgument{"System.ArgumentException", u"entryType"};
        required(strings, name_id, u"entryName");
        Entry e;
        e.format = format;
        e.type = value;
        e.mode = value == '5' ? 0755 : 0644;
        e.name = name_id;
        e.link = e.user = e.group = strings.create(u"");
        e.modified = e.access = e.change = now(offsets);
        return save(e);
    }
    static void memory(uint32_t stream) {
        if (!MemoryStreams::is_stream(stream)) throw StorageError{5, "TAR requires a memory stream"};
    }
    uint32_t open(MemoryStreams& streams, uint32_t stream, uint32_t format, bool leave, bool write) {
        nonnull(stream, u"archiveStream");
        memory(stream);
        auto& s = streams.get(stream);
        if (!s.open || !(write ? s.writable : s.readable))
            throw BadArgument{"System.ArgumentException", u"archiveStream"};
        if (!format || format > gnu) throw BadArgument{"System.ArgumentOutOfRangeException", u"format"};
        if (archives_.size() >= 512) throw StorageError{7, "TAR archive budget exhausted"};
        archives_.push_back({stream, format, leave, false, false, false, s.position});
        return archive_tag + static_cast<uint32_t>(archives_.size());
    }

#include "vm/typed/io_tar_wire.inc"

public:
    static bool is_entry(uint32_t id) { return (id & 0xff000000u) == entry_tag; }
    static bool is_archive(uint32_t id) { return (id & 0xff000000u) == archive_tag; }
    uint32_t name(uint32_t id) { return get(id).name; }
    void close(uint32_t id, MemoryStreams& streams, Bytes& bytes) {
        auto& a = archive(id);
        if (a.closed) return;
        if (a.wrote) append(a, streams, bytes, Buffer(2 * block));
        if (!a.leave) streams.invoke(bytes, a.stream, StreamOp::Close, 0, 0, 0);
        a.closed = true;
    }

    template<class Args>
    Number invoke(const Call& call, MemoryStreams& streams, Bytes& bytes, StringPool& strings,
                  OffsetValues& offsets, uint32_t handle, const Args& args) {
        const auto op = static_cast<Op>(call.id);
        const auto result = [&](uint64_t n) { return Number{call.signature.result.kind, n}; };
        const auto arg = [&](size_t i) { return i < args.size() ? args[i].bits : 0u; };
        const auto value = arg(0);
        if (op == Op::New) {
            if (entry(call.owner))
                return {Kind::IoRecord, create(call.owner.token - posix.token, args.size() == 1,
                                               value, arg(1), strings, offsets)};
            const bool leave = args.size() > 1 && args.back().bits;
            return {Kind::IoRecord, open(streams, value, args.size() == 3 ? arg(1) : pax,
                                         leave, call.owner == writer_type)};
        }
        if (!entry(call.owner)) {
            auto& a = archive(handle);
            if (op == Op::Format) return result(a.format);
            if (op == Op::Close) {
                close(handle, streams, bytes);
                return result(0);
            }
            if (a.closed) throw BadArgument{"System.ObjectDisposedException", {}};
            if (op == Op::Next) return result(next(a, streams, bytes, strings, offsets, value != 0));
            if (op != Op::Write) throw StorageError{3, "invalid TAR archive operation"};
            nonnull(value, u"entry");
            write(a, get(value), streams, bytes, strings, offsets);
            return result(0);
        }
        auto& e = get(handle);
        switch (op) {
        case Op::Format: return result(e.format);
        case Op::EntryType: return result(e.type);
        case Op::Checksum: return result(e.checksum);
        case Op::DataOffset: return result(e.offset);
        case Op::Length: return result(e.stream ? streams.invoke(bytes, e.stream, StreamOp::Length, 0, 0, 0) : 0);
        case Op::Data: return result(e.stream);
        case Op::SetData:
            require(regular(e.type));
            if (value) {
                memory(value);
                if (!streams.invoke(bytes, value, StreamOp::CanRead, 0, 0, 0))
                    throw BadArgument{"System.ArgumentException", u"value"};
            }
            e.stream = value;
            break;
        case Op::Name: return result(e.name);
        case Op::SetName: required(strings, value, u"value"); e.name = value; break;
        case Op::Link: return result(e.link);
        case Op::SetLink: require(linked(e.type)); required(strings, value, u"value"); e.link = value; break;
        case Op::User: return result(e.user);
        case Op::SetUser: nonnull(value, u"value"); e.user = value; break;
        case Op::Group: return result(e.group);
        case Op::SetGroup: nonnull(value, u"value"); e.group = value; break;
        case Op::Uid: return result(e.uid);
        case Op::SetUid: e.uid = value; break;
        case Op::Gid: return result(e.gid);
        case Op::SetGid: e.gid = value; break;
        case Op::Mode: return result(e.mode);
        case Op::SetMode: range(value <= 07777); e.mode = value; break;
        case Op::Major: return result(e.major);
        case Op::SetMajor: require(device(e.type)); range(value <= 07777777); e.major = value; break;
        case Op::Minor: return result(e.minor);
        case Op::SetMinor: require(device(e.type)); range(value <= 07777777); e.minor = value; break;
        case Op::Modified: return result(e.modified);
        case Op::SetModified:
            if (e.format == v7 || e.format == ustar) range(offsets.get(value).utc_ticks() >= epoch);
            e.modified = value;
            break;
        case Op::Access: return result(e.access);
        case Op::SetAccess: e.access = value; break;
        case Op::Change: return result(e.change);
        case Op::SetChange: e.change = value; break;
        default: throw StorageError{3, "invalid TAR entry operation"};
        }
        return result(0);
    }
};
} // namespace novaclr::vm::typed::io_record::tar
#endif
