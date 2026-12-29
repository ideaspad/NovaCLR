// The low operation is an existing synchronous in-memory adapter. The high
// bits specify only how its checked arguments and completion are projected.
namespace completion {
inline constexpr uint32_t tag = 0x1a0000u, format = 0x1b0000u;
inline constexpr Type task{Kind::TaskValue}, task_int{Kind::TaskValue, 1};
inline constexpr Type value_task{Kind::ValueTaskInt, 1}, value_int{Kind::ValueTaskInt};
inline constexpr Type cancel{Kind::CancelToken}, integer{Kind::I32}, chars{Kind::CharArray};
inline constexpr Type string_type{Kind::String}, object{Kind::Object};

inline bool bind_format(const BindingRequest& request, Call& result, uint8_t convention = 32) {
    const bool line = request.name == "WriteLine";
    if (!line && request.name != "Write") return false;
    auto shape = request.shape;
    const auto emit = [&](std::initializer_list<Type> params) {
        result = {{{}, params, true}, writer, request.token, Builtin::IoRecord,
                  format | WriteString | (line ? LineFlag : 0u)};
        return true;
    };
    if (shape.end({convention, 1, 1, 28})) return emit({object});
    if (shape.end({convention, 2, 1, 14, 28})) return emit({string_type, object});
    if (shape.end({convention, 3, 1, 14, 28, 28})) return emit({string_type, object, object});
    if (shape.end({convention, 4, 1, 14, 28, 28, 28})) return emit({string_type, object, object, object});
    if (shape.end({convention, 2, 1, 14, 29, 28})) return emit({string_type, {Kind::ObjectArray}});
    return shape.take({convention, 2, 1, 14, 21, 17}) && shape.runtime("ReadOnlySpan`1") &&
           shape.end({1, 28}) && emit({string_type, {Kind::ReadOnlyObjectSpan}});
}

inline bool result_type(Shape& shape, Type output) {
    const bool boxed = output.kind == Kind::TaskValue;
    const bool count = output == task_int || output == value_int;
    if (count && !shape.take({21})) return false;
    if (!shape.take({static_cast<uint8_t>(boxed ? 18 : 17)})) return false;
    const auto name = boxed ? count ? "Task`1" : "Task" : count ? "ValueTask`1" : "ValueTask";
    return shape.runtime(name, "System.Threading.Tasks") && (!count || shape.take({1, 8}));
}

inline bool bind(const BindingRequest& request, Type owner, Call& result) {
    if (owner == writer && bind_format(request, result)) return true;
    const auto name = request.name;
    if (name.size() < 6 || name.substr(name.size() - 5) != "Async") return false;
    const bool output = owner == writer || owner == string_writer || owner == stream_writer;
    const bool input = owner == reader || owner == string_reader || owner == stream_reader;
    const bool stream = owner == stream_type || owner == memory_stream || owner == buffered_stream ||
                        compression_type(owner);
    if (!output && !input && !stream && owner != binary_writer && owner != zip_archive) return false;
    auto shape = request.shape;
    if (!shape.take({32})) return false;
    const auto count = shape.take({0}) ? 0 : shape.take({1}) ? 1 : shape.take({2}) ? 2 :
                       shape.take({3}) ? 3 : shape.take({4}) ? 4 : -1;
    if (count < 0) return false;
    const auto emit = [&](uint32_t op, Type type, std::initializer_list<Type> params = {}) {
        if (params.size() != static_cast<size_t>(count) || !shape.end()) return false;
        result = {{type, params, true}, owner, request.token, Builtin::IoRecord, tag | op};
        return true;
    };
    const auto token = [&]() {
        return shape.take({17}) && shape.runtime("CancellationToken", "System.Threading");
    };
    const auto memory = [&](bool read_only, uint8_t element) {
        return shape.take({21, 17}) && shape.runtime(read_only ? "ReadOnlyMemory`1" : "Memory`1") &&
               shape.take({1, element});
    };
    if (name == "DisposeAsync" && !count && !input && result_type(shape, value_task)) {
        if (owner == zip_archive) return emit(static_cast<uint32_t>(ZipOp::Close), value_task);
        if (owner == binary_writer) return emit(static_cast<uint32_t>(BinaryIO::Close), value_task);
        if (output) return emit(WriterClose, value_task);
        return emit(static_cast<uint32_t>(StreamOp::Close), value_task);
    }
    if (name == "FlushAsync" && (output || stream) && count <= 1 && result_type(shape, task)) {
        const auto op = output ? uint32_t{WriterFlush} : static_cast<uint32_t>(StreamOp::Flush);
        return !count ? emit(op, task) : token() && emit(op, task, {cancel});
    }
    if (output && (name == "WriteAsync" || name == "WriteLineAsync") && result_type(shape, task)) {
        const bool line = name == "WriteLineAsync";
        const auto flag = line ? uint32_t{LineFlag} : 0u;
        if (!count) return line && emit(flag | WriteBase, task);
        if (count == 1) {
            if (shape.take({3})) return emit(flag | (WriteBase + 3), task, {integer});
            if (shape.take({14})) return emit(flag | WriteString, task, {string_type});
            return shape.take({29, 3}) && emit(flag | WriteArray, task, {chars});
        }
        if (count == 2) {
            if (shape.take({18})) return shape.runtime("StringBuilder", "System.Text") && token() &&
                                        emit(flag | WriteBuilder, task, {{Kind::Builder}, cancel});
            return memory(true, 3) && token() && emit(flag | WriteSpan, task, {{Kind::ReadOnlyCharMemory}, cancel});
        }
        return shape.take({29, 3, 8, 8}) && emit(flag | WriteRange, task, {chars, integer, integer});
    }
    if (input && (name == "ReadAsync" || name == "ReadBlockAsync")) {
        if (count == 3) return result_type(shape, task_int) && shape.take({29, 3, 8, 8}) &&
                               emit(Buffer, task_int, {chars, integer, integer});
        return count == 2 && result_type(shape, value_int) && memory(false, 3) && token() &&
               emit(SpanRead, value_int, {{Kind::CharMemory}, cancel});
    }
    if (!stream) return false;
    using Stream = StreamOp;
    const auto send = [&](Stream op, Type type, std::initializer_list<Type> params) {
        return emit(static_cast<uint32_t>(op), type, params);
    };
    if (name == "CopyToAsync") {
        if (!result_type(shape, task) || !shape.take({18}) || !shape.runtime("Stream", "System.IO")) return false;
        if (count == 1) return send(Stream::CopyTo, task, {stream_type});
        if (!shape.take({8})) return token() && send(Stream::CopyTo, task, {stream_type, cancel});
        if (count == 2) return send(Stream::BufferedCopy, task, {stream_type, integer});
        return token() && send(Stream::BufferedCopy, task, {stream_type, integer, cancel});
    }
    if (name == "ReadAtLeastAsync")
        return count == 4 && result_type(shape, value_int) && memory(false, 5) && shape.take({8, 2}) &&
               token() && send(Stream::AtLeast, value_int, {{Kind::ByteMemory}, integer, integer, cancel});
    const bool write = name == "WriteAsync";
    const bool exact = name == "ReadExactlyAsync";
    if (!write && !exact && name != "ReadAsync") return false;
    if (count == 2) {
        const auto type = write || exact ? value_task : value_int;
        return result_type(shape, type) && memory(write, 5) && token() &&
               send(write ? Stream::WriteSpan : exact ? Stream::ExactSpan : Stream::ReadSpan, type,
                    {{write ? Kind::ReadOnlyByteMemory : Kind::ByteMemory}, cancel});
    }
    const auto type = write ? task : exact ? value_task : task_int;
    const auto op = write ? Stream::Write : exact ? Stream::Exact : Stream::Read;
    if (!result_type(shape, type) || !shape.take({29, 5, 8, 8})) return false;
    if (count == 3 && !exact) return send(op, type, {{Kind::ByteArray}, integer, integer});
    return count == 4 && token() && send(op, type, {{Kind::ByteArray}, integer, integer, cancel});
}
}  // namespace completion
