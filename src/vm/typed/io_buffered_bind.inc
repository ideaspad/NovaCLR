inline constexpr Type buffered_stream{Kind::IoRecord, 22};
enum BufferedOp : uint32_t { UnderlyingStream = 5300, BufferSize };

inline bool bind_buffered(const BindingRequest& request, Call& result) {
    auto s = request.shape;
    const auto n = request.name;
    constexpr Type integer{Kind::I32};
    const auto bind = [&](uint32_t id, Type out, std::vector<Type> args = {}) {
        result = {{out, args, true}, buffered_stream, request.token, Builtin::IoRecord, id};
        return true;
    };
    if (n == ".ctor") {
        const bool size = s.take({32, 2, 1, 18});
        if ((!size && !s.take({32, 1, 1, 18})) || !s.runtime("Stream", "System.IO")) return false;
        return size ? s.end({8}) && bind(0, {}, {stream_type, integer}) : s.end() && bind(0, {}, {stream_type});
    }
    if (n == "get_BufferSize") return s.end({32, 0, 8}) && bind(BufferSize, integer);
    if (n == "get_UnderlyingStream")
        return s.take({32, 0, 18}) && s.runtime("Stream", "System.IO") && s.end() && bind(UnderlyingStream, stream_type);
    if (n == "Synchronized" || n == "get_CanTimeout" || n == "get_ReadTimeout" || n == "set_ReadTimeout" ||
        n == "get_WriteTimeout" || n == "set_WriteTimeout" || n == "Close" || n == "Dispose" ||
        n == "ReadAtLeast" || n == "ReadExactly") return false;
    if (n == "CopyTo" && !s.take({32, 2})) return false;
    return bind_stream(request, buffered_stream, result);
}
