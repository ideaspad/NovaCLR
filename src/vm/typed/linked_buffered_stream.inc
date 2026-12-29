// Original .NET 10 CoreLib System.IO.BufferedStream & System.IO.Stream
// verification and execution. Included by linked_list_item.cpp.
struct LinkedBufferedStream::CoreGraph {
    enum Scope : uint16_t {
        BufferedStreamType = 256,
        StreamType,
        SeekOriginType,
        MbroType,
        ObjectType,
        ValueTypeType,
        StringType,
        ByteType,
        Int32Type,
        ArrayType,
        RawArrayDataType,
        ArrayPoolType,
        BufferType,
        SpanType,
        ReadOnlySpanType,
        MemExtType,
        MemMarshalType,
        SpanHelpersType,
        HelpersType,
        UnsafeType,
        MathType,
        TypeClass,
        RuntimeType,
        MemberInfoType,
        TypeHandleStruct,
        NativeHandleType,
        MethodTableType,
        AuxDataType,
        CorElementType,
        GcType,
        NumberBaseIface,
        ThrowHelperType,
        ExArgType,
        ExResType,
        SrType,
        ExceptionType,
        ArgNullType,
        ArgRangeType,
        ArgExType,
        ObjDispType,
        NotSupType,
        IoExType,
        EofExType,
        ScopeEnd
    };

    enum Role : uint8_t {
        // BufferedStream managed bodies
        BsCtorDefault,
        BsCtorSized,
        BsEnsureNotClosed,
        BsEnsureCanSeek,
        BsEnsureCanRead,
        BsEnsureCanWrite,
        BsEnsureShadow,
        BsEnsureBuffer,
        BsGetUnderlying,
        BsGetBufferSize,
        BsGetCanRead,
        BsGetCanWrite,
        BsGetCanSeek,
        BsGetLength,
        BsGetPosition,
        BsSetPosition,
        BsDisposeBool,
        BsFlush,
        BsFlushRead,
        BsClearReadBeforeWrite,
        BsFlushWrite,
        BsReadFromBufArr,
        BsReadFromBufSpan,
        BsReadArr,
        BsReadSpan,
        BsReadByte,
        BsReadByteSlow,
        BsWriteToBufArr,
        BsWriteToBufSpan,
        BsWriteArr,
        BsWriteSpan,
        BsWriteByte,
        BsWriteByteSlow,
        BsSeek,
        BsSetLength,
        BsCopyToSized,
        // Stream base managed bodies
        StCtor,
        StGetCopyBufSize,
        StDispose,
        StClose,
        StDisposeBool,
        StCopyToDefault,
        StCopyToSized,
        StReadSpan,
        StReadByte,
        StReadExactlySpan,
        StReadExactlyArr,
        StReadAtLeastSpan,
        StReadAtLeastCore,
        StWriteSpan,
        StWriteByte,
        StValidateBufArgs,
        StValidateReadAtLeast,
        StValidateCopyTo,
        MbroCtor,
        ObjCtor,
        // Buffer / Span / ReadOnlySpan / Math / Array / MemoryExtensions
        BufBlockCopy,
        BufMemmove,
        ArrNativeLength,
        MathMinI32,
        MathMinI64,
        MemExtAsSpan3,
        SpanCtorArr,
        SpanCtorRange,
        SpanCtorPtr,
        SpanGetLength,
        SpanOpImplicit,
        SpanSlice1,
        RoSpanCtorRange,
        RoSpanCtorPtr,
        RoSpanGetLength,
        RoSpanCopyTo,
        RoSpanSlice1,
        RoSpanSlice2,
        // GC / Type / RuntimeTypeHandle chain
        GcSuppressFinalize,
        MtHasFinalizer,
        GcKeepAlive,
        ObjGetType,
        RthGetRuntimeType,
        AuxExposedClass,
        TypeFromHandle,
        TypeIsValueType,
        RtIsValueTypeImpl,
        RtGetNativeHandle,
        ThIsTypeDesc,
        MtIsValueType,
        TypeInequality,
        TypeEquality,
        ThCtor,
        ThAsMethodTable,
        // Argument / ThrowHelper / SR chain
        ArgNullThrowIfNull,
        ArgNullThrow,
        ArgRangeThrowIfNeg,
        ArgRangeThrowNeg,
        ArgRangeThrowIfNegOrZero,
        ArgRangeThrowNegOrZero,
        Int32IsNegative,
        Int32IsZero,
        ThThrowArgNull,
        ThThrowArgRange2,
        ThThrowArgRange0,
        ThThrowArgDestTooShort,
        ThThrowEof,
        ThCreateEof,
        ThThrowStreamClosed,
        ThThrowUnseekable,
        ThThrowUnreadable,
        ThThrowUnwritable,
        ThGetArgName,
        ThGetArgRangeEx,
        ThGetResString,
        SrMustBePositive,
        SrCannotWriteReadBuf,
        SrStreamClosed,
        SrUnseekable,
        SrUnreadable,
        SrUnwritable,
        SrStreamTooLong,
        SrEofReadBeyond,
        SrDestTooShort,
        SrInvalidOffLen,
        SrNeedNonNegNum,
        SrNotGreaterThanBuf,
        SrMustBeNonNeg,
        SrMustBeNonNegNonZero,
        ManagedCount,

        // Genuine VM / runtime services
        GetMethodTable = ManagedCount,
        UnsafeAsObj,
        UnsafeAsRef,
        UnsafeAsPointer,
        UnsafeAddNInt,
        UnsafeAddByteOffset,
        MmArrayDataRefGeneric,
        MmArrayDataRefArray,
        RhHasRefs,
        ShMemmove,
        PoolGetShared,
        PoolRent,
        PoolReturn,
        MemberInfoGetName,
        SrGetResource,
        SrFormat1,
        SrFormat2,
        ArgNullCtor,
        ArgRangeCtor0,
        ArgRangeCtor2,
        ArgRangeCtor3,
        ArgExCtor1,
        ArgExCtor2,
        ObjDispCtor,
        NotSupCtor,
        IoExCtor,
        EofExCtor,
        ServiceEnd,

        // Virtual Stream dispatch slots (dispatched to BufferedStream / subclass callback / built-in)
        StSlotCanRead = ServiceEnd,
        StSlotCanWrite,
        StSlotCanSeek,
        StSlotLength,
        StSlotPosition,
        StSlotSetPosition,
        StSlotFlush,
        StSlotSeek,
        StSlotSetLength,
        StSlotReadArr,
        StSlotWriteArr,
        // Verified unreachable runtime fallbacks
        GcSuppressFinalizeInternal,
        RthGetSlow,
        TypeEqualsSlot,
        TypeIsValueSlot,
        TypeIsSubclassSlot,
        ArrCorElementType,
        RhIsPrimitiveType,
        RhGetElementSize,
        SrMustBePrimArray,
        ThrowArrayMismatch,
        BulkMove,
        SrOtherGetter,
        RoleCount
    };

    enum FieldId : uint8_t {
        NoField,
        BsStream,
        BsBuffer,
        BsBufferSize,
        BsReadPos,
        BsReadLen,
        BsWritePos,
        RawArrLength,
        SpanRef,
        SpanLen,
        RoSpanRef,
        RoSpanLen,
        MtFlags,
        MtAux,
        AuxExposedRaw,
        HandleType,
        RtHandle,
        NativeAddr
    };

    enum BufKind : uint8_t {
        BufNone = 0,
        BufByteArray = 1,
        BufStackBlock = 2
    };

    enum class Tag : uint8_t {
        Empty,
        Stream,
        ByteArray,
        I32,
        I64,
        Native,
        I32Addr,
        Byref,
        SpanVal,
        SpanAddr,
        RoSpanVal,
        RoSpanAddr,
        Pool,
        Text,
        TypeHandleVal,
        TypeObject,
        NativeHandleVal,
        NativeHandleAddr,
        MethodTablePtr,
        AuxPtr,
        RawClassSlot,
        ClassPtr,
        BoxI32,
        ErrorObj
    };

    struct Word {
        Tag tag = Tag::Empty;
        uint64_t value = 0;
        uint32_t extra = 0;
        uint32_t size = 0;
        uint8_t kind = BufNone;
        bool known = false;
        uint8_t slot = 0;
        Word* ref_ptr = nullptr;
    };

    struct Edge {
        Role target = RoleCount;
        FieldId field = NoField;
        uint32_t token_id = 0;
        std::u16string text;
        std::vector<size_t> switch_targets;
    };

    struct FinallyClause {
        size_t try_start = 0;
        size_t try_end = 0;
        size_t handler_start = 0;
        size_t handler_end = 0;
    };

    struct Body {
        Function fn;
        std::vector<Edge> edges;
        std::vector<FinallyClause> finallies;
        uint32_t local_count = 0;
    };

    const Image* image = nullptr;
    std::array<Body, RoleCount> bodies{};
    std::map<std::u16string, std::u16string> resources;
    size_t total_bytes = 0;

    static constexpr uint32_t id_stream_obj = 0x100u;
    static constexpr uint32_t id_byte_type = 0x200u;
    static constexpr uint32_t id_byte_array = 0x300u;
    static constexpr uint32_t id_value_type = 0x400u;

    struct MethodRule {
        Scope owner;
        std::string_view name;
        uint16_t flags;
        uint16_t impl;
        Tag result;
        std::initializer_list<Tag> args;
        std::initializer_list<uint16_t> sig;
    };

    static const MethodRule& rule(Role role) {
        static const std::array<MethodRule, RoleCount> rules = {{
            // BsCtorDefault
            {BufferedStreamType, ".ctor", 0x1886, 0, Tag::Empty, {Tag::Stream, Tag::Stream},
             {0x20, 1, 1, 0x12, StreamType}},
            // BsCtorSized
            {BufferedStreamType, ".ctor", 0x1886, 0, Tag::Empty, {Tag::Stream, Tag::Stream, Tag::I32},
             {0x20, 2, 1, 0x12, StreamType, 8}},
            // BsEnsureNotClosed
            {BufferedStreamType, "EnsureNotClosed", 0x0081, 0, Tag::Empty, {Tag::Stream}, {0x20, 0, 1}},
            // BsEnsureCanSeek
            {BufferedStreamType, "EnsureCanSeek", 0x0081, 0, Tag::Empty, {Tag::Stream}, {0x20, 0, 1}},
            // BsEnsureCanRead
            {BufferedStreamType, "EnsureCanRead", 0x0081, 0, Tag::Empty, {Tag::Stream}, {0x20, 0, 1}},
            // BsEnsureCanWrite
            {BufferedStreamType, "EnsureCanWrite", 0x0081, 0, Tag::Empty, {Tag::Stream}, {0x20, 0, 1}},
            // BsEnsureShadow
            {BufferedStreamType, "EnsureShadowBufferAllocated", 0x0081, 0, Tag::Empty, {Tag::Stream}, {0x20, 0, 1}},
            // BsEnsureBuffer
            {BufferedStreamType, "EnsureBufferAllocated", 0x0081, 0, Tag::Empty, {Tag::Stream}, {0x20, 0, 1}},
            // BsGetUnderlying
            {BufferedStreamType, "get_UnderlyingStream", 0x0886, 0, Tag::Stream, {Tag::Stream},
             {0x20, 0, 0x12, StreamType}},
            // BsGetBufferSize
            {BufferedStreamType, "get_BufferSize", 0x0886, 0, Tag::I32, {Tag::Stream}, {0x20, 0, 8}},
            // BsGetCanRead
            {BufferedStreamType, "get_CanRead", 0x08c6, 0, Tag::I32, {Tag::Stream}, {0x20, 0, 2}},
            // BsGetCanWrite
            {BufferedStreamType, "get_CanWrite", 0x08c6, 0, Tag::I32, {Tag::Stream}, {0x20, 0, 2}},
            // BsGetCanSeek
            {BufferedStreamType, "get_CanSeek", 0x08c6, 0, Tag::I32, {Tag::Stream}, {0x20, 0, 2}},
            // BsGetLength
            {BufferedStreamType, "get_Length", 0x08c6, 0, Tag::I64, {Tag::Stream}, {0x20, 0, 10}},
            // BsGetPosition
            {BufferedStreamType, "get_Position", 0x08c6, 0, Tag::I64, {Tag::Stream}, {0x20, 0, 10}},
            // BsSetPosition
            {BufferedStreamType, "set_Position", 0x08c6, 0, Tag::Empty, {Tag::Stream, Tag::I64}, {0x20, 1, 1, 10}},
            // BsDisposeBool
            {BufferedStreamType, "Dispose", 0x00c4, 0, Tag::Empty, {Tag::Stream, Tag::I32}, {0x20, 1, 1, 2}},
            // BsFlush
            {BufferedStreamType, "Flush", 0x00c6, 0, Tag::Empty, {Tag::Stream}, {0x20, 0, 1}},
            // BsFlushRead
            {BufferedStreamType, "FlushRead", 0x0081, 0, Tag::Empty, {Tag::Stream}, {0x20, 0, 1}},
            // BsClearReadBeforeWrite
            {BufferedStreamType, "ClearReadBufferBeforeWrite", 0x0081, 0, Tag::Empty, {Tag::Stream}, {0x20, 0, 1}},
            // BsFlushWrite
            {BufferedStreamType, "FlushWrite", 0x0081, 0, Tag::Empty, {Tag::Stream}, {0x20, 0, 1}},
            // BsReadFromBufArr
            {BufferedStreamType, "ReadFromBuffer", 0x0081, 0, Tag::I32,
             {Tag::Stream, Tag::ByteArray, Tag::I32, Tag::I32}, {0x20, 3, 8, 0x1d, 5, 8, 8}},
            // BsReadFromBufSpan
            {BufferedStreamType, "ReadFromBuffer", 0x0081, 0, Tag::I32,
             {Tag::Stream, Tag::SpanVal}, {0x20, 1, 8, 0x15, 0x11, SpanType, 1, 5}},
            // BsReadArr
            {BufferedStreamType, "Read", 0x00c6, 0, Tag::I32,
             {Tag::Stream, Tag::ByteArray, Tag::I32, Tag::I32}, {0x20, 3, 8, 0x1d, 5, 8, 8}},
            // BsReadSpan
            {BufferedStreamType, "Read", 0x00c6, 0, Tag::I32,
             {Tag::Stream, Tag::SpanVal}, {0x20, 1, 8, 0x15, 0x11, SpanType, 1, 5}},
            // BsReadByte
            {BufferedStreamType, "ReadByte", 0x00c6, 0, Tag::I32, {Tag::Stream}, {0x20, 0, 8}},
            // BsReadByteSlow
            {BufferedStreamType, "ReadByteSlow", 0x0081, 0, Tag::I32, {Tag::Stream}, {0x20, 0, 8}},
            // BsWriteToBufArr
            {BufferedStreamType, "WriteToBuffer", 0x0081, 0, Tag::Empty,
             {Tag::Stream, Tag::ByteArray, Tag::I32Addr, Tag::I32Addr}, {0x20, 3, 1, 0x1d, 5, 0x10, 8, 0x10, 8}},
            // BsWriteToBufSpan
            {BufferedStreamType, "WriteToBuffer", 0x0081, 0, Tag::I32,
             {Tag::Stream, Tag::RoSpanVal}, {0x20, 1, 8, 0x15, 0x11, ReadOnlySpanType, 1, 5}},
            // BsWriteArr
            {BufferedStreamType, "Write", 0x00c6, 0, Tag::Empty,
             {Tag::Stream, Tag::ByteArray, Tag::I32, Tag::I32}, {0x20, 3, 1, 0x1d, 5, 8, 8}},
            // BsWriteSpan
            {BufferedStreamType, "Write", 0x00c6, 0, Tag::Empty,
             {Tag::Stream, Tag::RoSpanVal}, {0x20, 1, 1, 0x15, 0x11, ReadOnlySpanType, 1, 5}},
            // BsWriteByte
            {BufferedStreamType, "WriteByte", 0x00c6, 0, Tag::Empty, {Tag::Stream, Tag::I32}, {0x20, 1, 1, 5}},
            // BsWriteByteSlow
            {BufferedStreamType, "WriteByteSlow", 0x0081, 0, Tag::Empty, {Tag::Stream, Tag::I32}, {0x20, 1, 1, 5}},
            // BsSeek
            {BufferedStreamType, "Seek", 0x00c6, 0, Tag::I64,
             {Tag::Stream, Tag::I64, Tag::I32}, {0x20, 2, 10, 10, 0x11, SeekOriginType}},
            // BsSetLength
            {BufferedStreamType, "SetLength", 0x00c6, 0, Tag::Empty, {Tag::Stream, Tag::I64}, {0x20, 1, 1, 10}},
            // BsCopyToSized
            {BufferedStreamType, "CopyTo", 0x00c6, 0, Tag::Empty,
             {Tag::Stream, Tag::Stream, Tag::I32}, {0x20, 2, 1, 0x12, StreamType, 8}},

            // Stream base managed bodies
            // StCtor
            {StreamType, ".ctor", 0x1884, 0, Tag::Empty, {Tag::Stream}, {0x20, 0, 1}},
            // StGetCopyBufSize
            {StreamType, "GetCopyBufferSize", 0x0081, 0, Tag::I32, {Tag::Stream}, {0x20, 0, 8}},
            // StDispose
            {StreamType, "Dispose", 0x01e6, 0, Tag::Empty, {Tag::Stream}, {0x20, 0, 1}},
            // StClose
            {StreamType, "Close", 0x01c6, 0, Tag::Empty, {Tag::Stream}, {0x20, 0, 1}},
            // StDisposeBool
            {StreamType, "Dispose", 0x01c4, 0, Tag::Empty, {Tag::Stream, Tag::I32}, {0x20, 1, 1, 2}},
            // StCopyToDefault
            {StreamType, "CopyTo", 0x0086, 0, Tag::Empty, {Tag::Stream, Tag::Stream},
             {0x20, 1, 1, 0x12, StreamType}},
            // StCopyToSized
            {StreamType, "CopyTo", 0x01c6, 0, Tag::Empty, {Tag::Stream, Tag::Stream, Tag::I32},
             {0x20, 2, 1, 0x12, StreamType, 8}},
            // StReadSpan
            {StreamType, "Read", 0x01c6, 0, Tag::I32, {Tag::Stream, Tag::SpanVal},
             {0x20, 1, 8, 0x15, 0x11, SpanType, 1, 5}},
            // StReadByte
            {StreamType, "ReadByte", 0x01c6, 0, Tag::I32, {Tag::Stream}, {0x20, 0, 8}},
            // StReadExactlySpan
            {StreamType, "ReadExactly", 0x0086, 0, Tag::Empty, {Tag::Stream, Tag::SpanVal},
             {0x20, 1, 1, 0x15, 0x11, SpanType, 1, 5}},
            // StReadExactlyArr
            {StreamType, "ReadExactly", 0x0086, 0, Tag::Empty,
             {Tag::Stream, Tag::ByteArray, Tag::I32, Tag::I32}, {0x20, 3, 1, 0x1d, 5, 8, 8}},
            // StReadAtLeastSpan
            {StreamType, "ReadAtLeast", 0x0086, 0, Tag::I32,
             {Tag::Stream, Tag::SpanVal, Tag::I32, Tag::I32},
             {0x20, 3, 8, 0x15, 0x11, SpanType, 1, 5, 8, 2}},
            // StReadAtLeastCore
            {StreamType, "ReadAtLeastCore", 0x0081, 0, Tag::I32,
             {Tag::Stream, Tag::SpanVal, Tag::I32, Tag::I32},
             {0x20, 3, 8, 0x15, 0x11, SpanType, 1, 5, 8, 2}},
            // StWriteSpan
            {StreamType, "Write", 0x01c6, 0, Tag::Empty, {Tag::Stream, Tag::RoSpanVal},
             {0x20, 1, 1, 0x15, 0x11, ReadOnlySpanType, 1, 5}},
            // StWriteByte
            {StreamType, "WriteByte", 0x01c6, 0, Tag::Empty, {Tag::Stream, Tag::I32}, {0x20, 1, 1, 5}},
            // StValidateBufArgs
            {StreamType, "ValidateBufferArguments", 0x0094, 0x0100, Tag::Empty,
             {Tag::ByteArray, Tag::I32, Tag::I32}, {0, 3, 1, 0x1d, 5, 8, 8}},
            // StValidateReadAtLeast
            {StreamType, "ValidateReadAtLeastArguments", 0x0091, 0, Tag::Empty, {Tag::I32, Tag::I32},
             {0, 2, 1, 8, 8}},
            // StValidateCopyTo
            {StreamType, "ValidateCopyToArguments", 0x0094, 0, Tag::Empty, {Tag::Stream, Tag::I32},
             {0, 2, 1, 0x12, StreamType, 8}},
            // MbroCtor
            {MbroType, ".ctor", 0x1884, 0, Tag::Empty, {Tag::Stream}, {0x20, 0, 1}},
            // ObjCtor
            {ObjectType, ".ctor", 0x1886, 0, Tag::Empty, {Tag::Stream}, {0x20, 0, 1}},

            // Buffer / Span / ReadOnlySpan / Math / Array / MemoryExtensions
            // BufBlockCopy
            {BufferType, "BlockCopy", 0x0096, 0, Tag::Empty,
             {Tag::ByteArray, Tag::I32, Tag::ByteArray, Tag::I32, Tag::I32},
             {0, 5, 1, 0x12, ArrayType, 8, 0x12, ArrayType, 8, 8}},
            // BufMemmove
            {BufferType, "Memmove", 0x0093, 0x0100, Tag::Empty,
             {Tag::Byref, Tag::Byref, Tag::Native}, {0x10, 1, 3, 1, 0x10, 0x1e, 0, 0x10, 0x1e, 0, 0x19}},
            // ArrNativeLength
            {ArrayType, "get_NativeLength", 0x0883, 0, Tag::Native, {Tag::ByteArray}, {0x20, 0, 0x19}},
            // MathMinI32
            {MathType, "Min", 0x0096, 0, Tag::I32, {Tag::I32, Tag::I32}, {0, 2, 8, 8, 8}},
            // MathMinI64
            {MathType, "Min", 0x0096, 0, Tag::I64, {Tag::I64, Tag::I64}, {0, 2, 10, 10, 10}},
            // MemExtAsSpan3
            {MemExtType, "AsSpan", 0x0096, 0x0100, Tag::SpanVal,
             {Tag::ByteArray, Tag::I32, Tag::I32},
             {0x10, 1, 3, 0x15, 0x11, SpanType, 1, 0x1e, 0, 0x1d, 0x1e, 0, 8, 8}},
            // SpanCtorArr
            {SpanType, ".ctor", 0x1886, 0x0100, Tag::Empty, {Tag::SpanAddr, Tag::ByteArray},
             {0x20, 1, 1, 0x1d, 0x13, 0}},
            // SpanCtorRange
            {SpanType, ".ctor", 0x1886, 0x0100, Tag::Empty,
             {Tag::SpanAddr, Tag::ByteArray, Tag::I32, Tag::I32}, {0x20, 3, 1, 0x1d, 0x13, 0, 8, 8}},
            // SpanCtorPtr
            {SpanType, ".ctor", 0x1883, 0x0100, Tag::Empty, {Tag::SpanAddr, Tag::Byref, Tag::I32},
             {0x20, 2, 1, 0x10, 0x13, 0, 8}},
            // SpanGetLength
            {SpanType, "get_Length", 0x0886, 0, Tag::I32, {Tag::SpanAddr}, {0x20, 0, 8}},
            // SpanOpImplicit
            {SpanType, "op_Implicit", 0x0896, 0, Tag::SpanVal, {Tag::ByteArray},
             {0, 1, 0x15, 0x11, SpanType, 1, 0x13, 0, 0x1d, 0x13, 0}},
            // SpanSlice1
            {SpanType, "Slice", 0x0086, 0x0100, Tag::SpanVal, {Tag::SpanAddr, Tag::I32},
             {0x20, 1, 0x15, 0x11, SpanType, 1, 0x13, 0, 8}},
            // RoSpanCtorRange
            {ReadOnlySpanType, ".ctor", 0x1886, 0x0100, Tag::Empty,
             {Tag::RoSpanAddr, Tag::ByteArray, Tag::I32, Tag::I32}, {0x20, 3, 1, 0x1d, 0x13, 0, 8, 8}},
            // RoSpanCtorPtr
            {ReadOnlySpanType, ".ctor", 0x1883, 0x0100, Tag::Empty,
             {Tag::RoSpanAddr, Tag::Byref, Tag::I32}, {0x20, 2, 1, 0x10, 0x13, 0, 8}},
            // RoSpanGetLength
            {ReadOnlySpanType, "get_Length", 0x0886, 0, Tag::I32, {Tag::RoSpanAddr}, {0x20, 0, 8}},
            // RoSpanCopyTo
            {ReadOnlySpanType, "CopyTo", 0x0086, 0x0100, Tag::Empty, {Tag::RoSpanAddr, Tag::SpanVal},
             {0x20, 1, 1, 0x15, 0x11, SpanType, 1, 0x13, 0}},
            // RoSpanSlice1
            {ReadOnlySpanType, "Slice", 0x0086, 0x0100, Tag::RoSpanVal, {Tag::RoSpanAddr, Tag::I32},
             {0x20, 1, 0x15, 0x11, ReadOnlySpanType, 1, 0x13, 0, 8}},
            // RoSpanSlice2
            {ReadOnlySpanType, "Slice", 0x0086, 0x0100, Tag::RoSpanVal,
             {Tag::RoSpanAddr, Tag::I32, Tag::I32},
             {0x20, 2, 0x15, 0x11, ReadOnlySpanType, 1, 0x13, 0, 8, 8}},

            // GC / Type / RuntimeTypeHandle chain
            // GcSuppressFinalize
            {GcType, "SuppressFinalize", 0x0096, 0, Tag::Empty, {Tag::Stream}, {0, 1, 1, 0x1c}},
            // MtHasFinalizer
            {MethodTableType, "get_HasFinalizer", 0x0886, 0, Tag::I32, {Tag::MethodTablePtr}, {0x20, 0, 2}},
            // GcKeepAlive
            {GcType, "KeepAlive", 0x0096, 0x0008, Tag::Empty, {Tag::Stream}, {0, 1, 1, 0x1c}},
            // ObjGetType
            {ObjectType, "GetType", 0x0086, 0, Tag::TypeObject, {Tag::Stream}, {0x20, 0, 0x12, TypeClass}},
            // RthGetRuntimeType
            {TypeHandleStruct, "GetRuntimeType", 0x0093, 0x0100, Tag::TypeObject,
             {Tag::MethodTablePtr}, {0, 1, 0x12, RuntimeType, 0x0f, 0x11, MethodTableType}},
            // AuxExposedClass
            {AuxDataType, "get_ExposedClassObject", 0x0886, 0, Tag::TypeObject,
             {Tag::AuxPtr}, {0x20, 0, 0x12, RuntimeType}},
            // TypeFromHandle
            {TypeClass, "GetTypeFromHandle", 0x0096, 0, Tag::TypeObject,
             {Tag::TypeHandleVal}, {0, 1, 0x12, TypeClass, 0x11, TypeHandleStruct}},
            // TypeIsValueType
            {TypeClass, "get_IsValueType", 0x0886, 0, Tag::I32, {Tag::TypeObject}, {0x20, 0, 2}},
            // RtIsValueTypeImpl
            {RuntimeType, "IsValueTypeImpl", 0x00c4, 0, Tag::I32, {Tag::TypeObject}, {0x20, 0, 2}},
            // RtGetNativeHandle
            {RuntimeType, "GetNativeTypeHandle", 0x0083, 0, Tag::NativeHandleVal,
             {Tag::TypeObject}, {0x20, 0, 0x11, NativeHandleType}},
            // ThIsTypeDesc
            {NativeHandleType, "get_IsTypeDesc", 0x0886, 0x0100, Tag::I32, {Tag::NativeHandleAddr}, {0x20, 0, 2}},
            // MtIsValueType
            {MethodTableType, "get_IsValueType", 0x0886, 0, Tag::I32, {Tag::MethodTablePtr}, {0x20, 0, 2}},
            // TypeInequality
            {TypeClass, "op_Inequality", 0x0896, 0, Tag::I32,
             {Tag::TypeObject, Tag::TypeObject}, {0, 2, 2, 0x12, TypeClass, 0x12, TypeClass}},
            // TypeEquality
            {TypeClass, "op_Equality", 0x0896, 0, Tag::I32,
             {Tag::TypeObject, Tag::TypeObject}, {0, 2, 2, 0x12, TypeClass, 0x12, TypeClass}},
            // ThCtor
            {NativeHandleType, ".ctor", 0x1886, 0x0100, Tag::Empty,
             {Tag::NativeHandleAddr, Tag::Native}, {0x20, 1, 1, 0x0f, 1}},
            // ThAsMethodTable
            {NativeHandleType, "AsMethodTable", 0x0086, 0x0100, Tag::MethodTablePtr,
             {Tag::NativeHandleAddr}, {0x20, 0, 0x0f, 0x11, MethodTableType}},

            // Argument / ThrowHelper / SR chain
            // ArgNullThrowIfNull
            {ArgNullType, "ThrowIfNull", 0x0096, 0, Tag::Empty, {Tag::Stream, Tag::Text}, {0, 2, 1, 0x1c, 0x0e}},
            // ArgNullThrow
            {ArgNullType, "Throw", 0x0093, 0, Tag::Empty, {Tag::Text}, {0, 1, 1, 0x0e}},
            // ArgRangeThrowIfNeg
            {ArgRangeType, "ThrowIfNegative", 0x0096, 0, Tag::Empty,
             {Tag::I32, Tag::Text}, {0x10, 1, 2, 1, 0x1e, 0, 0x0e}},
            // ArgRangeThrowNeg
            {ArgRangeType, "ThrowNegative", 0x0091, 0, Tag::Empty,
             {Tag::I32, Tag::Text}, {0x10, 1, 2, 1, 0x1e, 0, 0x0e}},
            // ArgRangeThrowIfNegOrZero
            {ArgRangeType, "ThrowIfNegativeOrZero", 0x0096, 0, Tag::Empty,
             {Tag::I32, Tag::Text}, {0x10, 1, 2, 1, 0x1e, 0, 0x0e}},
            // ArgRangeThrowNegOrZero
            {ArgRangeType, "ThrowNegativeOrZero", 0x0091, 0, Tag::Empty,
             {Tag::I32, Tag::Text}, {0x10, 1, 2, 1, 0x1e, 0, 0x0e}},
            // Int32IsNegative
            {Int32Type, "IsNegative", 0x0096, 0, Tag::I32, {Tag::I32}, {0, 1, 2, 8}},
            // Int32IsZero
            {Int32Type, "System.Numerics.INumberBase<System.Int32>.IsZero", 0x0091, 0, Tag::I32,
             {Tag::I32}, {0, 1, 2, 8}},
            // ThThrowArgNull
            {ThrowHelperType, "ThrowArgumentNullException", 0x0093, 0, Tag::Empty,
             {Tag::I32}, {0, 1, 1, 0x11, ExArgType}},
            // ThThrowArgRange2
            {ThrowHelperType, "ThrowArgumentOutOfRangeException", 0x0093, 0, Tag::Empty,
             {Tag::I32, Tag::I32}, {0, 2, 1, 0x11, ExArgType, 0x11, ExResType}},
            // ThThrowArgRange0
            {ThrowHelperType, "ThrowArgumentOutOfRangeException", 0x0093, 0, Tag::Empty, {}, {0, 0, 1}},
            // ThThrowArgDestTooShort
            {ThrowHelperType, "ThrowArgumentException_DestinationTooShort", 0x0093, 0, Tag::Empty, {}, {0, 0, 1}},
            // ThThrowEof
            {ThrowHelperType, "ThrowEndOfFileException", 0x0093, 0, Tag::Empty, {}, {0, 0, 1}},
            // ThCreateEof
            {ThrowHelperType, "CreateEndOfFileException", 0x0093, 0, Tag::ErrorObj, {}, {0, 0, 0x12, ExceptionType}},
            // ThThrowStreamClosed
            {ThrowHelperType, "ThrowObjectDisposedException_StreamClosed", 0x0093, 0, Tag::Empty,
             {Tag::Text}, {0, 1, 1, 0x0e}},
            // ThThrowUnseekable
            {ThrowHelperType, "ThrowNotSupportedException_UnseekableStream", 0x0093, 0, Tag::Empty, {}, {0, 0, 1}},
            // ThThrowUnreadable
            {ThrowHelperType, "ThrowNotSupportedException_UnreadableStream", 0x0093, 0, Tag::Empty, {}, {0, 0, 1}},
            // ThThrowUnwritable
            {ThrowHelperType, "ThrowNotSupportedException_UnwritableStream", 0x0093, 0, Tag::Empty, {}, {0, 0, 1}},
            // ThGetArgName
            {ThrowHelperType, "GetArgumentName", 0x0091, 0, Tag::Text, {Tag::I32}, {0, 1, 0x0e, 0x11, ExArgType}},
            // ThGetArgRangeEx
            {ThrowHelperType, "GetArgumentOutOfRangeException", 0x0091, 0, Tag::ErrorObj,
             {Tag::I32, Tag::I32}, {0, 2, 0x12, ArgRangeType, 0x11, ExArgType, 0x11, ExResType}},
            // ThGetResString
            {ThrowHelperType, "GetResourceString", 0x0091, 0, Tag::Text, {Tag::I32}, {0, 1, 0x0e, 0x11, ExResType}},
            // SrMustBePositive
            {SrType, "get_ArgumentOutOfRange_MustBePositive", 0x0893, 0, Tag::Text, {}, {0, 0, 0x0e}},
            // SrCannotWriteReadBuf
            {SrType, "get_NotSupported_CannotWriteToBufferedStreamIfReadBufferCannotBeFlushed",
             0x0893, 0, Tag::Text, {}, {0, 0, 0x0e}},
            // SrStreamClosed
            {SrType, "get_ObjectDisposed_StreamClosed", 0x0893, 0, Tag::Text, {}, {0, 0, 0x0e}},
            // SrUnseekable
            {SrType, "get_NotSupported_UnseekableStream", 0x0893, 0, Tag::Text, {}, {0, 0, 0x0e}},
            // SrUnreadable
            {SrType, "get_NotSupported_UnreadableStream", 0x0893, 0, Tag::Text, {}, {0, 0, 0x0e}},
            // SrUnwritable
            {SrType, "get_NotSupported_UnwritableStream", 0x0893, 0, Tag::Text, {}, {0, 0, 0x0e}},
            // SrStreamTooLong
            {SrType, "get_IO_StreamTooLong", 0x0893, 0, Tag::Text, {}, {0, 0, 0x0e}},
            // SrEofReadBeyond
            {SrType, "get_IO_EOF_ReadBeyondEOF", 0x0893, 0, Tag::Text, {}, {0, 0, 0x0e}},
            // SrDestTooShort
            {SrType, "get_Argument_DestinationTooShort", 0x0893, 0, Tag::Text, {}, {0, 0, 0x0e}},
            // SrInvalidOffLen
            {SrType, "get_Argument_InvalidOffLen", 0x0893, 0, Tag::Text, {}, {0, 0, 0x0e}},
            // SrNeedNonNegNum
            {SrType, "get_ArgumentOutOfRange_NeedNonNegNum", 0x0893, 0, Tag::Text, {}, {0, 0, 0x0e}},
            // SrNotGreaterThanBuf
            {SrType, "get_ArgumentOutOfRange_NotGreaterThanBufferLength", 0x0893, 0, Tag::Text, {}, {0, 0, 0x0e}},
            // SrMustBeNonNeg
            {SrType, "get_ArgumentOutOfRange_Generic_MustBeNonNegative", 0x0893, 0, Tag::Text, {}, {0, 0, 0x0e}},
            // SrMustBeNonNegNonZero
            {SrType, "get_ArgumentOutOfRange_Generic_MustBeNonNegativeNonZero",
             0x0893, 0, Tag::Text, {}, {0, 0, 0x0e}},

            // Genuine VM / runtime services
            // GetMethodTable
            {HelpersType, "GetMethodTable", 0x0093, 0, Tag::MethodTablePtr,
             {Tag::Stream}, {0, 1, 0x0f, 0x11, MethodTableType, 0x1c}},
            // UnsafeAsObj
            {UnsafeType, "As", 0x0096, 0x0100, Tag::ByteArray,
             {Tag::ByteArray}, {0x10, 1, 1, 0x1e, 0, 0x1c}},
            // UnsafeAsRef
            {UnsafeType, "As", 0x0096, 0x0100, Tag::Byref,
             {Tag::Byref}, {0x10, 2, 1, 0x10, 0x1e, 1, 0x10, 0x1e, 0}},
            // UnsafeAsPointer
            {UnsafeType, "AsPointer", 0x0096, 0x0100, Tag::ClassPtr,
             {Tag::RawClassSlot}, {0x10, 1, 1, 0x0f, 1, 0x10, 0x1e, 0}},
            // UnsafeAddNInt
            {UnsafeType, "Add", 0x0096, 0x0100, Tag::Byref,
             {Tag::Byref, Tag::Native}, {0x10, 1, 2, 0x10, 0x1e, 0, 0x10, 0x1e, 0, 0x18}},
            // UnsafeAddByteOffset
            {UnsafeType, "AddByteOffset", 0x0096, 0x0100, Tag::Byref,
             {Tag::Byref, Tag::Native}, {0x10, 1, 2, 0x10, 0x1e, 0, 0x10, 0x1e, 0, 0x19}},
            // MmArrayDataRefGeneric
            {MemMarshalType, "GetArrayDataReference", 0x0096, 0, Tag::Byref,
             {Tag::ByteArray}, {0x10, 1, 1, 0x10, 0x1e, 0, 0x1d, 0x1e, 0}},
            // MmArrayDataRefArray
            {MemMarshalType, "GetArrayDataReference", 0x0096, 0x0100, Tag::Byref,
             {Tag::ByteArray}, {0, 1, 0x10, 5, 0x12, ArrayType}},
            // RhHasRefs
            {HelpersType, "IsReferenceOrContainsReferences", 0x0096, 0, Tag::I32, {}, {0x10, 1, 0, 2}},
            // ShMemmove
            {SpanHelpersType, "Memmove", 0x0093, 0, Tag::Empty,
             {Tag::Byref, Tag::Byref, Tag::Native}, {0, 3, 1, 0x10, 5, 0x10, 5, 0x19}},
            // PoolGetShared
            {ArrayPoolType, "get_Shared", 0x0896, 0, Tag::Pool, {},
             {0, 0, 0x15, 0x12, ArrayPoolType, 1, 0x13, 0}},
            // PoolRent
            {ArrayPoolType, "Rent", 0x05c6, 0, Tag::ByteArray, {Tag::Pool, Tag::I32},
             {0x20, 1, 0x1d, 0x13, 0, 8}},
            // PoolReturn
            {ArrayPoolType, "Return", 0x05c6, 0, Tag::Empty, {Tag::Pool, Tag::ByteArray, Tag::I32},
             {0x20, 2, 1, 0x1d, 0x13, 0, 2}},
            // MemberInfoGetName
            {MemberInfoType, "get_Name", 0x0dc6, 0, Tag::Text, {Tag::TypeObject}, {0x20, 0, 0x0e}},
            // SrGetResource
            {SrType, "GetResourceString", 0x0093, 0, Tag::Text, {Tag::Text}, {0, 1, 0x0e, 0x0e}},
            // SrFormat1
            {SrType, "Format", 0x0093, 0, Tag::Text, {Tag::Text, Tag::Text}, {0, 2, 0x0e, 0x0e, 0x1c}},
            // SrFormat2
            {SrType, "Format", 0x0093, 0, Tag::Text, {Tag::Text, Tag::Text, Tag::BoxI32},
             {0, 3, 0x0e, 0x0e, 0x1c, 0x1c}},
            // ArgNullCtor
            {ArgNullType, ".ctor", 0x1886, 0, Tag::ErrorObj, {Tag::Text}, {0x20, 1, 1, 0x0e}},
            // ArgRangeCtor0
            {ArgRangeType, ".ctor", 0x1886, 0, Tag::ErrorObj, {}, {0x20, 0, 1}},
            // ArgRangeCtor2
            {ArgRangeType, ".ctor", 0x1886, 0, Tag::ErrorObj, {Tag::Text, Tag::Text}, {0x20, 2, 1, 0x0e, 0x0e}},
            // ArgRangeCtor3
            {ArgRangeType, ".ctor", 0x1886, 0, Tag::ErrorObj,
             {Tag::Text, Tag::BoxI32, Tag::Text}, {0x20, 3, 1, 0x0e, 0x1c, 0x0e}},
            // ArgExCtor1
            {ArgExType, ".ctor", 0x1886, 0, Tag::ErrorObj, {Tag::Text}, {0x20, 1, 1, 0x0e}},
            // ArgExCtor2
            {ArgExType, ".ctor", 0x1886, 0, Tag::ErrorObj, {Tag::Text, Tag::Text}, {0x20, 2, 1, 0x0e, 0x0e}},
            // ObjDispCtor
            {ObjDispType, ".ctor", 0x1886, 0, Tag::ErrorObj, {Tag::Text, Tag::Text}, {0x20, 2, 1, 0x0e, 0x0e}},
            // NotSupCtor
            {NotSupType, ".ctor", 0x1886, 0, Tag::ErrorObj, {Tag::Text}, {0x20, 1, 1, 0x0e}},
            // IoExCtor
            {IoExType, ".ctor", 0x1886, 0, Tag::ErrorObj, {Tag::Text}, {0x20, 1, 1, 0x0e}},
            // EofExCtor
            {EofExType, ".ctor", 0x1886, 0, Tag::ErrorObj, {Tag::Text}, {0x20, 1, 1, 0x0e}},

            // Virtual Stream dispatch slots
            // StSlotCanRead
            {StreamType, "get_CanRead", 0x0dc6, 0, Tag::I32, {Tag::Stream}, {0x20, 0, 2}},
            // StSlotCanWrite
            {StreamType, "get_CanWrite", 0x0dc6, 0, Tag::I32, {Tag::Stream}, {0x20, 0, 2}},
            // StSlotCanSeek
            {StreamType, "get_CanSeek", 0x0dc6, 0, Tag::I32, {Tag::Stream}, {0x20, 0, 2}},
            // StSlotLength
            {StreamType, "get_Length", 0x0dc6, 0, Tag::I64, {Tag::Stream}, {0x20, 0, 10}},
            // StSlotPosition
            {StreamType, "get_Position", 0x0dc6, 0, Tag::I64, {Tag::Stream}, {0x20, 0, 10}},
            // StSlotSetPosition
            {StreamType, "set_Position", 0x0dc6, 0, Tag::Empty, {Tag::Stream, Tag::I64}, {0x20, 1, 1, 10}},
            // StSlotFlush
            {StreamType, "Flush", 0x05c6, 0, Tag::Empty, {Tag::Stream}, {0x20, 0, 1}},
            // StSlotSeek
            {StreamType, "Seek", 0x05c6, 0, Tag::I64, {Tag::Stream, Tag::I64, Tag::I32},
             {0x20, 2, 10, 10, 0x11, SeekOriginType}},
            // StSlotSetLength
            {StreamType, "SetLength", 0x05c6, 0, Tag::Empty, {Tag::Stream, Tag::I64}, {0x20, 1, 1, 10}},
            // StSlotReadArr
            {StreamType, "Read", 0x05c6, 0, Tag::I32,
             {Tag::Stream, Tag::ByteArray, Tag::I32, Tag::I32}, {0x20, 3, 8, 0x1d, 5, 8, 8}},
            // StSlotWriteArr
            {StreamType, "Write", 0x05c6, 0, Tag::Empty,
             {Tag::Stream, Tag::ByteArray, Tag::I32, Tag::I32}, {0x20, 3, 1, 0x1d, 5, 8, 8}},

            // Verified unreachable runtime fallbacks
            // GcSuppressFinalizeInternal
            {GcType, "SuppressFinalizeInternal", 0x0091, 0x1000, Tag::Empty, {Tag::Stream}, {0, 1, 1, 0x1c}},
            // RthGetSlow
            {TypeHandleStruct, "GetRuntimeTypeFromHandleSlow", 0x0091, 0x0008, Tag::TypeObject,
             {Tag::MethodTablePtr}, {0, 1, 0x12, RuntimeType, 0x18}},
            // TypeEqualsSlot
            {TypeClass, "Equals", 0x01c6, 0, Tag::I32, {Tag::TypeObject, Tag::TypeObject},
             {0x20, 1, 2, 0x12, TypeClass}},
            // TypeIsValueSlot
            {TypeClass, "IsValueTypeImpl", 0x01c4, 0, Tag::I32, {Tag::TypeObject}, {0x20, 0, 2}},
            // TypeIsSubclassSlot
            {TypeClass, "IsSubclassOf", 0x01c6, 0, Tag::I32, {Tag::TypeObject, Tag::TypeObject},
             {0x20, 1, 2, 0x12, TypeClass}},
            // ArrCorElementType
            {ArrayType, "GetCorElementTypeOfElementType", 0x0083, 0x1000, Tag::I32,
             {Tag::ByteArray}, {0x20, 0, 0x11, CorElementType}},
            // RhIsPrimitiveType
            {HelpersType, "IsPrimitiveType", 0x0093, 0, Tag::I32, {Tag::I32}, {0, 1, 2, 0x11, CorElementType}},
            // RhGetElementSize
            {HelpersType, "GetElementSize", 0x0093, 0, Tag::I32, {Tag::ByteArray}, {0, 1, 7, 0x12, ArrayType}},
            // SrMustBePrimArray
            {SrType, "get_Arg_MustBePrimArray", 0x0893, 0, Tag::Text, {}, {0, 0, 0x0e}},
            // ThrowArrayMismatch
            {ThrowHelperType, "ThrowArrayTypeMismatchException", 0x0093, 0, Tag::Empty, {}, {0, 0, 1}},
            // BulkMove
            {BufferType, "BulkMoveWithWriteBarrier", 0x0093, 0, Tag::Empty,
             {Tag::Byref, Tag::Byref, Tag::Native}, {0, 3, 1, 0x10, 5, 0x10, 5, 0x19}},
            // SrOtherGetter (placeholder for unreachable SR.get_* arms in ThrowHelper.GetResourceString)
            {SrType, "get_ArgumentOutOfRange_IndexMustBeLess", 0x0893, 0, Tag::Text, {}, {0, 0, 0x0e}},
        }};
        return rules[role];
    }

    static Role entry_role(EntryKind kind) {
        switch (kind) {
        case EntryKind::CtorDefault: return BsCtorDefault;
        case EntryKind::CtorSized: return BsCtorSized;
        case EntryKind::GetUnderlyingStream: return BsGetUnderlying;
        case EntryKind::GetBufferSize: return BsGetBufferSize;
        case EntryKind::GetCanRead: return BsGetCanRead;
        case EntryKind::GetCanWrite: return BsGetCanWrite;
        case EntryKind::GetCanSeek: return BsGetCanSeek;
        case EntryKind::GetLength: return BsGetLength;
        case EntryKind::GetPosition: return BsGetPosition;
        case EntryKind::SetPosition: return BsSetPosition;
        case EntryKind::Flush: return BsFlush;
        case EntryKind::ReadArray: return BsReadArr;
        case EntryKind::ReadSpan: return BsReadSpan;
        case EntryKind::ReadByte: return BsReadByte;
        case EntryKind::WriteArray: return BsWriteArr;
        case EntryKind::WriteSpan: return BsWriteSpan;
        case EntryKind::WriteByte: return BsWriteByte;
        case EntryKind::Seek: return BsSeek;
        case EntryKind::SetLength: return BsSetLength;
        case EntryKind::CopyToDefault: return StCopyToDefault;
        case EntryKind::CopyToSized: return BsCopyToSized;
        case EntryKind::Close: return StClose;
        case EntryKind::Dispose: return StDispose;
        case EntryKind::ReadExactlySpan: return StReadExactlySpan;
        case EntryKind::ReadExactlyArray: return StReadExactlyArr;
        case EntryKind::ReadAtLeastSpan: return StReadAtLeastSpan;
        case EntryKind::StreamReadSpan: return StReadSpan;
        case EntryKind::StreamWriteSpan: return StWriteSpan;
        case EntryKind::StreamReadByte: return StReadByte;
        case EntryKind::StreamWriteByte: return StWriteByte;
        case EntryKind::StreamCopyToSized: return StCopyToSized;
        case EntryKind::Count: break;
        }
        require(false, "invalid BufferedStream entry kind");
        return BsCtorDefault;
    }

    static bool is_stream_virtual_role(Role r, StreamSlot& slot, Role& bs_override, Role& st_base) {
        bs_override = RoleCount;
        st_base = RoleCount;
        switch (r) {
        case StSlotCanRead:   slot = StreamSlot::GetCanRead;  bs_override = BsGetCanRead;  return true;
        case StSlotCanWrite:  slot = StreamSlot::GetCanWrite; bs_override = BsGetCanWrite; return true;
        case StSlotCanSeek:   slot = StreamSlot::GetCanSeek;  bs_override = BsGetCanSeek;  return true;
        case StSlotLength:    slot = StreamSlot::GetLength;   bs_override = BsGetLength;   return true;
        case StSlotPosition:  slot = StreamSlot::GetPosition; bs_override = BsGetPosition; return true;
        case StSlotSetPosition: slot = StreamSlot::SetPosition; bs_override = BsSetPosition; return true;
        case StSlotFlush:     slot = StreamSlot::Flush;       bs_override = BsFlush;       return true;
        case StSlotSeek:      slot = StreamSlot::Seek;        bs_override = BsSeek;        return true;
        case StSlotSetLength: slot = StreamSlot::SetLength;   bs_override = BsSetLength;   return true;
        case StSlotReadArr:   slot = StreamSlot::ReadArray;   bs_override = BsReadArr;     return true;
        case StSlotWriteArr:  slot = StreamSlot::WriteArray;  bs_override = BsWriteArr;    return true;
        case StReadSpan:      slot = StreamSlot::ReadSpan;    bs_override = BsReadSpan;    st_base = StReadSpan;    return true;
        case StWriteSpan:     slot = StreamSlot::WriteSpan;   bs_override = BsWriteSpan;   st_base = StWriteSpan;   return true;
        case StReadByte:      slot = StreamSlot::ReadByte;    bs_override = BsReadByte;    st_base = StReadByte;    return true;
        case StWriteByte:     slot = StreamSlot::WriteByte;   bs_override = BsWriteByte;   st_base = StWriteByte;   return true;
        case StCopyToSized:   slot = StreamSlot::CopyToSized; bs_override = BsCopyToSized; st_base = StCopyToSized; return true;
        case StClose:         slot = StreamSlot::Close;       bs_override = StClose;       st_base = StClose;       return true;
        case StDispose:       slot = StreamSlot::Dispose;     bs_override = StDispose;     st_base = StDispose;     return true;
        case StDisposeBool:   slot = StreamSlot::DisposeBool; bs_override = BsDisposeBool; st_base = StDisposeBool; return true;
        default: return false;
        }
    }

    struct Binder {
        CoreGraph& graph;
        const Module& core;
        const metadata::Tables& t;
        metadata::UserStringHeap user_strings;
        std::array<uint32_t, ScopeEnd - BufferedStreamType> types{};
        std::map<uint32_t, Role> by_token;
        std::map<uint32_t, FieldId> fields;

        uint32_t& type_slot(Scope s) { return types[s - BufferedStreamType]; }
        uint32_t type_of(Scope s) const { return types[s - BufferedStreamType]; }

        static uint32_t read_compressed(const std::vector<uint8_t>& bytes, size_t& pos, size_t end) {
            require(pos < end, "truncated BufferedStream blob");
            const uint8_t first = bytes[pos++];
            if (first < 0x80u) return first;
            if (first < 0xc0u) {
                require(pos < end, "truncated BufferedStream blob");
                return ((uint32_t{first} & 0x3fu) << 8) | bytes[pos++];
            }
            require((first & 0xe0u) == 0xc0u && pos + 3 <= end, "invalid BufferedStream blob");
            const uint32_t a = bytes[pos++], b = bytes[pos++], c = bytes[pos++];
            return ((uint32_t{first} & 0x1fu) << 24) | (a << 16) | (b << 8) | c;
        }

        bool match_blob(metadata::FileRange range, std::initializer_list<uint16_t> expected) const {
            size_t pos = range.offset;
            const size_t end = range.offset + range.size;
            for (const uint16_t item : expected) {
                if (item >= BufferedStreamType) {
                    const uint32_t tok = type_of(static_cast<Scope>(item));
                    if (!tok || pos >= end) return false;
                    const uint32_t coded = read_compressed(core.image.bytes, pos, end);
                    if ((coded & 3u) != 0u || (coded >> 2) != (tok & mask)) return false;
                } else {
                    if (pos >= end || core.image.bytes[pos++] != static_cast<uint8_t>(item)) return false;
                }
            }
            return pos == end;
        }

        uint32_t find_type(std::string_view ns, std::string_view name, uint32_t enclosing = 0) const {
            uint32_t found = 0;
            for (const auto& entry : core.classes) {
                const auto row = entry.first & mask;
                if (t.string(t.get(2, row, 1)) != name || t.string(t.get(2, row, 2)) != ns) continue;
                if (entry.second.enclosing != enclosing) continue;
                require(!found, "ambiguous BufferedStream CoreLib type");
                found = entry.first;
            }
            require(found != 0, "missing BufferedStream CoreLib type");
            return found;
        }

        uint32_t find_field(Scope owner, std::string_view name, uint16_t flags,
                            std::initializer_list<uint16_t> sig) const {
            const auto owner_rid = type_of(owner) & mask;
            const uint32_t first = t.get(2, owner_rid, 4);
            const uint32_t last = owner_rid < t.count(2) ? t.get(2, owner_rid + 1, 4) : t.count(4) + 1;
            uint32_t found = 0;
            for (uint32_t rid = first; rid < last; ++rid) {
                if (t.get(4, rid, 0) != flags || t.string(t.get(4, rid, 1)) != name) continue;
                if (!match_blob(t.blob(t.get(4, rid, 2)), sig)) continue;
                require(!found, "ambiguous BufferedStream CoreLib field");
                found = 0x04000000u | rid;
            }
            require(found != 0, "missing BufferedStream CoreLib field");
            return found;
        }

        const Method& find_method(Role role) const {
            const auto& r = rule(role);
            const auto owner_rid = type_of(r.owner) & mask;
            const uint32_t first = t.get(2, owner_rid, 5);
            const uint32_t last = owner_rid < t.count(2) ? t.get(2, owner_rid + 1, 5) : t.count(6) + 1;
            const Method* found = nullptr;
            for (uint32_t rid = first; rid < last; ++rid) {
                const auto& m = definition(core, 0x06000000u | rid);
                if (m.name != r.name || m.flags != r.flags || m.impl_flags != r.impl) continue;
                if (!match_blob(t.blob(t.get(6, rid, 4)), r.sig)) continue;
                require(!found, "ambiguous BufferedStream CoreLib method");
                found = &m;
            }
            require(found, "missing BufferedStream CoreLib method");
            return *found;
        }

        void resolve_types() {
            type_slot(BufferedStreamType) = find_type("System.IO", "BufferedStream");
            type_slot(StreamType) = find_type("System.IO", "Stream");
            type_slot(SeekOriginType) = find_type("System.IO", "SeekOrigin");
            type_slot(MbroType) = find_type("System", "MarshalByRefObject");
            type_slot(ObjectType) = find_type("System", "Object");
            type_slot(ValueTypeType) = find_type("System", "ValueType");
            type_slot(StringType) = find_type("System", "String");
            type_slot(ByteType) = find_type("System", "Byte");
            type_slot(Int32Type) = find_type("System", "Int32");
            type_slot(ArrayType) = find_type("System", "Array");
            type_slot(RawArrayDataType) = find_type("System.Runtime.CompilerServices", "RawArrayData");
            type_slot(ArrayPoolType) = find_type("System.Buffers", "ArrayPool`1");
            type_slot(BufferType) = find_type("System", "Buffer");
            type_slot(SpanType) = find_type("System", "Span`1");
            type_slot(ReadOnlySpanType) = find_type("System", "ReadOnlySpan`1");
            type_slot(MemExtType) = find_type("System", "MemoryExtensions");
            type_slot(MemMarshalType) = find_type("System.Runtime.InteropServices", "MemoryMarshal");
            type_slot(SpanHelpersType) = find_type("System", "SpanHelpers");
            type_slot(HelpersType) = find_type("System.Runtime.CompilerServices", "RuntimeHelpers");
            type_slot(UnsafeType) = find_type("System.Runtime.CompilerServices", "Unsafe");
            type_slot(MathType) = find_type("System", "Math");
            type_slot(TypeClass) = find_type("System", "Type");
            type_slot(RuntimeType) = find_type("System", "RuntimeType");
            type_slot(MemberInfoType) = find_type("System.Reflection", "MemberInfo");
            type_slot(TypeHandleStruct) = find_type("System", "RuntimeTypeHandle");
            type_slot(NativeHandleType) = find_type("System.Runtime.CompilerServices", "TypeHandle");
            type_slot(MethodTableType) = find_type("System.Runtime.CompilerServices", "MethodTable");
            type_slot(AuxDataType) = find_type("System.Runtime.CompilerServices", "MethodTableAuxiliaryData");
            type_slot(CorElementType) = find_type("System.Reflection", "CorElementType");
            type_slot(GcType) = find_type("System", "GC");
            type_slot(NumberBaseIface) = find_type("System.Numerics", "INumberBase`1");
            type_slot(ThrowHelperType) = find_type("System", "ThrowHelper");
            type_slot(ExArgType) = find_type("System", "ExceptionArgument");
            type_slot(ExResType) = find_type("System", "ExceptionResource");
            type_slot(SrType) = find_type("System", "SR");
            type_slot(ExceptionType) = find_type("System", "Exception");
            type_slot(ArgNullType) = find_type("System", "ArgumentNullException");
            type_slot(ArgRangeType) = find_type("System", "ArgumentOutOfRangeException");
            type_slot(ArgExType) = find_type("System", "ArgumentException");
            type_slot(ObjDispType) = find_type("System", "ObjectDisposedException");
            type_slot(NotSupType) = find_type("System", "NotSupportedException");
            type_slot(IoExType) = find_type("System.IO", "IOException");
            type_slot(EofExType) = find_type("System.IO", "EndOfStreamException");

            // Verify inheritance chain: BufferedStream -> Stream -> MarshalByRefObject -> Object.
            require(core.classes.at(type_of(BufferedStreamType)).base == type_of(StreamType) &&
                    core.classes.at(type_of(StreamType)).base == type_of(MbroType) &&
                    core.classes.at(type_of(MbroType)).base == type_of(ObjectType),
                    "unexpected BufferedStream inheritance chain");

            fields[find_field(BufferedStreamType, "_stream", 0x0001, {6, 0x12, StreamType})] = BsStream;
            fields[find_field(BufferedStreamType, "_buffer", 0x0001, {6, 0x1d, 5})] = BsBuffer;
            fields[find_field(BufferedStreamType, "_bufferSize", 0x0021, {6, 8})] = BsBufferSize;
            fields[find_field(BufferedStreamType, "_readPos", 0x0001, {6, 8})] = BsReadPos;
            fields[find_field(BufferedStreamType, "_readLen", 0x0001, {6, 8})] = BsReadLen;
            fields[find_field(BufferedStreamType, "_writePos", 0x0001, {6, 8})] = BsWritePos;
            fields[find_field(RawArrayDataType, "Length", 0x0006, {6, 9})] = RawArrLength;
            fields[find_field(MethodTableType, "Flags", 0x0001, {6, 9})] = MtFlags;
            fields[find_field(MethodTableType, "AuxiliaryData", 0x0006, {6, 0x0f, 0x11, AuxDataType})] = MtAux;
            fields[find_field(AuxDataType, "ExposedClassObjectRaw", 0x0001, {6, 0x18})] = AuxExposedRaw;
            fields[find_field(TypeHandleStruct, "m_type", 0x0003, {6, 0x12, RuntimeType})] = HandleType;
            fields[find_field(RuntimeType, "m_handle", 0x0003, {6, 0x18})] = RtHandle;
            fields[find_field(NativeHandleType, "m_asTAddr", 0x0021, {6, 0x0f, 1})] = NativeAddr;
        }

        void resolve_methods() {
            for (unsigned i = 0; i < RoleCount; ++i) {
                const auto role = static_cast<Role>(i);
                const auto& m = find_method(role);
                graph.bodies[role].fn.method = &m;
                graph.bodies[role].fn.owner = core.owners.at(m.token);
                by_token[m.token] = role;
            }
            metadata::TypeNode i32_arg;
            i32_arg.kind = E::I4;
            for (const Role r : {ArgRangeThrowIfNeg, ArgRangeThrowNeg,
                                 ArgRangeThrowIfNegOrZero, ArgRangeThrowNegOrZero}) {
                metadata::validate_generic_method_constraints(
                    core.pe, t, graph.bodies[r].fn.method->token, {}, {i32_arg});
            }
        }

        FieldId resolve_field(uint32_t token) const {
            if (token >> 24 == 4) {
                const auto found = fields.find(token);
                require(found != fields.end(), "unexpected BufferedStream FieldDef");
                return found->second;
            }
            require(token >> 24 == 10, "unexpected BufferedStream field token");
            const auto rid = token & mask;
            require(rid && rid <= t.count(10), "invalid BufferedStream field MemberRef");
            const auto parent = t.get(10, rid, 0);
            require((parent & 7u) == 4, "expected TypeSpec field parent");
            const auto spec_blob = t.blob(t.get(27, parent >> 3, 0));
            const auto name = t.string(t.get(10, rid, 1));
            const bool is_span = match_blob(spec_blob, {0x15, 0x11, SpanType, 1, 0x13, 0}) ||
                                 match_blob(spec_blob, {0x15, 0x11, SpanType, 1, 5});
            const bool is_ro = !is_span &&
                               (match_blob(spec_blob, {0x15, 0x11, ReadOnlySpanType, 1, 0x13, 0}) ||
                                match_blob(spec_blob, {0x15, 0x11, ReadOnlySpanType, 1, 5}));
            require(is_span || is_ro, "unexpected BufferedStream TypeSpec field");
            if (name == "_reference") return is_span ? SpanRef : RoSpanRef;
            if (name == "_length") return is_span ? SpanLen : RoSpanLen;
            require(false, "unexpected Span field");
            return NoField;
        }

        Role resolve_call(Role caller, uint32_t token, uint32_t constraint) const {
            if (token >> 24 == 6) {
                const auto found = by_token.find(token);
                if (found != by_token.end()) return found->second;
                if (caller == ThGetResString) {
                    const auto& m = definition(core, token);
                    if (core.owners.at(token) == type_of(SrType) && m.flags == 0x0893 && m.impl_flags == 0 &&
                        m.name.substr(0, 4) == "get_" && match_blob(t.blob(t.get(6, token & mask, 4)), {0, 0, 0x0e})) {
                        return SrOtherGetter;
                    }
                }
                require(false, "unexpected BufferedStream MethodDef call");
            }
            if (token >> 24 == 43) {
                const auto rid = token & mask;
                require(rid && rid <= t.count(43), "invalid BufferedStream MethodSpec");
                const auto target = t.get(43, rid, 0);
                require((target & 1u) == 0, "expected MethodDef MethodSpec");
                const auto md_tok = 0x06000000u | (target >> 1);
                const auto found = by_token.find(md_tok);
                require(found != by_token.end(), "unexpected BufferedStream MethodSpec target");
                const auto spec_blob = t.blob(t.get(43, rid, 1));
                const Role r = found->second;
                if (r == ArgRangeThrowIfNeg || r == ArgRangeThrowNeg ||
                    r == ArgRangeThrowIfNegOrZero || r == ArgRangeThrowNegOrZero) {
                    require(match_blob(spec_blob, {0x0a, 1, 8}) || match_blob(spec_blob, {0x0a, 1, 0x1e, 0}),
                            "unexpected ThrowIfNegative instantiation");
                } else if (r == BufMemmove || r == MemExtAsSpan3 || r == UnsafeAddByteOffset) {
                    require(match_blob(spec_blob, {0x0a, 1, 5}) || match_blob(spec_blob, {0x0a, 1, 0x13, 0}),
                            "unexpected byte MethodSpec instantiation");
                } else if (r == UnsafeAsObj) {
                    require(match_blob(spec_blob, {0x0a, 1, 0x12, RawArrayDataType}),
                            "unexpected Unsafe.As<RawArrayData> instantiation");
                } else if (r == UnsafeAsRef) {
                    require(match_blob(spec_blob, {0x0a, 2, 0x1e, 0, 5}),
                            "unexpected Unsafe.As<T,byte> instantiation");
                } else if (r == UnsafeAsPointer) {
                    require(match_blob(spec_blob, {0x0a, 1, 0x18}),
                            "unexpected Unsafe.AsPointer instantiation");
                } else if (r == UnsafeAddNInt || r == MmArrayDataRefGeneric || r == RhHasRefs) {
                    require(match_blob(spec_blob, {0x0a, 1, 0x13, 0}) ||
                            match_blob(spec_blob, {0x0a, 1, 0x1e, 0}) ||
                            match_blob(spec_blob, {0x0a, 1, 5}),
                            "unexpected generic helper instantiation");
                } else {
                    require(false, "unhandled BufferedStream MethodSpec");
                }
                return r;
            }
            require(token >> 24 == 10, "unexpected BufferedStream call token");
            const auto rid = token & mask;
            require(rid && rid <= t.count(10), "invalid BufferedStream MemberRef");
            const auto parent = t.get(10, rid, 0);
            require((parent & 7u) == 4, "expected TypeSpec MemberRef parent");
            const auto spec_blob = t.blob(t.get(27, parent >> 3, 0));
            const auto name = t.string(t.get(10, rid, 1));
            const auto sig_blob = t.blob(t.get(10, rid, 2));
            if (constraint) {
                require(match_blob(spec_blob, {0x15, 0x12, NumberBaseIface, 1, 0x1e, 0}),
                        "unexpected constrained INumberBase call");
                if (name == "IsNegative" && match_blob(sig_blob, {0, 1, 2, 0x13, 0})) return Int32IsNegative;
                if (name == "IsZero" && match_blob(sig_blob, {0, 1, 2, 0x13, 0})) return Int32IsZero;
                require(false, "unexpected constrained call");
            }
            if (match_blob(spec_blob, {0x15, 0x11, SpanType, 1, 5}) ||
                match_blob(spec_blob, {0x15, 0x11, SpanType, 1, 0x13, 0}) ||
                match_blob(spec_blob, {0x15, 0x11, SpanType, 1, 0x1e, 0})) {
                if (name == ".ctor" && match_blob(sig_blob, {0x20, 1, 1, 0x1d, 0x13, 0})) return SpanCtorArr;
                if (name == ".ctor" && match_blob(sig_blob, {0x20, 3, 1, 0x1d, 0x13, 0, 8, 8})) return SpanCtorRange;
                if (name == ".ctor" && match_blob(sig_blob, {0x20, 2, 1, 0x10, 0x13, 0, 8})) return SpanCtorPtr;
                if (name == "get_Length" && match_blob(sig_blob, {0x20, 0, 8})) return SpanGetLength;
                if (name == "op_Implicit" && match_blob(sig_blob, {0, 1, 0x15, 0x11, SpanType, 1, 0x13, 0, 0x1d, 0x13, 0}))
                    return SpanOpImplicit;
                if (name == "Slice" && match_blob(sig_blob, {0x20, 1, 0x15, 0x11, SpanType, 1, 0x13, 0, 8}))
                    return SpanSlice1;
            }
            if (match_blob(spec_blob, {0x15, 0x11, ReadOnlySpanType, 1, 5}) ||
                match_blob(spec_blob, {0x15, 0x11, ReadOnlySpanType, 1, 0x13, 0})) {
                if (name == ".ctor" && match_blob(sig_blob, {0x20, 3, 1, 0x1d, 0x13, 0, 8, 8})) return RoSpanCtorRange;
                if (name == ".ctor" && match_blob(sig_blob, {0x20, 2, 1, 0x10, 0x13, 0, 8})) return RoSpanCtorPtr;
                if (name == "get_Length" && match_blob(sig_blob, {0x20, 0, 8})) return RoSpanGetLength;
                if (name == "CopyTo" && match_blob(sig_blob, {0x20, 1, 1, 0x15, 0x11, SpanType, 1, 0x13, 0}))
                    return RoSpanCopyTo;
                if (name == "Slice" && match_blob(sig_blob, {0x20, 1, 0x15, 0x11, ReadOnlySpanType, 1, 0x13, 0, 8}))
                    return RoSpanSlice1;
                if (name == "Slice" && match_blob(sig_blob, {0x20, 2, 0x15, 0x11, ReadOnlySpanType, 1, 0x13, 0, 8, 8}))
                    return RoSpanSlice2;
            }
            if (match_blob(spec_blob, {0x15, 0x12, ArrayPoolType, 1, 5})) {
                if (name == "get_Shared" && match_blob(sig_blob, {0, 0, 0x15, 0x12, ArrayPoolType, 1, 0x13, 0}))
                    return PoolGetShared;
                if (name == "Rent" && match_blob(sig_blob, {0x20, 1, 0x1d, 0x13, 0, 8})) return PoolRent;
                if (name == "Return" && match_blob(sig_blob, {0x20, 2, 1, 0x1d, 0x13, 0, 2})) return PoolReturn;
            }
            require(false, "unexpected BufferedStream MemberRef call");
            return RoleCount;
        }

        static uint16_t read_u16(const std::vector<uint8_t>& b, size_t off) {
            return static_cast<uint16_t>(b[off] | (uint32_t{b[off + 1]} << 8));
        }
        static uint32_t read_u32(const std::vector<uint8_t>& b, size_t off) {
            return uint32_t{b[off]} | (uint32_t{b[off + 1]} << 8) |
                   (uint32_t{b[off + 2]} << 16) | (uint32_t{b[off + 3]} << 24);
        }

        void decode_body(Role role) {
            auto& body = graph.bodies[role];
            const auto& m = *body.fn.method;
            require(m.rva && m.il_size > 0 && m.il_size <= 4096, "missing BufferedStream CoreLib IL body");
            graph.total_bytes += m.il_size;
            body.local_count = m.local_count;
            require(body.local_count <= 8, "BufferedStream local count limit");

            const auto& bytes = core.image.bytes;
            const size_t base = m.il_offset;
            const size_t end = base + m.il_size;
            require(end <= bytes.size(), "truncated BufferedStream IL body");

            std::map<uint32_t, size_t> il_to_pc;
            std::vector<int32_t> raw_branch;
            std::vector<std::vector<int32_t>> raw_switches;
            size_t pos = base;
            uint32_t pending_constraint = 0;

            while (pos < end) {
                const uint32_t il = static_cast<uint32_t>(pos - base);
                uint16_t op = bytes[pos++];
                if (op == 0xfe) {
                    require(pos < end, "truncated 0xfe opcode");
                    op = static_cast<uint16_t>(0xfe00u | bytes[pos++]);
                }
                if (op == 0xfe16) {
                    require(pos + 4 <= end, "truncated constrained prefix");
                    pending_constraint = read_u32(bytes, pos);
                    pos += 4;
                    continue;
                }
                il_to_pc[il] = body.fn.code.size();
                Instruction ins{};
                ins.il = il;
                ins.op = op;
                ins.constraint = pending_constraint;
                pending_constraint = 0;
                Edge edge{};
                int32_t branch_target = -1;
                std::vector<int32_t> sw_targets;

                const auto need = [&](size_t n) { require(pos + n <= end, "truncated BufferedStream operand"); };
                switch (op) {
                case 0x00: case 0x02: case 0x03: case 0x04: case 0x05:
                case 0x06: case 0x07: case 0x08: case 0x09:
                case 0x0a: case 0x0b: case 0x0c: case 0x0d:
                case 0x14: case 0x15: case 0x16: case 0x17: case 0x18: case 0x19:
                case 0x1a: case 0x1b: case 0x1c: case 0x1d: case 0x1e:
                case 0x25: case 0x26: case 0x2a: case 0x4a: case 0x50: case 0x54:
                case 0x58: case 0x59: case 0x5a: case 0x5f: case 0x69: case 0x6a:
                case 0x6e: case 0x7a: case 0x8e: case 0x91: case 0x9c: case 0xb8:
                case 0xd3: case 0xd6: case 0xdc: case 0xe0:
                case 0xfe01: case 0xfe03: case 0xfe04:
                    break;
                case 0x0e: case 0x0f: case 0x10: case 0x11: case 0x12: case 0x13:
                    need(1); ins.operand = bytes[pos++];
                    break;
                case 0x1f:
                    need(1); ins.operand = static_cast<uint32_t>(static_cast<int32_t>(static_cast<int8_t>(bytes[pos++])));
                    break;
                case 0x20:
                    need(4); ins.operand = read_u32(bytes, pos); pos += 4;
                    break;
                case 0x2b: case 0x2c: case 0x2d: case 0x2e: case 0x2f: case 0x30:
                case 0x31: case 0x32: case 0x33: case 0x34: case 0x35: case 0x36:
                case 0x37: case 0xde: {
                    need(1);
                    const int8_t d = static_cast<int8_t>(bytes[pos++]);
                    branch_target = static_cast<int32_t>(pos - base) + d;
                    break;
                }
                case 0x38: case 0x39: case 0x3a: case 0x3b: case 0x3c: case 0x3d:
                case 0x3e: case 0x3f: case 0x40: case 0x41: case 0x42: case 0x43:
                case 0x44: case 0xdd: {
                    need(4);
                    const int32_t d = static_cast<int32_t>(read_u32(bytes, pos)); pos += 4;
                    branch_target = static_cast<int32_t>(pos - base) + d;
                    break;
                }
                case 0x45: {
                    need(4);
                    const uint32_t cnt = read_u32(bytes, pos); pos += 4;
                    require(cnt <= 128, "BufferedStream switch size limit");
                    need(size_t{cnt} * 4);
                    const int32_t after = static_cast<int32_t>(pos + size_t{cnt} * 4 - base);
                    sw_targets.reserve(cnt);
                    for (uint32_t i = 0; i < cnt; ++i) {
                        const int32_t d = static_cast<int32_t>(read_u32(bytes, pos)); pos += 4;
                        sw_targets.push_back(after + d);
                    }
                    break;
                }
                case 0x28: case 0x6f: case 0x73:
                    need(4); ins.operand = read_u32(bytes, pos); pos += 4;
                    edge.target = resolve_call(role, ins.operand, ins.constraint);
                    break;
                case 0x72:
                    need(4); ins.operand = read_u32(bytes, pos); pos += 4;
                    edge.text = user_strings.read_with_control_flags(ins.operand, pos - 4, 4096);
                    break;
                case 0x75:
                    need(4); ins.operand = read_u32(bytes, pos); pos += 4;
                    require(ins.operand == type_of(RuntimeType), "unexpected BufferedStream isinst");
                    break;
                case 0x7b: case 0x7c: case 0x7d:
                    need(4); ins.operand = read_u32(bytes, pos); pos += 4;
                    edge.field = resolve_field(ins.operand);
                    break;
                case 0x8c:
                    need(4); ins.operand = read_u32(bytes, pos); pos += 4;
                    require(ins.operand >> 24 == 27 &&
                            match_blob(t.blob(t.get(27, ins.operand & mask, 0)), {0x1e, 0}),
                            "unexpected BufferedStream box operand");
                    break;
                case 0x8d:
                    need(4); ins.operand = read_u32(bytes, pos); pos += 4;
                    require(ins.operand == type_of(ByteType), "expected byte[] newarr in BufferedStream");
                    break;
                case 0xd0: {
                    need(4); ins.operand = read_u32(bytes, pos); pos += 4;
                    if (ins.operand == type_of(ValueTypeType)) {
                        edge.token_id = id_value_type;
                    } else {
                        require(ins.operand >> 24 == 27, "expected TypeSpec ldtoken");
                        const auto sb = t.blob(t.get(27, ins.operand & mask, 0));
                        if (match_blob(sb, {0x13, 0}) || match_blob(sb, {5})) edge.token_id = id_byte_type;
                        else if (match_blob(sb, {0x1d, 0x13, 0}) || match_blob(sb, {0x1d, 5})) edge.token_id = id_byte_array;
                        else require(false, "unexpected BufferedStream ldtoken");
                    }
                    break;
                }
                case 0xfe15: {
                    need(4); ins.operand = read_u32(bytes, pos); pos += 4;
                    require(ins.operand >> 24 == 27, "expected TypeSpec initobj");
                    const auto sb = t.blob(t.get(27, ins.operand & mask, 0));
                    require(match_blob(sb, {0x15, 0x11, SpanType, 1, 0x13, 0}) ||
                            match_blob(sb, {0x15, 0x11, ReadOnlySpanType, 1, 0x13, 0}),
                            "unexpected BufferedStream initobj");
                    break;
                }
                case 0xfe1c:
                    need(4); ins.operand = read_u32(bytes, pos); pos += 4;
                    require(ins.operand >> 24 == 27 &&
                            match_blob(t.blob(t.get(27, ins.operand & mask, 0)), {0x1e, 0}),
                            "unexpected BufferedStream sizeof");
                    break;
                default:
                    require(false, "unsupported BufferedStream CoreLib opcode");
                }
                body.fn.code.push_back(ins);
                body.edges.push_back(std::move(edge));
                raw_branch.push_back(branch_target);
                raw_switches.push_back(std::move(sw_targets));
            }
            require(!pending_constraint, "dangling constrained prefix");

            for (size_t i = 0; i < body.fn.code.size(); ++i) {
                if (raw_branch[i] >= 0) {
                    const auto found = il_to_pc.find(static_cast<uint32_t>(raw_branch[i]));
                    require(found != il_to_pc.end(), "invalid BufferedStream branch target");
                    body.fn.code[i].target = static_cast<uint32_t>(found->second);
                }
                if (!raw_switches[i].empty()) {
                    auto& dst = body.edges[i].switch_targets;
                    dst.reserve(raw_switches[i].size());
                    for (const int32_t t_il : raw_switches[i]) {
                        const auto found = il_to_pc.find(static_cast<uint32_t>(t_il));
                        require(found != il_to_pc.end(), "invalid BufferedStream switch target");
                        dst.push_back(found->second);
                    }
                }
            }

            // Decode fat/small try/finally EH clauses if present.
            if (m.has_sections) {
                size_t sect = (end + 3u) & ~size_t{3u};
                for (;;) {
                    require(sect + 4 <= bytes.size(), "truncated BufferedStream EH section");
                    const uint8_t kind = bytes[sect];
                    require((kind & 0x3fu) == 0x01u, "expected EH section in BufferedStream");
                    const bool fat = (kind & 0x40u) != 0;
                    const uint32_t data_sz = fat ? (read_u32(bytes, sect) >> 8) : uint32_t{bytes[sect + 1]};
                    require(data_sz >= 4 && sect + data_sz <= bytes.size(), "invalid BufferedStream EH size");
                    const size_t clause_sz = fat ? 24u : 12u;
                    const size_t count = (data_sz - 4u) / clause_sz;
                    for (size_t c = 0; c < count; ++c) {
                        const size_t co = sect + 4u + c * clause_sz;
                        uint32_t flags = 0, try_off = 0, try_len = 0, h_off = 0, h_len = 0;
                        if (fat) {
                            flags = read_u32(bytes, co);
                            try_off = read_u32(bytes, co + 4);
                            try_len = read_u32(bytes, co + 8);
                            h_off = read_u32(bytes, co + 12);
                            h_len = read_u32(bytes, co + 16);
                        } else {
                            flags = read_u16(bytes, co);
                            try_off = read_u16(bytes, co + 2);
                            try_len = bytes[co + 4];
                            h_off = read_u16(bytes, co + 5);
                            h_len = bytes[co + 7];
                        }
                        require(flags == 0x0002u, "only finally EH clauses supported in BufferedStream");
                        const auto map_pc = [&](uint32_t off) -> size_t {
                            if (off == m.il_size) return body.fn.code.size();
                            const auto it = il_to_pc.find(off);
                            require(it != il_to_pc.end(), "unaligned BufferedStream EH boundary");
                            return it->second;
                        };
                        FinallyClause fc{map_pc(try_off), map_pc(try_off + try_len),
                                         map_pc(h_off), map_pc(h_off + h_len)};
                        require(fc.try_start < fc.try_end && fc.handler_start < fc.handler_end,
                                "invalid BufferedStream finally range");
                        body.finallies.push_back(fc);
                    }
                    if (!(kind & 0x80u)) break;
                    sect = (sect + data_sz + 3u) & ~size_t{3u};
                }
            }
        }

        void load_resources() {
            for (const Role r : {SrMustBePositive, SrCannotWriteReadBuf, SrStreamClosed,
                                 SrUnseekable, SrUnreadable, SrUnwritable, SrStreamTooLong,
                                 SrEofReadBeyond, SrDestTooShort, SrInvalidOffLen, SrNeedNonNegNum,
                                 SrNotGreaterThanBuf, SrMustBeNonNeg, SrMustBeNonNegNonZero}) {
                const auto& b = graph.bodies[r];
                require(b.fn.code.size() == 3 && b.fn.code[0].op == 0x72 && b.fn.code[1].op == 0x28 &&
                        b.edges[1].target == SrGetResource && b.fn.code[2].op == 0x2a,
                        "unexpected SR getter IL in BufferedStream");
                const auto& key = b.edges[0].text;
                graph.resources.emplace(key, linked_resource(core, key));
            }
        }

        void verify_all();
    };

    struct Execution {
        const CoreGraph& graph;
        Bytes* bytes = nullptr;
        StringPool* strings = nullptr;
        Runtime* runtime = nullptr;
        const Host* host = nullptr;
        const interp::Options* options = nullptr;
        Fault* fault = nullptr;
        bool verify = false;
        interp::Result result{};
        Fault pending_error{};
        Word pending_span{};

        struct Frame {
            bool reached = false;
            size_t top = 0;
            std::array<Word, 12> stack{};
            std::array<Word, 6> args{};
            std::array<Word, 8> locals{};
        };

        struct PendingFinally {
            size_t clause_index = 0;
            size_t resume_pc = 0;
            bool unwinding = false;
            interp::Result saved_result{};
            Fault saved_error{};
        };

        void fail_at(uint32_t status, const Method& method, uint32_t il, const char* reason) {
            if (result.status) return;
            result.status = status;
            result.method = &method;
            result.image = graph.image;
            result.il_offset = il;
            result.reason = reason;
        }

        void emit(const Method& caller, const Instruction& site, const Method& callee, const char* kind) {
            if (!verify && host && host->on_event) host->on_event(caller, site, callee, kind);
        }

        Instance& instance(uint64_t ref, const Method& caller, uint32_t il) {
            const uint32_t id = unpack_stream(ref);
            const auto found = runtime->instances.find(id);
            if (is_object_stream(ref) || found == runtime->instances.end()) {
                fail_at(3, caller, il, "invalid linked BufferedStream instance");
                static Instance dummy{};
                return dummy;
            }
            return found->second;
        }

        uint8_t read_buf_byte(uint8_t kind, uint32_t handle, uint32_t offset) const {
            if (kind == BufStackBlock) return host->read_stack(handle, offset);
            return bytes->read(handle, offset);
        }

        void write_buf_byte(uint8_t kind, uint32_t handle, uint32_t offset, uint8_t v) const {
            if (kind == BufStackBlock) host->write_stack(handle, offset, v);
            else bytes->write(handle, offset, v);
        }

        uint32_t buf_size(uint8_t kind, uint32_t handle) const {
            if (!handle) return 0u;
            if (kind == BufStackBlock) return host->stack_size(handle);
            return bytes->size(handle);
        }

        Word read_field(FieldId fid, const Word& obj, const Method& caller, uint32_t il, Role role) {
            switch (fid) {
            case BsStream:
                if (verify) return {Tag::Stream, 1u};
                return {Tag::Stream, instance(obj.value, caller, il).stream};
            case BsBuffer:
                if (verify) return {Tag::ByteArray, 1u, 0, 0, BufByteArray};
                return {Tag::ByteArray, instance(obj.value, caller, il).buffer, 0, 0, BufByteArray};
            case BsBufferSize:
                if (verify) return {Tag::I32, 0u};
                return {Tag::I32, static_cast<uint32_t>(instance(obj.value, caller, il).buffer_size)};
            case BsReadPos:
                if (verify) return {Tag::I32, 0u};
                return {Tag::I32, static_cast<uint32_t>(instance(obj.value, caller, il).read_pos)};
            case BsReadLen:
                if (verify) return {Tag::I32, 0u};
                return {Tag::I32, static_cast<uint32_t>(instance(obj.value, caller, il).read_len)};
            case BsWritePos:
                if (verify) return {Tag::I32, 0u};
                return {Tag::I32, static_cast<uint32_t>(instance(obj.value, caller, il).write_pos)};
            case RawArrLength:
                if (verify) return {Tag::I32, 0u};
                return {Tag::I32, obj.value ? bytes->size(static_cast<uint32_t>(obj.value)) : 0u};
            case SpanRef:
            case RoSpanRef:
                return {Tag::Byref, obj.value, obj.extra, 1u, obj.kind, false};
            case SpanLen:
            case RoSpanLen:
                return {Tag::I32, obj.size};
            case MtFlags:
                if (obj.value == id_byte_type)
                    return {Tag::I32, 262144u, 0, 0, BufNone, true};
                return {Tag::I32, 0u, 0, 0, BufNone, true};
            case MtAux:
                return {Tag::AuxPtr, obj.value};
            case HandleType:
                return {Tag::TypeObject, obj.value, 0, 0, BufNone, obj.known};
            case RtHandle:
                return {Tag::Native, obj.value, 0, 0, BufNone, obj.known};
            case NativeAddr:
                return {role == ThAsMethodTable ? Tag::MethodTablePtr : Tag::Native,
                        obj.value, 0, 0, BufNone, obj.known};
            default:
                fail_at(3, caller, il, "unsupported BufferedStream ldfld");
                return {};
            }
        }

        void write_field(FieldId fid, const Word& obj, const Word& val, const Method& caller, uint32_t il) {
            if (verify) return;
            switch (fid) {
            case BsStream:
                instance(obj.value, caller, il).stream = val.value;
                return;
            case BsBuffer:
                instance(obj.value, caller, il).buffer = static_cast<uint32_t>(val.value);
                return;
            case BsBufferSize:
                instance(obj.value, caller, il).buffer_size = interp::signed_bits(static_cast<uint32_t>(val.value));
                return;
            case BsReadPos:
                instance(obj.value, caller, il).read_pos = interp::signed_bits(static_cast<uint32_t>(val.value));
                return;
            case BsReadLen:
                instance(obj.value, caller, il).read_len = interp::signed_bits(static_cast<uint32_t>(val.value));
                return;
            case BsWritePos:
                instance(obj.value, caller, il).write_pos = interp::signed_bits(static_cast<uint32_t>(val.value));
                return;
            case SpanRef:
                pending_span.tag = Tag::SpanVal;
                pending_span.value = val.value;
                pending_span.extra = val.extra;
                pending_span.kind = val.kind;
                return;
            case SpanLen:
                pending_span.tag = Tag::SpanVal;
                pending_span.size = static_cast<uint32_t>(val.value);
                return;
            case RoSpanRef:
                pending_span.tag = Tag::RoSpanVal;
                pending_span.value = val.value;
                pending_span.extra = val.extra;
                pending_span.kind = val.kind;
                return;
            case RoSpanLen:
                pending_span.tag = Tag::RoSpanVal;
                pending_span.size = static_cast<uint32_t>(val.value);
                return;
            case NativeAddr:
                if (obj.ref_ptr) {
                    obj.ref_ptr->tag = Tag::NativeHandleVal;
                    obj.ref_ptr->value = val.value;
                }
                return;
            default:
                fail_at(3, caller, il, "unsupported BufferedStream stfld");
                return;
            }
        }

        Word invoke_service(Role target_role, const std::array<Word, 6>& args,
                            const Method& caller, const Instruction& site) {
            switch (target_role) {
            case GetMethodTable:
                if (args[0].tag == Tag::ByteArray) return {Tag::MethodTablePtr, id_byte_array};
                return {Tag::MethodTablePtr, id_stream_obj, static_cast<uint32_t>(args[0].value),
                        static_cast<uint32_t>(args[0].value >> 32)};
            case UnsafeAsObj:
                return args[0];
            case UnsafeAsRef:
                return args[0];
            case UnsafeAsPointer:
                return {Tag::ClassPtr, args[0].value, args[0].extra, args[0].size, args[0].kind, args[0].known};
            case UnsafeAddNInt:
            case UnsafeAddByteOffset: {
                Word out = args[0];
                const int64_t next = static_cast<int64_t>(out.value) + static_cast<int64_t>(args[1].value);
                if (next < 0) {
                    fail_at(3, caller, site.il, "negative BufferedStream Unsafe.Add");
                    return {};
                }
                out.value = static_cast<uint64_t>(next);
                return out;
            }
            case MmArrayDataRefGeneric:
            case MmArrayDataRefArray:
                return {Tag::Byref, 0u, static_cast<uint32_t>(args[0].value), 1u, BufByteArray};
            case RhHasRefs:
                return {Tag::I32, 0u, 0, 0, BufNone, true};
            case ShMemmove: {
                const Word& dst = args[0];
                const Word& src = args[1];
                const uint64_t count = args[2].value;
                if (!count) return {};
                const uint32_t s_len = buf_size(src.kind, src.extra);
                const uint32_t d_len = buf_size(dst.kind, dst.extra);
                if (src.value > s_len || count > s_len - src.value ||
                    dst.value > d_len || count > d_len - dst.value || count > (4u * 1024u * 1024u)) {
                    fail_at(3, caller, site.il, "BufferedStream Memmove out of bounds");
                    return {};
                }
                std::vector<uint8_t> tmp(static_cast<size_t>(count));
                for (size_t i = 0; i < tmp.size(); ++i)
                    tmp[i] = read_buf_byte(src.kind, src.extra, static_cast<uint32_t>(src.value + i));
                for (size_t i = 0; i < tmp.size(); ++i)
                    write_buf_byte(dst.kind, dst.extra, static_cast<uint32_t>(dst.value + i), tmp[i]);
                return {};
            }
            case PoolGetShared:
                return {Tag::Pool, 1u};
            case PoolRent: {
                const int32_t len = interp::signed_bits(static_cast<uint32_t>(args[1].value));
                if (len < 0) {
                    fail_at(6, caller, site.il, "System.ArgumentOutOfRangeException");
                    return {};
                }
                return {Tag::ByteArray, bytes->create(len), 0, 0, BufByteArray};
            }
            case PoolReturn:
                return {};
            case MemberInfoGetName: {
                const uint64_t sref = (uint64_t{args[0].size} << 32) | uint64_t{args[0].extra};
                const auto name = host && host->stream_name ? host->stream_name(sref) : std::u16string(u"Stream");
                return {Tag::Text, strings->create(name)};
            }
            case SrGetResource: {
                const auto key = strings->text(static_cast<uint32_t>(args[0].value));
                const auto found = graph.resources.find(key);
                if (found == graph.resources.end()) {
                    fail_at(5, caller, site.il, "unverified CoreLib BufferedStream resource key");
                    return {};
                }
                return {Tag::Text, strings->create(found->second)};
            }
            case SrFormat1: {
                const auto& fmt = strings->text(static_cast<uint32_t>(args[0].value));
                const auto& first = strings->text(static_cast<uint32_t>(args[1].value));
                // Replace "{0}" with first parameter (matches String.Format(fmt, p1) for SR.Format).
                std::u16string out;
                size_t pos = 0;
                for (;;) {
                    const size_t hit = fmt.find(u"{0}", pos);
                    if (hit == std::u16string::npos) {
                        out.append(fmt, pos, fmt.size() - pos);
                        break;
                    }
                    out.append(fmt, pos, hit - pos);
                    out.append(first);
                    pos = hit + 3;
                }
                return {Tag::Text, strings->create(out)};
            }
            case SrFormat2: {
                const auto& fmt = strings->text(static_cast<uint32_t>(args[0].value));
                const auto& first = strings->text(static_cast<uint32_t>(args[1].value));
                return {Tag::Text, strings->create(linked_format(fmt, first, 8, args[2].value, nullptr))};
            }
            case ArgNullCtor: {
                pending_error = {};
                pending_error.reason = "System.ArgumentNullException";
                if (args[0].value) pending_error.parameter = strings->text(static_cast<uint32_t>(args[0].value));
                pending_error.hresult = 0x80004003u;
                pending_error.arity = 1;
                return {Tag::ErrorObj, 1u};
            }
            case ArgRangeCtor0: {
                pending_error = {};
                pending_error.reason = "System.ArgumentOutOfRangeException";
                pending_error.hresult = 0x80131502u;
                pending_error.arity = 0;
                return {Tag::ErrorObj, 1u};
            }
            case ArgRangeCtor2: {
                pending_error = {};
                pending_error.reason = "System.ArgumentOutOfRangeException";
                if (args[0].value) pending_error.parameter = strings->text(static_cast<uint32_t>(args[0].value));
                if (args[1].value) pending_error.message = strings->text(static_cast<uint32_t>(args[1].value));
                pending_error.hresult = 0x80131502u;
                pending_error.arity = 2;
                return {Tag::ErrorObj, 1u};
            }
            case ArgRangeCtor3: {
                pending_error = {};
                pending_error.reason = "System.ArgumentOutOfRangeException";
                if (args[0].value) pending_error.parameter = strings->text(static_cast<uint32_t>(args[0].value));
                pending_error.actual = interp::signed_bits(static_cast<uint32_t>(args[1].value));
                pending_error.has_actual = true;
                if (args[2].value) pending_error.message = strings->text(static_cast<uint32_t>(args[2].value));
                pending_error.hresult = 0x80131502u;
                pending_error.arity = 3;
                return {Tag::ErrorObj, 1u};
            }
            case ArgExCtor1: {
                pending_error = {};
                pending_error.reason = "System.ArgumentException";
                if (args[0].value) pending_error.message = strings->text(static_cast<uint32_t>(args[0].value));
                pending_error.hresult = 0x80070057u;
                pending_error.arity = 1;
                return {Tag::ErrorObj, 1u};
            }
            case ArgExCtor2: {
                pending_error = {};
                pending_error.reason = "System.ArgumentException";
                if (args[0].value) pending_error.message = strings->text(static_cast<uint32_t>(args[0].value));
                if (args[1].value) pending_error.parameter = strings->text(static_cast<uint32_t>(args[1].value));
                pending_error.hresult = 0x80070057u;
                pending_error.arity = 2;
                return {Tag::ErrorObj, 1u};
            }
            case ObjDispCtor: {
                pending_error = {};
                pending_error.reason = "System.ObjectDisposedException";
                if (args[0].value) pending_error.parameter = strings->text(static_cast<uint32_t>(args[0].value));
                if (args[1].value) pending_error.message = strings->text(static_cast<uint32_t>(args[1].value));
                pending_error.hresult = 0x80131622u;
                pending_error.arity = 2;
                return {Tag::ErrorObj, 1u};
            }
            case NotSupCtor: {
                pending_error = {};
                pending_error.reason = "System.NotSupportedException";
                if (args[0].value) pending_error.message = strings->text(static_cast<uint32_t>(args[0].value));
                pending_error.hresult = 0x80131515u;
                pending_error.arity = 1;
                return {Tag::ErrorObj, 1u};
            }
            case IoExCtor: {
                pending_error = {};
                pending_error.reason = "System.IO.IOException";
                if (args[0].value) pending_error.message = strings->text(static_cast<uint32_t>(args[0].value));
                pending_error.hresult = 0x80131620u;
                pending_error.arity = 1;
                return {Tag::ErrorObj, 1u};
            }
            case EofExCtor: {
                pending_error = {};
                pending_error.reason = "System.IO.EndOfStreamException";
                if (args[0].value) pending_error.message = strings->text(static_cast<uint32_t>(args[0].value));
                pending_error.hresult = 0x80070026u;
                pending_error.arity = 1;
                return {Tag::ErrorObj, 1u};
            }
            default:
                fail_at(5, caller, site.il, "unsupported BufferedStream service");
                return {};
            }
        }

        CallArgs pack_stream_args(StreamSlot slot, const std::array<Word, 6>& args) const {
            CallArgs out{};
            switch (slot) {
            case StreamSlot::SetPosition:
            case StreamSlot::SetLength:
                out.i0 = static_cast<int64_t>(args[1].value);
                break;
            case StreamSlot::Seek:
                out.i0 = static_cast<int64_t>(args[1].value);
                out.i1 = interp::signed_bits(static_cast<uint32_t>(args[2].value));
                break;
            case StreamSlot::ReadArray:
            case StreamSlot::WriteArray:
                out.arr = static_cast<uint32_t>(args[1].value);
                out.i0 = interp::signed_bits(static_cast<uint32_t>(args[2].value));
                out.i1 = interp::signed_bits(static_cast<uint32_t>(args[3].value));
                break;
            case StreamSlot::ReadSpan:
            case StreamSlot::WriteSpan:
                out.span = {args[1].extra, static_cast<uint32_t>(args[1].value), args[1].size,
                            args[1].kind == BufStackBlock};
                break;
            case StreamSlot::WriteByte:
            case StreamSlot::DisposeBool:
                out.i0 = interp::signed_bits(static_cast<uint32_t>(args[1].value));
                break;
            case StreamSlot::CopyToSized:
                out.stream = args[1].value;
                out.i0 = interp::signed_bits(static_cast<uint32_t>(args[2].value));
                break;
            default:
                break;
            }
            return out;
        }

        Word dispatch_stream_virtual(Role slot_role, const std::array<Word, 6>& call_args,
                                     const Method& caller, const Instruction& site, uint32_t depth) {
            StreamSlot slot{};
            Role bs_override = RoleCount;
            Role st_base = RoleCount;
            (void)is_stream_virtual_role(slot_role, slot, bs_override, st_base);
            const uint64_t recv = call_args[0].value;
            if (!recv) {
                fail_at(6, caller, site.il, "System.NullReferenceException");
                return {};
            }
            const auto& slot_method = *graph.bodies[slot_role].fn.method;
            const auto& slot_spec = rule(slot_role);

            // 1. Target is a linked BufferedStream -> execute CoreLib BufferedStream override directly.
            if (!is_object_stream(recv) && runtime->instances.count(unpack_stream(recv))) {
                const auto& target_method = *graph.bodies[bs_override].fn.method;
                emit(caller, site, target_method, "enter");
                const Word ret = execute_body(bs_override, call_args, depth + 1);
                if (result.status) {
                    if (result.status == 6) emit(caller, site, target_method, "unwind");
                    return {};
                }
                emit(caller, site, target_method, "return");
                return ret;
            }

            // 2. Target is a user-defined derived Stream subclass (Kind::Object).
            if (is_object_stream(recv)) {
                const uint32_t obj = unpack_stream(recv);
                if (host && host->has_override && host->has_override(obj, slot)) {
                    emit(caller, site, slot_method, "service");
                    CallResult cr{};
                    host->invoke_override(caller, site, slot_method, obj, slot, pack_stream_args(slot, call_args), cr);
                    if (cr.error_status) {
                        fail_at(cr.error_status, caller, site.il,
                                cr.error_reason ? cr.error_reason : "derived Stream error");
                        return {};
                    }
                    if (cr.threw) {
                        pending_error = cr.fault;
                        fail_at(6, caller, site.il, cr.fault.reason ? cr.fault.reason : "System.Exception");
                        return {};
                    }
                    if (slot_spec.result == Tag::I64) return {Tag::I64, static_cast<uint64_t>(cr.i64)};
                    if (slot_spec.result == Tag::I32) return {Tag::I32, static_cast<uint32_t>(cr.i64)};
                    return {};
                }
                // Not overridden on subclass -> execute CoreLib Stream base body if concrete.
                if (st_base != RoleCount) {
                    const auto& base_method = *graph.bodies[st_base].fn.method;
                    emit(caller, site, base_method, "enter");
                    const Word ret = execute_body(st_base, call_args, depth + 1);
                    if (result.status) {
                        if (result.status == 6) emit(caller, site, base_method, "unwind");
                        return {};
                    }
                    emit(caller, site, base_method, "return");
                    return ret;
                }
                fail_at(5, caller, site.il, "missing derived Stream override");
                return {};
            }

            // 3. Target is a built-in stream (MemoryStream, Stream.Null, etc.).
            // Run CoreLib Stream::Dispose / Close / CopyTo(Stream, int) IL so nested writes/disposals
            // to any destination stream (including BufferedStream or derived Stream) work uniformly.
            if (slot == StreamSlot::Dispose || slot == StreamSlot::Close || slot == StreamSlot::CopyToSized) {
                const auto& base_method = *graph.bodies[st_base].fn.method;
                emit(caller, site, base_method, "enter");
                const Word ret = execute_body(st_base, call_args, depth + 1);
                if (result.status) {
                    if (result.status == 6) emit(caller, site, base_method, "unwind");
                    return {};
                }
                emit(caller, site, base_method, "return");
                return ret;
            }
            emit(caller, site, slot_method, "service");
            CallResult cr{};
            host->invoke_builtin(unpack_stream(recv), slot, pack_stream_args(slot, call_args), cr);
            if (cr.error_status) {
                fail_at(cr.error_status, caller, site.il,
                        cr.error_reason ? cr.error_reason : "built-in Stream error");
                return {};
            }
            if (cr.threw) {
                pending_error = cr.fault;
                fail_at(6, caller, site.il, cr.fault.reason ? cr.fault.reason : "System.Exception");
                return {};
            }
            if (slot_spec.result == Tag::I64) return {Tag::I64, static_cast<uint64_t>(cr.i64)};
            if (slot_spec.result == Tag::I32) return {Tag::I32, static_cast<uint32_t>(cr.i64)};
            return {};
        }

        // Find innermost finally clause covering pc whose try block does not contain dest_pc (or any if dest_pc == SIZE_MAX).
        static bool find_enclosing_finally(const Body& body, size_t pc, size_t dest_pc,
                                           size_t min_clause_skip, size_t& out_idx) {
            bool found = false;
            size_t best_len = SIZE_MAX;
            for (size_t i = 0; i < body.finallies.size(); ++i) {
                if (i == min_clause_skip) continue;
                const auto& f = body.finallies[i];
                if (pc >= f.try_start && pc < f.try_end &&
                    (dest_pc == SIZE_MAX || dest_pc < f.try_start || dest_pc >= f.try_end)) {
                    const size_t len = f.try_end - f.try_start;
                    if (len < best_len) {
                        best_len = len;
                        out_idx = i;
                        found = true;
                    }
                }
            }
            return found;
        }

        Word execute_body(Role role, const std::array<Word, 6>& initial_args, uint32_t depth) {
            const auto& body = graph.bodies[role];
            const auto& fn = body.fn;
            const auto& method = *fn.method;
            const auto& code = fn.code;
            const auto& spec = rule(role);

            std::vector<Frame> incoming;
            std::vector<size_t> pending;
            std::vector<PendingFinally> finally_stack;
            Frame frame{};
            frame.reached = true;
            frame.args = initial_args;
            if (verify) {
                incoming.resize(code.size());
                incoming.at(0) = frame;
                pending.push_back(0);
            } else {
                if (depth > options->max_depth) {
                    fail_at(7, method, 0, "BufferedStream call depth");
                    return {};
                }
                if (options->on_enter) options->on_enter(options->user, method, depth);
            }

            const auto merge = [&](size_t target, const Frame& out) {
                require(target < incoming.size(), "BufferedStream branch out of range");
                auto& dest = incoming[target];
                if (!dest.reached) {
                    dest = out;
                    dest.reached = true;
                    pending.push_back(target);
                    return;
                }
                require(dest.top == out.top, "BufferedStream stack height mismatch");
                bool changed = false;
                for (size_t i = 0; i < dest.top; ++i) {
                    if (dest.stack[i].tag == Tag::Empty && out.stack[i].tag != Tag::Empty) {
                        dest.stack[i].tag = out.stack[i].tag;
                        dest.stack[i].known = false;
                        changed = true;
                        continue;
                    }
                    if (out.stack[i].tag == Tag::Empty && dest.stack[i].tag != Tag::Empty) {
                        if (dest.stack[i].known) {
                            dest.stack[i].known = false;
                            changed = true;
                        }
                        continue;
                    }
                    require(dest.stack[i].tag == out.stack[i].tag, "BufferedStream stack type mismatch");
                    if (dest.stack[i].known && (!out.stack[i].known || dest.stack[i].value != out.stack[i].value)) {
                        dest.stack[i].known = false;
                        changed = true;
                    }
                }
                for (size_t i = 0; i < dest.locals.size(); ++i) {
                    if (dest.locals[i].tag == Tag::Empty && out.locals[i].tag != Tag::Empty) {
                        dest.locals[i] = out.locals[i];
                        dest.locals[i].known = false;
                        changed = true;
                    } else if (dest.locals[i].tag != Tag::Empty && out.locals[i].tag != Tag::Empty) {
                        require(dest.locals[i].tag == out.locals[i].tag, "BufferedStream local type mismatch");
                        if (dest.locals[i].known && (!out.locals[i].known || dest.locals[i].value != out.locals[i].value)) {
                            dest.locals[i].known = false;
                            changed = true;
                        }
                    }
                }
                if (changed) pending.push_back(target);
            };

            const auto push = [&](Word w) {
                require(frame.top < frame.stack.size(), "BufferedStream stack overflow");
                frame.stack[frame.top++] = w;
            };
            const auto pop = [&](Tag expected) -> Word {
                require(frame.top, "BufferedStream stack underflow");
                const Word w = frame.stack[--frame.top];
                if (expected != Tag::Empty) {
                    require(w.tag == expected || w.tag == Tag::Empty, "BufferedStream operand type mismatch");
                }
                return w;
            };
            const auto pop_any = [&]() -> Word {
                require(frame.top, "BufferedStream stack underflow");
                return frame.stack[--frame.top];
            };

            size_t pc = 0;
            size_t returns = 0;
            size_t throws = 0;
            std::vector<bool> finally_seeded(body.finallies.size(), false);

            const auto handle_runtime_fault = [&](size_t fault_pc) -> bool {
                if (result.status != 6) return false;
                size_t clause_idx = 0;
                if (!find_enclosing_finally(body, fault_pc, SIZE_MAX, SIZE_MAX, clause_idx)) return false;
                PendingFinally pf{};
                pf.clause_index = clause_idx;
                pf.resume_pc = SIZE_MAX;
                pf.unwinding = true;
                pf.saved_result = result;
                pf.saved_error = pending_error;
                finally_stack.push_back(pf);
                result.status = 0;
                result.reason = nullptr;
                frame.top = 0;
                pc = body.finallies[clause_idx].handler_start;
                return true;
            };

            while (verify ? !pending.empty() : pc < code.size()) {
                if (verify) {
                    pc = pending.back();
                    pending.pop_back();
                    frame = incoming[pc];
                    // Seed any finally handlers whose try block covers this reachable pc.
                    for (size_t fi = 0; fi < body.finallies.size(); ++fi) {
                        const auto& f = body.finallies[fi];
                        if (pc >= f.try_start && pc < f.try_end) {
                            Frame h = frame;
                            h.top = 0;
                            merge(f.handler_start, h);
                            finally_seeded[fi] = true;
                        }
                    }
                } else {
                    if (result.steps >= options->budget) {
                        fail_at(7, method, code[pc].il, "BufferedStream execution limit");
                        return {};
                    }
                    ++result.steps;
                }

                const auto& ins = code[pc];
                const auto& edge = body.edges[pc];
                const size_t next_pc = pc + 1;
                bool fallthrough = true;
                bool jumped = false;

                const auto branch = [&](bool known, bool take) {
                    if (verify) {
                        if (!known || take) merge(ins.target, frame);
                        if (!known || !take) merge(next_pc, frame);
                        fallthrough = false;
                    } else if (take) {
                        if (ins.target <= pc && options->on_safepoint) {
                            const ir::Instruction poll{ir::Op::Bge, ins.il, 0, 0, 0,
                                                       static_cast<uint32_t>(ins.target)};
                            options->on_safepoint(options->user, method, poll, depth);
                        }
                        pc = ins.target;
                        jumped = true;
                    }
                };

                switch (ins.op) {
                case 0x00: break;
                case 0x02: case 0x03: case 0x04: case 0x05:
                    push(frame.args.at(ins.op - 0x02));
                    break;
                case 0x0e:
                    push(frame.args.at(ins.operand));
                    break;
                case 0x0f: {
                    Word& target_arg = frame.args.at(ins.operand);
                    Word w = target_arg;
                    w.slot = static_cast<uint8_t>(ins.operand);
                    w.ref_ptr = &target_arg;
                    if (w.tag == Tag::SpanVal) w.tag = Tag::SpanAddr;
                    else if (w.tag == Tag::RoSpanVal) w.tag = Tag::RoSpanAddr;
                    else if (w.tag == Tag::I32) w.tag = Tag::I32Addr;
                    else if (w.tag == Tag::TypeHandleVal) {}
                    else require(false, "unsupported BufferedStream ldarga.s");
                    push(w);
                    break;
                }
                case 0x10: {
                    const Word w = pop(frame.args.at(ins.operand).tag);
                    frame.args.at(ins.operand) = w;
                    break;
                }
                case 0x06: case 0x07: case 0x08: case 0x09:
                    push(frame.locals.at(ins.op - 0x06));
                    break;
                case 0x11:
                    push(frame.locals.at(ins.operand));
                    break;
                case 0x0a: case 0x0b: case 0x0c: case 0x0d:
                    frame.locals.at(ins.op - 0x0a) = pop_any();
                    break;
                case 0x13:
                    frame.locals.at(ins.operand) = pop_any();
                    break;
                case 0x12: {
                    Word& target_loc = frame.locals.at(ins.operand);
                    Word w = target_loc;
                    w.slot = static_cast<uint8_t>(ins.operand);
                    w.ref_ptr = &target_loc;
                    if (w.tag == Tag::SpanVal) w.tag = Tag::SpanAddr;
                    else if (w.tag == Tag::RoSpanVal) w.tag = Tag::RoSpanAddr;
                    else if (w.tag == Tag::NativeHandleVal || role == RtIsValueTypeImpl)
                        w.tag = Tag::NativeHandleAddr;
                    else require(false, "unsupported BufferedStream ldloca.s");
                    push(w);
                    break;
                }
                case 0x14:
                    push({Tag::Empty, 0u, 0, 0, BufNone, true});
                    break;
                case 0x15: case 0x16: case 0x17: case 0x18: case 0x19:
                case 0x1a: case 0x1b: case 0x1c: case 0x1d: case 0x1e:
                    push({Tag::I32, static_cast<uint32_t>(static_cast<int32_t>(ins.op) - 0x16),
                          0, 0, BufNone, true});
                    break;
                case 0x1f: case 0x20:
                    push({Tag::I32, ins.operand, 0, 0, BufNone, true});
                    break;
                case 0x25:
                    require(frame.top > 0, "BufferedStream dup underflow");
                    push(frame.stack[frame.top - 1]);
                    break;
                case 0x26:
                    (void)pop_any();
                    break;
                case 0x2b: case 0x38:
                    branch(true, true);
                    break;
                case 0x2c: case 0x39: case 0x2d: case 0x3a: {
                    const Word v = pop_any();
                    const bool nonzero = v.value != 0;
                    const bool take = (ins.op == 0x2c || ins.op == 0x39) ? !nonzero : nonzero;
                    branch(v.known, take);
                    break;
                }
                case 0x45: {
                    const Word idx_w = pop(Tag::I32);
                    if (verify) {
                        for (const size_t t_pc : edge.switch_targets) merge(t_pc, frame);
                        merge(next_pc, frame);
                        fallthrough = false;
                    } else {
                        const uint32_t idx = static_cast<uint32_t>(idx_w.value);
                        if (idx < edge.switch_targets.size()) {
                            pc = edge.switch_targets[idx];
                            jumped = true;
                        }
                    }
                    break;
                }
                case 0x2e: case 0x3b: case 0x2f: case 0x3c: case 0x30: case 0x3d:
                case 0x31: case 0x3e: case 0x32: case 0x3f:
                case 0x33: case 0x40: case 0x34: case 0x41: case 0x35: case 0x42:
                case 0x36: case 0x43: case 0x37: case 0x44: {
                    const Word r = pop_any();
                    const Word l = pop_any();
                    const Tag cmp_tag = l.tag != Tag::Empty ? l.tag : r.tag;
                    require(l.tag == r.tag || l.tag == Tag::Empty || r.tag == Tag::Empty,
                            "BufferedStream branch operand mismatch");
                    bool take = false;
                    const bool known = l.known && r.known;
                    if (cmp_tag == Tag::I32) {
                        const int32_t a = interp::signed_bits(static_cast<uint32_t>(l.value));
                        const int32_t b = interp::signed_bits(static_cast<uint32_t>(r.value));
                        const uint32_t ua = static_cast<uint32_t>(l.value);
                        const uint32_t ub = static_cast<uint32_t>(r.value);
                        switch (ins.op) {
                        case 0x2e: case 0x3b: take = a == b; break;
                        case 0x2f: case 0x3c: take = a >= b; break;
                        case 0x30: case 0x3d: take = a > b; break;
                        case 0x31: case 0x3e: take = a <= b; break;
                        case 0x32: case 0x3f: take = a < b; break;
                        case 0x33: case 0x40: take = ua != ub; break;
                        case 0x34: case 0x41: take = ua >= ub; break;
                        case 0x35: case 0x42: take = ua > ub; break;
                        case 0x36: case 0x43: take = ua <= ub; break;
                        case 0x37: case 0x44: take = ua < ub; break;
                        default: break;
                        }
                    } else if (cmp_tag == Tag::I64) {
                        const int64_t a = static_cast<int64_t>(l.value);
                        const int64_t b = static_cast<int64_t>(r.value);
                        const uint64_t ua = l.value, ub = r.value;
                        switch (ins.op) {
                        case 0x2e: case 0x3b: take = a == b; break;
                        case 0x2f: case 0x3c: take = a >= b; break;
                        case 0x30: case 0x3d: take = a > b; break;
                        case 0x31: case 0x3e: take = a <= b; break;
                        case 0x32: case 0x3f: take = a < b; break;
                        case 0x33: case 0x40: take = ua != ub; break;
                        case 0x34: case 0x41: take = ua >= ub; break;
                        case 0x35: case 0x42: take = ua > ub; break;
                        case 0x36: case 0x43: take = ua <= ub; break;
                        case 0x37: case 0x44: take = ua < ub; break;
                        default: break;
                        }
                    } else if (cmp_tag == Tag::Native || cmp_tag == Tag::TypeObject ||
                               cmp_tag == Tag::ByteArray || cmp_tag == Tag::Stream ||
                               cmp_tag == Tag::Text || cmp_tag == Tag::MethodTablePtr ||
                               cmp_tag == Tag::Empty) {
                        const uint64_t ua = l.value, ub = r.value;
                        switch (ins.op) {
                        case 0x2e: case 0x3b: take = ua == ub; break;
                        case 0x33: case 0x40: take = ua != ub; break;
                        case 0x34: case 0x41: take = ua >= ub; break;
                        case 0x35: case 0x42: take = ua > ub; break;
                        case 0x36: case 0x43: take = ua <= ub; break;
                        case 0x37: case 0x44: take = ua < ub; break;
                        default: require(false, "unsupported BufferedStream ref branch"); break;
                        }
                    } else {
                        require(false, "unsupported BufferedStream branch tag");
                    }
                    branch(known, take);
                    break;
                }
                case 0x4a: {
                    const Word addr = pop(Tag::I32Addr);
                    const uint32_t v = (!verify && addr.ref_ptr) ? static_cast<uint32_t>(addr.ref_ptr->value) : 0u;
                    push({Tag::I32, v});
                    break;
                }
                case 0x54: {
                    const Word val = pop(Tag::I32);
                    const Word addr = pop(Tag::I32Addr);
                    if (!verify && addr.ref_ptr) addr.ref_ptr->value = static_cast<uint32_t>(val.value);
                    break;
                }
                case 0x50: {
                    const Word ptr = pop(Tag::ClassPtr);
                    push({Tag::TypeObject, ptr.value, ptr.extra, ptr.size, BufNone, ptr.known});
                    break;
                }
                case 0x58: {
                    const Word r = pop_any();
                    const Word l = pop_any();
                    require(l.tag == r.tag && (l.tag == Tag::I32 || l.tag == Tag::I64 || l.tag == Tag::Native),
                            "BufferedStream add mismatch");
                    if (l.tag == Tag::I32) {
                        push({Tag::I32, static_cast<uint32_t>(l.value) + static_cast<uint32_t>(r.value),
                              0, 0, BufNone, l.known && r.known});
                    } else {
                        push({l.tag, l.value + r.value, 0, 0, BufNone, l.known && r.known});
                    }
                    break;
                }
                case 0xd6: {
                    const Word r = pop_any();
                    const Word l = pop_any();
                    require(l.tag == r.tag && (l.tag == Tag::I32 || l.tag == Tag::I64),
                            "BufferedStream add.ovf mismatch");
                    if (l.tag == Tag::I32) {
                        const int64_t sum = int64_t{interp::signed_bits(static_cast<uint32_t>(l.value))} +
                                            int64_t{interp::signed_bits(static_cast<uint32_t>(r.value))};
                        if (!verify && (sum < INT32_MIN || sum > INT32_MAX)) {
                            pending_error = {};
                            pending_error.reason = "System.OverflowException";
                            fail_at(6, method, ins.il, "System.OverflowException");
                            if (handle_runtime_fault(pc)) { jumped = true; break; }
                            return {};
                        }
                        push({Tag::I32, static_cast<uint32_t>(static_cast<int32_t>(sum)),
                              0, 0, BufNone, l.known && r.known});
                    } else {
                        const int64_t a = static_cast<int64_t>(l.value);
                        const int64_t b = static_cast<int64_t>(r.value);
                        const bool ovf = (b > 0 && a > INT64_MAX - b) || (b < 0 && a < INT64_MIN - b);
                        if (!verify && ovf) {
                            pending_error = {};
                            pending_error.reason = "System.OverflowException";
                            fail_at(6, method, ins.il, "System.OverflowException");
                            if (handle_runtime_fault(pc)) { jumped = true; break; }
                            return {};
                        }
                        push({Tag::I64, static_cast<uint64_t>(a + b), 0, 0, BufNone, l.known && r.known});
                    }
                    break;
                }
                case 0x59: {
                    const Word r = pop_any();
                    const Word l = pop_any();
                    require(l.tag == r.tag && (l.tag == Tag::I32 || l.tag == Tag::I64),
                            "BufferedStream sub mismatch");
                    if (l.tag == Tag::I32) {
                        push({Tag::I32, static_cast<uint32_t>(l.value) - static_cast<uint32_t>(r.value),
                              0, 0, BufNone, l.known && r.known});
                    } else {
                        push({Tag::I64, l.value - r.value, 0, 0, BufNone, l.known && r.known});
                    }
                    break;
                }
                case 0x5a: {
                    const Word r = pop(Tag::Native);
                    const Word l = pop(Tag::Native);
                    push({Tag::Native, l.value * r.value, 0, 0, BufNone, l.known && r.known});
                    break;
                }
                case 0x5f: {
                    const Word r = pop_any();
                    const Word l = pop_any();
                    require(l.tag == r.tag && (l.tag == Tag::I32 || l.tag == Tag::Native),
                            "BufferedStream and mismatch");
                    push({l.tag, l.tag == Tag::I32 ? static_cast<uint32_t>(l.value & r.value) : (l.value & r.value),
                          0, 0, BufNone, l.known && r.known});
                    break;
                }
                case 0x69: {
                    const Word v = pop_any();
                    require(v.tag == Tag::I32 || v.tag == Tag::I64 || v.tag == Tag::Native,
                            "bad BufferedStream conv.i4");
                    push({Tag::I32, static_cast<uint32_t>(v.value), 0, 0, BufNone, v.known});
                    break;
                }
                case 0x6a: {
                    const Word v = pop(Tag::I32);
                    const int64_t wide = static_cast<int64_t>(interp::signed_bits(static_cast<uint32_t>(v.value)));
                    push({Tag::I64, static_cast<uint64_t>(wide), 0, 0, BufNone, v.known});
                    break;
                }
                case 0x6e: {
                    const Word v = pop(Tag::I32);
                    push({Tag::I64, static_cast<uint64_t>(static_cast<uint32_t>(v.value)),
                          0, 0, BufNone, v.known});
                    break;
                }
                case 0xb8: {
                    // conv.ovf.u4 (checked int32 -> uint32)
                    const Word v = pop(Tag::I32);
                    const int32_t s = interp::signed_bits(static_cast<uint32_t>(v.value));
                    if (!verify && s < 0) {
                        pending_error = {};
                        pending_error.reason = "System.OverflowException";
                        fail_at(6, method, ins.il, "System.OverflowException");
                        if (handle_runtime_fault(pc)) { jumped = true; break; }
                        return {};
                    }
                    push({Tag::I32, static_cast<uint32_t>(s), 0, 0, BufNone, v.known});
                    break;
                }
                case 0xd3: {
                    const Word v = pop(Tag::I32);
                    const int64_t wide = static_cast<int64_t>(interp::signed_bits(static_cast<uint32_t>(v.value)));
                    push({Tag::Native, static_cast<uint64_t>(wide), 0, 0, BufNone, v.known});
                    break;
                }
                case 0xe0: {
                    const Word v = pop(Tag::I32);
                    push({Tag::Native, static_cast<uint64_t>(static_cast<uint32_t>(v.value)),
                          0, 0, BufNone, v.known});
                    break;
                }
                case 0xfe01: {
                    const Word r = pop_any();
                    const Word l = pop_any();
                    require(l.tag == r.tag || l.tag == Tag::Empty || r.tag == Tag::Empty,
                            "BufferedStream ceq mismatch");
                    const bool eq = l.tag == Tag::I32
                        ? static_cast<uint32_t>(l.value) == static_cast<uint32_t>(r.value)
                        : l.value == r.value;
                    push({Tag::I32, eq ? 1u : 0u, 0, 0, BufNone, l.known && r.known});
                    break;
                }
                case 0xfe03: {
                    const Word r = pop_any();
                    const Word l = pop_any();
                    require(l.tag == r.tag && (l.tag == Tag::I32 || l.tag == Tag::Native),
                            "BufferedStream cgt.un mismatch");
                    const bool gt = l.tag == Tag::I32
                        ? static_cast<uint32_t>(l.value) > static_cast<uint32_t>(r.value)
                        : l.value > r.value;
                    push({Tag::I32, gt ? 1u : 0u, 0, 0, BufNone, l.known && r.known});
                    break;
                }
                case 0xfe04: {
                    const Word r = pop_any();
                    const Word l = pop_any();
                    require(l.tag == r.tag && (l.tag == Tag::I32 || l.tag == Tag::I64),
                            "BufferedStream clt mismatch");
                    bool lt = false;
                    if (l.tag == Tag::I32) {
                        lt = interp::signed_bits(static_cast<uint32_t>(l.value)) <
                             interp::signed_bits(static_cast<uint32_t>(r.value));
                    } else {
                        lt = static_cast<int64_t>(l.value) < static_cast<int64_t>(r.value);
                    }
                    push({Tag::I32, lt ? 1u : 0u, 0, 0, BufNone, l.known && r.known});
                    break;
                }
                case 0x72:
                    push({Tag::Text, verify ? 1u : strings->create(edge.text)});
                    break;
                case 0x75: {
                    const Word obj = pop(Tag::TypeObject);
                    push(obj);
                    break;
                }
                case 0x7b: {
                    const Word obj = pop_any();
                    const Word val = read_field(edge.field, obj, method, ins.il, role);
                    if (!verify && result.status) return {};
                    push(val);
                    break;
                }
                case 0x7c: {
                    const Word obj = pop_any();
                    require(edge.field == AuxExposedRaw, "unsupported BufferedStream ldflda");
                    push({Tag::RawClassSlot, obj.value, obj.extra, obj.size, BufNone, obj.known});
                    break;
                }
                case 0x7d: {
                    const Word val = pop_any();
                    const Word obj = pop_any();
                    write_field(edge.field, obj, val, method, ins.il);
                    if (!verify && result.status) return {};
                    break;
                }
                case 0x8c: {
                    const Word v = pop(Tag::I32);
                    push({Tag::BoxI32, v.value, 0, 0, BufNone, v.known});
                    break;
                }
                case 0x8d: {
                    const Word len_w = pop(Tag::I32);
                    const int32_t len = interp::signed_bits(static_cast<uint32_t>(len_w.value));
                    if (verify) {
                        push({Tag::ByteArray, 1u, 0, 0, BufByteArray});
                    } else {
                        if (len < 0) {
                            pending_error = {};
                            pending_error.reason = "System.OverflowException";
                            fail_at(6, method, ins.il, "System.OverflowException");
                            if (handle_runtime_fault(pc)) { jumped = true; break; }
                            return {};
                        }
                        push({Tag::ByteArray, bytes->create(len), 0, 0, BufByteArray});
                    }
                    break;
                }
                case 0x8e: {
                    const Word arr = pop(Tag::ByteArray);
                    const uint32_t len = verify ? 0u : bytes->size(static_cast<uint32_t>(arr.value));
                    push({Tag::Native, len});
                    break;
                }
                case 0x91: {
                    const Word idx_w = pop(Tag::I32);
                    const Word arr = pop(Tag::ByteArray);
                    uint8_t bval = 0;
                    if (!verify) {
                        const uint32_t idx = static_cast<uint32_t>(idx_w.value);
                        if (!arr.value) {
                            fail_at(6, method, ins.il, "System.NullReferenceException");
                            if (handle_runtime_fault(pc)) { jumped = true; break; }
                            return {};
                        }
                        if (idx >= bytes->size(static_cast<uint32_t>(arr.value))) {
                            fail_at(6, method, ins.il, "System.IndexOutOfRangeException");
                            if (handle_runtime_fault(pc)) { jumped = true; break; }
                            return {};
                        }
                        bval = bytes->read(static_cast<uint32_t>(arr.value), idx);
                    }
                    push({Tag::I32, bval});
                    break;
                }
                case 0x9c: {
                    const Word val_w = pop(Tag::I32);
                    const Word idx_w = pop(Tag::I32);
                    const Word arr = pop(Tag::ByteArray);
                    if (!verify) {
                        const uint32_t idx = static_cast<uint32_t>(idx_w.value);
                        if (!arr.value) {
                            fail_at(6, method, ins.il, "System.NullReferenceException");
                            if (handle_runtime_fault(pc)) { jumped = true; break; }
                            return {};
                        }
                        if (idx >= bytes->size(static_cast<uint32_t>(arr.value))) {
                            fail_at(6, method, ins.il, "System.IndexOutOfRangeException");
                            if (handle_runtime_fault(pc)) { jumped = true; break; }
                            return {};
                        }
                        bytes->write(static_cast<uint32_t>(arr.value), idx, static_cast<uint8_t>(val_w.value));
                    }
                    break;
                }
                case 0xd0:
                    push({Tag::TypeHandleVal, edge.token_id, 0, 0, BufNone, true});
                    break;
                case 0xfe15: {
                    const Word addr = pop_any();
                    require(addr.tag == Tag::SpanAddr || addr.tag == Tag::RoSpanAddr, "bad BufferedStream initobj");
                    pending_span = {addr.tag == Tag::SpanAddr ? Tag::SpanVal : Tag::RoSpanVal, 0u, 0u, 0u, BufNone};
                    break;
                }
                case 0xfe1c:
                    push({Tag::I32, 1u, 0, 0, BufNone, true});
                    break;
                case 0xdd: case 0xde: {
                    frame.top = 0;
                    if (verify) {
                        merge(ins.target, frame);
                        fallthrough = false;
                    } else {
                        size_t clause_idx = 0;
                        if (find_enclosing_finally(body, pc, ins.target, SIZE_MAX, clause_idx)) {
                            PendingFinally pf{};
                            pf.clause_index = clause_idx;
                            pf.resume_pc = ins.target;
                            pf.unwinding = false;
                            finally_stack.push_back(pf);
                            pc = body.finallies[clause_idx].handler_start;
                        } else {
                            pc = ins.target;
                        }
                        jumped = true;
                    }
                    break;
                }
                case 0xdc: {
                    require(!frame.top, "non-empty stack at BufferedStream endfinally");
                    if (verify) {
                        fallthrough = false;
                    } else {
                        require(!finally_stack.empty(), "BufferedStream endfinally without active finally");
                        const PendingFinally done = finally_stack.back();
                        finally_stack.pop_back();
                        const size_t outer_ref_pc = body.finallies[done.clause_index].try_start;
                        size_t next_clause = 0;
                        if (done.unwinding) {
                            if (find_enclosing_finally(body, outer_ref_pc, SIZE_MAX, done.clause_index, next_clause)) {
                                PendingFinally pf = done;
                                pf.clause_index = next_clause;
                                finally_stack.push_back(pf);
                                pc = body.finallies[next_clause].handler_start;
                                jumped = true;
                            } else {
                                result = done.saved_result;
                                pending_error = done.saved_error;
                                if (fault) *fault = pending_error;
                                return {};
                            }
                        } else {
                            if (find_enclosing_finally(body, outer_ref_pc, done.resume_pc, done.clause_index, next_clause)) {
                                PendingFinally pf{};
                                pf.clause_index = next_clause;
                                pf.resume_pc = done.resume_pc;
                                pf.unwinding = false;
                                finally_stack.push_back(pf);
                                pc = body.finallies[next_clause].handler_start;
                                jumped = true;
                            } else {
                                pc = done.resume_pc;
                                jumped = true;
                            }
                        }
                    }
                    break;
                }
                case 0x7a: {
                    (void)pop(Tag::ErrorObj);
                    if (verify) {
                        ++throws;
                        fallthrough = false;
                        break;
                    }
                    emit(method, ins, method, "throw");
                    if (fault) *fault = pending_error;
                    fail_at(6, method, ins.il, pending_error.reason ? pending_error.reason : "System.Exception");
                    if (handle_runtime_fault(pc)) { jumped = true; break; }
                    return {};
                }
                case 0x28: case 0x6f: case 0x73: {
                    const Role callee_role = edge.target;
                    require(callee_role < RoleCount, "unbound BufferedStream call");
                    const auto& callee_spec = rule(callee_role);
                    const bool ctor = ins.op == 0x73;
                    const bool managed_ctor = ctor && callee_role < ManagedCount;
                    const size_t first_pop = managed_ctor ? 1u : 0u;
                    std::array<Word, 6> call_args{};
                    const size_t total_params = callee_spec.args.size();
                    require(total_params <= call_args.size(), "too many BufferedStream call args");
                    for (size_t i = total_params; i > first_pop; --i) {
                        const Tag expected = *(callee_spec.args.begin() + (i - 1));
                        if (callee_role == ArgNullThrowIfNull && i == 1) {
                            call_args[0] = pop(role == BufBlockCopy ? Tag::ByteArray : Tag::Stream);
                        } else if (callee_role == ObjGetType && i == 1) {
                            call_args[0] = pop((role == BufBlockCopy || role == SpanCtorArr || role == SpanCtorRange)
                                               ? Tag::ByteArray : Tag::Stream);
                        } else if (callee_role == GetMethodTable && i == 1) {
                            const Word w = pop_any();
                            require(w.tag == Tag::Stream || w.tag == Tag::ByteArray || w.tag == Tag::Empty,
                                    "BufferedStream GetMethodTable operand mismatch");
                            call_args[0] = w;
                        } else if (callee_role == GcKeepAlive && i == 1) {
                            const Word w = pop_any();
                            require(w.tag == Tag::Stream || w.tag == Tag::ByteArray ||
                                    w.tag == Tag::TypeObject || w.tag == Tag::Empty,
                                    "BufferedStream GcKeepAlive operand mismatch");
                            call_args[0] = w;
                        } else {
                            call_args[i - 1] = pop(expected);
                        }
                    }
                    if (verify) {
                        Tag ret_tag = callee_spec.result;
                        if (managed_ctor) {
                            if (callee_role == SpanCtorArr || callee_role == SpanCtorRange || callee_role == SpanCtorPtr)
                                ret_tag = Tag::SpanVal;
                            else if (callee_role == RoSpanCtorRange || callee_role == RoSpanCtorPtr)
                                ret_tag = Tag::RoSpanVal;
                            else if (callee_role == ThCtor)
                                ret_tag = Tag::NativeHandleVal;
                        }
                        if (ret_tag != Tag::Empty) {
                            Word w{ret_tag, 0u};
                            if (callee_role == RhHasRefs) { w.value = 0u; w.known = true; }
                            push(w);
                        }
                        if (callee_role == ArgNullThrow || callee_role == ArgRangeThrowNeg ||
                            callee_role == ArgRangeThrowNegOrZero || callee_role == ThThrowArgNull ||
                            callee_role == ThThrowArgRange2 || callee_role == ThThrowArgRange0 ||
                            callee_role == ThThrowArgDestTooShort || callee_role == ThThrowEof ||
                            callee_role == ThThrowStreamClosed || callee_role == ThThrowUnseekable ||
                            callee_role == ThThrowUnreadable || callee_role == ThThrowUnwritable ||
                            callee_role == ThrowArrayMismatch) {
                            fallthrough = false;
                        }
                        break;
                    }

                    if (depth >= options->max_depth) {
                        fail_at(7, method, ins.il, "BufferedStream call depth");
                        return {};
                    }
                    const auto& callee_method = *graph.bodies[callee_role].fn.method;
                    const ir::Instruction call_ins{ir::Op::Call, ins.il, 0, 0,
                                                   callee_method.parameter_count, callee_role, ins.operand};
                    if (options->on_safepoint) options->on_safepoint(options->user, method, call_ins, depth);
                    if (options->on_call) options->on_call(options->user, method, call_ins, callee_method);

                    // Virtual Stream calls (0x6f) on Stream slots dispatch by dynamic receiver type!
                    StreamSlot v_slot{};
                    Role v_bs = RoleCount, v_st = RoleCount;
                    if (ins.op == 0x6f && is_stream_virtual_role(callee_role, v_slot, v_bs, v_st)) {
                        const Word ret = dispatch_stream_virtual(callee_role, call_args, method, ins, depth);
                        if (result.status) {
                            if (handle_runtime_fault(pc)) { jumped = true; break; }
                            return {};
                        }
                        if (callee_spec.result != Tag::Empty) push(ret);
                        break;
                    }

                    // Virtual Type.IsValueTypeImpl on RuntimeType.
                    Role actual_role = callee_role;
                    if (ins.op == 0x6f && callee_role == TypeIsValueSlot) actual_role = RtIsValueTypeImpl;

                    if (actual_role >= ServiceEnd) {
                        fail_at(5, method, ins.il, "unreachable BufferedStream runtime branch");
                        return {};
                    }
                    if (actual_role >= ManagedCount) {
                        emit(method, ins, callee_method, "service");
                        const Word sv = invoke_service(actual_role, call_args, method, ins);
                        if (result.status) {
                            if (handle_runtime_fault(pc)) { jumped = true; break; }
                            return {};
                        }
                        if (callee_spec.result != Tag::Empty) push(sv);
                        break;
                    }

                    if (ins.op == 0x6f && !call_args[0].value) {
                        fail_at(6, method, ins.il, "System.NullReferenceException");
                        if (handle_runtime_fault(pc)) { jumped = true; break; }
                        return {};
                    }
                    Word ctor_slot{};
                    if (managed_ctor) {
                        if (actual_role == SpanCtorArr || actual_role == SpanCtorRange || actual_role == SpanCtorPtr) {
                            pending_span = {Tag::SpanVal, 0u, 0u, 0u, BufNone};
                            call_args[0] = {Tag::SpanAddr};
                        } else if (actual_role == RoSpanCtorRange || actual_role == RoSpanCtorPtr) {
                            pending_span = {Tag::RoSpanVal, 0u, 0u, 0u, BufNone};
                            call_args[0] = {Tag::RoSpanAddr};
                        } else if (actual_role == ThCtor) {
                            ctor_slot = {Tag::NativeHandleVal, 0u};
                            call_args[0] = {Tag::NativeHandleAddr, 0u, 0, 0, BufNone, false, 0, &ctor_slot};
                        }
                    }
                    const auto& target_method = *graph.bodies[actual_role].fn.method;
                    emit(method, ins, target_method, "enter");
                    const Word ret = execute_body(actual_role, call_args, depth + 1);
                    if (result.status) {
                        if (result.status == 6) emit(method, ins, target_method, "unwind");
                        if (handle_runtime_fault(pc)) { jumped = true; break; }
                        return {};
                    }
                    emit(method, ins, target_method, "return");
                    if (managed_ctor) {
                        if (actual_role == ThCtor) push(ctor_slot);
                        else push(pending_span);
                    } else if (callee_spec.result != Tag::Empty) {
                        push(ret);
                    }
                    break;
                }
                case 0x2a: {
                    Word ret{};
                    if (spec.result != Tag::Empty) ret = pop(spec.result);
                    require(!frame.top, "leftover operands on BufferedStream return");
                    if (verify) {
                        ++returns;
                        fallthrough = false;
                    } else {
                        return ret;
                    }
                    break;
                }
                default:
                    require(false, "unsupported BufferedStream instruction");
                }

                if (verify) {
                    if (fallthrough) merge(next_pc, frame);
                } else if (!jumped) {
                    pc = next_pc;
                }
            }
            if (verify) {
                require(returns > 0 || throws > 0, "BufferedStream body has no reachable exit");
                return {};
            }
            fail_at(3, method, static_cast<uint32_t>(method.il_size), "missing BufferedStream return");
            return {};
        }
    };

    CoreGraph(const Module& core) : image(&core.image) {
        require(linked_core_module(core), "expected CoreLib module for BufferedStream");
        Binder binder{*this, core, core.tables, metadata::UserStringHeap(core.pe)};
        binder.resolve_types();
        binder.resolve_methods();
        for (unsigned i = 0; i < ManagedCount; ++i) binder.decode_body(static_cast<Role>(i));
        binder.load_resources();
        binder.verify_all();
    }
};

void LinkedBufferedStream::CoreGraph::Binder::verify_all() {
    for (unsigned i = 0; i < ManagedCount; ++i) {
        const auto role = static_cast<Role>(i);
        const auto& spec = rule(role);
        std::array<Word, 6> args{};
        size_t idx = 0;
        for (const auto tag : spec.args) args[idx++] = {tag, 0u};
        Execution exec{graph};
        exec.verify = true;
        (void)exec.execute_body(role, args, 1);
    }
}

std::shared_ptr<const LinkedBufferedStream::CoreGraph> LinkedBufferedStream::build_graph(const Module& core) {
    return std::make_shared<CoreGraph>(core);
}

LinkedBufferedStream::LinkedBufferedStream(std::shared_ptr<const CoreGraph> graph, EntryKind kind,
                                           Type owner, Signature signature, uint32_t legacy_op)
    : graph_(std::move(graph)),
      kind_(kind),
      owner_(owner),
      signature_(std::move(signature)),
      legacy_op_(legacy_op) {}

const Image& LinkedBufferedStream::image() const { return *graph_->image; }

const Method& LinkedBufferedStream::target() const {
    return *graph_->bodies[CoreGraph::entry_role(kind_)].fn.method;
}

size_t LinkedBufferedStream::bytes() const { return graph_->total_bytes; }

interp::Result LinkedBufferedStream::execute(Bytes& bytes, StringPool& strings, Runtime& runtime,
                                             const Host& host, uint64_t receiver, const CallArgs& call_args,
                                             const interp::Options& options, Fault* fault,
                                             CallResult* out) const {
    if (fault) *fault = {};
    if (out) *out = {};
    CoreGraph::Execution exec{*graph_, &bytes, &strings, &runtime, &host, &options, fault};
    if (!options.max_depth) {
        exec.fail_at(7, target(), 0, "BufferedStream call depth");
        return exec.result;
    }
    const auto role = CoreGraph::entry_role(kind_);
    std::array<CoreGraph::Word, 6> args{};
    args[0] = {CoreGraph::Tag::Stream, receiver};
    switch (kind_) {
    case EntryKind::CtorDefault:
    case EntryKind::CopyToDefault:
        args[1] = {CoreGraph::Tag::Stream, call_args.stream};
        break;
    case EntryKind::CtorSized:
    case EntryKind::CopyToSized:
    case EntryKind::StreamCopyToSized:
        args[1] = {CoreGraph::Tag::Stream, call_args.stream};
        args[2] = {CoreGraph::Tag::I32, static_cast<uint32_t>(call_args.i0)};
        break;
    case EntryKind::SetPosition:
    case EntryKind::SetLength:
        args[1] = {CoreGraph::Tag::I64, static_cast<uint64_t>(call_args.i0)};
        break;
    case EntryKind::Seek:
        args[1] = {CoreGraph::Tag::I64, static_cast<uint64_t>(call_args.i0)};
        args[2] = {CoreGraph::Tag::I32, static_cast<uint32_t>(call_args.i1)};
        break;
    case EntryKind::ReadArray:
    case EntryKind::WriteArray:
    case EntryKind::ReadExactlyArray:
        args[1] = {CoreGraph::Tag::ByteArray, call_args.arr, 0, 0, CoreGraph::BufByteArray};
        args[2] = {CoreGraph::Tag::I32, static_cast<uint32_t>(call_args.i0)};
        args[3] = {CoreGraph::Tag::I32, static_cast<uint32_t>(call_args.i1)};
        break;
    case EntryKind::ReadSpan:
    case EntryKind::StreamReadSpan:
    case EntryKind::ReadExactlySpan:
        args[1] = {CoreGraph::Tag::SpanVal, call_args.span.offset, call_args.span.handle, call_args.span.length,
                   call_args.span.handle ? (call_args.span.stack_backed ? CoreGraph::BufStackBlock : CoreGraph::BufByteArray)
                                         : CoreGraph::BufNone};
        break;
    case EntryKind::ReadAtLeastSpan:
        args[1] = {CoreGraph::Tag::SpanVal, call_args.span.offset, call_args.span.handle, call_args.span.length,
                   call_args.span.handle ? (call_args.span.stack_backed ? CoreGraph::BufStackBlock : CoreGraph::BufByteArray)
                                         : CoreGraph::BufNone};
        args[2] = {CoreGraph::Tag::I32, static_cast<uint32_t>(call_args.i0)};
        args[3] = {CoreGraph::Tag::I32, static_cast<uint32_t>(call_args.i1)};
        break;
    case EntryKind::WriteSpan:
    case EntryKind::StreamWriteSpan:
        args[1] = {CoreGraph::Tag::RoSpanVal, call_args.span.offset, call_args.span.handle, call_args.span.length,
                   call_args.span.handle ? (call_args.span.stack_backed ? CoreGraph::BufStackBlock : CoreGraph::BufByteArray)
                                         : CoreGraph::BufNone};
        break;
    case EntryKind::WriteByte:
    case EntryKind::StreamWriteByte:
        args[1] = {CoreGraph::Tag::I32, static_cast<uint32_t>(call_args.i0)};
        break;
    default:
        break;
    }
    const auto ret = exec.execute_body(role, args, 1);
    if (!exec.result.status && out) {
        if (ret.tag == CoreGraph::Tag::I32) out->i64 = interp::signed_bits(static_cast<uint32_t>(ret.value));
        else if (ret.tag == CoreGraph::Tag::I64) out->i64 = static_cast<int64_t>(ret.value);
        else if (ret.tag == CoreGraph::Tag::Stream) out->stream = ret.value;
    }
    return exec.result;
}
