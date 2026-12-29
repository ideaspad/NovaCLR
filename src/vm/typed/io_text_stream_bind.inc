enum TextStreamOp : uint32_t {
    TextBase = 5200, CurrentEncoding, EndOfStream, Discard, AutoFlush, SetAutoFlush
};

inline bool bind_text_stream(const BindingRequest& request, Type owner, Call& result) {
    const auto n = request.name;
    auto s = request.shape;
    constexpr Type i{Kind::I32}, encoding{Kind::Encoding};
    const bool writing = owner == stream_writer;
    const auto bind = [&](uint32_t op, Type out, std::vector<Type> args = {}) {
        result = {{out, args, true}, owner, request.token, Builtin::IoRecord, op};
        return true;
    };
    if (n == ".ctor") {
        const uint8_t maximum = writing ? 4 : 5;
        uint8_t count = 1;
        while (count <= maximum && !s.take({32, count, 1, 18})) ++count;
        if (count > maximum || !s.runtime("Stream", "System.IO")) return false;
        if (count == 1) return s.end() && bind(0, {}, {stream_type});
        if (!writing && count == 2 && s.end({2})) return bind(0, {}, {stream_type, i});
        if (!s.take({18}) || !s.runtime("Encoding", "System.Text")) return false;
        std::vector<Type> args{stream_type, encoding};
        if (!writing && count > 2) {
            if (!s.take({2})) return false;
            args.push_back(i);
        }
        if (count >= maximum - 1) {
            if (!s.take({8})) return false;
            args.push_back(i);
        }
        if (count == maximum) {
            if (!s.take({2})) return false;
            args.push_back(i);
        }
        return s.end() && bind(0, {}, args);
    }
    if (n == "get_BaseStream")
        return s.take({32, 0, 18}) && s.runtime("Stream", "System.IO") && s.end() && bind(TextBase, stream_type);
    if (writing) {
        if (n == "get_AutoFlush") return s.end({32, 0, 2}) && bind(AutoFlush, i);
        if (n == "set_AutoFlush") return s.end({32, 1, 1, 2}) && bind(SetAutoFlush, {}, {i});
        if (n == "Flush") return s.end({32, 0, 1}) && bind(WriterFlush, {});
        if (n == "Write" && s.end({32, 1, 1, 29, 3})) return bind(WriteArray, {}, {{Kind::CharArray}});
        return bind_writer(request, owner, result);
    }
    if (n == "get_CurrentEncoding")
        return s.take({32, 0, 18}) && s.runtime("Encoding", "System.Text") && s.end() &&
               bind(CurrentEncoding, encoding);
    if (n == "get_EndOfStream") return s.end({32, 0, 2}) && bind(EndOfStream, i);
    if (n == "DiscardBufferedData") return s.end({32, 0, 1}) && bind(Discard, {});
    return bind_reader(request, owner, result);
}
