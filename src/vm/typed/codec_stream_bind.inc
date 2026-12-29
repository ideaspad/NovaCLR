// Encoding.GetEncoder/GetDecoder, stream state, and public fallback cursors.
// Bind exact runtime identities and CLI tags, including Boolean vs Int32 byrefs.
bool bind_codec_stream(const BindingRequest& request, Call& result) {
    using S = CodecStreamOp;
    const auto name = request.name;
    const auto owns = [&](std::string_view type) { return request.runtime_owner(type, "System.Text"); };
    constexpr Type integer{Kind::I32};
    const auto bind = [&](S op, Type owner, Type ret, std::vector<Type> args = {}) {
        result = {{ret, std::move(args), true}, owner, request.token, Builtin::TextCodec, static_cast<uint32_t>(op)};
        return true;
    };
    for (bool encode : {true, false}) {
        const auto codec_name = encode ? "Encoder" : "Decoder";
        const auto policy_name = encode ? "EncoderFallback" : "DecoderFallback";
        const auto replacement_name = encode ? "EncoderReplacementFallback" : "DecoderReplacementFallback";
        const auto buffer_name = encode ? "EncoderFallbackBuffer" : "DecoderFallbackBuffer";
        const Type codec{encode ? Kind::TextEncoder : Kind::TextDecoder};
        const Type policy{encode ? Kind::EncoderFallback : Kind::DecoderFallback};
        const Type buffer{encode ? Kind::EncoderBuffer : Kind::DecoderBuffer};
        auto shape = request.shape;
        if (name == (encode ? "GetEncoder" : "GetDecoder") &&
            (owns("Encoding") || encoding_member_base(request.module, request.token))) {
            return shape.take({0x20, 0, 0x12}) && shape.runtime(codec_name, "System.Text") && shape.end() &&
                   bind(encode ? S::NewEncoder : S::NewDecoder, {Kind::Encoding}, codec);
        }
        if (name == "CreateFallbackBuffer" && owns(policy_name)) {
            return shape.take({0x20, 0, 0x12}) && shape.runtime(buffer_name, "System.Text") && shape.end() &&
                   bind(S::CreateBuffer, policy, buffer);
        }
        if (name == ".ctor") {
            if (owns(encode ? "EncoderReplacementFallbackBuffer" : "DecoderReplacementFallbackBuffer")) {
                return shape.take({0x20, 1, Void, 0x12}) && shape.runtime(replacement_name, "System.Text") &&
                       shape.end() && bind(S::ConstructBuffer, buffer, {}, {policy});
            }
            if (owns(encode ? "EncoderExceptionFallbackBuffer" : "DecoderExceptionFallbackBuffer"))
                return shape.end({0x20, 0, Void}) && bind(S::ConstructBuffer, buffer, {});
        }
        if (owns(buffer_name)) {
            if (name == "Reset") return shape.end({0x20, 0, Void}) && bind(S::Reset, buffer, {});
            if (name == "get_Remaining") return shape.end({0x20, 0, Int}) && bind(S::Remaining, buffer, integer);
            if (name == "GetNextChar") return shape.end({0x20, 0, Character}) && bind(S::Next, buffer, integer);
            if (name == "MovePrevious") return shape.end({0x20, 0, Boolean}) && bind(S::Previous, buffer, integer);
            if (name != "Fallback") return false;
            if (!encode) return shape.end({0x20, 2, Boolean, 0x1d, Byte, Int}) &&
                                bind(S::Fallback, buffer, integer, {{Kind::ByteArray}, integer});
            if (shape.end({0x20, 2, Boolean, Character, Int}))
                return bind(S::Fallback, buffer, integer, {integer, integer});
            return shape.end({0x20, 3, Boolean, Character, Character, Int}) &&
                   bind(S::Fallback, buffer, integer, {integer, integer, integer});
        }
        if (!owns(codec_name)) continue;
        if (name == "Reset") return shape.end({0x20, 0, Void}) && bind(S::Reset, codec, {});
        if (name == "get_Fallback") return shape.take({0x20, 0, 0x12}) &&
            shape.runtime(policy_name, "System.Text") && shape.end() && bind(S::Policy, codec, policy);
        if (name == "set_Fallback") return shape.take({0x20, 1, Void, 0x12}) &&
            shape.runtime(policy_name, "System.Text") && shape.end() && bind(S::SetPolicy, codec, {}, {policy});
        if (name == "get_FallbackBuffer") return shape.take({0x20, 0, 0x12}) &&
            shape.runtime(buffer_name, "System.Text") && shape.end() && bind(S::Buffer, codec, buffer);

        const auto input = encode ? CharArray : ByteArray;
        const auto output = encode ? ByteArray : CharArray;
        const auto source = encode ? CharSource : ByteSource;
        const auto dest = encode ? ByteTarget : CharTarget;
        const auto method = [&](S op, std::initializer_list<Tag> args) {
            auto cursor = shape;
            const bool convert = op == S::Convert;
            const auto n = static_cast<uint8_t>(args.size() + (convert ? 3 : 0));
            if (!cursor.take({0x20, n, convert ? Void : Int})) return false;
            std::vector<Type> params;
            for (auto tag : args) {
                if (!match(cursor, tag)) return false;
                params.push_back(type_of(tag));
            }
            if (convert) {
                if (!cursor.take({0x10, Int, 0x10, Int, 0x10, Boolean})) return false;
                params.insert(params.end(), {{Kind::ByRef}, {Kind::ByRef}, {Kind::ByRef, 2}});
            }
            return cursor.end() && bind(op, codec, convert ? Type{} : integer, std::move(params));
        };
        if (name == (encode ? "GetByteCount" : "GetCharCount")) {
            return method(S::Count, {source, Boolean}) || method(S::Count, {input, Int, Int, Boolean}) ||
                   (!encode && method(S::Count, {input, Int, Int}));
        }
        if (name == (encode ? "GetBytes" : "GetChars")) {
            return method(S::Transcode, {source, dest, Boolean}) ||
                   method(S::Transcode, {input, Int, Int, output, Int, Boolean}) ||
                   (!encode && method(S::Transcode, {input, Int, Int, output, Int}));
        }
        return name == "Convert" && (method(S::Convert, {source, dest, Boolean}) ||
            method(S::Convert, {input, Int, Int, output, Int, Int, Boolean}));
    }
    return false;
}
