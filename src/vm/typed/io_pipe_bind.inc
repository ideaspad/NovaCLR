namespace pipe_io {
inline constexpr auto assembly =
    "System.IO.Pipelines, Version=10.0.0.0, Culture=neutral, PublicKeyToken=cc7b13ffcd2ddd51, Flags=0";
inline constexpr auto memory_assembly =
    "System.Memory, Version=10.0.0.0, Culture=neutral, PublicKeyToken=cc7b13ffcd2ddd51, Flags=0";
enum Owner : uint32_t {
    Options = 490, ReadOptions, WriteOptions, Scheduler, Pair, Input, Output, Pool
};
enum class Op : uint32_t {
    New, Default, Inline, ThreadPool, PoolRef, Segment, Pause, Resume, ReaderScheduler, WriterScheduler,
    Sync, Buffer, ReadSize, Open, Zero, WriteSize, FromStream, Reader, Writer, Complete, Reset, CanCount,
    Count, Advance, Allocate
};
inline constexpr Type record(uint32_t owner) { return {Kind::IoRecord, owner}; }
inline constexpr bool valid(Type type) {
    return type.kind == Kind::IoRecord && type.token >= Options && type.token <= Pool;
}
inline uint32_t owner_type(const Module& module, uint32_t row) {
    constexpr const char* names[] = {"PipeOptions", "StreamPipeReaderOptions", "StreamPipeWriterOptions",
                                     "PipeScheduler", "Pipe", "PipeReader", "PipeWriter"};
    for (uint32_t i = 0; i < std::size(names); ++i)
        if (assembly_type_ref(module, row, names[i], "System.IO.Pipelines", assembly)) return Options + i;
    return 0;
}
inline bool bind_pipe(const BindingRequest& request, Type owner, Call& result) {
    constexpr Type integer{Kind::I32}, wide{Kind::I64}, allocator = record(Pool), scheduler = record(Scheduler);
    const auto name = request.name;
    auto shape = request.shape;
    const auto emit = [&](Op op, Type output, std::initializer_list<Type> params = {}, bool instance = true) {
        result = {{output, params, instance}, owner, request.token, Builtin::IoRecord, static_cast<uint32_t>(op)};
        return true;
    };
    const auto ref = [&](uint32_t kind) {
        uint32_t token = 0;
        return shape.take({18}) && shape.type_ref(token) && owner_type(request.module, token & 0xffffffu) == kind;
    };
    const auto pool = [&]() {
        uint32_t token = 0;
        return shape.take({21, 18}) && shape.type_ref(token) &&
               assembly_type_ref(request.module, token & 0xffffffu, "MemoryPool`1", "System.Buffers", memory_assembly) &&
               shape.take({1, 5});
    };
    switch (owner.token) {
    case Options:
        if (name == ".ctor")
            return shape.take({32, 7, 1}) && pool() && ref(Scheduler) && ref(Scheduler) &&
                   shape.end({10, 10, 8, 2}) &&
                   emit(Op::New, {}, {allocator, scheduler, scheduler, wide, wide, integer, integer});
        if (name == "get_Default")
            return shape.take({0, 0}) && ref(Options) && shape.end() && emit(Op::Default, owner, {}, false);
        if (name == "get_MinimumSegmentSize") return shape.end({32, 0, 8}) && emit(Op::Segment, integer);
        if (name == "get_PauseWriterThreshold") return shape.end({32, 0, 10}) && emit(Op::Pause, wide);
        if (name == "get_ResumeWriterThreshold") return shape.end({32, 0, 10}) && emit(Op::Resume, wide);
        if (name == "get_UseSynchronizationContext") return shape.end({32, 0, 2}) && emit(Op::Sync, integer);
        if (name == "get_ReaderScheduler" || name == "get_WriterScheduler")
            return shape.take({32, 0}) && ref(Scheduler) && shape.end() &&
                   emit(name == "get_ReaderScheduler" ? Op::ReaderScheduler : Op::WriterScheduler, scheduler);
        break;
    case ReadOptions:
        if (name == ".ctor") {
            if (shape.take({32, 4, 1})) return pool() && shape.end({8, 8, 2}) &&
                                                 emit(Op::New, {}, {allocator, integer, integer, integer});
            return shape.take({32, 5, 1}) && pool() && shape.end({8, 8, 2, 2}) &&
                   emit(Op::New, {}, {allocator, integer, integer, integer, integer});
        }
        if (name == "get_BufferSize") return shape.end({32, 0, 8}) && emit(Op::Buffer, integer);
        if (name == "get_MinimumReadSize") return shape.end({32, 0, 8}) && emit(Op::ReadSize, integer);
        if (name == "get_UseZeroByteReads") return shape.end({32, 0, 2}) && emit(Op::Zero, integer);
        if (name == "get_LeaveOpen") return shape.end({32, 0, 2}) && emit(Op::Open, integer);
        break;
    case WriteOptions:
        if (name == ".ctor") return shape.take({32, 3, 1}) && pool() && shape.end({8, 2}) &&
                                    emit(Op::New, {}, {allocator, integer, integer});
        if (name == "get_MinimumBufferSize") return shape.end({32, 0, 8}) && emit(Op::WriteSize, integer);
        if (name == "get_LeaveOpen") return shape.end({32, 0, 2}) && emit(Op::Open, integer);
        break;
    case Scheduler:
        return (name == "get_Inline" || name == "get_ThreadPool") && shape.take({0, 0}) &&
               ref(Scheduler) && shape.end() &&
               emit(name == "get_Inline" ? Op::Inline : Op::ThreadPool, owner, {}, false);
    case Pair:
        if (name == ".ctor") {
            if (shape.end({32, 0, 1})) return emit(Op::New, {});
            return shape.take({32, 1, 1}) && ref(Options) && shape.end() && emit(Op::New, {}, {record(Options)});
        }
        if (name == "get_Reader") return shape.take({32, 0}) && ref(Input) && shape.end() &&
                                         emit(Op::Reader, record(Input));
        if (name == "get_Writer") return shape.take({32, 0}) && ref(Output) && shape.end() &&
                                         emit(Op::Writer, record(Output));
        return name == "Reset" && shape.end({32, 0, 1}) && emit(Op::Reset, {});
    case Input:
    case Output: {
        const auto options = owner.token == Input ? ReadOptions : WriteOptions;
        if (name == "Create")
            return shape.take({0, 2}) && ref(owner.token) && shape.take({18}) &&
                   shape.runtime("Stream", "System.IO") && ref(options) && shape.end() &&
                   emit(Op::FromStream, owner, {stream_type, record(options)}, false);
        if (name == "Complete") {
            uint32_t token = 0;
            return shape.take({32, 1, 1, 18}) && shape.runtime("Exception", "System", &token) && shape.end() &&
                   emit(Op::Complete, {}, {{Kind::Exception, token}});
        }
        if (owner.token != Output) return false;
        if (name == "get_CanGetUnflushedBytes") return shape.end({32, 0, 2}) && emit(Op::CanCount, integer);
        if (name == "get_UnflushedBytes") return shape.end({32, 0, 10}) && emit(Op::Count, wide);
        if (name == "Advance") return shape.end({32, 1, 1, 8}) && emit(Op::Advance, {}, {integer});
        if (name == "GetSpan" || name == "GetMemory") {
            const bool span = name == "GetSpan";
            return shape.take({32, 1, 21, 17}) && shape.runtime(span ? "Span`1" : "Memory`1") &&
                   shape.end({1, 5, 8}) && emit(Op::Allocate, {span ? Kind::ByteSpan : Kind::ByteMemory}, {integer});
        }
        return false;
    }
    default: return false;
    }
    return name == "get_Pool" && shape.take({32, 0}) && pool() && shape.end() && emit(Op::PoolRef, allocator);
}
}  // namespace pipe_io
