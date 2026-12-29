inline constexpr Type raw_stream{Kind::IoRecord, 15};
inline constexpr Type gzip_stream{Kind::IoRecord, 16};
inline constexpr Type zlib_stream{Kind::IoRecord, 17};

inline bool compression_type(Type owner) {
    return owner == raw_stream || owner == gzip_stream || owner == zlib_stream;
}

// CompressionMode and CompressionLevel have the same evaluation stack type.
// Retain the exact constructor identity in the call rather than overloading an
// enum parameter with a non-CLI tag.
enum class CompressionOp : uint32_t { Mode = 5000, Level, Options, Base };

inline bool record_constructor(const Call& call) {
    if (call.builtin != Builtin::IoRecord) return false;
    if (!call.id) return true;
    const auto op = static_cast<CompressionOp>(call.id);
    return compression_type(call.owner) && op >= CompressionOp::Mode && op <= CompressionOp::Options;
}

inline bool bind_compression(const BindingRequest& request, Type owner, Call& result) {
    using Op = CompressionOp;
    auto s = request.shape;
    if (request.name == "get_BaseStream") {
        if (!s.take({0x20, 0, 0x12}) || !s.runtime("Stream", "System.IO") || !s.end()) return false;
        result = {{stream_type, {}, true}, owner, request.token, Builtin::IoRecord, static_cast<uint32_t>(Op::Base)};
        return true;
    }
    if (request.name != ".ctor") {
        // Inherited Stream members have Stream as the MemberRef parent.
        if (request.name == "Synchronized" || request.name == "get_CanTimeout" ||
            request.name == "get_ReadTimeout" || request.name == "set_ReadTimeout" ||
            request.name == "get_WriteTimeout" || request.name == "set_WriteTimeout" ||
            request.name == "Close" || request.name == "Dispose" ||
            request.name == "ReadAtLeast" || request.name == "ReadExactly") return false;
        if (request.name == "CopyTo" && !s.take({0x20, 2})) return false;
        return bind_stream(request, owner, result);
    }
    const bool leave = s.take({0x20, 3, 1, 0x12});
    if ((!leave && !s.take({0x20, 2, 1, 0x12})) || !s.runtime("Stream", "System.IO")) return false;
    const bool options = s.take({0x12});
    uint32_t token = 0;
    if ((!options && !s.take({0x11})) || !s.type_ref(token)) return false;
    const auto parameter = [&](std::string_view name) {
        return assembly_type_ref(request.module, token & 0xffffffu, name, "System.IO.Compression", compression);
    };
    Op op;
    if (options) {
        if (!leave || !parameter("ZLibCompressionOptions")) return false;
        op = Op::Options;
    } else if (parameter("CompressionMode")) op = Op::Mode;
    else if (parameter("CompressionLevel")) op = Op::Level;
    else return false;
    if (!(leave ? s.end({2}) : s.end())) return false;
    Signature sig{{}, {stream_type, options ? Type{Kind::IoRecord, ZLib} : Type{Kind::I32}}, true};
    if (leave) sig.parameters.push_back({Kind::I32});
    result = {sig, owner, request.token, Builtin::IoRecord, static_cast<uint32_t>(op)};
    return true;
}
