// Binary I/O uses the existing invocation-local stream family. The declared
// owner and each raw CLI scalar tag are checked before normalizing stack types.
inline constexpr Type binary_reader{Kind::IoRecord, 13};

enum class BinaryIO : uint32_t {
    New, Base, Close, Flush, Seek, Var32, Var64, String, Peek, Next, ReadBytes, ReadChars,
    Bytes, Chars, ByteRange, CharRange, ByteSpan, CharSpan, Exact, Decimal, Half,
    Scalar = 32
};

struct BinaryScalar {
    std::string_view name;
    uint8_t tag;
    Kind kind;
    uint32_t size;
};

inline constexpr BinaryScalar binary_scalars[] = {
    {"ReadBoolean", 2, Kind::I32, 1}, {"ReadChar", 3, Kind::I32, 0},
    {"ReadSByte", 4, Kind::I32, 1}, {"ReadByte", 5, Kind::I32, 1},
    {"ReadInt16", 6, Kind::I32, 2}, {"ReadUInt16", 7, Kind::I32, 2},
    {"ReadInt32", 8, Kind::I32, 4}, {"ReadUInt32", 9, Kind::I32, 4},
    {"ReadInt64", 10, Kind::I64, 8}, {"ReadUInt64", 11, Kind::I64, 8},
    {"ReadSingle", 12, Kind::F32, 4}, {"ReadDouble", 13, Kind::F64, 8}
};

inline bool bind_binary_io(const BindingRequest& request, Type owner, Call& result) {
    using Op = BinaryIO;
    constexpr Type i{Kind::I32}, wide{Kind::I64}, encoding{Kind::Encoding};
    constexpr Type bytes{Kind::ByteArray}, chars{Kind::CharArray};
    auto shape = request.shape;
    const auto name = request.name;
    const bool output = owner == binary_writer;
    const auto bind = [&](Op op, Type ret, std::vector<Type> args = {}) {
        result = {{ret, args, true}, owner, request.token, Builtin::IoRecord, static_cast<uint32_t>(op)};
        return true;
    };
    if (name == ".ctor") {
        for (uint8_t count = 1; count <= 3; ++count) {
            if (!shape.take({0x20, count, 1, 0x12})) continue;
            if (!shape.runtime("Stream", "System.IO")) return false;
            if (count == 1) return shape.end() && bind(Op::New, {}, {stream_type});
            if (!shape.take({0x12}) || !shape.runtime("Encoding", "System.Text")) return false;
            if (count == 2) return shape.end() && bind(Op::New, {}, {stream_type, encoding});
            return shape.end({2}) && bind(Op::New, {}, {stream_type, encoding, i});
        }
        return false;
    }
    if (name == "get_BaseStream") {
        return shape.take({0x20, 0, 0x12}) && shape.runtime("Stream", "System.IO") &&
               shape.end() && bind(Op::Base, stream_type);
    }
    if (name == "Dispose" || name == "Close") return shape.end({0x20, 0, 1}) && bind(Op::Close, {});
    if (output) {
        if (name == "Flush") return shape.end({0x20, 0, 1}) && bind(Op::Flush, {});
        if (name == "Seek") {
            return shape.take({0x20, 2, 10, 8, 0x11}) && shape.runtime("SeekOrigin", "System.IO") &&
                   shape.end() && bind(Op::Seek, wide, {i, i});
        }
        if (name == "Write7BitEncodedInt") return shape.end({0x20, 1, 1, 8}) && bind(Op::Var32, {}, {i});
        if (name == "Write7BitEncodedInt64") return shape.end({0x20, 1, 1, 10}) && bind(Op::Var64, {}, {wide});
        if (name != "Write") return false;
        if (shape.end({0x20, 1, 1, 14})) return bind(Op::String, {}, {{Kind::String}});
        if (shape.end({0x20, 1, 1, 0x1d, 5})) return bind(Op::Bytes, {}, {bytes});
        if (shape.end({0x20, 1, 1, 0x1d, 3})) return bind(Op::Chars, {}, {chars});
    } else {
        if (name == "Read7BitEncodedInt") return shape.end({0x20, 0, 8}) && bind(Op::Var32, i);
        if (name == "Read7BitEncodedInt64") return shape.end({0x20, 0, 10}) && bind(Op::Var64, wide);
        if (name == "ReadString") return shape.end({0x20, 0, 14}) && bind(Op::String, {Kind::String});
        if (name == "PeekChar") return shape.end({0x20, 0, 8}) && bind(Op::Peek, i);
        if (name == "Read" && shape.end({0x20, 0, 8})) return bind(Op::Next, i);
        if (name == "ReadBytes") return shape.end({0x20, 1, 0x1d, 5, 8}) && bind(Op::ReadBytes, bytes, {i});
        if (name == "ReadChars") return shape.end({0x20, 1, 0x1d, 3, 8}) && bind(Op::ReadChars, chars, {i});
        if (name == "ReadExactly") {
            return shape.take({0x20, 1, 1, 0x15, 0x11}) && shape.runtime("Span`1") &&
                   shape.end({1, 5}) && bind(Op::Exact, {}, {{Kind::ByteSpan}});
        }
    }
    if (output || name == "Read") {
        const uint8_t tag = output ? 1 : 8;
        const Type ret = output ? Type{} : i;
        if (shape.end({0x20, 3, tag, 0x1d, 5, 8, 8})) return bind(Op::ByteRange, ret, {bytes, i, i});
        if (shape.end({0x20, 3, tag, 0x1d, 3, 8, 8})) return bind(Op::CharRange, ret, {chars, i, i});
        if (shape.take({0x20, 1, tag, 0x15, 0x11})) {
            if (!shape.runtime(output ? "ReadOnlySpan`1" : "Span`1")) return false;
            if (shape.end({1, 5})) return bind(Op::ByteSpan, ret, {{output ? Kind::ReadOnlyByteSpan : Kind::ByteSpan}});
            return shape.end({1, 3}) && bind(Op::CharSpan, ret, {{output ? Kind::ReadOnlyCharSpan : Kind::CharSpan}});
        }
    }
    if (!(output ? shape.take({0x20, 1, 1}) : shape.take({0x20, 0}))) return false;
    const auto scalar = [&](Op op, Kind kind) {
        return output ? bind(op, {}, {{kind}}) : bind(op, {kind});
    };
    if (shape.take({0x11})) {
        if ((output || name == "ReadHalf") && shape.runtime("Half") && shape.end())
            return scalar(Op::Half, Kind::HalfBits);
        return (output || name == "ReadDecimal") && shape.runtime("Decimal") &&
               shape.end() && scalar(Op::Decimal, Kind::Decimal);
    }
    for (uint32_t j = 0; j < std::size(binary_scalars); ++j) {
        const auto& item = binary_scalars[j];
        if ((output || name == item.name) && shape.end({item.tag}))
            return scalar(static_cast<Op>(static_cast<uint32_t>(Op::Scalar) + j), item.kind);
    }
    return false;
}
