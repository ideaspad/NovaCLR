// SqlBytes and SqlChars are reference wrappers. A null SQL value is a
// property of the wrapper; it does not imply a null CLR reference.
inline Type buffer_type(const Module& module, uint32_t row) {
    if (reference(module, row, {Byte, "SqlBytes"})) return {Kind::SqlByteBuffer};
    if (reference(module, row, {Byte, "SqlChars"})) return {Kind::SqlCharBuffer};
    return {};
}

enum class BufferOp : uint32_t {
    Construct, Null, IsNull, Length, MaxLength, Storage, Buffer, Value,
    Get, Set, Read, Write, SetLength, SetNull, FromScalar, ToScalar
};

inline bool bind_buffer(const BindingRequest& request, Type owner, Call& result) {
    const bool chars = owner.kind == Kind::SqlCharBuffer;
    const Type scalar = chars ? text_type : binary_type;
    const Type array{chars ? Kind::CharArray : Kind::ByteArray};
    const Type element{Kind::I32, chars ? 3u : 5u};
    const Type i64 = native_type(Long), i32 = native_type(Int), empty{Kind::Void, 1};
    const Type state{Kind::I32, 0x103};
    const auto accept = [&](BufferOp op, bool instance, Type out, std::initializer_list<Type> parameters) {
        auto shape = request.shape;
        const auto take = [&](Type type) {
            if (type == array) return shape.take({0x1d, static_cast<uint8_t>(element.token)});
            if (type == owner || type == state) {
                uint32_t token = 0;
                if (!shape.take({static_cast<uint8_t>(type == owner ? 0x12 : 0x11)}) || !shape.type_ref(token))
                    return false;
                const auto row = token & 0xffffffu;
                return type == owner ? buffer_type(shape.module(), row) == owner :
                       reference(shape.module(), row, {Int, "StorageState"});
            }
            return value_signature(shape, type);
        };
        if (!shape.take({static_cast<uint8_t>(instance ? 0x20 : 0),
                         static_cast<uint8_t>(parameters.size())}) || !take(out)) return false;
        if (out.kind != Kind::SqlScalar) out.token = 0;
        Signature sig{out, {}, instance};
        for (auto p : parameters) {
            if (!take(p)) return false;
            if (p.kind != Kind::SqlScalar) p.token = 0;
            sig.parameters.push_back(p);
        }
        if (!shape.end()) return false;
        result = {std::move(sig), instance ? owner : Type{}, request.token,
                  Builtin::SqlBuffer, static_cast<uint32_t>(op)};
        return true;
    };
    const auto name = request.name;
    if (name == ".ctor")
        return accept(BufferOp::Construct, true, empty, {}) ||
               accept(BufferOp::Construct, true, empty, {array}) ||
               accept(BufferOp::Construct, true, empty, {scalar});
    if (name == "get_Null") return accept(BufferOp::Null, false, owner, {});
    if (name == "get_IsNull") return accept(BufferOp::IsNull, true, native_type(Boolean), {});
    if (name == "get_Length") return accept(BufferOp::Length, true, i64, {});
    if (name == "get_MaxLength") return accept(BufferOp::MaxLength, true, i64, {});
    if (name == "get_Storage") return accept(BufferOp::Storage, true, state, {});
    if (name == "get_Buffer") return accept(BufferOp::Buffer, true, array, {});
    if (name == "get_Value") return accept(BufferOp::Value, true, array, {});
    if (name == "get_Item") return accept(BufferOp::Get, true, element, {i64});
    if (name == "set_Item") return accept(BufferOp::Set, true, empty, {i64, element});
    if (name == "Read") return accept(BufferOp::Read, true, i64, {i64, array, i32, i32});
    if (name == "Write") return accept(BufferOp::Write, true, empty, {i64, array, i32, i32});
    if (name == "SetLength") return accept(BufferOp::SetLength, true, empty, {i64});
    if (name == "SetNull") return accept(BufferOp::SetNull, true, empty, {});
    if (name == (chars ? "ToSqlString" : "ToSqlBinary")) return accept(BufferOp::ToScalar, true, scalar, {});
    return name == "op_Explicit" && (accept(BufferOp::FromScalar, false, owner, {scalar}) ||
                                   accept(BufferOp::ToScalar, false, scalar, {owner}));
}
