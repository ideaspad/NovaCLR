// Common Stream operations and the MemoryStream-specific overloads.
// Only public framework TypeRefs can be named by ldtoken. The other
// identities come from an actual stream object owned by this invocation.
enum class StreamClass : uint32_t {
    Stream = 0xf6000001u, Memory, Unmanaged, Resource, Null, Synchronized
};

inline Type stream_handle(const Module& module, uint32_t token) {
    if ((token >> 24) != 1) return {};
    const auto row = token & 0xffffffu;
    const auto handle = [](StreamClass id) { return Type{Kind::TypeHandle, static_cast<uint32_t>(id)}; };
    if (runtime_type(module, row, "Stream", "System.IO")) return handle(StreamClass::Stream);
    if (runtime_type(module, row, "MemoryStream", "System.IO")) return handle(StreamClass::Memory);
    if (runtime_type(module, row, "UnmanagedMemoryStream", "System.IO")) return handle(StreamClass::Unmanaged);
    return {};
}

inline bool stream_handle(Type type) {
    return type.kind == Kind::TypeHandle && type.token >= static_cast<uint32_t>(StreamClass::Stream) &&
           type.token <= static_cast<uint32_t>(StreamClass::Unmanaged);
}

inline bool stream_base(const Module& module, uint32_t token) {
    return (token >> 24) == 1 && runtime_type(module, token & 0xffffffu, "Stream", "System.IO");
}

enum class StreamOp : uint32_t {
    Create, Capacity, Resize, Length, Position, Move, SetLength, CanRead, CanWrite,
    CanTimeout, Timeout, Close, Flush, ReadByte, WriteByte, Read, Write, Exact,
    Seek, Buffer, Snapshot, WriteTo, CopyTo, BufferedCopy, ReadSpan = 1201, WriteSpan, ExactSpan, AtLeast, CanSeek, TryBuffer,
    BaseCtor, DisposeCore
};

inline bool stream_override_slot(const Module& module, uint32_t method, uint32_t& slot) {
    const auto row = method & 0xffffffu;
    if (method >> 24 != 6 || !row || row > module.image.methods.size()) return false;
    const auto owner_it = module.owners.find(method);
    if (owner_it == module.owners.end()) return false;
    const auto cls_it = module.classes.find(owner_it->second);
    if (cls_it == module.classes.end()) return false;
    const auto& info = cls_it->second;
    if (!info.sealed || info.abstract || info.generic || !stream_base(module, info.base)) return false;
    const auto& candidate = module.image.methods.at(row - 1);
    if ((candidate.flags & 0x550u) != 0x40u || candidate.calling_convention != 0x20u) return false;
    Shape raw(module, module.tables.blob(module.tables.get(6, row, 4)));
    const auto name = candidate.name;
    const auto access = candidate.flags & 7u;
    if (name == "Dispose") {
        if (access != 4u || !raw.end({0x20, 1, 1, 2})) return false;
        slot = 18u;
        return true;
    }
    if (access != 6u) return false;
    if (name == "get_CanRead" && raw.end({0x20, 0, 2})) { slot = 0u; return true; }
    if (name == "get_CanWrite" && raw.end({0x20, 0, 2})) { slot = 1u; return true; }
    if (name == "get_CanSeek" && raw.end({0x20, 0, 2})) { slot = 2u; return true; }
    if (name == "get_Length" && raw.end({0x20, 0, 10})) { slot = 3u; return true; }
    if (name == "get_Position" && raw.end({0x20, 0, 10})) { slot = 4u; return true; }
    if (name == "set_Position" && raw.end({0x20, 1, 1, 10})) { slot = 5u; return true; }
    if (name == "Flush" && raw.end({0x20, 0, 1})) { slot = 6u; return true; }
    if (name == "Read") {
        Shape alt = raw;
        if (raw.end({0x20, 3, 8, 0x1d, 5, 8, 8})) { slot = 7u; return true; }
        if (alt.take({0x20, 1, 8, 0x15, 0x11}) && alt.runtime("Span`1") && alt.end({1, 5})) { slot = 8u; return true; }
        return false;
    }
    if (name == "ReadByte" && raw.end({0x20, 0, 8})) { slot = 9u; return true; }
    if (name == "Write") {
        Shape alt = raw;
        if (raw.end({0x20, 3, 1, 0x1d, 5, 8, 8})) { slot = 10u; return true; }
        if (alt.take({0x20, 1, 1, 0x15, 0x11}) && alt.runtime("ReadOnlySpan`1") && alt.end({1, 5})) {
            slot = 11u; return true;
        }
        return false;
    }
    if (name == "WriteByte" && raw.end({0x20, 1, 1, 5})) { slot = 12u; return true; }
    if (name == "Seek" && raw.take({0x20, 2, 10, 10, 0x11}) && raw.runtime("SeekOrigin", "System.IO") && raw.end()) {
        slot = 13u; return true;
    }
    if (name == "SetLength" && raw.end({0x20, 1, 1, 10})) { slot = 14u; return true; }
    if (name == "CopyTo" && raw.take({0x20, 2, 1, 0x12}) && raw.runtime("Stream", "System.IO") && raw.end({8})) {
        slot = 15u; return true;
    }
    if (name == "Close" && raw.end({0x20, 0, 1})) { slot = 16u; return true; }
    return false;
}

inline std::vector<uint32_t> stream_override_targets(const Module& module, uint32_t type) {
    std::vector<uint32_t> targets;
    const auto cls_it = module.classes.find(type);
    if (cls_it == module.classes.end() || !stream_base(module, cls_it->second.base)) return targets;
    const auto row = type & 0xffffffu;
    const auto end = row == module.tables.count(2) ? module.tables.count(6) + 1 : module.tables.get(2, row + 1, 5);
    uint32_t seen = 0;
    for (auto i = module.tables.get(2, row, 5); i < end; ++i) {
        const auto& candidate = module.image.methods.at(i - 1);
        if (!(candidate.flags & 0x40u)) continue;
        uint32_t slot = 0;
        if (!stream_override_slot(module, candidate.token, slot))
            throw metadata::ParseError{5, 0, "unsupported stream override"};
        if (seen & (1u << slot)) throw metadata::ParseError{3, 0, "ambiguous stream override"};
        seen |= (1u << slot);
        targets.push_back(candidate.token);
    }
    constexpr uint32_t abstract_mask = (1u << 0) | (1u << 1) | (1u << 2) | (1u << 3) | (1u << 4) |
                                       (1u << 5) | (1u << 6) | (1u << 7) | (1u << 10) | (1u << 13) | (1u << 14);
    if ((seen & abstract_mask) != abstract_mask) throw metadata::ParseError{5, 0, "incomplete stream overrides"};
    return targets;
}

inline bool bind_stream(const BindingRequest& request, Type owner, Call& result) {
    using Op = StreamOp;
    constexpr Type i{Kind::I32}, wide{Kind::I64}, array{Kind::ByteArray};
    auto s = request.shape;
    const auto n = request.name;
    const auto bind = [&](Op op, Type out, std::vector<Type> args = {}) {
        result = {{out, args, true}, owner, request.token, Builtin::IoRecord, static_cast<uint32_t>(op)};
        return true;
    };
    if (owner == memory_stream) {
        if (n == ".ctor") {
            if (s.end({32, 0, 1})) return bind(Op::Create, {});
            if (s.end({32, 1, 1, 8})) return bind(Op::Create, {}, {i});
            if (s.end({32, 1, 1, 29, 5})) return bind(Op::Create, {}, {array});
            if (s.end({32, 2, 1, 29, 5, 2})) return bind(Op::Create, {}, {array, i});
            if (s.end({32, 3, 1, 29, 5, 8, 8})) return bind(Op::Create, {}, {array, i, i});
            if (s.end({32, 4, 1, 29, 5, 8, 8, 2})) return bind(Op::Create, {}, {array, i, i, i});
            return s.end({32, 5, 1, 29, 5, 8, 8, 2, 2}) && bind(Op::Create, {}, {array, i, i, i, i});
        }
        if (n == "get_Capacity") return s.end({32, 0, 8}) && bind(Op::Capacity, i);
        if (n == "set_Capacity") return s.end({32, 1, 1, 8}) && bind(Op::Resize, {}, {i});
        if (n == "ToArray" || n == "GetBuffer")
            return s.end({32, 0, 29, 5}) && bind(n == "ToArray" ? Op::Snapshot : Op::Buffer, array);
        if (n == "TryGetBuffer")
            return s.take({32, 1, 2, 0x10, 0x15, 0x11}) && s.runtime("ArraySegment`1") &&
                   s.end({1, 5}) && bind(Op::TryBuffer, i, {{Kind::ByteSegmentAddress}});
        if (n == "WriteTo")
            return s.take({32, 1, 1, 18}) && s.runtime("Stream", "System.IO") && s.end() &&
                   bind(Op::WriteTo, {}, {stream_type});
    } else {
        if (owner == stream_type && n == ".ctor") return s.end({32, 0, 1}) && bind(Op::BaseCtor, {});
        if (owner == stream_type && n == "Dispose" && s.end({32, 1, 1, 2})) return bind(Op::DisposeCore, {}, {i});
        if (n == "Close" || n == "Dispose") return s.end({32, 0, 1}) && bind(Op::Close, {});
        if (n == "get_CanTimeout") return s.end({32, 0, 2}) && bind(Op::CanTimeout, i);
        if (n == "get_ReadTimeout" || n == "get_WriteTimeout") return s.end({32, 0, 8}) && bind(Op::Timeout, i);
        if (n == "set_ReadTimeout" || n == "set_WriteTimeout")
            return s.end({32, 1, 1, 8}) && bind(Op::Timeout, {}, {i});
        if (n == "ReadExactly" && s.end({32, 3, 1, 29, 5, 8, 8}))
            return bind(Op::Exact, {}, {array, i, i});
        if (n == "CopyTo" && s.take({32, 1, 1, 18})) return s.runtime("Stream", "System.IO") &&
                                  s.end() && bind(Op::CopyTo, {}, {stream_type});
    }
    if (n == "CopyTo")
        return s.take({32, 2, 1, 18}) && s.runtime("Stream", "System.IO") &&
               s.end({8}) && bind(Op::BufferedCopy, {}, {stream_type, i});
    constexpr Type span{Kind::ByteSpan}, read_only{Kind::ReadOnlyByteSpan};
    if (n == "Write" && s.take({32, 1, 1, 21, 17}))
        return s.runtime("ReadOnlySpan`1") && s.end({1, 5}) && bind(Op::WriteSpan, {}, {read_only});
    if (n == "Read" && s.take({32, 1, 8, 21, 17}))
        return s.runtime("Span`1") && s.end({1, 5}) && bind(Op::ReadSpan, i, {span});
    if (owner == stream_type && n == "ReadExactly" && s.take({32, 1, 1, 21, 17}))
        return s.runtime("Span`1") && s.end({1, 5}) && bind(Op::ExactSpan, {}, {span});
    if (owner == stream_type && n == "ReadAtLeast" && s.take({32, 3, 8, 21, 17}))
        return s.runtime("Span`1") && s.end({1, 5, 8, 2}) && bind(Op::AtLeast, i, {span, i, i});
    if (n == "get_CanSeek") return s.end({32, 0, 2}) && bind(Op::CanSeek, i);
    if (n == "get_CanRead") return s.end({32, 0, 2}) && bind(Op::CanRead, i);
    if (n == "get_CanWrite") return s.end({32, 0, 2}) && bind(Op::CanWrite, i);
    if (n == "get_Length") return s.end({32, 0, 10}) && bind(Op::Length, wide);
    if (n == "get_Position") return s.end({32, 0, 10}) && bind(Op::Position, wide);
    if (n == "set_Position") return s.end({32, 1, 1, 10}) && bind(Op::Move, {}, {wide});
    if (n == "SetLength") return s.end({32, 1, 1, 10}) && bind(Op::SetLength, {}, {wide});
    if (n == "Seek") return s.take({32, 2, 10, 10, 17}) && s.runtime("SeekOrigin", "System.IO") &&
                            s.end() && bind(Op::Seek, wide, {wide, i});
    if (n == "Flush") return s.end({32, 0, 1}) && bind(Op::Flush, {});
    if (n == "ReadByte") return s.end({32, 0, 8}) && bind(Op::ReadByte, i);
    if (n == "WriteByte") return s.end({32, 1, 1, 5}) && bind(Op::WriteByte, {}, {i});
    if (n == "Read") return s.end({32, 3, 8, 29, 5, 8, 8}) && bind(Op::Read, i, {array, i, i});
    return n == "Write" && s.end({32, 3, 1, 29, 5, 8, 8}) && bind(Op::Write, {}, {array, i, i});
}

// The constructor lends one reserved identity through its base calls. A slot
// remains unreadable until the verified stfld publishes its inner reference.
struct StreamWrapperSlots {
    static uint32_t allocate(std::vector<uint32_t>& slots, uint32_t tag) {
        if (slots.size() >= 4096) throw StorageError{7, "stream wrapper limit"};
        slots.push_back(0);
        return tag | static_cast<uint32_t>(slots.size());
    }

    static void store(std::vector<uint32_t>& slots, uint32_t tag, uint32_t self, uint32_t inner) {
        const auto slot = self & ~tag;
        if ((self & tag) != tag || !slot || slot > slots.size() || slots[slot - 1] || !inner)
            throw StorageError{3, "invalid stream wrapper store"};
        slots[slot - 1] = inner;
    }
};

// Buffer IDs are invocation-local. Positions, including Seek results in .NET 10,
// are relative to the window. Add the origin only when touching the array.
namespace tar { class Archives; }
class MemoryStreams {
    friend class tar::Archives;
    friend class BinaryStreams;
    friend class CompressionStreams;
    friend class ZipArchives;
    friend class TextStreams;
    friend class BufferedStreams;
    // IDisposable receives an IoRecord without a type token. Keep this pool's
    // handles disjoint from the small, one-based IDs used by Readers.
    static constexpr uint32_t stream_tag = 0x80000000u;
    struct State {
        uint32_t buffer = 0, origin = 0, position = 0, length = 0, capacity = 0;
        bool writable = true, open = true, expandable = true, visible = true;
        bool discard = false;
        // ZIP entry streams reuse the bounded byte-array pool but differ from
        // MemoryStream in their public read, write and seek capabilities.
        bool readable = true, seekable = true;
        // Resource, TAR and ZIP streams share storage, never their virtual slots.
        bool memory_instance = false;
        // A non-copying TAR entry reads a bounded window of a seekable archive.
        uint32_t parent = 0, start = 0;
        uint32_t source_assembly = 0;
    };
    // The VM serializes execution within an invocation. Each synchronized
    // wrapper has a distinct identity but forwards to the same stream state.
    static constexpr uint32_t wrapper_tag = 0x40000000u;
    std::vector<uint32_t> wrappers_;
    std::vector<State> items_;
    uint32_t empty_ = 0;
    uint32_t null_ = 0;

    static void range(bool bad, std::u16string_view name) {
        if (bad) throw BadArgument{"System.ArgumentOutOfRangeException", name};
    }
    static void require(bool supported) {
        if (!supported) throw BadArgument{"System.NotSupportedException", {}};
    }
    static void check_open(const State& s) {
        if (!s.open) throw BadArgument{"System.ObjectDisposedException", {}};
    }
    static void copy(Bytes& bytes, uint32_t src, uint32_t from, uint32_t dest, uint32_t to, uint32_t n) {
        if (src == dest && from < to && from + n > to) {
            while (n) {
                --n;
                bytes.write(dest, to + n, bytes.read(src, from + n));
            }
        } else {
            for (uint32_t j = 0; j < n; ++j) bytes.write(dest, to + j, bytes.read(src, from + j));
        }
    }
    uint32_t allocate(Bytes& bytes, uint32_t n) {
        if (!n && empty_) return empty_;
        const auto id = bytes.create(static_cast<int32_t>(n));
        if (!n) empty_ = id;
        return id;
    }
    void resize(State& s, Bytes& bytes, uint32_t n) {
        if (s.capacity == n) return;
        require(s.expandable);
        const auto id = allocate(bytes, n);
        copy(bytes, s.buffer, 0, id, 0, s.length);
        s.buffer = id;
        s.capacity = n;
    }
    void grow(State& s, Bytes& bytes, uint32_t end, bool clear = true) {
        if (end <= s.length) return;
        if (end > INT32_MAX - s.origin) throw BadArgument{"System.IO.IOException", {}};
        if (end > s.capacity) {
            resize(s, bytes, std::max({256u, s.capacity * 2, end}));
        } else if (clear) {
            for (uint32_t j = s.length; j < end; ++j) bytes.write(s.buffer, s.origin + j, 0);
        }
        s.length = end;
    }
    void write(State& s, Bytes& bytes, uint32_t src, uint32_t start, uint32_t count) {
        if (s.discard) return;
        check_open(s);
        require(s.writable);
        const auto end = s.position + count;
        // Writing a wrapped array back into itself must not erase its source.
        grow(s, bytes, end, s.position > s.length);
        copy(bytes, src, start, s.buffer, s.origin + s.position, count);
        s.position = end;
    }
    uint32_t stream_slot(uint32_t id) const noexcept {
        if (!is_stream(id)) return 0;
        if (id & wrapper_tag) {
            const uint32_t slot = id & ~(stream_tag | wrapper_tag);
            if (!slot || slot > wrappers_.size()) return 0;
            id = wrappers_[slot - 1];
        }
        id &= ~stream_tag;
        return id <= items_.size() ? id : 0;
    }
    State& get(uint32_t id) {
        if (!id) throw BadArgument{"System.NullReferenceException", {}};
        const auto slot = stream_slot(id);
        if (!slot) throw StorageError{3, "invalid memory stream handle"};
        return items_[slot - 1];
    }

    void position_window(State& s, uint32_t n) {
        if (!s.parent || !n) return;
        auto& parent = get(s.parent);
        check_open(parent);
        if (s.start > parent.length || s.length > parent.length - s.start)
            throw BadArgument{"System.IO.EndOfStreamException", {}};
        s.buffer = parent.buffer;
        s.origin = parent.origin + s.start;
        parent.position = s.start + s.position + n;
    }
public:
    static bool is_wrapper(uint32_t id) { return (id & wrapper_tag) != 0; }
    static bool is_stream(uint32_t id) { return (id & stream_tag) != 0; }

    uint32_t synchronized_inner(uint32_t id) const noexcept {
        if (!is_wrapper(id) || !stream_slot(id)) return 0;
        const auto index = id & ~(stream_tag | wrapper_tag);
        return wrappers_[index - 1];
    }

    bool is_null_instance(uint32_t id) const noexcept {
        return null_ && id == null_;
    }

    bool is_memory_instance(uint32_t id) const noexcept {
        if (is_wrapper(id)) return false;
        const auto slot = stream_slot(id);
        return slot && items_[slot - 1].memory_instance;
    }

    // Exposability is a construction-time permission. Closing a stream or
    // replacing its backing array does not change that permission.
    bool exposable(uint32_t id) {
        if (!is_memory_instance(id)) throw StorageError{3, "invalid linked buffer owner"};
        return get(id).visible;
    }

    struct Fields {
        bool open, writable, expandable;
        uint32_t origin, position, length, capacity, buffer;
    };
    Fields memory_fields(uint32_t id) {
        const auto& s = get(id);
        // The pool stores window-relative positions and the original permission.
        // CoreLib stores absolute indices and clears _writable on disposal.
        return {s.open, s.open && s.writable, s.open && s.expandable, s.origin, s.origin + s.position,
                s.origin + s.length, s.origin + s.capacity, s.buffer};
    }

    // CoreLib stores an absolute Int32. Reads cannot cross the end, but a
    // position explicitly assigned by the caller may exceed the length.
    void store_position(uint32_t id, uint32_t absolute, bool reading) {
        auto& s = get(id);
        if (!s.memory_instance || is_wrapper(id) || !s.open || absolute < s.origin ||
            absolute > 0x7fffffffu || (reading && absolute - s.origin > s.length))
            throw StorageError{3, "invalid linked stream position"};
        s.position = absolute - s.origin;
    }

    StreamClass stream_class(uint32_t id) const {
        const auto slot = stream_slot(id);
        if (!slot) throw StorageError{5, "unprojected stream instance"};
        if (is_wrapper(id)) return StreamClass::Synchronized;
        if (id == null_) return StreamClass::Null;
        const auto& item = items_[slot - 1];
        if (item.source_assembly) return StreamClass::Resource;
        if (item.memory_instance) return StreamClass::Memory;
        // Archive windows and other internal byte stores are not MemoryStream.
        throw StorageError{5, "unprojected stream storage"};
    }

    // Writes and allocation decisions belong to CoreLib. Check the bounds
    // and identity of each referenced field at the VM storage boundary.
    void store_length(uint32_t id, uint32_t absolute, bool allow_shrink) {
        auto& s = get(id);
        if (!is_memory_instance(id) || !s.open || !s.writable ||
            absolute < s.origin || absolute > s.origin + s.capacity ||
            (!allow_shrink && absolute - s.origin < s.length))
            throw StorageError{3, "invalid linked stream length"};
        s.length = absolute - s.origin;
    }

    void store_buffer(uint32_t id, Bytes& bytes, uint32_t buffer, uint32_t requested) {
        auto& s = get(id);
        if (!is_memory_instance(id) || !s.open || !s.expandable || s.origin || !buffer ||
            bytes.size(buffer) != requested || requested < s.length)
            throw StorageError{3, "invalid linked stream allocation"};
        s.buffer = buffer;
    }

    void store_capacity(uint32_t id, Bytes& bytes, uint32_t requested) {
        auto& s = get(id);
        if (!is_memory_instance(id) || !s.open || !s.expandable || s.origin ||
            bytes.size(s.buffer) != requested || requested < s.length)
            throw StorageError{3, "invalid linked stream capacity"};
        s.capacity = requested;
    }

    void store_open(uint32_t id, bool open) {
        auto& s = get(id);
        if (!is_memory_instance(id)) throw StorageError{3, "invalid linked stream state"};
        s.open = open;
    }

    void store_writable(uint32_t id, bool writable) {
        auto& s = get(id);
        if (!is_memory_instance(id)) throw StorageError{3, "invalid linked stream state"};
        s.writable = writable;
    }

    void store_expandable(uint32_t id, bool expandable) {
        auto& s = get(id);
        if (!is_memory_instance(id)) throw StorageError{3, "invalid linked stream state"};
        s.expandable = expandable;
    }

    void attach_assembly(uint32_t id, uint32_t assembly) { get(id).source_assembly = assembly; }
    uint32_t source_assembly(uint32_t id) const noexcept {
        const auto slot = stream_slot(id);
        return slot ? items_[slot - 1].source_assembly : 0;
    }

    // A loader consumes the unread window. The returned bytes never alias
    // the managed buffer, even when the stream wraps an array segment.
    std::vector<uint8_t> read_remaining(const Bytes& bytes, uint32_t id, size_t limit) {
        if (!is_stream(id)) throw StorageError{5, "unsupported assembly input stream"};
        auto& s = get(id);
        check_open(s);
        require(s.readable && s.seekable);
        if (s.position >= s.length) return {};
        const auto n = s.length - s.position;
        if (n > limit) throw StorageError{7, "embedded assembly limit"};
        position_window(s, n);
        std::vector<uint8_t> data(n);
        for (uint32_t i = 0; i < n; ++i) data[i] = bytes.read(s.buffer, s.origin + s.position + i);
        s.position += n;
        return data;
    }

    uint32_t create(Bytes& bytes, bool wrapped, size_t count, const std::array<uint32_t, 5>& args,
                    bool memory_instance = false, uint32_t shared_empty = 0) {
        State s;
        s.memory_instance = memory_instance;
        if (items_.size() >= 4096) throw StorageError{7, "memory stream limit"};
        if (wrapped) {
            if (!args[0]) throw BadArgument{"System.ArgumentNullException", u"buffer"};
            const auto size = bytes.size(args[0]);
            s.buffer = args[0];
            s.origin = count >= 3 ? args[1] : 0;
            s.capacity = s.length = count >= 3 ? args[2] : size;
            range(s.origin > INT32_MAX, u"index");
            range(s.length > INT32_MAX, u"count");
            if (s.origin + s.length > size) throw BadArgument{"System.ArgumentException", {}};
            s.visible = count == 5 && args[4];
            s.writable = count == 2 ? args[1] != 0 : count < 4 || args[3];
            s.expandable = false;
        } else {
            range(args[0] > INT32_MAX, u"capacity");
            s.capacity = args[0];
            if (!s.capacity && shared_empty) empty_ = shared_empty;
            s.buffer = allocate(bytes, s.capacity);
        }
        items_.push_back(s);
        return stream_tag | static_cast<uint32_t>(items_.size());
    }

    uint32_t null_stream() {
        if (!null_) {
            if (items_.size() >= 4096) throw StorageError{7, "memory stream limit"};
            items_.emplace_back();
            items_.back().discard = true;
            null_ = stream_tag | static_cast<uint32_t>(items_.size());
        }
        return null_;
    }

    bool is_synchronized(uint32_t id) {
        get(id);
        return (id & wrapper_tag) != 0;
    }
    uint32_t allocate_wrapper() { return StreamWrapperSlots::allocate(wrappers_, stream_tag | wrapper_tag); }
    void store_wrapper(uint32_t self, uint32_t inner) {
        if (is_synchronized(inner)) throw StorageError{3, "nested memory stream wrapper"};
        StreamWrapperSlots::store(wrappers_, stream_tag | wrapper_tag, self, inner);
    }

    uint32_t span_io(Bytes& bytes, uint32_t id, StreamOp op, uint32_t buffer, uint32_t start,
                     uint32_t count, uint32_t minimum, bool throw_on_end) {
        using Op = StreamOp;
        auto& s = get(id);
        const auto size = buffer ? bytes.size(buffer) : 0u;
        if (start > size || count > size - start) throw StorageError{3, "invalid stream span"};
        if (op == Op::AtLeast) range(minimum > count, u"minimumBytes");
        if (op == Op::ExactSpan) minimum = count;
        // ReadAtLeast and ReadExactly do not call Read when the minimum is zero.
        if ((op == Op::AtLeast || op == Op::ExactSpan) && !minimum) return 0;
        check_open(s);
        if (op == Op::WriteSpan) {
            write(s, bytes, buffer, start, count);
            return 0;
        }
        require(s.readable);
        const auto n = std::min(count, s.length > s.position ? s.length - s.position : 0u);
        position_window(s, n);
        copy(bytes, s.buffer, s.origin + s.position, buffer, start, n);
        s.position += n;
        if (n < minimum && (throw_on_end || op == Op::ExactSpan))
            throw BadArgument{"System.IO.EndOfStreamException", {}};
        return n;
    }

    uint32_t invoke(Bytes& bytes, uint32_t id, StreamOp op, uint64_t value, uint32_t offset, uint32_t count) {
        using Op = StreamOp;
        auto& s = get(id);
        const auto arg = static_cast<uint32_t>(value);
        if (op == Op::CanRead) return s.open && s.readable;
        if (op == Op::CanSeek) return s.open && s.seekable;
        if (op == Op::CanWrite) return s.open && s.writable;
        if (op == Op::CanTimeout || op == Op::Flush) return 0;
        if (op == Op::Timeout) throw BadArgument{"System.InvalidOperationException", {}};
        // Stream.Null intentionally ignores array arguments, positions,
        // close and copy operations. ReadExactly still validates its range.
        if (s.discard && op != Op::Exact) return op == Op::ReadByte ? UINT32_MAX : 0;
        if (op == Op::Close) {
            s.open = false;
            return 0;
        }
        if (op == Op::Buffer) {
            if (!s.visible) throw BadArgument{"System.UnauthorizedAccessException", {}};
            return s.buffer;
        }
        if (op == Op::Snapshot) {
            const auto result = allocate(bytes, s.length);
            copy(bytes, s.buffer, s.origin, result, 0, s.length);
            return result;
        }
        if (op == Op::Read || op == Op::Write || op == Op::Exact) {
            if (!arg) throw BadArgument{"System.ArgumentNullException", u"buffer"};
            range(offset > INT32_MAX, u"offset");
            range(count > INT32_MAX, u"count");
            if (offset + count > bytes.size(arg)) throw BadArgument{"System.ArgumentException", {}};
        }
        if (op == Op::BufferedCopy || op == Op::CopyTo) {
            if (!arg) throw BadArgument{"System.ArgumentNullException", u"destination"};
            range(op == Op::BufferedCopy && (!offset || offset > INT32_MAX), u"bufferSize");
            auto& dest = get(arg);
            check_open(dest);
            require(dest.writable);
            op = Op::CopyTo;
        }
        if (op == Op::Move || op == Op::SetLength) range(value > INT32_MAX, u"value");
        check_open(s);
        if (op == Op::Read || op == Op::Exact || op == Op::ReadByte || op == Op::CopyTo)
            require(s.readable);
        if (op == Op::Move || op == Op::Seek || op == Op::SetLength || op == Op::Length ||
            (op == Op::Position && s.readable)) require(s.seekable);
        const auto available = s.length > s.position ? s.length - s.position : 0u;
        switch (op) {
        case Op::Length: return s.length;
        case Op::Capacity: return s.capacity;
        case Op::Position: return s.position;
        case Op::Move:
            range(arg > INT32_MAX - s.origin, u"value");
            s.position = arg;
            break;
        case Op::Seek: {
            range(value > INT32_MAX && value <= INT64_MAX, u"offset");
            if (offset > 2) throw BadArgument{"System.ArgumentException", {}};
            const auto base = offset == 0 ? 0u : offset == 1 ? s.position : s.length;
            const auto next = value + base;
            if (next > INT32_MAX - s.origin) throw BadArgument{"System.IO.IOException", {}};
            s.position = static_cast<uint32_t>(next);
            return s.position;
        }
        case Op::Resize:
            range(arg > INT32_MAX || arg < s.length, u"value");
            resize(s, bytes, arg);
            break;
        case Op::SetLength:
            require(s.writable);
            range(arg > INT32_MAX - s.origin, u"value");
            grow(s, bytes, arg);
            s.length = arg;
            s.position = std::min(arg, s.position);
            break;
        case Op::ReadByte:
            position_window(s, available ? 1 : 0);
            return available ? bytes.read(s.buffer, s.origin + s.position++) : UINT32_MAX;
        case Op::WriteByte:
            require(s.writable);
            grow(s, bytes, s.position + 1);
            bytes.write(s.buffer, s.origin + s.position++, static_cast<uint8_t>(arg));
            break;
        case Op::Read:
        case Op::Exact: {
            const auto n = std::min(available, count);
            position_window(s, n);
            copy(bytes, s.buffer, s.origin + s.position, arg, offset, n);
            s.position += n;
            if (op == Op::Exact && n != count) throw BadArgument{"System.IO.EndOfStreamException", {}};
            return n;
        }
        case Op::Write:
            write(s, bytes, arg, offset, count);
            break;
        case Op::WriteTo:
        case Op::CopyTo: {
            if (!arg) throw BadArgument{"System.ArgumentNullException", op == Op::WriteTo ? u"stream" : u"destination"};
            auto& target = get(arg);
            const auto start = s.origin + (op == Op::CopyTo ? s.position : 0);
            const auto n = op == Op::CopyTo ? available : s.length;
            position_window(s, n);
            if (op == Op::CopyTo) {
                s.position += n;
                if (!n) break;
            }
            write(target, bytes, s.buffer, start, n);
            break;
        }
        default: throw StorageError{3, "invalid memory stream operation"};
        }
        return 0;
    }
};
