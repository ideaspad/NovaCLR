// Original .NET 10 CoreLib System.IO.StringReader / System.IO.TextReader
// verification and execution. Included by linked_list_item.cpp.
struct LinkedStringReader::CoreGraph {
    enum Scope : uint16_t {
        StringReaderType = 256,
        TextReaderType,
        MbroType,
        ObjectType,
        StringType,
        CharType,
        ByteType,
        Int16Type,
        Int32Type,
        TypeClass,
        RuntimeType,
        TypeHandleStruct,
        NativeHandleType,
        MethodTableType,
        AuxDataType,
        GcType,
        SpanType,
        ReadOnlySpanType,
        MemExtType,
        MemMarshalType,
        BufferType,
        SpanHelpersType,
        DontNegateType,
        NegatorIface,
        PackedHelpersType,
        Sse2Type,
        Vec128Type,
        Vec128Generic,
        HelpersType,
        UnsafeType,
        InAttrType,
        NumberBaseIface,
        ComparableIface,
        EqOpsIface,
        ThrowHelperType,
        ExArgEnum,
        SrType,
        ArgNullType,
        ArgRangeType,
        ArgExType,
        ObjDispType,
        ScopeEnd
    };

    enum Role : uint8_t {
        // Public/inherited entrypoints and StringReader/TextReader bodies
        SrCtor,
        SrClose,
        SrDisposeBool,
        SrPeek,
        SrReadChar,
        SrReadBuf,
        SrReadSpan,
        SrReadBlockSpan,
        SrReadToEnd,
        SrReadLine,
        SrThrowClosed,
        TrCtor,
        TrClose,
        TrDispose,
        TrDisposeBool,
        TrReadBlockBuf,
        MbroCtor,
        ObjCtor,
        // GC / MethodTable / Type / RuntimeTypeHandle
        GcSuppressFinalize,
        MtHasFinalizer,
        GcKeepAlive,
        ObjGetType,
        RthGetRuntimeType,
        AuxExposedClass,
        TypeFromHandle,
        TypeInequality,
        TypeEquality,
        ThTypeHandleOf,
        RtGetTypeHandle,
        RthCtor,
        RthToIntPtr,
        RthGetValue,
        ThCtor,
        ThAsMethodTable,
        // String / Span / MemoryExtensions / Buffer / SpanHelpers
        StrGetLength,
        StrGetChars,
        StrGetRawData,
        StrCopyTo,
        StrSub1,
        StrSub2,
        StrInternalSub,
        StrFastAlloc1,
        MemAsSpan1,
        MemAsSpan2,
        MemIndexOfAny,
        MmGetReference,
        RosCtor,
        RosGetItem,
        RosGetLength,
        RosCopyTo,
        SpanGetLength,
        BufMemmove,
        ShIndexOfAny1,
        ShIndexOfAny2,
        ShNonPackedIndexOfAny,
        PackedSupported,
        Int16Eq,
        DontNegate,
        // Guard & resource getters (managed IL)
        ArgNullThrowIfNull,
        ArgNullThrow,
        ArgRangeThrowIfNeg,
        Int32IsNegative,
        ArgRangeThrowNeg,
        ArgRangeThrowIfGreater,
        Int32CompareTo,
        SrInvalidOffLen,
        SrReaderClosed,
        SrMustBeNonNeg,
        // Switch-driven ThrowHelper (verified separately)
        ThrowHelperNull,
        ThrowHelperArgName,
        ManagedCount,
        // VM intrinsic / boundary services
        GetMethodTable = ManagedCount,
        UnsafeAsPointer,
        UnsafeAs,
        UnsafeAddI32,
        UnsafeAddNInt,
        UnsafeAddNUInt,
        UnsafeBitCast,
        MmArrayDataRef,
        RhHasRefs,
        RhBitwiseEq,
        Sse2Supported,
        Vec128Accel,
        ShMemmove,
        StrFastAlloc2,
        SrGetResource,
        SrFormat2,
        ArgNullCtor,
        ArgRangeCtor3,
        ArgExCtor,
        ObjDispCtor,
        // Unreachable checked branch targets
        GcSuppressFinalizeInternal,
        GetRuntimeTypeSlow,
        TypeEquals,
        TypeGetTypeHandleSlot,
        TrReadBufSlot,
        TrReadSpanSlot,
        StrThrowSub,
        ThrowIndexOutOfRange,
        ThrowDestTooShort,
        ThrowArgRange1,
        ThrowGreater,
        BulkMove,
        ShIndexOfAnyFallback,
        Vec128Count,
        RoleCount
    };

    enum FieldId : uint8_t {
        NoField,
        SrString,
        SrPos,
        StrLength,
        StrFirstChar,
        StrEmpty,
        RosRef,
        RosLen,
        SpanRef,
        SpanLen,
        MtFlags,
        MtAux,
        AuxExposedRaw,
        HandleType,
        RtHandle,
        NativeAddr
    };

    enum BufKind : uint8_t {
        BufNone = 0,
        BufString = 1,
        BufCharArray = 2,
        BufNewString = 3
    };

    enum class Tag : uint8_t {
        Empty,
        Reader,
        Text,
        CharArray,
        I32,
        I64,
        Native,
        Byref,
        SpanVal,
        SpanAddr,
        RosVal,
        RosAddr,
        I32Addr,
        TypeHandleVal,
        TypeHandleAddr,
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
    };

    struct Edge {
        Role target = RoleCount;
        FieldId field = NoField;
        uint32_t token_id = 0;
        std::u16string text;
    };

    struct Body {
        Function fn;
        std::vector<Edge> edges;
        uint32_t skip_start = 0;  // Start PC of excluded unreachable branch (SIMD / packed)
        uint32_t skip_end = 0;    // Exclusive end PC of excluded unreachable branch
    };

    const Image* image = nullptr;
    std::array<Body, RoleCount> bodies{};
    std::map<uint32_t, std::u16string> arg_names;
    std::map<std::u16string, std::u16string> resources;
    uint32_t runtime_type_owner = 0;
    size_t total_bytes = 0;

    static constexpr uint32_t id_string_reader = 0x100u;
    static constexpr uint32_t id_string_type = 0x200u;
    static constexpr uint32_t id_int16_type = 0x300u;
    static constexpr uint32_t id_byte_type = 0x400u;

    struct Rule {
        Scope owner;
        const char* name;
        uint16_t flags;
        uint16_t impl;
        Tag result;
        std::initializer_list<Tag> args;
        std::initializer_list<uint16_t> sig;
    };

    static const Rule& rule(Role role) {
        static const std::array<Rule, RoleCount> rules = {{
            // SrCtor
            {StringReaderType, ".ctor", 0x1886, 0, Tag::Empty, {Tag::Reader, Tag::Text}, {0x20, 1, 1, 0x0e}},
            // SrClose
            {StringReaderType, "Close", 0x00c6, 0, Tag::Empty, {Tag::Reader}, {0x20, 0, 1}},
            // SrDisposeBool
            {StringReaderType, "Dispose", 0x00c4, 0, Tag::Empty, {Tag::Reader, Tag::I32}, {0x20, 1, 1, 2}},
            // SrPeek
            {StringReaderType, "Peek", 0x00c6, 0, Tag::I32, {Tag::Reader}, {0x20, 0, 8}},
            // SrReadChar
            {StringReaderType, "Read", 0x00c6, 0, Tag::I32, {Tag::Reader}, {0x20, 0, 8}},
            // SrReadBuf
            {StringReaderType, "Read", 0x00c6, 0, Tag::I32,
             {Tag::Reader, Tag::CharArray, Tag::I32, Tag::I32}, {0x20, 3, 8, 0x1d, 3, 8, 8}},
            // SrReadSpan
            {StringReaderType, "Read", 0x00c6, 0, Tag::I32,
             {Tag::Reader, Tag::SpanVal}, {0x20, 1, 8, 0x15, 0x11, SpanType, 1, 3}},
            // SrReadBlockSpan
            {StringReaderType, "ReadBlock", 0x00c6, 0, Tag::I32,
             {Tag::Reader, Tag::SpanVal}, {0x20, 1, 8, 0x15, 0x11, SpanType, 1, 3}},
            // SrReadToEnd
            {StringReaderType, "ReadToEnd", 0x00c6, 0, Tag::Text, {Tag::Reader}, {0x20, 0, 0x0e}},
            // SrReadLine
            {StringReaderType, "ReadLine", 0x00c6, 0, Tag::Text, {Tag::Reader}, {0x20, 0, 0x0e}},
            // SrThrowClosed
            {StringReaderType, "ThrowObjectDisposedException_ReaderClosed", 0x0091, 0, Tag::Empty, {}, {0, 0, 1}},
            // TrCtor
            {TextReaderType, ".ctor", 0x1884, 0, Tag::Empty, {Tag::Reader}, {0x20, 0, 1}},
            // TrClose
            {TextReaderType, "Close", 0x01c6, 0, Tag::Empty, {Tag::Reader}, {0x20, 0, 1}},
            // TrDispose
            {TextReaderType, "Dispose", 0x01e6, 0, Tag::Empty, {Tag::Reader}, {0x20, 0, 1}},
            // TrDisposeBool
            {TextReaderType, "Dispose", 0x01c4, 0, Tag::Empty, {Tag::Reader, Tag::I32}, {0x20, 1, 1, 2}},
            // TrReadBlockBuf
            {TextReaderType, "ReadBlock", 0x01c6, 0, Tag::I32,
             {Tag::Reader, Tag::CharArray, Tag::I32, Tag::I32}, {0x20, 3, 8, 0x1d, 3, 8, 8}},
            // MbroCtor
            {MbroType, ".ctor", 0x1884, 0, Tag::Empty, {Tag::Reader}, {0x20, 0, 1}},
            // ObjCtor
            {ObjectType, ".ctor", 0x1886, 0, Tag::Empty, {Tag::Reader}, {0x20, 0, 1}},
            // GcSuppressFinalize
            {GcType, "SuppressFinalize", 0x0096, 0, Tag::Empty, {Tag::Reader}, {0, 1, 1, 0x1c}},
            // MtHasFinalizer
            {MethodTableType, "get_HasFinalizer", 0x0886, 0, Tag::I32, {Tag::MethodTablePtr}, {0x20, 0, 2}},
            // GcKeepAlive
            {GcType, "KeepAlive", 0x0096, 0x0008, Tag::Empty, {Tag::Reader}, {0, 1, 1, 0x1c}},
            // ObjGetType
            {ObjectType, "GetType", 0x0086, 0, Tag::TypeObject, {Tag::Reader}, {0x20, 0, 0x12, TypeClass}},
            // RthGetRuntimeType
            {TypeHandleStruct, "GetRuntimeType", 0x0093, 0x0100, Tag::TypeObject,
             {Tag::MethodTablePtr}, {0, 1, 0x12, RuntimeType, 0x0f, 0x11, MethodTableType}},
            // AuxExposedClass
            {AuxDataType, "get_ExposedClassObject", 0x0886, 0, Tag::TypeObject,
             {Tag::AuxPtr}, {0x20, 0, 0x12, RuntimeType}},
            // TypeFromHandle
            {TypeClass, "GetTypeFromHandle", 0x0096, 0, Tag::TypeObject,
             {Tag::TypeHandleVal}, {0, 1, 0x12, TypeClass, 0x11, TypeHandleStruct}},
            // TypeInequality
            {TypeClass, "op_Inequality", 0x0896, 0, Tag::I32,
             {Tag::TypeObject, Tag::TypeObject}, {0, 2, 2, 0x12, TypeClass, 0x12, TypeClass}},
            // TypeEquality
            {TypeClass, "op_Equality", 0x0896, 0, Tag::I32,
             {Tag::TypeObject, Tag::TypeObject}, {0, 2, 2, 0x12, TypeClass, 0x12, TypeClass}},
            // ThTypeHandleOf
            {NativeHandleType, "TypeHandleOf", 0x0096, 0x0100, Tag::NativeHandleVal,
             {}, {0x10, 1, 0, 0x11, NativeHandleType}},
            // RtGetTypeHandle
            {RuntimeType, "get_TypeHandle", 0x08c6, 0, Tag::TypeHandleVal,
             {Tag::TypeObject}, {0x20, 0, 0x11, TypeHandleStruct}},
            // RthCtor
            {TypeHandleStruct, ".ctor", 0x1883, 0, Tag::Empty,
             {Tag::TypeHandleAddr, Tag::TypeObject}, {0x20, 1, 1, 0x12, RuntimeType}},
            // RthToIntPtr
            {TypeHandleStruct, "ToIntPtr", 0x0096, 0, Tag::Native,
             {Tag::TypeHandleVal}, {0, 1, 0x18, 0x11, TypeHandleStruct}},
            // RthGetValue
            {TypeHandleStruct, "get_Value", 0x0886, 0, Tag::Native,
             {Tag::TypeHandleAddr}, {0x20, 0, 0x18}},
            // ThCtor
            {NativeHandleType, ".ctor", 0x1886, 0x0100, Tag::Empty,
             {Tag::NativeHandleAddr, Tag::Native}, {0x20, 1, 1, 0x0f, 1}},
            // ThAsMethodTable
            {NativeHandleType, "AsMethodTable", 0x0086, 0x0100, Tag::MethodTablePtr,
             {Tag::NativeHandleAddr}, {0x20, 0, 0x0f, 0x11, MethodTableType}},
            // StrGetLength
            {StringType, "get_Length", 0x0886, 0, Tag::I32, {Tag::Text}, {0x20, 0, 8}},
            // StrGetChars
            {StringType, "get_Chars", 0x0886, 0, Tag::I32, {Tag::Text, Tag::I32}, {0x20, 1, 3, 8}},
            // StrGetRawData
            {StringType, "GetRawStringData", 0x0083, 0, Tag::Byref, {Tag::Text}, {0x20, 0, 0x10, 3}},
            // StrCopyTo
            {StringType, "CopyTo", 0x0086, 0, Tag::Empty,
             {Tag::Text, Tag::I32, Tag::CharArray, Tag::I32, Tag::I32}, {0x20, 4, 1, 8, 0x1d, 3, 8, 8}},
            // StrSub1
            {StringType, "Substring", 0x0086, 0, Tag::Text, {Tag::Text, Tag::I32}, {0x20, 1, 0x0e, 8}},
            // StrSub2
            {StringType, "Substring", 0x0086, 0, Tag::Text, {Tag::Text, Tag::I32, Tag::I32}, {0x20, 2, 0x0e, 8, 8}},
            // StrInternalSub
            {StringType, "InternalSubString", 0x0081, 0, Tag::Text,
             {Tag::Text, Tag::I32, Tag::I32}, {0x20, 2, 0x0e, 8, 8}},
            // StrFastAlloc1
            {StringType, "FastAllocateString", 0x0093, 0, Tag::Text, {Tag::Native}, {0, 1, 0x0e, 0x18}},
            // MemAsSpan1
            {MemExtType, "AsSpan", 0x0096, 0x0100, Tag::RosVal,
             {Tag::Text, Tag::I32}, {0, 2, 0x15, 0x11, ReadOnlySpanType, 1, 3, 0x0e, 8}},
            // MemAsSpan2
            {MemExtType, "AsSpan", 0x0096, 0x0100, Tag::RosVal,
             {Tag::Text, Tag::I32, Tag::I32}, {0, 3, 0x15, 0x11, ReadOnlySpanType, 1, 3, 0x0e, 8, 8}},
            // MemIndexOfAny
            {MemExtType, "IndexOfAny", 0x0096, 0x0100, Tag::I32,
             {Tag::RosVal, Tag::I32, Tag::I32},
             {0x10, 1, 3, 8, 0x15, 0x11, ReadOnlySpanType, 1, 0x1e, 0, 0x1e, 0, 0x1e, 0}},
            // MmGetReference
            {MemMarshalType, "GetReference", 0x0096, 0, Tag::Byref,
             {Tag::RosVal}, {0x10, 1, 1, 0x10, 0x1e, 0, 0x15, 0x11, ReadOnlySpanType, 1, 0x1e, 0}},
            // RosCtor
            {ReadOnlySpanType, ".ctor", 0x1883, 0x0100, Tag::Empty,
             {Tag::RosAddr, Tag::Byref, Tag::I32}, {0x20, 2, 1, 0x10, 0x13, 0, 8}},
            // RosGetItem
            {ReadOnlySpanType, "get_Item", 0x0886, 0x0100, Tag::Byref,
             {Tag::RosAddr, Tag::I32}, {0x20, 1, 0x1f, InAttrType, 0x10, 0x13, 0, 8}},
            // RosGetLength
            {ReadOnlySpanType, "get_Length", 0x0886, 0, Tag::I32, {Tag::RosAddr}, {0x20, 0, 8}},
            // RosCopyTo
            {ReadOnlySpanType, "CopyTo", 0x0086, 0x0100, Tag::Empty,
             {Tag::RosAddr, Tag::SpanVal}, {0x20, 1, 1, 0x15, 0x11, SpanType, 1, 0x13, 0}},
            // SpanGetLength
            {SpanType, "get_Length", 0x0886, 0, Tag::I32, {Tag::SpanAddr}, {0x20, 0, 8}},
            // BufMemmove
            {BufferType, "Memmove", 0x0093, 0x0100, Tag::Empty,
             {Tag::Byref, Tag::Byref, Tag::Native}, {0x10, 1, 3, 1, 0x10, 0x1e, 0, 0x10, 0x1e, 0, 0x19}},
            // ShIndexOfAny1
            {SpanHelpersType, "IndexOfAnyValueType", 0x0093, 0x0100, Tag::I32,
             {Tag::Byref, Tag::I32, Tag::I32, Tag::I32}, {0x10, 1, 4, 8, 0x10, 0x1e, 0, 0x1e, 0, 0x1e, 0, 8}},
            // ShIndexOfAny2
            {SpanHelpersType, "IndexOfAnyValueType", 0x0091, 0x0100, Tag::I32,
             {Tag::Byref, Tag::I32, Tag::I32, Tag::I32}, {0x10, 2, 4, 8, 0x10, 0x1e, 0, 0x1e, 0, 0x1e, 0, 8}},
            // ShNonPackedIndexOfAny
            {SpanHelpersType, "NonPackedIndexOfAnyValueType", 0x0093, 0, Tag::I32,
             {Tag::Byref, Tag::I32, Tag::I32, Tag::I32}, {0x10, 2, 4, 8, 0x10, 0x1e, 0, 0x1e, 0, 0x1e, 0, 8}},
            // PackedSupported
            {PackedHelpersType, "get_PackedIndexOfIsSupported", 0x0896, 0, Tag::I32, {}, {0, 0, 2}},
            // Int16Eq
            {Int16Type, "System.Numerics.IEqualityOperators<System.Int16,System.Int16,System.Boolean>.op_Equality",
             0x0091, 0, Tag::I32, {Tag::I32, Tag::I32}, {0, 2, 2, 6, 6}},
            // DontNegate
            {DontNegateType, "NegateIfNeeded", 0x0096, 0, Tag::I32, {Tag::I32}, {0, 1, 2, 2}},
            // ArgNullThrowIfNull
            {ArgNullType, "ThrowIfNull", 0x0096, 0, Tag::Empty, {Tag::CharArray, Tag::Text}, {0, 2, 1, 0x1c, 0x0e}},
            // ArgNullThrow
            {ArgNullType, "Throw", 0x0093, 0, Tag::Empty, {Tag::Text}, {0, 1, 1, 0x0e}},
            // ArgRangeThrowIfNeg
            {ArgRangeType, "ThrowIfNegative", 0x0096, 0, Tag::Empty,
             {Tag::I32, Tag::Text}, {0x10, 1, 2, 1, 0x1e, 0, 0x0e}},
            // Int32IsNegative
            {Int32Type, "IsNegative", 0x0096, 0, Tag::I32, {Tag::I32}, {0, 1, 2, 8}},
            // ArgRangeThrowNeg
            {ArgRangeType, "ThrowNegative", 0x0091, 0, Tag::Empty,
             {Tag::I32, Tag::Text}, {0x10, 1, 2, 1, 0x1e, 0, 0x0e}},
            // ArgRangeThrowIfGreater
            {ArgRangeType, "ThrowIfGreaterThan", 0x0096, 0, Tag::Empty,
             {Tag::I32, Tag::I32, Tag::Text}, {0x10, 1, 3, 1, 0x1e, 0, 0x1e, 0, 0x0e}},
            // Int32CompareTo
            {Int32Type, "CompareTo", 0x01e6, 0, Tag::I32, {Tag::I32Addr, Tag::I32}, {0x20, 1, 8, 8}},
            // SrInvalidOffLen
            {SrType, "get_Argument_InvalidOffLen", 0x0893, 0, Tag::Text, {}, {0, 0, 0x0e}},
            // SrReaderClosed
            {SrType, "get_ObjectDisposed_ReaderClosed", 0x0893, 0, Tag::Text, {}, {0, 0, 0x0e}},
            // SrMustBeNonNeg
            {SrType, "get_ArgumentOutOfRange_Generic_MustBeNonNegative", 0x0893, 0, Tag::Text, {}, {0, 0, 0x0e}},
            // ThrowHelperNull
            {ThrowHelperType, "ThrowArgumentNullException", 0x0093, 0, Tag::Empty,
             {Tag::I32}, {0, 1, 1, 0x11, ExArgEnum}},
            // ThrowHelperArgName
            {ThrowHelperType, "GetArgumentName", 0x0091, 0, Tag::Text,
             {Tag::I32}, {0, 1, 0x0e, 0x11, ExArgEnum}},
            // --- Services ---
            // GetMethodTable
            {HelpersType, "GetMethodTable", 0x0093, 0, Tag::MethodTablePtr,
             {Tag::Reader}, {0, 1, 0x0f, 0x11, MethodTableType, 0x1c}},
            // UnsafeAsPointer
            {UnsafeType, "AsPointer", 0x0096, 0x0100, Tag::ClassPtr,
             {Tag::RawClassSlot}, {0x10, 1, 1, 0x0f, 1, 0x10, 0x1e, 0}},
            // UnsafeAs
            {UnsafeType, "As", 0x0096, 0x0100, Tag::Byref,
             {Tag::Byref}, {0x10, 2, 1, 0x10, 0x1e, 1, 0x10, 0x1e, 0}},
            // UnsafeAddI32
            {UnsafeType, "Add", 0x0096, 0x0100, Tag::Byref,
             {Tag::Byref, Tag::I32}, {0x10, 1, 2, 0x10, 0x1e, 0, 0x10, 0x1e, 0, 8}},
            // UnsafeAddNInt
            {UnsafeType, "Add", 0x0096, 0x0100, Tag::Byref,
             {Tag::Byref, Tag::Native}, {0x10, 1, 2, 0x10, 0x1e, 0, 0x10, 0x1e, 0, 0x18}},
            // UnsafeAddNUInt
            {UnsafeType, "Add", 0x0096, 0x0100, Tag::Byref,
             {Tag::Byref, Tag::Native}, {0x10, 1, 2, 0x10, 0x1e, 0, 0x10, 0x1e, 0, 0x19}},
            // UnsafeBitCast
            {UnsafeType, "BitCast", 0x0096, 0x0100, Tag::I32,
             {Tag::I32}, {0x10, 2, 1, 0x1e, 1, 0x1e, 0}},
            // MmArrayDataRef
            {MemMarshalType, "GetArrayDataReference", 0x0096, 0, Tag::Byref,
             {Tag::CharArray}, {0x10, 1, 1, 0x10, 0x1e, 0, 0x1d, 0x1e, 0}},
            // RhHasRefs
            {HelpersType, "IsReferenceOrContainsReferences", 0x0096, 0, Tag::I32, {}, {0x10, 1, 0, 2}},
            // RhBitwiseEq
            {HelpersType, "IsBitwiseEquatable", 0x0093, 0, Tag::I32, {}, {0x10, 1, 0, 2}},
            // Sse2Supported
            {Sse2Type, "get_IsSupported", 0x0896, 0, Tag::I32, {}, {0, 0, 2}},
            // Vec128Accel
            {Vec128Type, "get_IsHardwareAccelerated", 0x0896, 0, Tag::I32, {}, {0, 0, 2}},
            // ShMemmove
            {SpanHelpersType, "Memmove", 0x0093, 0, Tag::Empty,
             {Tag::Byref, Tag::Byref, Tag::Native}, {0, 3, 1, 0x10, 5, 0x10, 5, 0x19}},
            // StrFastAlloc2
            {StringType, "FastAllocateString", 0x0093, 0x1000, Tag::Text,
             {Tag::MethodTablePtr, Tag::Native}, {0, 2, 0x0e, 0x0f, 0x11, MethodTableType, 0x18}},
            // SrGetResource
            {SrType, "GetResourceString", 0x0093, 0, Tag::Text, {Tag::Text}, {0, 1, 0x0e, 0x0e}},
            // SrFormat2
            {SrType, "Format", 0x0093, 0, Tag::Text,
             {Tag::Text, Tag::Text, Tag::BoxI32}, {0, 3, 0x0e, 0x0e, 0x1c, 0x1c}},
            // ArgNullCtor
            {ArgNullType, ".ctor", 0x1886, 0, Tag::ErrorObj, {Tag::Text}, {0x20, 1, 1, 0x0e}},
            // ArgRangeCtor3
            {ArgRangeType, ".ctor", 0x1886, 0, Tag::ErrorObj,
             {Tag::Text, Tag::BoxI32, Tag::Text}, {0x20, 3, 1, 0x0e, 0x1c, 0x0e}},
            // ArgExCtor
            {ArgExType, ".ctor", 0x1886, 0, Tag::ErrorObj, {Tag::Text}, {0x20, 1, 1, 0x0e}},
            // ObjDispCtor
            {ObjDispType, ".ctor", 0x1886, 0, Tag::ErrorObj,
             {Tag::Text, Tag::Text}, {0x20, 2, 1, 0x0e, 0x0e}},
            // --- Unreachable checked targets ---
            // GcSuppressFinalizeInternal
            {GcType, "SuppressFinalizeInternal", 0x0091, 0x1000, Tag::Empty, {Tag::Reader}, {0, 1, 1, 0x1c}},
            // GetRuntimeTypeSlow
            {TypeHandleStruct, "GetRuntimeTypeFromHandleSlow", 0x0091, 0x0008, Tag::TypeObject,
             {Tag::MethodTablePtr}, {0, 1, 0x12, RuntimeType, 0x18}},
            // TypeEquals
            {TypeClass, "Equals", 0x01c6, 0, Tag::I32,
             {Tag::TypeObject, Tag::TypeObject}, {0x20, 1, 2, 0x12, TypeClass}},
            // TypeGetTypeHandleSlot
            {TypeClass, "get_TypeHandle", 0x09c6, 0, Tag::TypeHandleVal,
             {Tag::TypeObject}, {0x20, 0, 0x11, TypeHandleStruct}},
            // TrReadBufSlot
            {TextReaderType, "Read", 0x01c6, 0, Tag::I32,
             {Tag::Reader, Tag::CharArray, Tag::I32, Tag::I32}, {0x20, 3, 8, 0x1d, 3, 8, 8}},
            // TrReadSpanSlot
            {TextReaderType, "Read", 0x01c6, 0, Tag::I32,
             {Tag::Reader, Tag::SpanVal}, {0x20, 1, 8, 0x15, 0x11, SpanType, 1, 3}},
            // StrThrowSub
            {StringType, "ThrowSubstringArgumentOutOfRange", 0x0081, 0, Tag::Empty,
             {Tag::Text, Tag::I32, Tag::I32}, {0x20, 2, 1, 8, 8}},
            // ThrowIndexOutOfRange
            {ThrowHelperType, "ThrowIndexOutOfRangeException", 0x0093, 0, Tag::Empty, {}, {0, 0, 1}},
            // ThrowDestTooShort
            {ThrowHelperType, "ThrowArgumentException_DestinationTooShort", 0x0093, 0, Tag::Empty, {}, {0, 0, 1}},
            // ThrowArgRange1
            {ThrowHelperType, "ThrowArgumentOutOfRangeException", 0x0093, 0, Tag::Empty,
             {Tag::I32}, {0, 1, 1, 0x11, ExArgEnum}},
            // ThrowGreater
            {ArgRangeType, "ThrowGreater", 0x0091, 0, Tag::Empty,
             {Tag::I32, Tag::I32, Tag::Text}, {0x10, 1, 3, 1, 0x1e, 0, 0x1e, 0, 0x0e}},
            // BulkMove
            {BufferType, "BulkMoveWithWriteBarrier", 0x0093, 0, Tag::Empty,
             {Tag::Byref, Tag::Byref, Tag::Native}, {0, 3, 1, 0x10, 5, 0x10, 5, 0x19}},
            // ShIndexOfAnyFallback
            {SpanHelpersType, "IndexOfAny", 0x0096, 0, Tag::I32,
             {Tag::Byref, Tag::I32, Tag::I32, Tag::I32}, {0x10, 1, 4, 8, 0x10, 0x1e, 0, 0x1e, 0, 0x1e, 0, 8}},
            // Vec128Count
            {Vec128Generic, "get_Count", 0x0896, 0, Tag::I32, {}, {0, 0, 8}},
        }};
        return rules[role];
    }

    static Role entry_role(EntryKind kind) {
        switch (kind) {
        case EntryKind::Ctor: return SrCtor;
        case EntryKind::SrClose: return SrClose;
        case EntryKind::TrClose: return TrClose;
        case EntryKind::Dispose: return TrDispose;
        case EntryKind::Peek: return SrPeek;
        case EntryKind::ReadChar: return SrReadChar;
        case EntryKind::ReadBuffer: return SrReadBuf;
        case EntryKind::ReadBlockBuffer: return TrReadBlockBuf;
        case EntryKind::ReadSpan: return SrReadSpan;
        case EntryKind::ReadBlockSpan: return SrReadBlockSpan;
        case EntryKind::ReadToEnd: return SrReadToEnd;
        case EntryKind::ReadLine: return SrReadLine;
        }
        require(false, "invalid StringReader entry kind");
        return SrCtor;
    }

    struct Binder {
        CoreGraph& graph;
        const Module& core;
        const metadata::Tables& t;
        std::array<uint32_t, ScopeEnd - StringReaderType> types{};
        std::map<uint32_t, Role> by_token;
        std::map<uint32_t, FieldId> fields;

        uint32_t& type_slot(Scope s) { return types[s - StringReaderType]; }
        uint32_t type_of(Scope s) const { return types[s - StringReaderType]; }

        static uint32_t read_compressed(const std::vector<uint8_t>& bytes, size_t& pos, size_t end) {
            require(pos < end, "truncated StringReader blob");
            const uint8_t first = bytes[pos++];
            if (first < 0x80u) return first;
            if (first < 0xc0u) {
                require(pos < end, "truncated StringReader blob");
                return ((uint32_t{first} & 0x3fu) << 8) | bytes[pos++];
            }
            require((first & 0xe0u) == 0xc0u && pos + 3 <= end, "invalid StringReader blob");
            const uint32_t a = bytes[pos++], b = bytes[pos++], c = bytes[pos++];
            return ((uint32_t{first} & 0x1fu) << 24) | (a << 16) | (b << 8) | c;
        }

        uint32_t find_type(std::string_view ns, std::string_view name, uint32_t enclosing = 0) const {
            uint32_t found = 0;
            for (const auto& [token, cls] : core.classes) {
                if (cls.enclosing != enclosing) continue;
                const auto rid = token & mask;
                if (t.string(t.get(2, rid, 1)) == name &&
                    (enclosing ? t.string(t.get(2, rid, 2)).empty() : t.string(t.get(2, rid, 2)) == ns)) {
                    require(!found, "ambiguous StringReader CoreLib type");
                    found = token;
                }
            }
            require(found, "missing StringReader CoreLib type");
            return found;
        }

        bool match_blob(metadata::FileRange blob, std::initializer_list<uint16_t> pat) const {
            const auto& bytes = core.image.bytes;
            size_t pos = blob.offset;
            const size_t end = blob.offset + blob.size;
            for (const uint16_t item : pat) {
                if (pos >= end) return false;
                if (item < 256u) {
                    if (bytes[pos++] != item) return false;
                } else {
                    const uint32_t coded = read_compressed(bytes, pos, end);
                    if ((coded & 3u) != 0u) return false;
                    if ((0x02000000u | (coded >> 2)) != type_of(static_cast<Scope>(item))) return false;
                }
            }
            return pos == end;
        }

        uint32_t find_field(Scope owner, std::string_view name, uint16_t flags,
                            std::initializer_list<uint16_t> sig) const {
            const auto owner_rid = type_of(owner) & mask;
            const uint32_t first = t.get(2, owner_rid, 4);
            const uint32_t last = owner_rid < t.count(2) ? t.get(2, owner_rid + 1, 4) : t.count(4) + 1;
            uint32_t found = 0;
            for (uint32_t rid = first; rid < last; ++rid) {
                if (t.string(t.get(4, rid, 1)) != name) continue;
                if (t.get(4, rid, 0) != flags || !match_blob(t.blob(t.get(4, rid, 2)), sig)) continue;
                require(!found, "ambiguous StringReader CoreLib field");
                found = 0x04000000u | rid;
            }
            require(found, "missing StringReader CoreLib field");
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
                require(!found, "ambiguous StringReader CoreLib method");
                found = &m;
            }
            require(found, "missing StringReader CoreLib method");
            return *found;
        }

        void resolve_types() {
            type_slot(StringReaderType) = find_type("System.IO", "StringReader");
            type_slot(TextReaderType) = find_type("System.IO", "TextReader");
            type_slot(MbroType) = find_type("System", "MarshalByRefObject");
            type_slot(ObjectType) = find_type("System", "Object");
            type_slot(StringType) = find_type("System", "String");
            type_slot(CharType) = find_type("System", "Char");
            type_slot(ByteType) = find_type("System", "Byte");
            type_slot(Int16Type) = find_type("System", "Int16");
            type_slot(Int32Type) = find_type("System", "Int32");
            type_slot(TypeClass) = find_type("System", "Type");
            type_slot(RuntimeType) = find_type("System", "RuntimeType");
            type_slot(TypeHandleStruct) = find_type("System", "RuntimeTypeHandle");
            type_slot(NativeHandleType) = find_type("System.Runtime.CompilerServices", "TypeHandle");
            type_slot(MethodTableType) = find_type("System.Runtime.CompilerServices", "MethodTable");
            type_slot(AuxDataType) = find_type("System.Runtime.CompilerServices", "MethodTableAuxiliaryData");
            type_slot(GcType) = find_type("System", "GC");
            type_slot(SpanType) = find_type("System", "Span`1");
            type_slot(ReadOnlySpanType) = find_type("System", "ReadOnlySpan`1");
            type_slot(MemExtType) = find_type("System", "MemoryExtensions");
            type_slot(MemMarshalType) = find_type("System.Runtime.InteropServices", "MemoryMarshal");
            type_slot(BufferType) = find_type("System", "Buffer");
            type_slot(SpanHelpersType) = find_type("System", "SpanHelpers");
            type_slot(DontNegateType) = find_type("", "DontNegate`1", type_of(SpanHelpersType));
            type_slot(NegatorIface) = find_type("", "INegator`1", type_of(SpanHelpersType));
            type_slot(PackedHelpersType) = find_type("System", "PackedSpanHelpers");
            type_slot(Sse2Type) = find_type("System.Runtime.Intrinsics.X86", "Sse2");
            type_slot(Vec128Type) = find_type("System.Runtime.Intrinsics", "Vector128");
            type_slot(Vec128Generic) = find_type("System.Runtime.Intrinsics", "Vector128`1");
            type_slot(HelpersType) = find_type("System.Runtime.CompilerServices", "RuntimeHelpers");
            type_slot(UnsafeType) = find_type("System.Runtime.CompilerServices", "Unsafe");
            type_slot(InAttrType) = find_type("System.Runtime.InteropServices", "InAttribute");
            type_slot(NumberBaseIface) = find_type("System.Numerics", "INumberBase`1");
            type_slot(ComparableIface) = find_type("System", "IComparable`1");
            type_slot(EqOpsIface) = find_type("System.Numerics", "IEqualityOperators`3");
            type_slot(ThrowHelperType) = find_type("System", "ThrowHelper");
            type_slot(ExArgEnum) = find_type("System", "ExceptionArgument");
            type_slot(SrType) = find_type("System", "SR");
            type_slot(ArgNullType) = find_type("System", "ArgumentNullException");
            type_slot(ArgRangeType) = find_type("System", "ArgumentOutOfRangeException");
            type_slot(ArgExType) = find_type("System", "ArgumentException");
            type_slot(ObjDispType) = find_type("System", "ObjectDisposedException");
            graph.runtime_type_owner = type_of(RuntimeType);

            fields[find_field(StringReaderType, "_s", 1, {6, 0x0e})] = SrString;
            fields[find_field(StringReaderType, "_pos", 1, {6, 8})] = SrPos;
            fields[find_field(StringType, "_stringLength", 0x00a1, {6, 8})] = StrLength;
            fields[find_field(StringType, "_firstChar", 0x0081, {6, 3})] = StrFirstChar;
            fields[find_field(StringType, "Empty", 0x0036, {6, 0x0e})] = StrEmpty;
            fields[find_field(MethodTableType, "Flags", 1, {6, 9})] = MtFlags;
            fields[find_field(MethodTableType, "AuxiliaryData", 6, {6, 0x0f, 0x11, AuxDataType})] = MtAux;
            fields[find_field(AuxDataType, "ExposedClassObjectRaw", 1, {6, 0x18})] = AuxExposedRaw;
            fields[find_field(TypeHandleStruct, "m_type", 3, {6, 0x12, RuntimeType})] = HandleType;
            fields[find_field(RuntimeType, "m_handle", 3, {6, 0x18})] = RtHandle;
            fields[find_field(NativeHandleType, "m_asTAddr", 0x0021, {6, 0x0f, 1})] = NativeAddr;
        }

        void resolve_methods() {
            for (unsigned i = 0; i < RoleCount; ++i) {
                const auto role = static_cast<Role>(i);
                const auto& m = find_method(role);
                graph.bodies[role].fn.method = &m;
                graph.bodies[role].fn.origin = &core.image;
                graph.bodies[role].fn.owner = core.owners.at(m.token);
                by_token[m.token] = role;
            }
            // Validate generic constraints for ThrowIfNegative<int>, ThrowIfGreaterThan<int>,
            // IndexOfAny<char>, IndexOfAnyValueType<short>, NonPackedIndexOfAnyValueType<short, DontNegate<short>>.
            metadata::TypeNode i32_arg;
            i32_arg.kind = E::I4;
            for (const Role r : {ArgRangeThrowIfNeg, ArgRangeThrowNeg, ArgRangeThrowIfGreater}) {
                metadata::validate_generic_method_constraints(
                    core.pe, t, graph.bodies[r].fn.method->token, {}, {i32_arg});
            }
            metadata::TypeNode char_arg;
            char_arg.kind = E::Char;
            metadata::validate_generic_method_constraints(
                core.pe, t, graph.bodies[MemIndexOfAny].fn.method->token, {}, {char_arg});
            metadata::TypeNode i16_arg;
            i16_arg.kind = E::I2;
            metadata::validate_generic_method_constraints(
                core.pe, t, graph.bodies[ShIndexOfAny1].fn.method->token, {}, {i16_arg});
        }

        FieldId resolve_field(uint32_t token) const {
            if (token >> 24 == 4) {
                const auto found = fields.find(token);
                require(found != fields.end(), "unexpected StringReader FieldDef");
                return found->second;
            }
            require(token >> 24 == 10, "unexpected StringReader field token");
            const auto rid = token & mask;
            require(rid && rid <= t.count(10), "invalid StringReader field MemberRef");
            const auto parent = t.get(10, rid, 0);
            require((parent & 7u) == 4u, "expected TypeSpec parent for span field");
            const auto spec_rid = parent >> 3;
            require(spec_rid && spec_rid <= t.count(27), "invalid span field TypeSpec");
            const auto ts = t.blob(t.get(27, spec_rid, 0));
            const auto name = t.string(t.get(10, rid, 1));
            const auto sig = t.blob(t.get(10, rid, 2));
            const bool is_ros = match_blob(ts, {0x15, 0x11, ReadOnlySpanType, 1, 0x13, 0}) ||
                                match_blob(ts, {0x15, 0x11, ReadOnlySpanType, 1, 0x1e, 0}) ||
                                match_blob(ts, {0x15, 0x11, ReadOnlySpanType, 1, 3});
            const bool is_span = !is_ros && (match_blob(ts, {0x15, 0x11, SpanType, 1, 0x13, 0}) ||
                                             match_blob(ts, {0x15, 0x11, SpanType, 1, 3}));
            require(is_ros || is_span, "unexpected span field owner");
            if (name == "_reference" && match_blob(sig, {6, 0x10, 0x13, 0}))
                return is_ros ? RosRef : SpanRef;
            if (name == "_length" && match_blob(sig, {6, 8}))
                return is_ros ? RosLen : SpanLen;
            require(false, "unexpected span field member");
            return NoField;
        }

        Role resolve_call(Role caller, const Instruction& ins) const {
            const uint32_t token = ins.operand;
            if (token >> 24 == 6) {
                const auto found = by_token.find(token);
                require(found != by_token.end(), "unexpected StringReader MethodDef call");
                Role target = found->second;
                // Map virtual base slots to their verified StringReader/RuntimeType overrides.
                if (ins.op == 0x6f) {
                    if (target == TrDisposeBool &&
                        (caller == SrClose || caller == TrClose || caller == TrDispose))
                        return SrDisposeBool;
                    if (target == TrReadBufSlot && caller == TrReadBlockBuf)
                        return SrReadBuf;
                    if (target == TrReadSpanSlot && caller == SrReadBlockSpan)
                        return SrReadSpan;
                    if (target == TypeGetTypeHandleSlot && caller == ThTypeHandleOf)
                        return RtGetTypeHandle;
                }
                return target;
            }
            if (token >> 24 == 43) {
                const auto rid = token & mask;
                require(rid && rid <= t.count(43), "invalid StringReader MethodSpec");
                const auto coded = t.get(43, rid, 0);
                require(!(coded & 1u), "expected MethodDef in StringReader MethodSpec");
                const uint32_t mtok = 0x06000000u | (coded >> 1);
                const auto found = by_token.find(mtok);
                require(found != by_token.end(), "unexpected StringReader MethodSpec target");
                const Role target = found->second;
                const auto spec = t.blob(t.get(43, rid, 1));
                switch (target) {
                case UnsafeAsPointer:
                    require(match_blob(spec, {0x0a, 1, 0x18}), "bad AsPointer spec");
                    return target;
                case UnsafeAs:
                    require(match_blob(spec, {0x0a, 2, 0x1e, 0, 5}) ||
                            match_blob(spec, {0x0a, 2, 0x1e, 0, 6}), "bad Unsafe.As spec");
                    return target;
                case UnsafeBitCast:
                    require(match_blob(spec, {0x0a, 2, 0x1e, 0, 5}) ||
                            match_blob(spec, {0x0a, 2, 0x1e, 0, 6}), "bad Unsafe.BitCast spec");
                    return target;
                case UnsafeAddI32:
                    require(match_blob(spec, {0x0a, 1, 3}) || match_blob(spec, {0x0a, 1, 0x1e, 0}),
                            "bad Unsafe.Add(i32) spec");
                    return target;
                case UnsafeAddNInt:
                    require(match_blob(spec, {0x0a, 1, 3}) || match_blob(spec, {0x0a, 1, 0x13, 0}),
                            "bad Unsafe.Add(nint) spec");
                    return target;
                case UnsafeAddNUInt:
                    require(match_blob(spec, {0x0a, 1, 0x1e, 0}), "bad Unsafe.Add(nuint) spec");
                    return target;
                case MmArrayDataRef:
                    require(match_blob(spec, {0x0a, 1, 3}), "bad GetArrayDataReference spec");
                    return target;
                case MmGetReference:
                    require(match_blob(spec, {0x0a, 1, 0x1e, 0}), "bad GetReference spec");
                    return target;
                case RhHasRefs:
                case RhBitwiseEq:
                    require(match_blob(spec, {0x0a, 1, 0x1e, 0}), "bad RuntimeHelpers spec");
                    return target;
                case ThTypeHandleOf:
                    require(match_blob(spec, {0x0a, 1, 0x0e}), "bad TypeHandleOf spec");
                    return target;
                case BufMemmove:
                    require(match_blob(spec, {0x0a, 1, 3}) || match_blob(spec, {0x0a, 1, 0x13, 0}),
                            "bad Buffer.Memmove spec");
                    return target;
                case MemIndexOfAny:
                    require(match_blob(spec, {0x0a, 1, 3}), "bad MemoryExtensions.IndexOfAny spec");
                    return target;
                case ShIndexOfAny1:
                    require(match_blob(spec, {0x0a, 1, 5}) || match_blob(spec, {0x0a, 1, 6}),
                            "bad SpanHelpers.IndexOfAnyValueType(1) spec");
                    return target;
                case ShIndexOfAny2:
                    require(match_blob(spec, {0x0a, 2, 0x1e, 0, 0x15, 0x11, DontNegateType, 1, 0x1e, 0}),
                            "bad SpanHelpers.IndexOfAnyValueType(2) spec");
                    return target;
                case ShNonPackedIndexOfAny:
                    require(match_blob(spec, {0x0a, 2, 0x1e, 0, 0x1e, 1}),
                            "bad SpanHelpers.NonPackedIndexOfAnyValueType spec");
                    return target;
                case ShIndexOfAnyFallback:
                    require(match_blob(spec, {0x0a, 1, 0x1e, 0}), "bad SpanHelpers.IndexOfAny spec");
                    return target;
                case ArgRangeThrowIfNeg:
                case ArgRangeThrowIfGreater:
                    require(match_blob(spec, {0x0a, 1, 8}), "bad range guard spec");
                    return target;
                case ArgRangeThrowNeg:
                case ThrowGreater:
                    require(match_blob(spec, {0x0a, 1, 0x1e, 0}), "bad throw guard spec");
                    return target;
                default:
                    require(false, "unsupported StringReader MethodSpec target");
                    return RoleCount;
                }
            }
            require(token >> 24 == 10, "unexpected StringReader call token");
            const auto rid = token & mask;
            require(rid && rid <= t.count(10), "invalid StringReader MemberRef");
            const auto parent = t.get(10, rid, 0);
            require((parent & 7u) == 4u, "expected TypeSpec parent for StringReader MemberRef");
            const auto spec_rid = parent >> 3;
            require(spec_rid && spec_rid <= t.count(27), "invalid StringReader MemberRef TypeSpec");
            const auto ts = t.blob(t.get(27, spec_rid, 0));
            const auto name = t.string(t.get(10, rid, 1));
            const auto sig = t.blob(t.get(10, rid, 2));
            if (name == ".ctor" && match_blob(ts, {0x15, 0x11, ReadOnlySpanType, 1, 3}) &&
                match_blob(sig, {0x20, 2, 1, 0x10, 0x13, 0, 8}))
                return RosCtor;
            if (name == "get_Item" && match_blob(ts, {0x15, 0x11, ReadOnlySpanType, 1, 3}) &&
                match_blob(sig, {0x20, 1, 0x1f, InAttrType, 0x10, 0x13, 0, 8}))
                return RosGetItem;
            if (name == "get_Length" &&
                (match_blob(ts, {0x15, 0x11, ReadOnlySpanType, 1, 0x1e, 0}) ||
                 match_blob(ts, {0x15, 0x11, ReadOnlySpanType, 1, 3})) &&
                match_blob(sig, {0x20, 0, 8}))
                return RosGetLength;
            if (name == "CopyTo" && match_blob(ts, {0x15, 0x11, ReadOnlySpanType, 1, 3}) &&
                match_blob(sig, {0x20, 1, 1, 0x15, 0x11, SpanType, 1, 0x13, 0}))
                return RosCopyTo;
            if (name == "get_Length" &&
                (match_blob(ts, {0x15, 0x11, SpanType, 1, 3}) ||
                 match_blob(ts, {0x15, 0x11, SpanType, 1, 0x13, 0})) &&
                match_blob(sig, {0x20, 0, 8}))
                return SpanGetLength;
            if (name == "IsNegative" && match_blob(ts, {0x15, 0x12, NumberBaseIface, 1, 0x1e, 0}) &&
                match_blob(sig, {0, 1, 2, 0x13, 0})) {
                require(caller == ArgRangeThrowIfNeg && ins.op == 0x28 &&
                        ins.constraint >> 24 == 27 &&
                        match_blob(t.blob(t.get(27, ins.constraint & mask, 0)), {0x1e, 0}),
                        "invalid constrained IsNegative call");
                return Int32IsNegative;
            }
            if (name == "CompareTo" && match_blob(ts, {0x15, 0x12, ComparableIface, 1, 0x1e, 0}) &&
                match_blob(sig, {0x20, 1, 8, 0x13, 0})) {
                require(caller == ArgRangeThrowIfGreater && ins.op == 0x6f &&
                        ins.constraint >> 24 == 27 &&
                        match_blob(t.blob(t.get(27, ins.constraint & mask, 0)), {0x1e, 0}),
                        "invalid constrained CompareTo call");
                return Int32CompareTo;
            }
            if (name == "op_Equality" &&
                match_blob(ts, {0x15, 0x12, EqOpsIface, 3, 0x1e, 0, 0x1e, 0, 2}) &&
                match_blob(sig, {0, 2, 0x13, 2, 0x13, 0, 0x13, 1})) {
                require(caller == ShNonPackedIndexOfAny && ins.op == 0x28 &&
                        ins.constraint >> 24 == 27 &&
                        match_blob(t.blob(t.get(27, ins.constraint & mask, 0)), {0x1e, 0}),
                        "invalid constrained op_Equality call");
                return Int16Eq;
            }
            if (name == "NegateIfNeeded" &&
                match_blob(ts, {0x15, 0x12, NegatorIface, 1, 0x1e, 0}) &&
                match_blob(sig, {0, 1, 2, 2})) {
                require(caller == ShNonPackedIndexOfAny && ins.op == 0x28 &&
                        ins.constraint >> 24 == 27 &&
                        match_blob(t.blob(t.get(27, ins.constraint & mask, 0)), {0x1e, 1}),
                        "invalid constrained NegateIfNeeded call");
                return DontNegate;
            }
            if (name == "get_Count" && match_blob(ts, {0x15, 0x11, Vec128Generic, 1, 0x1e, 0}) &&
                match_blob(sig, {0, 0, 8}))
                return Vec128Count;
            require(false, "unsupported StringReader MemberRef call");
            return RoleCount;
        }

        uint32_t resolve_ldtoken(Role role, uint32_t token) const {
            if (token == type_of(StringReaderType)) return id_string_reader;
            if (token == type_of(ByteType)) return id_byte_type;
            if (token >> 24 == 27) {
                const auto rid = token & mask;
                require(rid && rid <= t.count(27), "invalid StringReader ldtoken TypeSpec");
                if (match_blob(t.blob(t.get(27, rid, 0)), {0x1e, 0})) {
                    if (role == ThTypeHandleOf) return id_string_type;
                    if (role == ShNonPackedIndexOfAny) return id_int16_type;
                }
            }
            require(false, "unsupported StringReader ldtoken");
            return 0;
        }

        void decode_body(Role role) {
            auto& body = graph.bodies[role];
            const auto& m = *body.fn.method;
            require(m.rva && m.il_size && !(m.impl_flags & 0x1003u) && !(m.flags & 0x2400u),
                    "missing StringReader CoreLib IL body");
            decode(core, body.fn);
            require(!body.fn.code.empty() && body.fn.code.size() <= 4096u, "invalid StringReader IL size");
            require(body.fn.handlers.empty(), "unexpected StringReader EH clauses");
            graph.total_bytes += m.il_size;
            if (role == ThrowHelperNull || role == ThrowHelperArgName) return;

            body.edges.resize(body.fn.code.size());
            // Identify unreachable SIMD / packed regions driven by known-false hardware queries.
            if (role == ShIndexOfAny2) {
                require(body.fn.code.size() >= 6 && body.fn.code[0].op == 0x28 &&
                        (body.fn.code[1].op == 0x2c || body.fn.code[1].op == 0x39),
                        "unexpected IndexOfAnyValueType(2) layout");
                body.skip_start = 2u;
                body.skip_end = body.fn.code[1].target;
                require(body.skip_end > body.skip_start && body.skip_end < body.fn.code.size(),
                        "invalid IndexOfAnyValueType(2) skip target");
            } else if (role == ShNonPackedIndexOfAny) {
                require(body.fn.code.size() >= 10 && body.fn.code[0].op == 0x28 &&
                        (body.fn.code[1].op == 0x2c || body.fn.code[1].op == 0x39) &&
                        (body.fn.code[4].op == 0x2f || body.fn.code[4].op == 0x3c),
                        "unexpected NonPackedIndexOfAnyValueType layout");
                body.skip_start = body.fn.code[4].target;
                body.skip_end = static_cast<uint32_t>(body.fn.code.size());
                require(body.skip_start > 5u && body.skip_start < body.skip_end,
                        "invalid NonPackedIndexOfAnyValueType SIMD target");
            }

            for (size_t i = 0; i < body.fn.code.size(); ++i) {
                if (body.skip_end > body.skip_start && i >= body.skip_start && i < body.skip_end) continue;
                const auto& ins = body.fn.code[i];
                auto& edge = body.edges[i];
                if (ins.op == 0x28 || ins.op == 0x6f || ins.op == 0x73) {
                    edge.target = resolve_call(role, ins);
                } else if (ins.op == 0x7b || ins.op == 0x7c || ins.op == 0x7d || ins.op == 0x7e) {
                    edge.field = resolve_field(ins.operand);
                } else if (ins.op == 0xd0) {
                    edge.token_id = resolve_ldtoken(role, ins.operand);
                } else if (ins.op == 0x72) {
                    require(ins.operand >> 24 == 0x70, "invalid StringReader ldstr token");
                    edge.text = metadata::UserStringHeap(core.pe).read(ins.operand, m.il_offset + ins.il + 1, 1024);
                } else if (ins.op == 0x75) {
                    require(ins.operand == type_of(RuntimeType), "unexpected StringReader isinst");
                } else if (ins.op == 0x71) {
                    require(role == ShNonPackedIndexOfAny && ins.operand >> 24 == 27 &&
                            match_blob(t.blob(t.get(27, ins.operand & mask, 0)), {0x1e, 0}),
                            "unexpected StringReader ldobj");
                } else if (ins.op == 0x8c) {
                    require(role == ArgRangeThrowNeg && ins.operand >> 24 == 27 &&
                            match_blob(t.blob(t.get(27, ins.operand & mask, 0)), {0x1e, 0}),
                            "unexpected StringReader box");
                } else if (ins.op == 0xfe15) {
                    require((role == MemAsSpan1 || role == MemAsSpan2) && ins.operand >> 24 == 27 &&
                            match_blob(t.blob(t.get(27, ins.operand & mask, 0)),
                                       {0x15, 0x11, ReadOnlySpanType, 1, 3}),
                            "unexpected StringReader initobj");
                } else if (ins.op == 0xfe1c) {
                    require((role == MemIndexOfAny || role == BufMemmove) && ins.operand >> 24 == 27 &&
                            match_blob(t.blob(t.get(27, ins.operand & mask, 0)), {0x1e, 0}),
                            "unexpected StringReader sizeof");
                }
            }
        }

        void verify_throw_helper() {
            // Verify ThrowHelper::ThrowArgumentNullException(ExceptionArgument) and
            // extract ExceptionArgument.s (17 -> "s") directly from GetArgumentName switch IL.
            const auto& th = graph.bodies[ThrowHelperNull].fn.code;
            require(th.size() == 4 && th[0].op == 0x02 && th[1].op == 0x28 &&
                    th[1].operand == graph.bodies[ThrowHelperArgName].fn.method->token &&
                    th[2].op == 0x73 && th[2].operand == graph.bodies[ArgNullCtor].fn.method->token &&
                    th[3].op == 0x7a,
                    "unexpected ThrowHelper.ThrowArgumentNullException body");
            const auto& name_code = graph.bodies[ThrowHelperArgName].fn.code;
            size_t sw = name_code.size();
            for (size_t i = 0; i < name_code.size(); ++i) {
                if (name_code[i].op == 0x45) {
                    sw = i;
                    break;
                }
            }
            require(sw < name_code.size() && sw >= 1 && name_code[sw - 1].op == 0x02,
                    "missing ThrowHelper.GetArgumentName switch");
            const auto& arms = name_code[sw].targets;
            // Collect ExceptionArgument values passed to ThrowHelperNull in SrCtor.
            const auto& ctor_code = graph.bodies[SrCtor].fn.code;
            for (size_t i = 0; i < ctor_code.size(); ++i) {
                if (ctor_code[i].op == 0x28 && graph.bodies[SrCtor].edges[i].target == ThrowHelperNull) {
                    require(i > 0, "missing ExceptionArgument before ThrowHelper");
                    const auto& prev = ctor_code[i - 1];
                    int32_t arg_id = -1;
                    if (prev.op >= 0x16 && prev.op <= 0x1e) arg_id = static_cast<int32_t>(prev.op - 0x16);
                    else if (prev.op == 0x1f || prev.op == 0x20) arg_id = interp::signed_bits(prev.operand);
                    require(arg_id >= 0 && static_cast<size_t>(arg_id) < arms.size(),
                            "invalid ExceptionArgument selector");
                    const uint32_t arm_pc = arms[static_cast<size_t>(arg_id)];
                    require(arm_pc + 1 < name_code.size() &&
                            name_code[arm_pc].op == 0x72 && name_code[arm_pc + 1].op == 0x2a,
                            "unexpected GetArgumentName switch arm");
                    const auto& name_method = *graph.bodies[ThrowHelperArgName].fn.method;
                    graph.arg_names[static_cast<uint32_t>(arg_id)] =
                        metadata::UserStringHeap(core.pe).read(
                            name_code[arm_pc].operand, name_method.il_offset + name_code[arm_pc].il + 1, 1024);
                }
            }
            require(!graph.arg_names.empty(), "missing StringReader ThrowHelper argument");

            // Preload verified SR resource strings directly from CoreLib's .resources stream.
            for (const Role sr_role : {SrInvalidOffLen, SrReaderClosed, SrMustBeNonNeg}) {
                const auto& sc = graph.bodies[sr_role].fn.code;
                require(sc.size() == 3 && sc[0].op == 0x72 && sc[1].op == 0x28 &&
                        graph.bodies[sr_role].edges[1].target == SrGetResource && sc[2].op == 0x2a,
                        "unexpected SR getter body");
                const auto& key = graph.bodies[sr_role].edges[0].text;
                try {
                    graph.resources[key] = linked_resource(core, key);
                } catch (const StorageError& error) {
                    throw metadata::ParseError{error.status, 0, error.reason};
                }
            }
        }

        void verify_all();
    };

    struct Frame {
        std::array<Word, 12> stack{};
        std::array<Word, 8> locals{};
        std::array<Word, 6> args{};
        size_t top = 0;
        bool reached = false;
    };

    struct Execution {
        const CoreGraph& graph;
        io_record::Readers* readers = nullptr;
        StringPool* strings = nullptr;
        Chars* chars = nullptr;
        const interp::Options* options = nullptr;
        LinkedListItem::Trace* trace = nullptr;
        Fault* fault = nullptr;
        interp::Result result{};
        bool verify = false;
        std::vector<std::u16string> new_strings;
        Word pending_ros{};
        uint32_t pending_rth_type = 0;
        uint32_t pending_th_addr = 0;
        Fault pending_error{};

        void fail_at(int32_t status, const Method& method, uint32_t il, const char* reason) {
            result.status = status;
            result.reason = reason;
            result.method = &method;
            result.il_offset = il;
            result.image = graph.image;
        }

        void event(const Method& caller, const Instruction& site, const Method& callee, const char* kind) {
            if (!trace) return;
            auto& slot = trace->at(trace->used++);
            slot = {&caller, &site, &callee, kind};
        }

        std::u16string_view read_text(const Word& w) const {
            if (w.kind == BufNewString) {
                require(w.value && w.value <= new_strings.size(), "invalid new string handle");
                return new_strings[static_cast<size_t>(w.value - 1)];
            }
            require(w.value != 0, "null string access");
            return strings->text(static_cast<uint32_t>(w.value));
        }

        uint32_t materialize_text(const Word& w) {
            if (w.kind == BufNewString) {
                require(w.value && w.value <= new_strings.size(), "invalid new string handle");
                return strings->create(new_strings[static_cast<size_t>(w.value - 1)]);
            }
            return static_cast<uint32_t>(w.value);
        }

        size_t buffer_char_len(uint8_t bkind, uint32_t owner) const {
            if (bkind == BufString) return owner ? strings->text(owner).size() : 0u;
            if (bkind == BufCharArray) return owner ? chars->size(owner) : 0u;
            if (bkind == BufNewString) return owner && owner <= new_strings.size() ? new_strings[owner - 1].size() : 0u;
            return 0u;
        }

        char16_t load_char(const Word& ref, const Method& caller, uint32_t il) {
            if (ref.size != 2u) {
                fail_at(3, caller, il, "invalid char byref unit size");
                return 0;
            }
            const size_t limit = buffer_char_len(ref.kind, ref.extra);
            if (ref.value >= limit) {
                fail_at(3, caller, il, "char byref out of bounds");
                return 0;
            }
            const size_t idx = static_cast<size_t>(ref.value);
            if (ref.kind == BufString) return strings->text(ref.extra)[idx];
            if (ref.kind == BufCharArray) return chars->array(ref.extra)[idx];
            return new_strings[ref.extra - 1][idx];
        }

        Word read_field(FieldId fid, const Word& obj, const Method& caller, uint32_t il) {
            switch (fid) {
            case SrString:
                return {Tag::Text, verify ? 0u : readers->source_field(static_cast<uint32_t>(obj.value)),
                        0, 0, BufString, false};
            case SrPos:
                return {Tag::I32, verify ? 0u : static_cast<uint32_t>(readers->pos_field(static_cast<uint32_t>(obj.value))),
                        0, 0, BufNone, false};
            case StrLength:
                return {Tag::I32, verify ? 0u : static_cast<uint32_t>(read_text(obj).size()),
                        0, 0, BufNone, false};
            case StrEmpty:
                return {Tag::Text, verify ? 1u : strings->symbol(u""), 0, 0, BufString, false};
            case RosRef:
                return {Tag::Byref, obj.value, obj.extra, 2u, obj.kind, false};
            case RosLen:
                return {Tag::I32, obj.size, 0, 0, BufNone, false};
            case SpanRef:
                return {Tag::Byref, obj.value, obj.extra, 2u, obj.kind, false};
            case SpanLen:
                return {Tag::I32, obj.size, 0, 0, BufNone, false};
            case MtFlags:
                // StringReader has no finalizer (HasFinalizer flag 0x100000 is clear).
                return {Tag::I32, 0u, 0, 0, BufNone, true};
            case MtAux:
                return {Tag::AuxPtr, obj.value, 0, 0, BufNone, false};
            case HandleType:
                return {Tag::TypeObject, obj.value, 0, 0, BufNone, obj.known};
            case RtHandle:
                return {Tag::Native, obj.value, 0, 0, BufNone, obj.known};
            case NativeAddr:
                return {Tag::MethodTablePtr, obj.value, 0, 0, BufNone, obj.known};
            default:
                fail_at(3, caller, il, "unsupported StringReader ldfld");
                return {};
            }
        }

        void write_field(FieldId fid, const Word& obj, const Word& val,
                         const Method& caller, uint32_t il) {
            switch (fid) {
            case SrString:
                if (!verify) readers->set_source_field(static_cast<uint32_t>(obj.value), materialize_text(val));
                return;
            case SrPos:
                if (!verify) readers->set_pos_field(static_cast<uint32_t>(obj.value),
                                                    interp::signed_bits(static_cast<uint32_t>(val.value)));
                return;
            case RosRef:
                pending_ros.tag = Tag::RosVal;
                pending_ros.value = val.value;
                pending_ros.extra = val.extra;
                pending_ros.kind = val.kind;
                return;
            case RosLen:
                pending_ros.tag = Tag::RosVal;
                pending_ros.size = static_cast<uint32_t>(val.value);
                return;
            case HandleType:
                pending_rth_type = static_cast<uint32_t>(val.value);
                return;
            case NativeAddr:
                pending_th_addr = static_cast<uint32_t>(val.value);
                return;
            default:
                fail_at(3, caller, il, "unsupported StringReader stfld");
                return;
            }
        }

        void run_throw_helper_null(const Method& caller, const Instruction& site, uint32_t arg_id, uint32_t depth) {
            const auto& th_method = *graph.bodies[ThrowHelperNull].fn.method;
            const auto& th_code = graph.bodies[ThrowHelperNull].fn.code;
            const auto& name_method = *graph.bodies[ThrowHelperArgName].fn.method;
            if (depth >= options->max_depth) {
                fail_at(7, th_method, 0, "StringReader call depth");
                return;
            }
            event(caller, site, th_method, "enter");
            if (options->on_enter) options->on_enter(options->user, th_method, depth + 1);
            const auto found = graph.arg_names.find(arg_id);
            if (found == graph.arg_names.end()) {
                fail_at(5, th_method, 0, "unverified ExceptionArgument");
                return;
            }
            event(th_method, th_code[1], name_method, "enter");
            if (options->on_enter) options->on_enter(options->user, name_method, depth + 2);
            result.steps += 3;
            event(th_method, th_code[1], name_method, "return");
            event(th_method, th_code[2], *graph.bodies[ArgNullCtor].fn.method, "service");
            event(th_method, th_code[3], th_method, "throw");
            if (fault) {
                fault->reason = "System.ArgumentNullException";
                fault->parameter = found->second;
                fault->message.clear();
                fault->has_actual = false;
                fault->hresult = 0x80004003u;
                fault->arity = 1;
            }
            fail_at(6, th_method, th_code[3].il, "System.ArgumentNullException");
            event(caller, site, th_method, "unwind");
        }

        Word invoke_service(Role target_role, const std::array<Word, 6>& args,
                            const Method& caller, const Instruction& site) {
            switch (target_role) {
            case GetMethodTable:
                return {Tag::MethodTablePtr, id_string_reader, 0, 0, BufNone, false};
            case UnsafeAsPointer:
                return {Tag::ClassPtr, args[0].value, 0, 0, BufNone, false};
            case UnsafeAs: {
                Word out = args[0];
                // Buffer.Memmove casts ref char -> ref byte; MemoryExtensions.IndexOfAny casts ref char -> ref short.
                if (caller.token == graph.bodies[BufMemmove].fn.method->token) {
                    if (out.size != 2u) {
                        fail_at(3, caller, site.il, "unexpected Unsafe.As unit size");
                        return {};
                    }
                    out.value *= 2u;
                    out.size = 1u;
                }
                return out;
            }
            case UnsafeBitCast:
                return {Tag::I32, static_cast<uint32_t>(static_cast<int32_t>(static_cast<int16_t>(args[0].value))),
                        0, 0, BufNone, args[0].known};
            case UnsafeAddI32:
            case UnsafeAddNInt:
            case UnsafeAddNUInt: {
                Word out = args[0];
                const int64_t delta = target_role == UnsafeAddI32
                    ? static_cast<int64_t>(interp::signed_bits(static_cast<uint32_t>(args[1].value)))
                    : static_cast<int64_t>(args[1].value);
                const int64_t next = static_cast<int64_t>(out.value) + delta;
                const size_t limit = buffer_char_len(out.kind, out.extra);
                if (next < 0 || static_cast<uint64_t>(next) > limit) {
                    fail_at(3, caller, site.il, "StringReader Unsafe.Add out of bounds");
                    return {};
                }
                out.value = static_cast<uint64_t>(next);
                return out;
            }
            case MmArrayDataRef:
                return {Tag::Byref, 0u, static_cast<uint32_t>(args[0].value), 2u, BufCharArray, false};
            case RhHasRefs:
                return {Tag::I32, 0u, 0, 0, BufNone, true};
            case RhBitwiseEq:
                return {Tag::I32, 1u, 0, 0, BufNone, true};
            case Sse2Supported:
                return {Tag::I32, 0u, 0, 0, BufNone, true};
            case Vec128Accel:
                return {Tag::I32, 0u, 0, 0, BufNone, true};
            case ShMemmove: {
                const Word& dst = args[0];
                const Word& src = args[1];
                const uint64_t bytes = args[2].value;
                if (!bytes) return {};
                if (dst.size != 1u || src.size != 1u || (dst.value & 1u) || (src.value & 1u) || (bytes & 1u)) {
                    fail_at(3, caller, site.il, "unaligned StringReader Memmove");
                    return {};
                }
                const uint64_t d_off = dst.value / 2u;
                const uint64_t s_off = src.value / 2u;
                const uint64_t count = bytes / 2u;
                const size_t d_len = buffer_char_len(dst.kind, dst.extra);
                const size_t s_len = buffer_char_len(src.kind, src.extra);
                if (d_off > d_len || count > d_len - d_off || s_off > s_len || count > s_len - s_off) {
                    fail_at(3, caller, site.il, "StringReader Memmove out of bounds");
                    return {};
                }
                if (src.kind != BufString) {
                    fail_at(3, caller, site.il, "unexpected StringReader Memmove source");
                    return {};
                }
                const auto view = std::u16string_view(strings->text(src.extra))
                    .substr(static_cast<size_t>(s_off), static_cast<size_t>(count));
                if (dst.kind == BufCharArray) {
                    chars->copy(dst.extra, static_cast<uint32_t>(d_off), view);
                } else if (dst.kind == BufNewString) {
                    auto& target = new_strings.at(dst.extra - 1);
                    std::copy(view.begin(), view.end(), target.begin() + static_cast<ptrdiff_t>(d_off));
                } else {
                    fail_at(3, caller, site.il, "unexpected StringReader Memmove destination");
                }
                return {};
            }
            case StrFastAlloc2: {
                const int64_t len = static_cast<int64_t>(args[1].value);
                if (len < 0 || len > 0x10000000) {
                    fail_at(7, caller, site.il, "StringReader string allocation limit");
                    return {};
                }
                if (new_strings.size() >= 256u) {
                    fail_at(7, caller, site.il, "StringReader allocation count limit");
                    return {};
                }
                new_strings.emplace_back(static_cast<size_t>(len), char16_t{0});
                return {Tag::Text, new_strings.size(), 0, 0, BufNewString, false};
            }
            case SrGetResource: {
                const auto key = std::u16string(read_text(args[0]));
                const auto found = graph.resources.find(key);
                if (found == graph.resources.end()) {
                    fail_at(5, caller, site.il, "unverified CoreLib resource key");
                    return {};
                }
                return {Tag::Text, strings->create(found->second), 0, 0, BufString, false};
            }
            case SrFormat2: {
                const auto fmt = std::u16string(read_text(args[0]));
                const auto first = std::u16string(read_text(args[1]));
                return {Tag::Text, strings->create(linked_format(fmt, first, 8, args[2].value, nullptr)),
                        0, 0, BufString, false};
            }
            case ArgNullCtor: {
                pending_error = {};
                pending_error.reason = "System.ArgumentNullException";
                if (args[0].value) pending_error.parameter = std::u16string(read_text(args[0]));
                pending_error.hresult = 0x80004003u;
                pending_error.arity = 1;
                return {Tag::ErrorObj, 1u};
            }
            case ArgRangeCtor3: {
                pending_error = {};
                pending_error.reason = "System.ArgumentOutOfRangeException";
                if (args[0].value) pending_error.parameter = std::u16string(read_text(args[0]));
                pending_error.actual = interp::signed_bits(static_cast<uint32_t>(args[1].value));
                pending_error.has_actual = true;
                if (args[2].value) pending_error.message = std::u16string(read_text(args[2]));
                pending_error.hresult = 0x80131502u;
                pending_error.arity = 3;
                return {Tag::ErrorObj, 1u};
            }
            case ArgExCtor: {
                pending_error = {};
                pending_error.reason = "System.ArgumentException";
                if (args[0].value) pending_error.message = std::u16string(read_text(args[0]));
                pending_error.hresult = 0x80070057u;
                pending_error.arity = 1;
                return {Tag::ErrorObj, 1u};
            }
            case ObjDispCtor: {
                pending_error = {};
                pending_error.reason = "System.ObjectDisposedException";
                if (args[0].value) pending_error.parameter = std::u16string(read_text(args[0]));
                if (args[1].value) pending_error.message = std::u16string(read_text(args[1]));
                pending_error.hresult = 0x80131622u;
                pending_error.arity = 2;
                return {Tag::ErrorObj, 1u};
            }
            default:
                fail_at(5, caller, site.il, "unsupported StringReader service");
                return {};
            }
        }

        Word execute_body(Role role, const std::array<Word, 6>& initial_args, uint32_t depth) {
            const auto& body = graph.bodies[role];
            const auto& fn = body.fn;
            const auto& method = *fn.method;
            const auto& code = fn.code;
            const auto& spec = rule(role);

            std::vector<Frame> incoming;
            std::vector<size_t> pending;
            Frame frame{};
            frame.reached = true;
            frame.args = initial_args;
            if (verify) {
                incoming.resize(code.size());
                incoming.at(0) = frame;
                pending.push_back(0);
            } else {
                if (depth > options->max_depth) {
                    fail_at(7, method, 0, "StringReader call depth");
                    return {};
                }
                if (options->on_enter) options->on_enter(options->user, method, depth);
            }

            const auto is_excluded = [&](size_t idx) {
                return body.skip_end > body.skip_start && idx >= body.skip_start && idx < body.skip_end;
            };

            const auto merge = [&](size_t dest_pc, const Frame& next_frame) {
                require(dest_pc < incoming.size(), "invalid StringReader branch target");
                require(!is_excluded(dest_pc), "branch enters excluded StringReader region");
                auto& dest = incoming[dest_pc];
                if (!dest.reached) {
                    dest = next_frame;
                    dest.reached = true;
                    pending.push_back(dest_pc);
                    return;
                }
                require(dest.top == next_frame.top, "StringReader stack height mismatch");
                bool changed = false;
                for (size_t i = 0; i < dest.top; ++i) {
                    require(dest.stack[i].tag == next_frame.stack[i].tag, "StringReader stack type mismatch");
                    if (dest.stack[i].known &&
                        (!next_frame.stack[i].known || dest.stack[i].value != next_frame.stack[i].value)) {
                        dest.stack[i].known = false;
                        changed = true;
                    }
                }
                for (size_t i = 0; i < dest.locals.size(); ++i) {
                    if (dest.locals[i].tag != Tag::Empty && next_frame.locals[i].tag == Tag::Empty) {
                        dest.locals[i] = {};
                        changed = true;
                    } else if (dest.locals[i].known &&
                               (!next_frame.locals[i].known || dest.locals[i].value != next_frame.locals[i].value)) {
                        dest.locals[i].known = false;
                        changed = true;
                    }
                }
                if (changed) pending.push_back(dest_pc);
            };

            const auto push = [&](Word w) {
                require(w.tag != Tag::Empty && frame.top < method.max_stack && frame.top < frame.stack.size(),
                        "StringReader stack overflow");
                frame.stack[frame.top++] = w;
            };
            const auto pop = [&](Tag expected) -> Word {
                require(frame.top && frame.stack[frame.top - 1].tag == expected,
                        "StringReader stack type mismatch");
                return frame.stack[--frame.top];
            };
            const auto pop_any = [&]() -> Word {
                require(frame.top, "StringReader stack underflow");
                return frame.stack[--frame.top];
            };

            size_t pc = 0;
            size_t returns = 0;
            size_t throws = 0;
            while (verify ? !pending.empty() : pc < code.size()) {
                if (verify) {
                    pc = pending.back();
                    pending.pop_back();
                    frame = incoming[pc];
                } else {
                    if (result.steps >= options->budget || (trace && trace->used >= (1u << 20))) {
                        fail_at(7, method, code[pc].il, "StringReader execution limit");
                        return {};
                    }
                    ++result.steps;
                }
                if (is_excluded(pc)) {
                    if (verify) require(false, "reached excluded StringReader region");
                    fail_at(5, method, code[pc].il, "unreachable StringReader region");
                    return {};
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
                    Word w = frame.args.at(ins.operand);
                    w.slot = static_cast<uint8_t>(ins.operand);
                    if (w.tag == Tag::SpanVal) w.tag = Tag::SpanAddr;
                    else if (w.tag == Tag::RosVal) w.tag = Tag::RosAddr;
                    else if (w.tag == Tag::TypeHandleVal) w.tag = Tag::TypeHandleAddr;
                    else if (w.tag == Tag::I32) w.tag = Tag::I32Addr;
                    else require(false, "unsupported StringReader ldarga.s");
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
                    Word w = frame.locals.at(ins.operand);
                    w.slot = static_cast<uint8_t>(ins.operand);
                    if (w.tag == Tag::RosVal || role == MemAsSpan1 || role == MemAsSpan2)
                        w.tag = Tag::RosAddr;
                    else if (w.tag == Tag::NativeHandleVal || role == StrFastAlloc1)
                        w.tag = Tag::NativeHandleAddr;
                    else require(false, "unsupported StringReader ldloca.s");
                    push(w);
                    break;
                }
                case 0x14:
                    push({Tag::Text, 0u, 0, 0, BufString, true});
                    break;
                case 0x15: case 0x16: case 0x17: case 0x18: case 0x19:
                case 0x1a: case 0x1b: case 0x1c: case 0x1d: case 0x1e:
                    push({Tag::I32, static_cast<uint32_t>(static_cast<int32_t>(ins.op) - 0x16),
                          0, 0, BufNone, true});
                    break;
                case 0x1f: case 0x20:
                    push({Tag::I32, ins.operand, 0, 0, BufNone, true});
                    break;
                case 0x25: {
                    require(frame.top > 0, "StringReader dup underflow");
                    push(frame.stack[frame.top - 1]);
                    break;
                }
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
                case 0x2e: case 0x3b: case 0x2f: case 0x3c: case 0x30: case 0x3d:
                case 0x31: case 0x3e: case 0x32: case 0x3f:
                case 0x33: case 0x40: case 0x34: case 0x41: case 0x35: case 0x42:
                case 0x36: case 0x43: case 0x37: case 0x44: {
                    const Word r = pop_any();
                    const Word l = pop_any();
                    require(l.tag == r.tag, "StringReader branch operand mismatch");
                    bool take = false;
                    const bool known = l.known && r.known;
                    if (l.tag == Tag::I32) {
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
                    } else if (l.tag == Tag::I64 || l.tag == Tag::Native || l.tag == Tag::TypeObject) {
                        const uint64_t ua = l.value, ub = r.value;
                        switch (ins.op) {
                        case 0x2e: case 0x3b: take = ua == ub; break;
                        case 0x33: case 0x40: take = ua != ub; break;
                        case 0x34: case 0x41: take = ua >= ub; break;
                        case 0x35: case 0x42: take = ua > ub; break;
                        case 0x36: case 0x43: take = ua <= ub; break;
                        case 0x37: case 0x44: take = ua < ub; break;
                        default: require(false, "unsupported wide branch"); break;
                        }
                    } else {
                        require(false, "unsupported StringReader branch tag");
                    }
                    branch(known, take);
                    break;
                }
                case 0x58: {
                    const Word r = pop_any();
                    const Word l = pop_any();
                    require(l.tag == r.tag && (l.tag == Tag::I32 || l.tag == Tag::I64 || l.tag == Tag::Native),
                            "StringReader add mismatch");
                    if (l.tag == Tag::I32) {
                        const uint32_t sum = static_cast<uint32_t>(l.value) + static_cast<uint32_t>(r.value);
                        push({Tag::I32, sum, 0, 0, BufNone, l.known && r.known});
                    } else {
                        push({l.tag, l.value + r.value, 0, 0, BufNone, l.known && r.known});
                    }
                    break;
                }
                case 0x59: {
                    const Word r = pop(Tag::I32);
                    const Word l = pop(Tag::I32);
                    const uint32_t diff = static_cast<uint32_t>(l.value) - static_cast<uint32_t>(r.value);
                    push({Tag::I32, diff, 0, 0, BufNone, l.known && r.known});
                    break;
                }
                case 0x5a: {
                    const Word r = pop(Tag::Native);
                    const Word l = pop(Tag::Native);
                    push({Tag::Native, l.value * r.value, 0, 0, BufNone, l.known && r.known});
                    break;
                }
                case 0x5f: {
                    const Word r = pop(Tag::I32);
                    const Word l = pop(Tag::I32);
                    push({Tag::I32, static_cast<uint32_t>(l.value & r.value), 0, 0, BufNone, l.known && r.known});
                    break;
                }
                case 0x69: {
                    const Word v = pop_any();
                    require(v.tag == Tag::I32 || v.tag == Tag::Native, "bad StringReader conv.i4");
                    push({Tag::I32, static_cast<uint32_t>(v.value), 0, 0, BufNone, v.known});
                    break;
                }
                case 0x6e: {
                    const Word v = pop(Tag::I32);
                    push({Tag::I64, static_cast<uint64_t>(static_cast<uint32_t>(v.value)), 0, 0, BufNone, v.known});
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
                    const Word r = pop(Tag::I32);
                    const Word l = pop(Tag::I32);
                    push({Tag::I32, static_cast<uint32_t>(l.value) == static_cast<uint32_t>(r.value) ? 1u : 0u,
                          0, 0, BufNone, l.known && r.known});
                    break;
                }
                case 0xfe03: {
                    const Word r = pop(Tag::I32);
                    const Word l = pop(Tag::I32);
                    push({Tag::I32, static_cast<uint32_t>(l.value) > static_cast<uint32_t>(r.value) ? 1u : 0u,
                          0, 0, BufNone, l.known && r.known});
                    break;
                }
                case 0xfe04: {
                    const Word r = pop(Tag::I32);
                    const Word l = pop(Tag::I32);
                    const int32_t a = interp::signed_bits(static_cast<uint32_t>(l.value));
                    const int32_t b = interp::signed_bits(static_cast<uint32_t>(r.value));
                    push({Tag::I32, a < b ? 1u : 0u, 0, 0, BufNone, l.known && r.known});
                    break;
                }
                case 0x49: {
                    const Word ref = pop(Tag::Byref);
                    const uint16_t ch = verify ? 0u : static_cast<uint16_t>(load_char(ref, method, ins.il));
                    if (!verify && result.status) return {};
                    push({Tag::I32, ch, 0, 0, BufNone, false});
                    break;
                }
                case 0x4a: {
                    const Word addr = pop(Tag::I32Addr);
                    push({Tag::I32, addr.value, 0, 0, BufNone, addr.known});
                    break;
                }
                case 0x50: {
                    const Word ptr = pop(Tag::ClassPtr);
                    push({Tag::TypeObject, ptr.value, 0, 0, BufNone, ptr.known});
                    break;
                }
                case 0x71: {
                    const Word ref = pop(Tag::Byref);
                    const uint16_t ch = verify ? 0u : static_cast<uint16_t>(load_char(ref, method, ins.il));
                    if (!verify && result.status) return {};
                    const int32_t s16 = static_cast<int32_t>(static_cast<int16_t>(ch));
                    push({Tag::I32, static_cast<uint32_t>(s16), 0, 0, BufNone, false});
                    break;
                }
                case 0x72:
                    push({Tag::Text, verify ? 1u : strings->create(edge.text), 0, 0, BufString, false});
                    break;
                case 0x75: {
                    const Word obj = pop(Tag::TypeObject);
                    push({Tag::TypeObject, obj.value, 0, 0, BufNone, obj.known});
                    break;
                }
                case 0x7b: {
                    const Word obj = pop_any();
                    const Word val = read_field(edge.field, obj, method, ins.il);
                    if (!verify && result.status) return {};
                    push(val);
                    break;
                }
                case 0x7c: {
                    const Word obj = pop_any();
                    if (edge.field == StrFirstChar) {
                        push({Tag::Byref, 0u, static_cast<uint32_t>(obj.value), 2u, obj.kind, false});
                    } else if (edge.field == AuxExposedRaw) {
                        push({Tag::RawClassSlot, obj.value, 0, 0, BufNone, obj.known});
                    } else {
                        require(false, "unsupported StringReader ldflda");
                    }
                    break;
                }
                case 0x7d: {
                    const Word val = pop_any();
                    const Word obj = pop_any();
                    write_field(edge.field, obj, val, method, ins.il);
                    if (!verify && result.status) return {};
                    break;
                }
                case 0x7e: {
                    require(edge.field == StrEmpty, "unexpected StringReader ldsfld");
                    push({Tag::Text, verify ? 1u : strings->symbol(u""), 0, 0, BufString, false});
                    break;
                }
                case 0x8c: {
                    const Word v = pop(Tag::I32);
                    push({Tag::BoxI32, v.value, 0, 0, BufNone, v.known});
                    break;
                }
                case 0x8e: {
                    const Word arr = pop(Tag::CharArray);
                    const uint32_t len = verify ? 0u : chars->size(static_cast<uint32_t>(arr.value));
                    push({Tag::Native, len, 0, 0, BufNone, false});
                    break;
                }
                case 0xd0:
                    push({Tag::TypeHandleVal, edge.token_id, 0, 0, BufNone, true});
                    break;
                case 0xfe15: {
                    const Word addr = pop(Tag::RosAddr);
                    frame.locals.at(addr.slot) = {Tag::RosVal, 0u, 0u, 0u, BufNone, false};
                    break;
                }
                case 0xfe1c:
                    // sizeof(char) == 2 in both MemoryExtensions.IndexOfAny<char> and Buffer.Memmove<char>.
                    push({Tag::I32, 2u, 0, 0, BufNone, true});
                    break;
                case 0x7a: {
                    (void)pop(Tag::ErrorObj);
                    if (verify) {
                        ++throws;
                        fallthrough = false;
                        break;
                    }
                    event(method, ins, method, "throw");
                    if (fault) *fault = pending_error;
                    fail_at(6, method, ins.il, pending_error.reason ? pending_error.reason : "System.Exception");
                    return {};
                }
                case 0x28: case 0x6f: case 0x73: {
                    const Role callee_role = edge.target;
                    require(callee_role < RoleCount, "unbound StringReader call");
                    const auto& callee_spec = rule(callee_role);
                    const bool ctor = ins.op == 0x73;
                    const bool managed_ctor = ctor && callee_role < ManagedCount;
                    const size_t first_pop = managed_ctor ? 1u : 0u;
                    std::array<Word, 6> call_args{};
                    const size_t total_params = callee_spec.args.size();
                    require(total_params <= call_args.size(), "too many StringReader call args");
                    for (size_t i = total_params; i > first_pop; --i) {
                        const Tag expected = *(callee_spec.args.begin() + (i - 1));
                        if (callee_role == ArgNullThrowIfNull && i == 1 &&
                            (role == GcSuppressFinalize || role == SrReadBuf || role == StrCopyTo)) {
                            call_args[0] = pop(role == GcSuppressFinalize ? Tag::Reader : Tag::CharArray);
                        } else {
                            call_args[i - 1] = pop(expected);
                        }
                    }
                    if (callee_role == ThrowHelperNull) {
                        if (verify) {
                            fallthrough = false;
                            break;
                        }
                        run_throw_helper_null(method, ins, static_cast<uint32_t>(call_args[0].value), depth);
                        return {};
                    }
                    if (verify) {
                        const Tag ret_tag = managed_ctor
                            ? (callee_role == RosCtor ? Tag::RosVal :
                               callee_role == RthCtor ? Tag::TypeHandleVal : Tag::NativeHandleVal)
                            : callee_spec.result;
                        if (ret_tag != Tag::Empty) {
                            Word w{ret_tag, 0u, 0, 0, BufNone, false};
                            if (callee_role == RhBitwiseEq) { w.value = 1u; w.known = true; }
                            else if (callee_role == RhHasRefs || callee_role == Sse2Supported ||
                                     callee_role == Vec128Accel || callee_role == PackedSupported) {
                                w.value = 0u; w.known = true;
                            }
                            push(w);
                        }
                        if (callee_role == SrThrowClosed || callee_role == ArgNullThrow ||
                            callee_role == ArgRangeThrowNeg || callee_role == ThrowGreater ||
                            callee_role == StrThrowSub || callee_role == ThrowIndexOutOfRange ||
                            callee_role == ThrowDestTooShort || callee_role == ThrowArgRange1) {
                            fallthrough = false;
                        }
                        break;
                    }
                    if (callee_role >= GcSuppressFinalizeInternal) {
                        fail_at(5, method, ins.il, "unreachable StringReader runtime branch");
                        return {};
                    }
                    const auto& callee_method = *graph.bodies[callee_role].fn.method;
                    if (depth >= options->max_depth) {
                        fail_at(7, method, ins.il, "StringReader call depth");
                        return {};
                    }
                    const ir::Instruction call_ins{ir::Op::Call, ins.il, 0, 0,
                                                   callee_method.parameter_count, callee_role, ins.operand};
                    if (options->on_safepoint) options->on_safepoint(options->user, method, call_ins, depth);
                    if (options->on_call) options->on_call(options->user, method, call_ins, callee_method);
                    if (callee_role >= ManagedCount) {
                        event(method, ins, callee_method, "service");
                        const Word sv = invoke_service(callee_role, call_args, method, ins);
                        if (result.status) return {};
                        if (callee_spec.result != Tag::Empty) push(sv);
                    } else {
                        if (managed_ctor) {
                            if (callee_role == RosCtor) {
                                pending_ros = {Tag::RosVal, 0u, 0u, 0u, BufNone, false};
                                call_args[0] = {Tag::RosAddr, 0u, 0u, 0u, BufNone, false};
                            } else if (callee_role == RthCtor) {
                                pending_rth_type = 0u;
                                call_args[0] = {Tag::TypeHandleAddr, 0u, 0u, 0u, BufNone, false};
                            } else if (callee_role == ThCtor) {
                                pending_th_addr = 0u;
                                call_args[0] = {Tag::NativeHandleAddr, 0u, 0u, 0u, BufNone, false};
                            }
                        }
                        event(method, ins, callee_method, "enter");
                        const Word ret = execute_body(callee_role, call_args, depth + 1);
                        if (result.status) {
                            if (result.status == 6) event(method, ins, callee_method, "unwind");
                            return {};
                        }
                        event(method, ins, callee_method, "return");
                        if (managed_ctor) {
                            if (callee_role == RosCtor) push(pending_ros);
                            else if (callee_role == RthCtor) push({Tag::TypeHandleVal, pending_rth_type});
                            else if (callee_role == ThCtor) push({Tag::NativeHandleVal, pending_th_addr});
                        } else if (callee_spec.result != Tag::Empty) {
                            push(ret);
                        }
                    }
                    break;
                }
                case 0x2a: {
                    Word ret{};
                    if (spec.result != Tag::Empty) ret = pop(spec.result);
                    require(!frame.top, "leftover operands on StringReader return");
                    if (verify) {
                        ++returns;
                        fallthrough = false;
                    } else {
                        if (role == StrInternalSub && ret.tag == Tag::Text && ret.kind == BufNewString) {
                            ret = {Tag::Text, materialize_text(ret), 0, 0, BufString, false};
                        }
                        return ret;
                    }
                    break;
                }
                default:
                    require(false, "unsupported StringReader instruction");
                }

                if (verify) {
                    if (fallthrough) merge(next_pc, frame);
                } else if (!jumped) {
                    pc = next_pc;
                }
            }
            if (verify) {
                require(returns > 0 || throws > 0, "StringReader body has no reachable exit");
                for (size_t i = 0; i < incoming.size(); ++i) {
                    if (is_excluded(i)) require(!incoming[i].reached, "excluded StringReader block reached");
                }
                return {};
            }
            fail_at(3, method, static_cast<uint32_t>(method.il_size), "missing StringReader return");
            return {};
        }
    };

    CoreGraph(const Module& core) : image(&core.image) {
        require(linked_core_module(core), "expected CoreLib module for StringReader");
        Binder binder{*this, core, core.tables};
        binder.resolve_types();
        binder.resolve_methods();
        for (unsigned i = 0; i < ManagedCount; ++i) binder.decode_body(static_cast<Role>(i));
        binder.verify_throw_helper();
        binder.verify_all();
    }
};

void LinkedStringReader::CoreGraph::Binder::verify_all() {
    for (unsigned i = 0; i < ThrowHelperNull; ++i) {
        const auto role = static_cast<Role>(i);
        const auto& spec = rule(role);
        std::array<Word, 6> args{};
        size_t idx = 0;
        for (const auto tag : spec.args) args[idx++] = {tag, 0u, 0, 0, BufNone, false};
        Execution exec{graph};
        exec.verify = true;
        (void)exec.execute_body(role, args, 1);
    }
}

std::shared_ptr<const LinkedStringReader::CoreGraph> LinkedStringReader::build_graph(const Module& core) {
    return std::make_shared<CoreGraph>(core);
}

LinkedStringReader::LinkedStringReader(std::shared_ptr<const CoreGraph> graph, EntryKind kind,
                                       Type owner, Signature signature, uint32_t legacy_op)
    : graph_(std::move(graph)),
      kind_(kind),
      owner_(owner),
      signature_(std::move(signature)),
      legacy_op_(legacy_op) {}

const Image& LinkedStringReader::image() const { return *graph_->image; }

const Method& LinkedStringReader::target() const {
    return *graph_->bodies[CoreGraph::entry_role(kind_)].fn.method;
}

size_t LinkedStringReader::bytes() const { return graph_->total_bytes; }

interp::Result LinkedStringReader::execute(io_record::Readers& readers, StringPool& strings, Chars& chars,
                                           uint32_t receiver, uint32_t arg0, int32_t arg1, int32_t arg2,
                                           uint32_t span_index, uint32_t span_count,
                                           const interp::Options& options,
                                           LinkedListItem::Trace* trace, Fault* fault,
                                           uint32_t* out_string) const {
    if (trace) trace->used = 0;
    if (fault) *fault = {};
    if (out_string) *out_string = 0;
    CoreGraph::Execution exec{*graph_, &readers, &strings, &chars, &options, trace, fault};
    if (!options.max_depth) {
        exec.fail_at(7, target(), 0, "StringReader call depth");
        return exec.result;
    }
    const auto role = CoreGraph::entry_role(kind_);
    std::array<CoreGraph::Word, 6> args{};
    args[0] = {CoreGraph::Tag::Reader, receiver, 0, 0, CoreGraph::BufNone, false};
    switch (kind_) {
    case EntryKind::Ctor:
        args[1] = {CoreGraph::Tag::Text, arg0, 0, 0, CoreGraph::BufString, false};
        break;
    case EntryKind::ReadBuffer:
    case EntryKind::ReadBlockBuffer:
        args[1] = {CoreGraph::Tag::CharArray, arg0, 0, 0, CoreGraph::BufCharArray, false};
        args[2] = {CoreGraph::Tag::I32, static_cast<uint32_t>(arg1), 0, 0, CoreGraph::BufNone, false};
        args[3] = {CoreGraph::Tag::I32, static_cast<uint32_t>(arg2), 0, 0, CoreGraph::BufNone, false};
        break;
    case EntryKind::ReadSpan:
    case EntryKind::ReadBlockSpan:
        args[1] = {CoreGraph::Tag::SpanVal, span_index, arg0, span_count,
                   arg0 ? CoreGraph::BufCharArray : CoreGraph::BufNone, false};
        break;
    default:
        break;
    }
    const auto ret = exec.execute_body(role, args, 1);
    if (!exec.result.status) {
        if (ret.tag == CoreGraph::Tag::I32) {
            exec.result.value = interp::signed_bits(static_cast<uint32_t>(ret.value));
        } else if (ret.tag == CoreGraph::Tag::Text && out_string) {
            *out_string = exec.materialize_text(ret);
        }
    }
    return exec.result;
}
