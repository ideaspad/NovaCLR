// Original .NET 10 CoreLib System.IO.StringWriter / System.IO.TextWriter
// verification and execution. Included by linked_list_item.cpp.
struct LinkedStringWriter::CoreGraph {
    enum Scope : uint16_t {
        StringWriterType = 256,
        TextWriterType,
        NullWriterType,
        MbroType,
        ObjectType,
        StringType,
        CharType,
        ByteType,
        Int32Type,
        ValueType,
        ArrayType,
        EmptyArrayType,
        BuilderType,
        ProviderType,
        CultureType,
        IsVolatileType,
        MathType,
        TypeClass,
        RuntimeType,
        TypeHandleStruct,
        NativeHandleType,
        MethodTableType,
        AuxDataType,
        GcType,
        GcAllocFlagsType,
        StackHandleType,
        SpanType,
        ReadOnlySpanType,
        MemMarshalType,
        BufferType,
        SpanHelpersType,
        HelpersType,
        UnsafeType,
        NumberBaseIface,
        ThrowHelperType,
        SrType,
        ArgNullType,
        ArgRangeType,
        ArgExType,
        ObjDispType,
        OomType,
        ScopeEnd
    };

    enum Role : uint8_t {
        // StringWriter / TextWriter entrypoints & helpers (verified managed bodies)
        SwCtorDefault,
        SwCtorProvider,
        SwCtorBuilder,
        SwCtorBuilderProvider,
        SwClose,
        SwDisposeBool,
        SwGetBuilder,
        SwWriteChar,
        SwWriteRange,
        SwWriteSpan,
        SwWriteString,
        SwWriteBuilder,
        SwWriteLineSpan,
        SwWriteLineBuilder,
        SwToString,
        TwCtorDefault,
        TwCtorProvider,
        TwCctor,
        NullWriterCtor,
        TwGetProvider,
        TwDispose,
        TwDisposeBool,
        TwFlush,
        TwGetNewLine,
        TwSetNewLine,
        TwWriteCharArray,
        TwWriteLineEmpty,
        TwWriteLineChar,
        TwWriteLineCharArray,
        TwWriteLineCharRange,
        TwWriteLineString,
        MbroCtor,
        ObjCtor,
        // CultureInfo / String / Array / Buffer
        CultureCurrent,
        StrGetLength,
        StrToCharArray,
        ArrayEmpty,
        BufMemmove,
        // StringBuilder ctors & Append(StringBuilder) IL chain
        SbCtorDefault,
        SbCtorCopy,
        SbGetLength,
        SbAppendBuilder,
        SbAppendCore,
        SbExpandBlock,
        MathMin,
        MathMax,
        SpanCtorRange,
        // GC / Type / RuntimeTypeHandle / ObjectHandleOnStack
        GcSuppressFinalize,
        MtHasFinalizer,
        GcKeepAlive,
        GcAllocUninit,
        GcAllocWorker,
        StackHandleCreate,
        StackHandleCtor,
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
        RtGetTypeHandle,
        RthCtor,
        RthToIntPtr,
        RthGetValue,
        ThCtor,
        ThAsMethodTable,
        // Argument guards & SR getters
        ArgNullThrowIfNull,
        ArgNullThrow,
        ArgRangeThrowIfNeg,
        ArgRangeThrowNeg,
        Int32IsNegative,
        SrInvalidOffLen,
        SrWriterClosed,
        SrMustBeNonNeg,
        SrCapacity,
        SrSmallCapacity,
        ManagedCount,

        // Delegated verified CoreLib StringBuilder IL graphs (via LinkedBuilderAppend)
        SbAppendChar = ManagedCount,
        SbAppendPart,
        SbAppendText,
        SbAppendSpan,
        SbToString,
        SbToStringSub,
        SbCopyToSpan,
        DelegateEnd,

        // Genuine VM / runtime services
        GetMethodTable = DelegateEnd,
        UnsafeAsPointer,
        UnsafeAs,
        UnsafeAddNInt,
        MmArrayDataRef,
        RhHasRefs,
        ShMemmove,
        GcAllocNewArray,
        SrGetResource,
        SrFormat2,
        ArgNullCtor,
        ArgRangeCtor2,
        ArgRangeCtor3,
        ArgExCtor,
        ObjDispCtor,
        OomCtor,
        ServiceEnd,

        // Verified abstract / base virtual slots & unreachable runtime fallback targets
        GcSuppressFinalizeInternal = ServiceEnd,
        RthGetSlow,
        TypeEqualsSlot,
        TypeIsValueSlot,
        TypeIsSubclassSlot,
        TypeGetTypeHandleSlot,
        ObjToStringSlot,
        TwWriteCharSlot,
        TwWriteRangeSlot,
        TwWriteSpanSlot,
        TwWriteStringSlot,
        TwWriteBuilderSlot,
        TwWriteLineSpanSlot,
        TwWriteLineBuilderSlot,
        CultureInitDefault,
        ThrowArrayMismatch,
        ThrowArgRange0,
        BulkMove,
        RoleCount
    };

    enum FieldId : uint8_t {
        NoField,
        SwSb,
        SwIsOpen,
        TwNull,
        TwStaticNewLine,
        TwCoreNewLine,
        TwCoreNewLineStr,
        TwProvider,
        CultureThread,
        CultureDefaultThread,
        CultureUserDefault,
        StrLength,
        StrFirstChar,
        EmptyArrayValue,
        SbChunkChars,
        SbChunkPrev,
        SbChunkLen,
        SbChunkOff,
        SbMaxCap,
        SpanRef,
        SpanLen,
        MtFlags,
        MtAux,
        AuxExposedRaw,
        HandleType,
        RtHandle,
        NativeAddr,
        StackHandlePtr
    };

    enum BufKind : uint8_t {
        BufNone = 0,
        BufString = 1,
        BufCharArray = 2,
        BufStagedChunk = 3
    };

    enum class Tag : uint8_t {
        Empty,
        Writer,
        Builder,
        Provider,
        Text,
        CharArray,
        I32,
        I64,
        Native,
        Byref,
        SpanVal,
        SpanAddr,
        TypeHandleVal,
        TypeHandleAddr,
        TypeObject,
        NativeHandleVal,
        NativeHandleAddr,
        MethodTablePtr,
        AuxPtr,
        RawClassSlot,
        ClassPtr,
        StackHandleVal,
        StackHandleAddr,
        ArrLocalAddr,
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
    };

    const Image* image = nullptr;
    std::array<Body, RoleCount> bodies{};
    std::map<std::u16string, std::u16string> resources;
    uint32_t runtime_type_owner = 0;
    size_t total_bytes = 0;

    std::unique_ptr<LinkedBuilderAppend> sb_append_char;
    std::unique_ptr<LinkedBuilderAppend> sb_append_part;
    std::unique_ptr<LinkedBuilderAppend> sb_append_text;
    std::unique_ptr<LinkedBuilderAppend> sb_append_span;
    std::unique_ptr<LinkedBuilderAppend> sb_to_string;
    std::unique_ptr<LinkedBuilderAppend> sb_to_string_sub;
    std::unique_ptr<LinkedBuilderAppend> sb_copy_to_span;

    static constexpr uint32_t id_string_writer = 0x100u;
    static constexpr uint32_t id_char_type = 0x200u;
    static constexpr uint32_t id_char_array = 0x300u;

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
            // SwCtorDefault
            {StringWriterType, ".ctor", 0x1886, 0, Tag::Empty, {Tag::Writer}, {0x20, 0, 1}},
            // SwCtorProvider
            {StringWriterType, ".ctor", 0x1886, 0, Tag::Empty, {Tag::Writer, Tag::Provider},
             {0x20, 1, 1, 0x12, ProviderType}},
            // SwCtorBuilder
            {StringWriterType, ".ctor", 0x1886, 0, Tag::Empty, {Tag::Writer, Tag::Builder},
             {0x20, 1, 1, 0x12, BuilderType}},
            // SwCtorBuilderProvider
            {StringWriterType, ".ctor", 0x1886, 0, Tag::Empty, {Tag::Writer, Tag::Builder, Tag::Provider},
             {0x20, 2, 1, 0x12, BuilderType, 0x12, ProviderType}},
            // SwClose
            {StringWriterType, "Close", 0x00c6, 0, Tag::Empty, {Tag::Writer}, {0x20, 0, 1}},
            // SwDisposeBool
            {StringWriterType, "Dispose", 0x00c4, 0, Tag::Empty, {Tag::Writer, Tag::I32}, {0x20, 1, 1, 2}},
            // SwGetBuilder
            {StringWriterType, "GetStringBuilder", 0x01c6, 0, Tag::Builder, {Tag::Writer},
             {0x20, 0, 0x12, BuilderType}},
            // SwWriteChar
            {StringWriterType, "Write", 0x00c6, 0, Tag::Empty, {Tag::Writer, Tag::I32}, {0x20, 1, 1, 3}},
            // SwWriteRange
            {StringWriterType, "Write", 0x00c6, 0, Tag::Empty,
             {Tag::Writer, Tag::CharArray, Tag::I32, Tag::I32}, {0x20, 3, 1, 0x1d, 3, 8, 8}},
            // SwWriteSpan
            {StringWriterType, "Write", 0x00c6, 0, Tag::Empty,
             {Tag::Writer, Tag::SpanVal}, {0x20, 1, 1, 0x15, 0x11, ReadOnlySpanType, 1, 3}},
            // SwWriteString
            {StringWriterType, "Write", 0x00c6, 0, Tag::Empty, {Tag::Writer, Tag::Text}, {0x20, 1, 1, 0x0e}},
            // SwWriteBuilder
            {StringWriterType, "Write", 0x00c6, 0, Tag::Empty, {Tag::Writer, Tag::Builder},
             {0x20, 1, 1, 0x12, BuilderType}},
            // SwWriteLineSpan
            {StringWriterType, "WriteLine", 0x00c6, 0, Tag::Empty,
             {Tag::Writer, Tag::SpanVal}, {0x20, 1, 1, 0x15, 0x11, ReadOnlySpanType, 1, 3}},
            // SwWriteLineBuilder
            {StringWriterType, "WriteLine", 0x00c6, 0, Tag::Empty, {Tag::Writer, Tag::Builder},
             {0x20, 1, 1, 0x12, BuilderType}},
            // SwToString
            {StringWriterType, "ToString", 0x00c6, 0, Tag::Text, {Tag::Writer}, {0x20, 0, 0x0e}},
            // TwCtorDefault
            {TextWriterType, ".ctor", 0x1884, 0, Tag::Empty, {Tag::Writer}, {0x20, 0, 1}},
            // TwCtorProvider
            {TextWriterType, ".ctor", 0x1884, 0, Tag::Empty, {Tag::Writer, Tag::Provider},
             {0x20, 1, 1, 0x12, ProviderType}},
            // TwCctor
            {TextWriterType, ".cctor", 0x1891, 0, Tag::Empty, {}, {0, 0, 1}},
            // NullWriterCtor
            {NullWriterType, ".ctor", 0x1883, 0, Tag::Empty, {Tag::Writer}, {0x20, 0, 1}},
            // TwGetProvider
            {TextWriterType, "get_FormatProvider", 0x09c6, 0, Tag::Provider, {Tag::Writer},
             {0x20, 0, 0x12, ProviderType}},
            // TwDispose
            {TextWriterType, "Dispose", 0x01e6, 0, Tag::Empty, {Tag::Writer}, {0x20, 0, 1}},
            // TwDisposeBool
            {TextWriterType, "Dispose", 0x01c4, 0, Tag::Empty, {Tag::Writer, Tag::I32}, {0x20, 1, 1, 2}},
            // TwFlush
            {TextWriterType, "Flush", 0x01c6, 0, Tag::Empty, {Tag::Writer}, {0x20, 0, 1}},
            // TwGetNewLine
            {TextWriterType, "get_NewLine", 0x09c6, 0, Tag::Text, {Tag::Writer}, {0x20, 0, 0x0e}},
            // TwSetNewLine
            {TextWriterType, "set_NewLine", 0x09c6, 0, Tag::Empty, {Tag::Writer, Tag::Text}, {0x20, 1, 1, 0x0e}},
            // TwWriteCharArray
            {TextWriterType, "Write", 0x01c6, 0, Tag::Empty, {Tag::Writer, Tag::CharArray}, {0x20, 1, 1, 0x1d, 3}},
            // TwWriteLineEmpty
            {TextWriterType, "WriteLine", 0x01c6, 0, Tag::Empty, {Tag::Writer}, {0x20, 0, 1}},
            // TwWriteLineChar
            {TextWriterType, "WriteLine", 0x01c6, 0, Tag::Empty, {Tag::Writer, Tag::I32}, {0x20, 1, 1, 3}},
            // TwWriteLineCharArray
            {TextWriterType, "WriteLine", 0x01c6, 0, Tag::Empty, {Tag::Writer, Tag::CharArray},
             {0x20, 1, 1, 0x1d, 3}},
            // TwWriteLineCharRange
            {TextWriterType, "WriteLine", 0x01c6, 0, Tag::Empty,
             {Tag::Writer, Tag::CharArray, Tag::I32, Tag::I32}, {0x20, 3, 1, 0x1d, 3, 8, 8}},
            // TwWriteLineString
            {TextWriterType, "WriteLine", 0x01c6, 0, Tag::Empty, {Tag::Writer, Tag::Text}, {0x20, 1, 1, 0x0e}},
            // MbroCtor
            {MbroType, ".ctor", 0x1884, 0, Tag::Empty, {Tag::Writer}, {0x20, 0, 1}},
            // ObjCtor
            {ObjectType, ".ctor", 0x1886, 0, Tag::Empty, {Tag::Writer}, {0x20, 0, 1}},
            // CultureCurrent
            {CultureType, "get_CurrentCulture", 0x0896, 0, Tag::Provider, {}, {0, 0, 0x12, CultureType}},
            // StrGetLength
            {StringType, "get_Length", 0x0886, 0, Tag::I32, {Tag::Text}, {0x20, 0, 8}},
            // StrToCharArray
            {StringType, "ToCharArray", 0x0086, 0, Tag::CharArray, {Tag::Text}, {0x20, 0, 0x1d, 3}},
            // ArrayEmpty
            {ArrayType, "Empty", 0x0096, 0, Tag::CharArray, {}, {0x10, 1, 0, 0x1d, 0x1e, 0}},
            // BufMemmove
            {BufferType, "Memmove", 0x0093, 0x0100, Tag::Empty,
             {Tag::Byref, Tag::Byref, Tag::Native}, {0x10, 1, 3, 1, 0x10, 0x1e, 0, 0x10, 0x1e, 0, 0x19}},
            // SbCtorDefault
            {BuilderType, ".ctor", 0x1886, 0, Tag::Empty, {Tag::Builder}, {0x20, 0, 1}},
            // SbCtorCopy
            {BuilderType, ".ctor", 0x1881, 0, Tag::Empty, {Tag::Builder, Tag::Builder},
             {0x20, 1, 1, 0x12, BuilderType}},
            // SbGetLength
            {BuilderType, "get_Length", 0x0886, 0, Tag::I32, {Tag::Builder}, {0x20, 0, 8}},
            // SbAppendBuilder
            {BuilderType, "Append", 0x0086, 0, Tag::Builder, {Tag::Builder, Tag::Builder},
             {0x20, 1, 0x12, BuilderType, 0x12, BuilderType}},
            // SbAppendCore
            {BuilderType, "AppendCore", 0x0081, 0, Tag::Builder,
             {Tag::Builder, Tag::Builder, Tag::I32, Tag::I32},
             {0x20, 3, 0x12, BuilderType, 0x12, BuilderType, 8, 8}},
            // SbExpandBlock
            {BuilderType, "ExpandByABlock", 0x0081, 0, Tag::Empty, {Tag::Builder, Tag::I32}, {0x20, 1, 1, 8}},
            // MathMin
            {MathType, "Min", 0x0096, 0, Tag::I32, {Tag::I32, Tag::I32}, {0, 2, 8, 8, 8}},
            // MathMax
            {MathType, "Max", 0x0096, 0, Tag::I32, {Tag::I32, Tag::I32}, {0, 2, 8, 8, 8}},
            // SpanCtorRange
            {SpanType, ".ctor", 0x1886, 0x0100, Tag::Empty,
             {Tag::SpanAddr, Tag::CharArray, Tag::I32, Tag::I32}, {0x20, 3, 1, 0x1d, 0x13, 0, 8, 8}},
            // GcSuppressFinalize
            {GcType, "SuppressFinalize", 0x0096, 0, Tag::Empty, {Tag::Writer}, {0, 1, 1, 0x1c}},
            // MtHasFinalizer
            {MethodTableType, "get_HasFinalizer", 0x0886, 0, Tag::I32, {Tag::MethodTablePtr}, {0x20, 0, 2}},
            // GcKeepAlive
            {GcType, "KeepAlive", 0x0096, 0x0008, Tag::Empty, {Tag::Writer}, {0, 1, 1, 0x1c}},
            // GcAllocUninit
            {GcType, "AllocateUninitializedArray", 0x0096, 0x0100, Tag::CharArray, {Tag::I32, Tag::I32},
             {0x10, 1, 2, 0x1d, 0x1e, 0, 8, 2}},
            // GcAllocWorker
            {GcType, "<AllocateUninitializedArray>g__AllocateNewArrayWorker|77_0", 0x0093, 0x0008,
             Tag::CharArray, {Tag::I32, Tag::I32}, {0x10, 1, 2, 0x1d, 0x1e, 0, 8, 2}},
            // StackHandleCreate
            {StackHandleType, "Create", 0x0093, 0, Tag::StackHandleVal, {Tag::ArrLocalAddr},
             {0x10, 1, 1, 0x11, StackHandleType, 0x10, 0x1e, 0}},
            // StackHandleCtor
            {StackHandleType, ".ctor", 0x1881, 0, Tag::Empty, {Tag::StackHandleAddr, Tag::ClassPtr},
             {0x20, 1, 1, 0x0f, 1}},
            // ObjGetType
            {ObjectType, "GetType", 0x0086, 0, Tag::TypeObject, {Tag::Writer}, {0x20, 0, 0x12, TypeClass}},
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
            {TypeHandleStruct, "get_Value", 0x0886, 0, Tag::Native, {Tag::TypeHandleAddr}, {0x20, 0, 0x18}},
            // ThCtor
            {NativeHandleType, ".ctor", 0x1886, 0x0100, Tag::Empty,
             {Tag::NativeHandleAddr, Tag::Native}, {0x20, 1, 1, 0x0f, 1}},
            // ThAsMethodTable
            {NativeHandleType, "AsMethodTable", 0x0086, 0x0100, Tag::MethodTablePtr,
             {Tag::NativeHandleAddr}, {0x20, 0, 0x0f, 0x11, MethodTableType}},
            // ArgNullThrowIfNull
            {ArgNullType, "ThrowIfNull", 0x0096, 0, Tag::Empty, {Tag::Builder, Tag::Text}, {0, 2, 1, 0x1c, 0x0e}},
            // ArgNullThrow
            {ArgNullType, "Throw", 0x0093, 0, Tag::Empty, {Tag::Text}, {0, 1, 1, 0x0e}},
            // ArgRangeThrowIfNeg
            {ArgRangeType, "ThrowIfNegative", 0x0096, 0, Tag::Empty,
             {Tag::I32, Tag::Text}, {0x10, 1, 2, 1, 0x1e, 0, 0x0e}},
            // ArgRangeThrowNeg
            {ArgRangeType, "ThrowNegative", 0x0091, 0, Tag::Empty,
             {Tag::I32, Tag::Text}, {0x10, 1, 2, 1, 0x1e, 0, 0x0e}},
            // Int32IsNegative
            {Int32Type, "IsNegative", 0x0096, 0, Tag::I32, {Tag::I32}, {0, 1, 2, 8}},
            // SrInvalidOffLen
            {SrType, "get_Argument_InvalidOffLen", 0x0893, 0, Tag::Text, {}, {0, 0, 0x0e}},
            // SrWriterClosed
            {SrType, "get_ObjectDisposed_WriterClosed", 0x0893, 0, Tag::Text, {}, {0, 0, 0x0e}},
            // SrMustBeNonNeg
            {SrType, "get_ArgumentOutOfRange_Generic_MustBeNonNegative", 0x0893, 0, Tag::Text, {}, {0, 0, 0x0e}},
            // SrCapacity
            {SrType, "get_ArgumentOutOfRange_Capacity", 0x0893, 0, Tag::Text, {}, {0, 0, 0x0e}},
            // SrSmallCapacity
            {SrType, "get_ArgumentOutOfRange_SmallCapacity", 0x0893, 0, Tag::Text, {}, {0, 0, 0x0e}},

            // Delegated LinkedBuilderAppend methods
            // SbAppendChar
            {BuilderType, "Append", 0x0086, 0, Tag::Builder, {Tag::Builder, Tag::I32},
             {0x20, 1, 0x12, BuilderType, 3}},
            // SbAppendPart
            {BuilderType, "Append", 0x0086, 0, Tag::Builder,
             {Tag::Builder, Tag::CharArray, Tag::I32, Tag::I32}, {0x20, 3, 0x12, BuilderType, 0x1d, 3, 8, 8}},
            // SbAppendText
            {BuilderType, "Append", 0x0086, 0, Tag::Builder, {Tag::Builder, Tag::Text},
             {0x20, 1, 0x12, BuilderType, 0x0e}},
            // SbAppendSpan
            {BuilderType, "Append", 0x0086, 0, Tag::Builder, {Tag::Builder, Tag::SpanVal},
             {0x20, 1, 0x12, BuilderType, 0x15, 0x11, ReadOnlySpanType, 1, 3}},
            // SbToString
            {BuilderType, "ToString", 0x00c6, 0, Tag::Text, {Tag::Builder}, {0x20, 0, 0x0e}},
            // SbToStringSub
            {BuilderType, "ToString", 0x0086, 0, Tag::Text, {Tag::Builder, Tag::I32, Tag::I32},
             {0x20, 2, 0x0e, 8, 8}},
            // SbCopyToSpan
            {BuilderType, "CopyTo", 0x0086, 0, Tag::Empty,
             {Tag::Builder, Tag::I32, Tag::SpanVal, Tag::I32},
             {0x20, 3, 1, 8, 0x15, 0x11, SpanType, 1, 3, 8}},

            // Genuine VM / runtime services
            // GetMethodTable
            {HelpersType, "GetMethodTable", 0x0093, 0, Tag::MethodTablePtr,
             {Tag::Writer}, {0, 1, 0x0f, 0x11, MethodTableType, 0x1c}},
            // UnsafeAsPointer
            {UnsafeType, "AsPointer", 0x0096, 0x0100, Tag::ClassPtr,
             {Tag::RawClassSlot}, {0x10, 1, 1, 0x0f, 1, 0x10, 0x1e, 0}},
            // UnsafeAs
            {UnsafeType, "As", 0x0096, 0x0100, Tag::Byref,
             {Tag::Byref}, {0x10, 2, 1, 0x10, 0x1e, 1, 0x10, 0x1e, 0}},
            // UnsafeAddNInt
            {UnsafeType, "Add", 0x0096, 0x0100, Tag::Byref,
             {Tag::Byref, Tag::Native}, {0x10, 1, 2, 0x10, 0x1e, 0, 0x10, 0x1e, 0, 0x18}},
            // MmArrayDataRef
            {MemMarshalType, "GetArrayDataReference", 0x0096, 0, Tag::Byref,
             {Tag::CharArray}, {0x10, 1, 1, 0x10, 0x1e, 0, 0x1d, 0x1e, 0}},
            // RhHasRefs
            {HelpersType, "IsReferenceOrContainsReferences", 0x0096, 0, Tag::I32, {}, {0x10, 1, 0, 2}},
            // ShMemmove
            {SpanHelpersType, "Memmove", 0x0093, 0, Tag::Empty,
             {Tag::Byref, Tag::Byref, Tag::Native}, {0, 3, 1, 0x10, 5, 0x10, 5, 0x19}},
            // GcAllocNewArray
            {GcType, "AllocateNewArray", 0x2091, 0x0080, Tag::Empty,
             {Tag::Native, Tag::I32, Tag::I32, Tag::StackHandleVal},
             {0, 4, 1, 0x18, 8, 0x11, GcAllocFlagsType, 0x11, StackHandleType}},
            // SrGetResource
            {SrType, "GetResourceString", 0x0093, 0, Tag::Text, {Tag::Text}, {0, 1, 0x0e, 0x0e}},
            // SrFormat2
            {SrType, "Format", 0x0093, 0, Tag::Text, {Tag::Text, Tag::Text, Tag::BoxI32},
             {0, 3, 0x0e, 0x0e, 0x1c, 0x1c}},
            // ArgNullCtor
            {ArgNullType, ".ctor", 0x1886, 0, Tag::ErrorObj, {Tag::Text}, {0x20, 1, 1, 0x0e}},
            // ArgRangeCtor2
            {ArgRangeType, ".ctor", 0x1886, 0, Tag::ErrorObj, {Tag::Text, Tag::Text}, {0x20, 2, 1, 0x0e, 0x0e}},
            // ArgRangeCtor3
            {ArgRangeType, ".ctor", 0x1886, 0, Tag::ErrorObj,
             {Tag::Text, Tag::BoxI32, Tag::Text}, {0x20, 3, 1, 0x0e, 0x1c, 0x0e}},
            // ArgExCtor
            {ArgExType, ".ctor", 0x1886, 0, Tag::ErrorObj, {Tag::Text}, {0x20, 1, 1, 0x0e}},
            // ObjDispCtor
            {ObjDispType, ".ctor", 0x1886, 0, Tag::ErrorObj, {Tag::Text, Tag::Text}, {0x20, 2, 1, 0x0e, 0x0e}},
            // OomCtor
            {OomType, ".ctor", 0x1886, 0, Tag::ErrorObj, {}, {0x20, 0, 1}},

            // Virtual slots & verified unreachable runtime fallbacks
            // GcSuppressFinalizeInternal
            {GcType, "SuppressFinalizeInternal", 0x0091, 0x1000, Tag::Empty, {Tag::Writer}, {0, 1, 1, 0x1c}},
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
            // TypeGetTypeHandleSlot
            {TypeClass, "get_TypeHandle", 0x09c6, 0, Tag::TypeHandleVal,
             {Tag::TypeObject}, {0x20, 0, 0x11, TypeHandleStruct}},
            // ObjToStringSlot
            {ObjectType, "ToString", 0x01c6, 0, Tag::Text, {Tag::Builder}, {0x20, 0, 0x0e}},
            // TwWriteCharSlot
            {TextWriterType, "Write", 0x01c6, 0, Tag::Empty, {Tag::Writer, Tag::I32}, {0x20, 1, 1, 3}},
            // TwWriteRangeSlot
            {TextWriterType, "Write", 0x01c6, 0, Tag::Empty,
             {Tag::Writer, Tag::CharArray, Tag::I32, Tag::I32}, {0x20, 3, 1, 0x1d, 3, 8, 8}},
            // TwWriteSpanSlot
            {TextWriterType, "Write", 0x01c6, 0, Tag::Empty,
             {Tag::Writer, Tag::SpanVal}, {0x20, 1, 1, 0x15, 0x11, ReadOnlySpanType, 1, 3}},
            // TwWriteStringSlot
            {TextWriterType, "Write", 0x01c6, 0, Tag::Empty, {Tag::Writer, Tag::Text}, {0x20, 1, 1, 0x0e}},
            // TwWriteBuilderSlot
            {TextWriterType, "Write", 0x01c6, 0, Tag::Empty, {Tag::Writer, Tag::Builder},
             {0x20, 1, 1, 0x12, BuilderType}},
            // TwWriteLineSpanSlot
            {TextWriterType, "WriteLine", 0x01c6, 0, Tag::Empty,
             {Tag::Writer, Tag::SpanVal}, {0x20, 1, 1, 0x15, 0x11, ReadOnlySpanType, 1, 3}},
            // TwWriteLineBuilderSlot
            {TextWriterType, "WriteLine", 0x01c6, 0, Tag::Empty, {Tag::Writer, Tag::Builder},
             {0x20, 1, 1, 0x12, BuilderType}},
            // CultureInitDefault
            {CultureType, "InitializeUserDefaultCulture", 0x0091, 0, Tag::Provider, {},
             {0, 0, 0x12, CultureType}},
            // ThrowArrayMismatch
            {ThrowHelperType, "ThrowArrayTypeMismatchException", 0x0093, 0, Tag::Empty, {}, {0, 0, 1}},
            // ThrowArgRange0
            {ThrowHelperType, "ThrowArgumentOutOfRangeException", 0x0093, 0, Tag::Empty, {}, {0, 0, 1}},
            // BulkMove
            {BufferType, "BulkMoveWithWriteBarrier", 0x0093, 0, Tag::Empty,
             {Tag::Byref, Tag::Byref, Tag::Native}, {0, 3, 1, 0x10, 5, 0x10, 5, 0x19}},
        }};
        return rules[role];
    }

    static Role entry_role(EntryKind kind) {
        switch (kind) {
        case EntryKind::CtorDefault: return SwCtorDefault;
        case EntryKind::CtorProvider: return SwCtorProvider;
        case EntryKind::CtorBuilder: return SwCtorBuilder;
        case EntryKind::CtorBuilderProvider: return SwCtorBuilderProvider;
        case EntryKind::Close: return SwClose;
        case EntryKind::Dispose: return TwDispose;
        case EntryKind::Flush: return TwFlush;
        case EntryKind::GetStringBuilder: return SwGetBuilder;
        case EntryKind::ToString: return SwToString;
        case EntryKind::GetNewLine: return TwGetNewLine;
        case EntryKind::SetNewLine: return TwSetNewLine;
        case EntryKind::GetFormatProvider: return TwGetProvider;
        case EntryKind::WriteChar: return SwWriteChar;
        case EntryKind::WriteCharArray: return TwWriteCharArray;
        case EntryKind::WriteCharRange: return SwWriteRange;
        case EntryKind::WriteSpan: return SwWriteSpan;
        case EntryKind::WriteString: return SwWriteString;
        case EntryKind::WriteBuilder: return SwWriteBuilder;
        case EntryKind::WriteLineEmpty: return TwWriteLineEmpty;
        case EntryKind::WriteLineChar: return TwWriteLineChar;
        case EntryKind::WriteLineCharArray: return TwWriteLineCharArray;
        case EntryKind::WriteLineCharRange: return TwWriteLineCharRange;
        case EntryKind::WriteLineSpan: return SwWriteLineSpan;
        case EntryKind::WriteLineString: return TwWriteLineString;
        case EntryKind::WriteLineBuilder: return SwWriteLineBuilder;
        }
        require(false, "invalid StringWriter entry kind");
        return SwCtorDefault;
    }

    struct Binder {
        CoreGraph& graph;
        const Module& core;
        const metadata::Tables& t;
        std::array<uint32_t, ScopeEnd - StringWriterType> types{};
        std::map<uint32_t, Role> by_token;
        std::map<uint32_t, FieldId> fields;
        uint32_t tw_static_nl_token = 0;

        uint32_t& type_slot(Scope s) { return types[s - StringWriterType]; }
        uint32_t type_of(Scope s) const { return types[s - StringWriterType]; }

        static uint32_t read_compressed(const std::vector<uint8_t>& bytes, size_t& pos, size_t end) {
            require(pos < end, "truncated StringWriter blob");
            const uint8_t first = bytes[pos++];
            if (first < 0x80u) return first;
            if (first < 0xc0u) {
                require(pos < end, "truncated StringWriter blob");
                return ((uint32_t{first} & 0x3fu) << 8) | bytes[pos++];
            }
            require((first & 0xe0u) == 0xc0u && pos + 3 <= end, "invalid StringWriter blob");
            const uint32_t a = bytes[pos++], b = bytes[pos++], c = bytes[pos++];
            return ((uint32_t{first} & 0x1fu) << 24) | (a << 16) | (b << 8) | c;
        }

        bool match_blob(metadata::FileRange range, std::initializer_list<uint16_t> expected) const {
            size_t pos = range.offset;
            const size_t end = range.offset + range.size;
            for (const uint16_t item : expected) {
                if (item >= StringWriterType) {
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
                require(!found, "ambiguous StringWriter CoreLib type");
                found = entry.first;
            }
            require(found != 0, "missing StringWriter CoreLib type");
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
                require(!found, "ambiguous StringWriter CoreLib field");
                found = 0x04000000u | rid;
            }
            require(found != 0, "missing StringWriter CoreLib field");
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
                require(!found, "ambiguous StringWriter CoreLib method");
                found = &m;
            }
            require(found, "missing StringWriter CoreLib method");
            return *found;
        }

        void resolve_types() {
            type_slot(StringWriterType) = find_type("System.IO", "StringWriter");
            type_slot(TextWriterType) = find_type("System.IO", "TextWriter");
            type_slot(NullWriterType) = find_type("", "NullTextWriter", type_of(TextWriterType));
            type_slot(MbroType) = find_type("System", "MarshalByRefObject");
            type_slot(ObjectType) = find_type("System", "Object");
            type_slot(StringType) = find_type("System", "String");
            type_slot(CharType) = find_type("System", "Char");
            type_slot(ByteType) = find_type("System", "Byte");
            type_slot(Int32Type) = find_type("System", "Int32");
            type_slot(ValueType) = find_type("System", "ValueType");
            type_slot(ArrayType) = find_type("System", "Array");
            type_slot(EmptyArrayType) = find_type("", "EmptyArray`1", type_of(ArrayType));
            type_slot(BuilderType) = find_type("System.Text", "StringBuilder");
            type_slot(ProviderType) = find_type("System", "IFormatProvider");
            type_slot(CultureType) = find_type("System.Globalization", "CultureInfo");
            type_slot(IsVolatileType) = find_type("System.Runtime.CompilerServices", "IsVolatile");
            type_slot(MathType) = find_type("System", "Math");
            type_slot(TypeClass) = find_type("System", "Type");
            type_slot(RuntimeType) = find_type("System", "RuntimeType");
            type_slot(TypeHandleStruct) = find_type("System", "RuntimeTypeHandle");
            type_slot(NativeHandleType) = find_type("System.Runtime.CompilerServices", "TypeHandle");
            type_slot(MethodTableType) = find_type("System.Runtime.CompilerServices", "MethodTable");
            type_slot(AuxDataType) = find_type("System.Runtime.CompilerServices", "MethodTableAuxiliaryData");
            type_slot(GcType) = find_type("System", "GC");
            type_slot(GcAllocFlagsType) = find_type("", "GC_ALLOC_FLAGS", type_of(GcType));
            type_slot(StackHandleType) = find_type("System.Runtime.CompilerServices", "ObjectHandleOnStack");
            type_slot(SpanType) = find_type("System", "Span`1");
            type_slot(ReadOnlySpanType) = find_type("System", "ReadOnlySpan`1");
            type_slot(MemMarshalType) = find_type("System.Runtime.InteropServices", "MemoryMarshal");
            type_slot(BufferType) = find_type("System", "Buffer");
            type_slot(SpanHelpersType) = find_type("System", "SpanHelpers");
            type_slot(HelpersType) = find_type("System.Runtime.CompilerServices", "RuntimeHelpers");
            type_slot(UnsafeType) = find_type("System.Runtime.CompilerServices", "Unsafe");
            type_slot(NumberBaseIface) = find_type("System.Numerics", "INumberBase`1");
            type_slot(ThrowHelperType) = find_type("System", "ThrowHelper");
            type_slot(SrType) = find_type("System", "SR");
            type_slot(ArgNullType) = find_type("System", "ArgumentNullException");
            type_slot(ArgRangeType) = find_type("System", "ArgumentOutOfRangeException");
            type_slot(ArgExType) = find_type("System", "ArgumentException");
            type_slot(ObjDispType) = find_type("System", "ObjectDisposedException");
            type_slot(OomType) = find_type("System", "OutOfMemoryException");
            graph.runtime_type_owner = type_of(RuntimeType);

            // Verify inheritance chain: StringWriter -> TextWriter -> MarshalByRefObject -> Object.
            require(core.classes.at(type_of(StringWriterType)).base == type_of(TextWriterType) &&
                    core.classes.at(type_of(TextWriterType)).base == type_of(MbroType) &&
                    core.classes.at(type_of(MbroType)).base == type_of(ObjectType) &&
                    core.classes.at(type_of(NullWriterType)).base == type_of(TextWriterType),
                    "unexpected StringWriter inheritance chain");

            fields[find_field(StringWriterType, "_sb", 0x0021, {6, 0x12, BuilderType})] = SwSb;
            fields[find_field(StringWriterType, "_isOpen", 0x0001, {6, 2})] = SwIsOpen;
            fields[find_field(TextWriterType, "Null", 0x0036, {6, 0x12, TextWriterType})] = TwNull;
            tw_static_nl_token = find_field(TextWriterType, "s_coreNewLine", 0x0031, {6, 0x1d, 3});
            fields[tw_static_nl_token] = TwStaticNewLine;
            fields[find_field(TextWriterType, "CoreNewLine", 0x0004, {6, 0x1d, 3})] = TwCoreNewLine;
            fields[find_field(TextWriterType, "CoreNewLineStr", 0x0001, {6, 0x0e})] = TwCoreNewLineStr;
            fields[find_field(TextWriterType, "_internalFormatProvider", 0x0021, {6, 0x12, ProviderType})] = TwProvider;
            fields[find_field(CultureType, "s_currentThreadCulture", 0x0011, {6, 0x12, CultureType})] = CultureThread;
            fields[find_field(CultureType, "s_DefaultThreadCurrentCulture", 0x0011,
                              {6, 0x1f, IsVolatileType, 0x12, CultureType})] = CultureDefaultThread;
            fields[find_field(CultureType, "s_userDefaultCulture", 0x0011,
                              {6, 0x1f, IsVolatileType, 0x12, CultureType})] = CultureUserDefault;
            fields[find_field(StringType, "_stringLength", 0x00a1, {6, 8})] = StrLength;
            fields[find_field(StringType, "_firstChar", 0x0081, {6, 3})] = StrFirstChar;
            fields[find_field(BuilderType, "m_ChunkChars", 0x0003, {6, 0x1d, 3})] = SbChunkChars;
            fields[find_field(BuilderType, "m_ChunkPrevious", 0x0003, {6, 0x12, BuilderType})] = SbChunkPrev;
            fields[find_field(BuilderType, "m_ChunkLength", 0x0003, {6, 8})] = SbChunkLen;
            fields[find_field(BuilderType, "m_ChunkOffset", 0x0003, {6, 8})] = SbChunkOff;
            fields[find_field(BuilderType, "m_MaxCapacity", 0x0003, {6, 8})] = SbMaxCap;
            fields[find_field(MethodTableType, "Flags", 0x0001, {6, 9})] = MtFlags;
            fields[find_field(MethodTableType, "AuxiliaryData", 0x0006, {6, 0x0f, 0x11, AuxDataType})] = MtAux;
            fields[find_field(AuxDataType, "ExposedClassObjectRaw", 0x0001, {6, 0x18})] = AuxExposedRaw;
            fields[find_field(TypeHandleStruct, "m_type", 0x0003, {6, 0x12, RuntimeType})] = HandleType;
            fields[find_field(RuntimeType, "m_handle", 0x0003, {6, 0x18})] = RtHandle;
            fields[find_field(NativeHandleType, "m_asTAddr", 0x0021, {6, 0x0f, 1})] = NativeAddr;
            fields[find_field(StackHandleType, "_ptr", 0x0001, {6, 0x0f, 1})] = StackHandlePtr;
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
            for (const Role r : {ArgRangeThrowIfNeg, ArgRangeThrowNeg}) {
                metadata::validate_generic_method_constraints(
                    core.pe, t, graph.bodies[r].fn.method->token, {}, {i32_arg});
            }
            // Compose verified CoreLib StringBuilder IL graphs via LinkedBuilderAppend.
            graph.sb_append_char = std::make_unique<LinkedBuilderAppend>(core, *graph.bodies[SbAppendChar].fn.method);
            graph.sb_append_part = std::make_unique<LinkedBuilderAppend>(core, *graph.bodies[SbAppendPart].fn.method);
            graph.sb_append_text = std::make_unique<LinkedBuilderAppend>(core, *graph.bodies[SbAppendText].fn.method);
            graph.sb_append_span = std::make_unique<LinkedBuilderAppend>(core, *graph.bodies[SbAppendSpan].fn.method);
            graph.sb_to_string = std::make_unique<LinkedBuilderAppend>(core, *graph.bodies[SbToString].fn.method);
            graph.sb_to_string_sub = std::make_unique<LinkedBuilderAppend>(core, *graph.bodies[SbToStringSub].fn.method);
            graph.sb_copy_to_span = std::make_unique<LinkedBuilderAppend>(core, *graph.bodies[SbCopyToSpan].fn.method);
            graph.total_bytes += graph.sb_append_char->bytes() + graph.sb_append_text->bytes() +
                                 graph.sb_to_string->bytes();
        }

        FieldId resolve_field(uint32_t token) const {
            if (token >> 24 == 4) {
                const auto found = fields.find(token);
                require(found != fields.end(), "unexpected StringWriter FieldDef");
                return found->second;
            }
            require(token >> 24 == 10, "unexpected StringWriter field token");
            const auto rid = token & mask;
            require(rid && rid <= t.count(10), "invalid StringWriter field MemberRef");
            const auto parent = t.get(10, rid, 0);
            require((parent & 7u) == 4u, "expected TypeSpec parent for StringWriter field");
            const auto spec_rid = parent >> 3;
            require(spec_rid && spec_rid <= t.count(27), "invalid field TypeSpec");
            const auto ts = t.blob(t.get(27, spec_rid, 0));
            const auto name = t.string(t.get(10, rid, 1));
            const auto sig = t.blob(t.get(10, rid, 2));
            if (match_blob(ts, {0x15, 0x11, SpanType, 1, 0x13, 0})) {
                if (name == "_reference" && match_blob(sig, {6, 0x10, 0x13, 0})) return SpanRef;
                if (name == "_length" && match_blob(sig, {6, 8})) return SpanLen;
            }
            if (match_blob(ts, {0x15, 0x12, EmptyArrayType, 1, 0x1e, 0}) &&
                name == "Value" && match_blob(sig, {6, 0x1d, 0x13, 0})) {
                return EmptyArrayValue;
            }
            require(false, "unexpected StringWriter MemberRef field");
            return NoField;
        }

        Role resolve_call(Role caller, const Instruction& ins) const {
            const uint32_t token = ins.operand;
            if (token >> 24 == 6) {
                const auto found = by_token.find(token);
                require(found != by_token.end(), "unexpected StringWriter MethodDef call");
                Role target = found->second;
                if (ins.op == 0x6f) {
                    if (target == TwDisposeBool && (caller == SwClose || caller == TwDispose))
                        return SwDisposeBool;
                    if (target == ObjToStringSlot && caller == SwToString)
                        return SbToString;
                    if (target == TwWriteRangeSlot && (caller == TwWriteCharArray || caller == TwWriteLineCharRange))
                        return SwWriteRange;
                    if (target == TwWriteCharSlot && caller == TwWriteLineChar)
                        return SwWriteChar;
                    if (target == TwWriteStringSlot && caller == TwWriteLineString)
                        return SwWriteString;
                    if (target == TypeIsValueSlot && caller == TypeIsValueType)
                        return RtIsValueTypeImpl;
                    if (target == TypeGetTypeHandleSlot && caller == GcAllocWorker)
                        return RtGetTypeHandle;
                }
                return target;
            }
            if (token >> 24 == 43) {
                const auto rid = token & mask;
                require(rid && rid <= t.count(43), "invalid StringWriter MethodSpec");
                const auto coded = t.get(43, rid, 0);
                require(!(coded & 1u), "expected MethodDef in StringWriter MethodSpec");
                const uint32_t mtok = 0x06000000u | (coded >> 1);
                const auto found = by_token.find(mtok);
                require(found != by_token.end(), "unexpected StringWriter MethodSpec target");
                const Role target = found->second;
                const auto spec = t.blob(t.get(43, rid, 1));
                switch (target) {
                case ArgRangeThrowIfNeg:
                    require(match_blob(spec, {0x0a, 1, 8}), "bad ThrowIfNegative spec");
                    return target;
                case ArgRangeThrowNeg:
                    require(match_blob(spec, {0x0a, 1, 0x1e, 0}), "bad ThrowNegative spec");
                    return target;
                case ArrayEmpty:
                    require(match_blob(spec, {0x0a, 1, 3}), "bad Array.Empty spec");
                    return target;
                case MmArrayDataRef:
                    require(match_blob(spec, {0x0a, 1, 3}) || match_blob(spec, {0x0a, 1, 0x13, 0}),
                            "bad GetArrayDataReference spec");
                    return target;
                case BufMemmove:
                    require(match_blob(spec, {0x0a, 1, 3}), "bad Buffer.Memmove spec");
                    return target;
                case RhHasRefs:
                    require(match_blob(spec, {0x0a, 1, 0x1e, 0}), "bad IsReferenceOrContainsReferences spec");
                    return target;
                case UnsafeAs:
                    require(match_blob(spec, {0x0a, 2, 0x1e, 0, 5}), "bad Unsafe.As spec");
                    return target;
                case UnsafeAsPointer:
                    require(match_blob(spec, {0x0a, 1, 0x18}) || match_blob(spec, {0x0a, 1, 0x1e, 0}),
                            "bad Unsafe.AsPointer spec");
                    return target;
                case UnsafeAddNInt:
                    require(match_blob(spec, {0x0a, 1, 0x13, 0}), "bad Unsafe.Add spec");
                    return target;
                case GcAllocUninit:
                    require(match_blob(spec, {0x0a, 1, 3}), "bad AllocateUninitializedArray spec");
                    return target;
                case GcAllocWorker:
                    require(match_blob(spec, {0x0a, 1, 0x1e, 0}), "bad AllocateNewArrayWorker spec");
                    return target;
                case StackHandleCreate:
                    require(match_blob(spec, {0x0a, 1, 0x1d, 0x1e, 0}), "bad ObjectHandleOnStack.Create spec");
                    return target;
                default:
                    require(false, "unsupported StringWriter MethodSpec role");
                }
            }
            if (token >> 24 == 10) {
                const auto rid = token & mask;
                require(rid && rid <= t.count(10), "invalid StringWriter MemberRef");
                const auto parent = t.get(10, rid, 0);
                require((parent & 7u) == 4u, "expected TypeSpec parent in StringWriter MemberRef");
                const auto spec_rid = parent >> 3;
                require(spec_rid && spec_rid <= t.count(27), "invalid MemberRef TypeSpec");
                const auto ts = t.blob(t.get(27, spec_rid, 0));
                const auto name = t.string(t.get(10, rid, 1));
                const auto sig = t.blob(t.get(10, rid, 2));
                if (caller == ArgRangeThrowIfNeg && ins.constraint &&
                    match_blob(ts, {0x15, 0x12, NumberBaseIface, 1, 0x1e, 0}) &&
                    name == "IsNegative" && match_blob(sig, {0, 1, 2, 0x13, 0})) {
                    require(ins.constraint >> 24 == 27 &&
                            match_blob(t.blob(t.get(27, ins.constraint & mask, 0)), {0x1e, 0}),
                            "bad IsNegative constraint");
                    return Int32IsNegative;
                }
                if (caller == SbAppendCore && name == ".ctor" &&
                    match_blob(ts, {0x15, 0x11, SpanType, 1, 3}) &&
                    match_blob(sig, {0x20, 3, 1, 0x1d, 0x13, 0, 8, 8})) {
                    return SpanCtorRange;
                }
            }
            require(false, "unexpected StringWriter call target");
            return RoleCount;
        }

        uint32_t resolve_ldtoken(Role caller, uint32_t token) const {
            if (token == type_of(StringWriterType)) return id_string_writer;
            if (token == type_of(ValueType)) return 0x400u;
            if (token >> 24 == 27) {
                const auto rid = token & mask;
                require(rid && rid <= t.count(27), "invalid StringWriter ldtoken TypeSpec");
                const auto blob = t.blob(t.get(27, rid, 0));
                if (caller == SpanCtorRange && match_blob(blob, {0x13, 0})) return id_char_type;
                if (caller == SpanCtorRange && match_blob(blob, {0x1d, 0x13, 0})) return id_char_array;
                if (caller == GcAllocWorker && match_blob(blob, {0x1d, 0x1e, 0})) return id_char_array;
            }
            require(false, "unexpected StringWriter ldtoken");
            return 0;
        }

        void decode_body(Role role) {
            auto& body = graph.bodies[role];
            const auto& m = *body.fn.method;
            require(m.rva && m.il_size && !(m.impl_flags & 0x1003u) && !(m.flags & 0x2400u),
                    "missing StringWriter CoreLib IL body");
            decode(core, body.fn);
            require(!body.fn.code.empty() && body.fn.code.size() <= 4096u, "invalid StringWriter IL size");
            require(body.fn.handlers.empty(), "unexpected StringWriter EH clauses");
            graph.total_bytes += m.il_size;

            body.edges.resize(body.fn.code.size());
            for (size_t i = 0; i < body.fn.code.size(); ++i) {
                const auto& ins = body.fn.code[i];
                auto& edge = body.edges[i];
                if (ins.op == 0x28 || ins.op == 0x6f || ins.op == 0x73) {
                    edge.target = resolve_call(role, ins);
                } else if (ins.op == 0x7b || ins.op == 0x7c || ins.op == 0x7d ||
                           ins.op == 0x7e || ins.op == 0x80) {
                    edge.field = resolve_field(ins.operand);
                } else if (ins.op == 0xd0) {
                    edge.token_id = resolve_ldtoken(role, ins.operand);
                } else if (ins.op == 0x72) {
                    require(ins.operand >> 24 == 0x70, "invalid StringWriter ldstr token");
                    edge.text = metadata::UserStringHeap(core.pe).read(ins.operand, m.il_offset + ins.il + 1, 1024);
                } else if (ins.op == 0x75) {
                    require(ins.operand == type_of(RuntimeType), "unexpected StringWriter isinst");
                } else if (ins.op == 0x8c) {
                    require(role == ArgRangeThrowNeg && ins.operand >> 24 == 27 &&
                            match_blob(t.blob(t.get(27, ins.operand & mask, 0)), {0x1e, 0}),
                            "unexpected StringWriter box");
                } else if (ins.op == 0x8d) {
                    const bool char_td = ins.operand == type_of(CharType);
                    const bool char_mvar = role == GcAllocUninit && ins.operand >> 24 == 27 &&
                        match_blob(t.blob(t.get(27, ins.operand & mask, 0)), {0x1e, 0});
                    require(char_td || char_mvar, "unexpected StringWriter newarr");
                } else if (ins.op == 0xfe15) {
                    require(role == SpanCtorRange && ins.operand >> 24 == 27 &&
                            match_blob(t.blob(t.get(27, ins.operand & mask, 0)),
                                       {0x15, 0x11, SpanType, 1, 0x13, 0}),
                            "unexpected StringWriter initobj");
                } else if (ins.op == 0xfe1c) {
                    require((role == BufMemmove || role == GcAllocUninit) && ins.operand >> 24 == 27 &&
                            match_blob(t.blob(t.get(27, ins.operand & mask, 0)), {0x1e, 0}),
                            "unexpected StringWriter sizeof");
                }
            }
        }

        void load_resources() {
            for (const Role sr_role : {SrInvalidOffLen, SrWriterClosed, SrMustBeNonNeg, SrCapacity, SrSmallCapacity}) {
                const auto& sc = graph.bodies[sr_role].fn.code;
                require(sc.size() == 3 && sc[0].op == 0x72 && sc[1].op == 0x28 &&
                        graph.bodies[sr_role].edges[1].target == SrGetResource && sc[2].op == 0x2a,
                        "unexpected StringWriter SR getter body");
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
        std::array<Word, 6> locals{};
        std::array<Word, 6> args{};
        size_t top = 0;
        bool reached = false;
    };

    struct Execution {
        const CoreGraph& graph;
        io_record::Writers* writers = nullptr;
        Builders* builders = nullptr;
        StringPool* strings = nullptr;
        Chars* chars = nullptr;
        Runtime* runtime = nullptr;
        const interp::Options* options = nullptr;
        LinkedListItem::Trace* trace = nullptr;
        Fault* fault = nullptr;
        bool verify = false;
        interp::Result result{};
        Fault pending_error{};

        // Pending value-type constructor targets (stack-local to the newobj site).
        Word pending_span{};
        uint32_t pending_rth_type = 0;
        uint32_t pending_th_addr = 0;
        uint32_t pending_stack_handle = 0;

        // Staging state for StringBuilder.AppendCore + ExpandByABlock.
        uint32_t stage_sb = 0;
        uint32_t stage_offset = 0;
        uint32_t stage_len = 0;
        uint32_t stage_cap = 0;
        uint32_t stage_max = 0;
        bool stage_replaced = false;
        bool stage_active = false;
        std::u16string stage_chars;

        void fail_at(int32_t status, const Method& m, uint32_t il, const char* reason) {
            result.status = status;
            result.reason = reason;
            result.method = &m;
            result.il_offset = il;
            result.image = graph.image;
        }

        void event(const Method& caller, const Instruction& site, const Method& callee, const char* kind) {
            if (!trace) return;
            auto& slot = trace->at(trace->used++);
            slot = {&caller, &site, &callee, kind};
        }

        void ensure_stage(uint32_t sb) {
            if (!stage_active || stage_sb != sb) {
                const auto cur = builders->chunk_layout(sb, builders->chunk_count(sb));
                stage_sb = sb;
                stage_offset = cur.offset;
                stage_len = cur.length;
                stage_cap = cur.capacity;
                stage_max = cur.maximum;
                stage_replaced = false;
                stage_active = true;
                stage_chars.clear();
            }
        }

        uint32_t create_default_builder() {
            static const Call create_sb{{{}, {}, true}, {Kind::Builder}, 0, Builtin::Builder, 1};
            return static_cast<uint32_t>(builders->invoke(create_sb, 0, {}, *strings).bits);
        }

        uint32_t ensure_core_new_line_arr(uint32_t writer_id) {
            auto& extra = runtime->extras[writer_id];
            const uint32_t current_str = writers->newline_field(writer_id);
            if (current_str && current_str != extra.nl_str_synced) {
                const auto& txt = strings->text(current_str);
                extra.nl_arr = chars->create(static_cast<int32_t>(txt.size()));
                if (!txt.empty()) chars->copy(extra.nl_arr, 0, txt);
                extra.nl_str_synced = current_str;
            }
            return extra.nl_arr;
        }

        void run_tw_cctor(const Method& caller, const Instruction& site, uint32_t depth) {
            if (runtime->cctor_done || runtime->cctor_running) return;
            const auto& cctor_method = *graph.bodies[TwCctor].fn.method;
            if (depth >= options->max_depth) {
                fail_at(7, caller, site.il, "StringWriter .cctor depth");
                return;
            }
            runtime->cctor_running = true;
            event(caller, site, cctor_method, "enter");
            std::array<Word, 6> empty_args{};
            (void)execute_body(TwCctor, empty_args, depth + 1);
            runtime->cctor_running = false;
            if (result.status) {
                if (result.status == 6) event(caller, site, cctor_method, "unwind");
                return;
            }
            runtime->cctor_done = true;
            event(caller, site, cctor_method, "return");
        }

        Word read_field(FieldId fid, const Word& obj, const Method& caller, const Instruction& site,
                        uint32_t depth, Role role) {
            switch (fid) {
            case SwSb:
                return {Tag::Builder, verify ? 1u : writers->builder_field(static_cast<uint32_t>(obj.value)),
                        0, 0, BufNone, false};
            case SwIsOpen:
                return {Tag::I32, verify ? 1u : (writers->is_open_field(static_cast<uint32_t>(obj.value)) ? 1u : 0u),
                        0, 0, BufNone, false};
            case TwStaticNewLine:
                if (!verify) {
                    run_tw_cctor(caller, site, depth);
                    if (result.status) return {};
                }
                return {Tag::CharArray, verify ? 1u : runtime->s_core_new_line_arr, 0, 0, BufCharArray, false};
            case TwCoreNewLine:
                return {Tag::CharArray, verify ? 1u : ensure_core_new_line_arr(static_cast<uint32_t>(obj.value)),
                        0, 0, BufCharArray, false};
            case TwCoreNewLineStr: {
                if (verify) return {Tag::Text, 1u, 0, 0, BufString, false};
                uint32_t nl = writers->newline_field(static_cast<uint32_t>(obj.value));
                if (!nl) nl = strings->create(u"\r\n");
                return {Tag::Text, nl, 0, 0, BufString, false};
            }
            case TwProvider:
                return {Tag::Provider, verify ? 0u : runtime->extras[static_cast<uint32_t>(obj.value)].provider,
                        0, 0, BufNone, false};
            case CultureThread:
            case CultureDefaultThread:
                return {Tag::Provider, 0u, 0, 0, BufNone, false};
            case CultureUserDefault:
                return {Tag::Provider, verify ? 1u : 1u, 0, 0, BufNone, false};
            case StrLength:
                return {Tag::I32, verify ? 0u : static_cast<uint32_t>(strings->text(static_cast<uint32_t>(obj.value)).size()),
                        0, 0, BufNone, false};
            case EmptyArrayValue:
                return {Tag::CharArray, verify ? 1u : chars->create(0), 0, 0, BufCharArray, false};
            case SbChunkChars:
                if (verify) return {Tag::CharArray, 1u, 0, 0, BufStagedChunk, false};
                if (obj.value == 0x7fffffffu) return {Tag::CharArray, 0u, 0, 0, BufStagedChunk, false};
                ensure_stage(static_cast<uint32_t>(obj.value));
                return {Tag::CharArray, static_cast<uint32_t>(obj.value), 0, stage_cap, BufStagedChunk, false};
            case SbChunkLen:
                if (verify) return {Tag::I32, 0u, 0, 0, BufNone, false};
                ensure_stage(static_cast<uint32_t>(obj.value));
                return {Tag::I32, stage_len, 0, 0, BufNone, false};
            case SbChunkOff:
                if (verify) return {Tag::I32, 0u, 0, 0, BufNone, false};
                ensure_stage(static_cast<uint32_t>(obj.value));
                return {Tag::I32, stage_offset, 0, 0, BufNone, false};
            case SbChunkPrev:
                return {Tag::Builder, 0u, 0, 0, BufNone, false};
            case SbMaxCap:
                if (verify) return {Tag::I32, 0x7fffffffu, 0, 0, BufNone, false};
                ensure_stage(static_cast<uint32_t>(obj.value));
                return {Tag::I32, stage_max, 0, 0, BufNone, false};
            case MtFlags:
                if (obj.value == id_char_type)
                    return {Tag::I32, 262144u, 0, 0, BufNone, true};  // ValueType flag set for Char
                return {Tag::I32, 0u, 0, 0, BufNone, true};           // No finalizer on StringWriter
            case MtAux:
                return {Tag::AuxPtr, obj.value, 0, 0, BufNone, false};
            case HandleType:
                return {Tag::TypeObject, obj.value, 0, 0, BufNone, obj.known};
            case RtHandle:
                return {Tag::Native, obj.value, 0, 0, BufNone, obj.known};
            case NativeAddr:
                return {role == ThAsMethodTable ? Tag::MethodTablePtr : Tag::Native,
                        obj.value, 0, 0, BufNone, obj.known};
            default:
                fail_at(3, caller, site.il, "unsupported StringWriter ldfld");
                return {};
            }
        }

        void write_field(FieldId fid, const Word& obj, const Word& val,
                         const Method& caller, uint32_t il) {
            switch (fid) {
            case SwSb:
                if (!verify) writers->set_builder_field(static_cast<uint32_t>(obj.value),
                                                        static_cast<uint32_t>(val.value));
                return;
            case SwIsOpen:
                if (!verify) writers->set_is_open_field(static_cast<uint32_t>(obj.value), val.value != 0);
                return;
            case TwNull:
                if (!verify) runtime->null_writer = static_cast<uint32_t>(val.value);
                return;
            case TwStaticNewLine:
                if (!verify) runtime->s_core_new_line_arr = static_cast<uint32_t>(val.value);
                return;
            case TwCoreNewLine:
                if (!verify) {
                    const auto wid = static_cast<uint32_t>(obj.value);
                    if (wid != runtime->null_writer && writers->is_string_writer(wid)) {
                        auto& extra = runtime->extras[wid];
                        extra.nl_arr = static_cast<uint32_t>(val.value);
                        extra.nl_str_synced = writers->newline_field(wid);
                    }
                }
                return;
            case TwCoreNewLineStr:
                if (!verify) {
                    const auto wid = static_cast<uint32_t>(obj.value);
                    if (wid != runtime->null_writer && writers->is_string_writer(wid)) {
                        writers->set_newline_field(wid, static_cast<uint32_t>(val.value));
                        runtime->extras[wid].nl_str_synced = static_cast<uint32_t>(val.value);
                    }
                }
                return;
            case TwProvider:
                if (!verify) {
                    const auto wid = static_cast<uint32_t>(obj.value);
                    if (wid != runtime->null_writer && writers->is_string_writer(wid))
                        runtime->extras[wid].provider = static_cast<uint32_t>(val.value);
                }
                return;
            case SbMaxCap:
            case SbChunkPrev:
                return;
            case SbChunkOff:
                if (!verify && obj.value != 0x7fffffffu) {
                    ensure_stage(static_cast<uint32_t>(obj.value));
                    stage_offset = static_cast<uint32_t>(val.value);
                }
                return;
            case SbChunkChars:
                if (!verify && obj.value != 0x7fffffffu && val.kind == BufStagedChunk) {
                    ensure_stage(static_cast<uint32_t>(obj.value));
                    stage_cap = val.size;
                    stage_replaced = true;
                }
                return;
            case SbChunkLen:
                if (!verify && obj.value != 0x7fffffffu) {
                    const uint32_t sb = static_cast<uint32_t>(obj.value);
                    ensure_stage(sb);
                    const uint32_t new_len = static_cast<uint32_t>(val.value);
                    if (stage_chars.empty() && new_len == 0) {
                        stage_len = 0;
                    } else {
                        const Builders::ChunkLayout layout{stage_offset, new_len, stage_cap, stage_max};
                        builders->publish_text(sb, layout, stage_chars, stage_replaced);
                        stage_len = new_len;
                        stage_replaced = false;
                        stage_chars.clear();
                    }
                }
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
            case HandleType:
                pending_rth_type = static_cast<uint32_t>(val.value);
                return;
            case NativeAddr:
                pending_th_addr = static_cast<uint32_t>(val.value);
                return;
            case StackHandlePtr:
                pending_stack_handle = static_cast<uint32_t>(val.value);
                return;
            default:
                fail_at(3, caller, il, "unsupported StringWriter stfld");
                return;
            }
        }

        Word invoke_builder_delegate(Role target_role, const std::array<Word, 6>& args,
                                     const Method& caller, const Instruction& site, uint32_t depth) {
            const LinkedBuilderAppend* delegate = nullptr;
            uint32_t sb_id = static_cast<uint32_t>(args[0].value);
            uint32_t item = 0, start = 0, count = 0;
            std::u16string copy_scratch;
            std::u16string_view borrowed;
            switch (target_role) {
            case SbAppendChar:
                delegate = graph.sb_append_char.get();
                item = static_cast<uint32_t>(args[1].value);
                break;
            case SbAppendPart:
                delegate = graph.sb_append_part.get();
                item = static_cast<uint32_t>(args[1].value);
                start = static_cast<uint32_t>(args[2].value);
                count = static_cast<uint32_t>(args[3].value);
                if (item) borrowed = chars->array(item);
                break;
            case SbAppendText:
                delegate = graph.sb_append_text.get();
                item = static_cast<uint32_t>(args[1].value);
                break;
            case SbAppendSpan:
                delegate = graph.sb_append_span.get();
                item = args[1].extra;
                borrowed = chars->view(args[1].extra, static_cast<uint32_t>(args[1].value), args[1].size, *strings);
                break;
            case SbToString:
                delegate = graph.sb_to_string.get();
                break;
            case SbToStringSub:
                delegate = graph.sb_to_string_sub.get();
                item = static_cast<uint32_t>(args[1].value);
                start = static_cast<uint32_t>(args[2].value);
                break;
            case SbCopyToSpan:
                delegate = graph.sb_copy_to_span.get();
                item = static_cast<uint32_t>(args[1].value);
                count = static_cast<uint32_t>(args[3].value);
                if (args[2].size) {
                    copy_scratch.assign(args[2].size, char16_t{0});
                    borrowed = copy_scratch;
                    start = 1u;
                }
                break;
            default:
                fail_at(5, caller, site.il, "unsupported StringBuilder delegate");
                return {};
            }
            if (depth >= options->max_depth) {
                fail_at(7, caller, site.il, "StringWriter call depth");
                return {};
            }
            interp::Options sub_opts = *options;
            sub_opts.budget = result.steps < options->budget ? options->budget - result.steps : 0;
            sub_opts.max_depth = options->max_depth - depth;
            LinkedBuilderAppend::Trace sub_trace;
            LinkedBuilderAppend::Trace* sub_ptr = trace ? &sub_trace : nullptr;

            const auto& callee_method = delegate->target();
            event(caller, site, callee_method, "enter");
            const auto completion = delegate->execute(*builders, *strings, sb_id, item, sub_opts,
                                                      sub_ptr, start, count, borrowed);
            result.steps += completion.result.steps;
            if (trace) {
                for (size_t i = 0; i < sub_trace.used; ++i) {
                    if (trace->used >= (1u << 20)) {
                        fail_at(7, caller, site.il, "StringWriter trace limit");
                        return {};
                    }
                    trace->at(trace->used++) = sub_trace.at(i);
                }
            }
            if (completion.result.status) {
                if (completion.result.status == 6) {
                    event(caller, site, callee_method, "unwind");
                    if (fault) {
                        fault->reason = completion.result.reason;
                        fault->parameter = completion.parameter ? strings->text(completion.parameter) : std::u16string{};
                        fault->message = completion.message ? strings->text(completion.message) : std::u16string{};
                        fault->actual = interp::signed_bits(completion.actual);
                        fault->has_actual = completion.has_actual;
                        fault->hresult = 0;
                        fault->arity = completion.has_actual ? 3 :
                            (completion.parameter && completion.message ? 2 : 1);
                    }
                }
                fail_at(completion.result.status, *completion.result.method,
                        completion.result.il_offset, completion.result.reason);
                return {};
            }
            event(caller, site, callee_method, "return");
            // Invalidate AppendCore staging cache whenever delegate mutated the builder.
            if (target_role != SbToString && target_role != SbToStringSub && target_role != SbCopyToSpan)
                stage_active = false;
            if (target_role == SbToString || target_role == SbToStringSub) {
                return {Tag::Text, completion.text, 0, 0, BufString, false};
            }
            if (target_role == SbCopyToSpan) {
                stage_chars.assign(count, char16_t{0});
                for (const auto& w : completion.writes) {
                    if (w.offset + w.units.size() > stage_chars.size()) {
                        fail_at(3, caller, site.il, "invalid StringBuilder.CopyTo write");
                        return {};
                    }
                    std::copy(w.units.begin(), w.units.end(), stage_chars.begin() + w.offset);
                }
                return {};
            }
            return {Tag::Builder, sb_id, 0, 0, BufNone, false};
        }

        Word invoke_service(Role target_role, const std::array<Word, 6>& args,
                            const Method& caller, const Instruction& site, Frame& frame) {
            switch (target_role) {
            case GetMethodTable:
                return {Tag::MethodTablePtr, id_string_writer, 0, 0, BufNone, false};
            case UnsafeAsPointer:
                return {Tag::ClassPtr, args[0].value, args[0].extra, args[0].size, args[0].kind, false, args[0].slot};
            case UnsafeAs: {
                Word out = args[0];
                if (out.size != 2u) {
                    fail_at(3, caller, site.il, "unexpected StringWriter Unsafe.As unit size");
                    return {};
                }
                out.value *= 2u;
                out.size = 1u;
                return out;
            }
            case UnsafeAddNInt: {
                Word out = args[0];
                const int64_t next = static_cast<int64_t>(out.value) + static_cast<int64_t>(args[1].value);
                if (next < 0) {
                    fail_at(3, caller, site.il, "negative StringWriter Unsafe.Add");
                    return {};
                }
                out.value = static_cast<uint64_t>(next);
                return out;
            }
            case MmArrayDataRef:
                return {Tag::Byref, 0u, static_cast<uint32_t>(args[0].value), 2u, args[0].kind, false};
            case RhHasRefs:
                return {Tag::I32, 0u, 0, 0, BufNone, true};
            case ShMemmove: {
                const Word& dst = args[0];
                const Word& src = args[1];
                const uint64_t bytes = args[2].value;
                if (!bytes) return {};
                if (dst.size != 1u || src.size != 1u || (dst.value & 1u) || (src.value & 1u) || (bytes & 1u)) {
                    fail_at(3, caller, site.il, "unaligned StringWriter Memmove");
                    return {};
                }
                const uint64_t d_off = dst.value / 2u;
                const uint64_t s_off = src.value / 2u;
                const uint64_t count = bytes / 2u;
                if (src.kind != BufString || dst.kind != BufCharArray) {
                    fail_at(3, caller, site.il, "unexpected StringWriter Memmove buffers");
                    return {};
                }
                const auto& src_txt = strings->text(src.extra);
                const size_t d_len = chars->size(dst.extra);
                if (s_off > src_txt.size() || count > src_txt.size() - s_off ||
                    d_off > d_len || count > d_len - d_off) {
                    fail_at(3, caller, site.il, "StringWriter Memmove out of bounds");
                    return {};
                }
                const auto view = std::u16string_view(src_txt)
                    .substr(static_cast<size_t>(s_off), static_cast<size_t>(count));
                chars->copy(dst.extra, static_cast<uint32_t>(d_off), view);
                return {};
            }
            case GcAllocNewArray: {
                const int32_t len = interp::signed_bits(static_cast<uint32_t>(args[1].value));
                if (len <= 0 || !stage_active) {
                    fail_at(3, caller, site.il, "invalid StringWriter GC array allocation");
                    return {};
                }
                builders->prepare_tail(stage_sb, static_cast<uint32_t>(len), 0);
                frame.locals.at(1) = {Tag::CharArray, stage_sb, 0, static_cast<uint32_t>(len), BufStagedChunk, false};
                return {};
            }
            case SrGetResource: {
                const auto key = strings->text(static_cast<uint32_t>(args[0].value));
                const auto found = graph.resources.find(key);
                if (found == graph.resources.end()) {
                    fail_at(5, caller, site.il, "unverified CoreLib StringWriter resource key");
                    return {};
                }
                return {Tag::Text, strings->create(found->second), 0, 0, BufString, false};
            }
            case SrFormat2: {
                const auto& fmt = strings->text(static_cast<uint32_t>(args[0].value));
                const auto& first = strings->text(static_cast<uint32_t>(args[1].value));
                return {Tag::Text, strings->create(linked_format(fmt, first, 8, args[2].value, nullptr)),
                        0, 0, BufString, false};
            }
            case ArgNullCtor: {
                pending_error = {};
                pending_error.reason = "System.ArgumentNullException";
                if (args[0].value) pending_error.parameter = strings->text(static_cast<uint32_t>(args[0].value));
                pending_error.hresult = 0x80004003u;
                pending_error.arity = 1;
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
            case ArgExCtor: {
                pending_error = {};
                pending_error.reason = "System.ArgumentException";
                if (args[0].value) pending_error.message = strings->text(static_cast<uint32_t>(args[0].value));
                pending_error.hresult = 0x80070057u;
                pending_error.arity = 1;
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
            case OomCtor: {
                pending_error = {};
                pending_error.reason = "System.OutOfMemoryException";
                pending_error.hresult = 0x8007000eu;
                pending_error.arity = 0;
                return {Tag::ErrorObj, 1u};
            }
            default:
                fail_at(5, caller, site.il, "unsupported StringWriter service");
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
                    fail_at(7, method, 0, "StringWriter call depth");
                    return {};
                }
                if (options->on_enter) options->on_enter(options->user, method, depth);
            }

            const auto merge = [&](size_t target, const Frame& out) {
                require(target < incoming.size(), "StringWriter branch out of range");
                auto& dest = incoming[target];
                if (!dest.reached) {
                    dest = out;
                    dest.reached = true;
                    pending.push_back(target);
                    return;
                }
                require(dest.top == out.top, "StringWriter stack height mismatch");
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
                    require(dest.stack[i].tag == out.stack[i].tag, "StringWriter stack type mismatch");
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
                        require(dest.locals[i].tag == out.locals[i].tag, "StringWriter local type mismatch");
                        if (dest.locals[i].known && (!out.locals[i].known || dest.locals[i].value != out.locals[i].value)) {
                            dest.locals[i].known = false;
                            changed = true;
                        }
                    }
                }
                if (changed) pending.push_back(target);
            };

            const auto push = [&](Word w) {
                require(frame.top < frame.stack.size(), "StringWriter stack overflow");
                frame.stack[frame.top++] = w;
            };
            const auto pop = [&](Tag expected) -> Word {
                require(frame.top, "StringWriter stack underflow");
                const Word w = frame.stack[--frame.top];
                if (expected != Tag::Empty) {
                    const bool compat = w.tag == expected || w.tag == Tag::Empty;
                    require(compat, "StringWriter operand type mismatch");
                }
                return w;
            };
            const auto pop_any = [&]() -> Word {
                require(frame.top, "StringWriter stack underflow");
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
                        fail_at(7, method, code[pc].il, "StringWriter execution limit");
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
                    Word w = frame.args.at(ins.operand);
                    w.slot = static_cast<uint8_t>(ins.operand);
                    if (w.tag == Tag::TypeHandleVal) w.tag = Tag::TypeHandleAddr;
                    else if (w.tag == Tag::SpanVal) w.tag = Tag::SpanAddr;
                    else require(false, "unsupported StringWriter ldarga.s");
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
                    if (w.tag == Tag::NativeHandleVal || role == RtIsValueTypeImpl)
                        w.tag = Tag::NativeHandleAddr;
                    else if (role == GcAllocWorker && ins.operand == 1)
                        w.tag = Tag::ArrLocalAddr;
                    else require(false, "unsupported StringWriter ldloca.s");
                    push(w);
                    break;
                }
                case 0x14: {
                    push({Tag::Empty, 0u, 0, 0, BufNone, true});
                    break;
                }
                case 0x15: case 0x16: case 0x17: case 0x18: case 0x19:
                case 0x1a: case 0x1b: case 0x1c: case 0x1d: case 0x1e:
                    push({Tag::I32, static_cast<uint32_t>(static_cast<int32_t>(ins.op) - 0x16),
                          0, 0, BufNone, true});
                    break;
                case 0x1f: case 0x20:
                    push({Tag::I32, ins.operand, 0, 0, BufNone, true});
                    break;
                case 0x25: {
                    require(frame.top > 0, "StringWriter dup underflow");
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
                    const Tag cmp_tag = l.tag != Tag::Empty ? l.tag : r.tag;
                    require(l.tag == r.tag || l.tag == Tag::Empty || r.tag == Tag::Empty,
                            "StringWriter branch operand mismatch");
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
                    } else if (cmp_tag == Tag::I64 || cmp_tag == Tag::Native ||
                               cmp_tag == Tag::TypeObject || cmp_tag == Tag::Builder ||
                               cmp_tag == Tag::Text || cmp_tag == Tag::CharArray ||
                               cmp_tag == Tag::Provider || cmp_tag == Tag::Writer ||
                               cmp_tag == Tag::MethodTablePtr || cmp_tag == Tag::Empty) {
                        const uint64_t ua = l.value, ub = r.value;
                        switch (ins.op) {
                        case 0x2e: case 0x3b: take = ua == ub; break;
                        case 0x33: case 0x40: take = ua != ub; break;
                        case 0x34: case 0x41: take = ua >= ub; break;
                        case 0x35: case 0x42: take = ua > ub; break;
                        case 0x36: case 0x43: take = ua <= ub; break;
                        case 0x37: case 0x44: take = ua < ub; break;
                        default: require(false, "unsupported StringWriter wide branch"); break;
                        }
                    } else {
                        require(false, "unsupported StringWriter branch tag");
                    }
                    branch(known, take);
                    break;
                }
                case 0x58: {
                    const Word r = pop_any();
                    const Word l = pop_any();
                    require(l.tag == r.tag && (l.tag == Tag::I32 || l.tag == Tag::I64 || l.tag == Tag::Native),
                            "StringWriter add mismatch");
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
                case 0x5b: {
                    const Word r = pop(Tag::I32);
                    const Word l = pop(Tag::I32);
                    const int32_t a = interp::signed_bits(static_cast<uint32_t>(l.value));
                    const int32_t b = interp::signed_bits(static_cast<uint32_t>(r.value));
                    require(b != 0 && !(a == INT32_MIN && b == -1), "invalid StringWriter div");
                    push({Tag::I32, static_cast<uint32_t>(a / b), 0, 0, BufNone, l.known && r.known});
                    break;
                }
                case 0x5f: {
                    const Word r = pop_any();
                    const Word l = pop_any();
                    require(l.tag == r.tag && (l.tag == Tag::I32 || l.tag == Tag::Native),
                            "StringWriter and mismatch");
                    push({l.tag, l.tag == Tag::I32 ? static_cast<uint32_t>(l.value & r.value) : (l.value & r.value),
                          0, 0, BufNone, l.known && r.known});
                    break;
                }
                case 0x60: {
                    const Word r = pop(Tag::I32);
                    const Word l = pop(Tag::I32);
                    push({Tag::I32, static_cast<uint32_t>(l.value | r.value), 0, 0, BufNone, l.known && r.known});
                    break;
                }
                case 0x69: {
                    const Word v = pop_any();
                    require(v.tag == Tag::I32 || v.tag == Tag::Native, "bad StringWriter conv.i4");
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
                    const Word r = pop_any();
                    const Word l = pop_any();
                    require(l.tag == r.tag || l.tag == Tag::Empty || r.tag == Tag::Empty,
                            "StringWriter ceq mismatch");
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
                            "StringWriter cgt.un mismatch");
                    const bool gt = l.tag == Tag::I32
                        ? static_cast<uint32_t>(l.value) > static_cast<uint32_t>(r.value)
                        : l.value > r.value;
                    push({Tag::I32, gt ? 1u : 0u, 0, 0, BufNone, l.known && r.known});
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
                case 0x50: {
                    const Word ptr = pop(Tag::ClassPtr);
                    push({Tag::TypeObject, ptr.value, 0, 0, BufNone, ptr.known});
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
                    const Word val = read_field(edge.field, obj, method, ins, depth, role);
                    if (!verify && result.status) return {};
                    push(val);
                    break;
                }
                case 0x7c: {
                    const Word obj = pop_any();
                    if (edge.field == StrFirstChar) {
                        push({Tag::Byref, 0u, static_cast<uint32_t>(obj.value), 2u, BufString, false});
                    } else if (edge.field == AuxExposedRaw) {
                        push({Tag::RawClassSlot, obj.value, 0, 0, BufNone, obj.known});
                    } else {
                        require(false, "unsupported StringWriter ldflda");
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
                    const Word val = read_field(edge.field, {}, method, ins, depth, role);
                    if (!verify && result.status) return {};
                    push(val);
                    break;
                }
                case 0x80: {
                    const Word val = pop_any();
                    write_field(edge.field, {}, val, method, ins.il);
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
                        push({Tag::CharArray, 1u, 0, 0, BufCharArray, false});
                    } else if (role == GcAllocUninit) {
                        if (len <= 0 || !stage_active) {
                            fail_at(3, method, ins.il, "invalid StringBuilder chunk allocation");
                            return {};
                        }
                        builders->prepare_tail(stage_sb, static_cast<uint32_t>(len), 0);
                        push({Tag::CharArray, stage_sb, 0, static_cast<uint32_t>(len), BufStagedChunk, false});
                    } else if (role == SbCtorDefault) {
                        push({Tag::CharArray, 0u, 0, static_cast<uint32_t>(len), BufNone, false});
                    } else {
                        const uint32_t arr = chars->create(len);
                        push({Tag::CharArray, arr, 0, static_cast<uint32_t>(len), BufCharArray, false});
                    }
                    break;
                }
                case 0x8e: {
                    const Word arr = pop(Tag::CharArray);
                    uint32_t len = 0;
                    if (!verify) {
                        len = arr.kind == BufStagedChunk ? arr.size
                            : chars->size(static_cast<uint32_t>(arr.value));
                    }
                    push({Tag::Native, len, 0, 0, BufNone, false});
                    break;
                }
                case 0xd0:
                    push({Tag::TypeHandleVal, edge.token_id, 0, 0, BufNone, true});
                    break;
                case 0xfe15: {
                    const Word addr = pop(Tag::SpanAddr);
                    (void)addr;
                    pending_span = {Tag::SpanVal, 0u, 0u, 0u, BufNone, false};
                    break;
                }
                case 0xfe1c:
                    // sizeof(char) == 2 in Buffer.Memmove<char> and GC.AllocateUninitializedArray<char>.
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
                    require(callee_role < RoleCount, "unbound StringWriter call");
                    const auto& callee_spec = rule(callee_role);
                    const bool ctor = ins.op == 0x73;
                    const bool managed_ctor = ctor && callee_role < ManagedCount;
                    const size_t first_pop = managed_ctor ? 1u : 0u;
                    std::array<Word, 6> call_args{};
                    const size_t total_params = callee_spec.args.size();
                    require(total_params <= call_args.size(), "too many StringWriter call args");
                    for (size_t i = total_params; i > first_pop; --i) {
                        const Tag expected = *(callee_spec.args.begin() + (i - 1));
                        if (callee_role == ArgNullThrowIfNull && i == 1) {
                            call_args[0] = pop(role == GcSuppressFinalize ? Tag::Writer
                                             : role == SwWriteRange ? Tag::CharArray : Tag::Builder);
                        } else if (callee_role == ObjGetType && i == 1) {
                            call_args[0] = pop(role == SpanCtorRange ? Tag::CharArray : Tag::Writer);
                        } else if (callee_role == GcKeepAlive && i == 1) {
                            call_args[0] = pop(role == RtIsValueTypeImpl ? Tag::TypeObject : Tag::Writer);
                        } else if (callee_role == ObjCtor && i == 1) {
                            call_args[0] = pop((role == SbCtorDefault || role == SbCtorCopy) ? Tag::Builder : Tag::Writer);
                        } else if (callee_role == UnsafeAsPointer && i == 1) {
                            call_args[0] = pop(role == StackHandleCreate ? Tag::ArrLocalAddr : Tag::RawClassSlot);
                        } else {
                            call_args[i - 1] = pop(expected);
                        }
                    }
                    if (verify) {
                        Tag ret_tag = callee_spec.result;
                        if (managed_ctor) {
                            if (callee_role == SbCtorDefault || callee_role == SbCtorCopy) ret_tag = Tag::Builder;
                            else if (callee_role == NullWriterCtor) ret_tag = Tag::Writer;
                            else if (callee_role == SpanCtorRange) ret_tag = Tag::SpanVal;
                            else if (callee_role == RthCtor) ret_tag = Tag::TypeHandleVal;
                            else if (callee_role == ThCtor) ret_tag = Tag::NativeHandleVal;
                            else if (callee_role == StackHandleCtor) ret_tag = Tag::StackHandleVal;
                        }
                        if (ret_tag != Tag::Empty) {
                            Word w{ret_tag, 0u, 0, 0, BufNone, false};
                            if (callee_role == RhHasRefs) { w.value = 0u; w.known = true; }
                            push(w);
                        }
                        if (callee_role == ArgNullThrow || callee_role == ArgRangeThrowNeg ||
                            callee_role == ThrowArrayMismatch || callee_role == ThrowArgRange0) {
                            fallthrough = false;
                        }
                        break;
                    }
                    if (callee_role >= ServiceEnd) {
                        fail_at(5, method, ins.il, "unreachable StringWriter runtime branch");
                        return {};
                    }
                    if (ins.op == 0x6f && !call_args[0].value) {
                        fail_at(6, method, ins.il, "System.NullReferenceException");
                        return {};
                    }
                    const auto& callee_method = *graph.bodies[callee_role].fn.method;
                    if (depth >= options->max_depth) {
                        fail_at(7, method, ins.il, "StringWriter call depth");
                        return {};
                    }
                    const ir::Instruction call_ins{ir::Op::Call, ins.il, 0, 0,
                                                   callee_method.parameter_count, callee_role, ins.operand};
                    if (options->on_safepoint) options->on_safepoint(options->user, method, call_ins, depth);
                    if (options->on_call) options->on_call(options->user, method, call_ins, callee_method);
                    if (callee_role >= ManagedCount && callee_role < DelegateEnd) {
                        const Word dv = invoke_builder_delegate(callee_role, call_args, method, ins, depth);
                        if (result.status) return {};
                        if (callee_spec.result != Tag::Empty) push(dv);
                    } else if (callee_role >= DelegateEnd) {
                        event(method, ins, callee_method, "service");
                        const Word sv = invoke_service(callee_role, call_args, method, ins, frame);
                        if (result.status) return {};
                        if (callee_spec.result != Tag::Empty) push(sv);
                    } else {
                        uint32_t fresh_sb = 0;
                        uint32_t fresh_null_writer = 0;
                        if (managed_ctor) {
                            if (callee_role == SbCtorDefault) {
                                fresh_sb = create_default_builder();
                                call_args[0] = {Tag::Builder, fresh_sb, 0, 0, BufNone, false};
                            } else if (callee_role == SbCtorCopy) {
                                fresh_sb = 0x7fffffffu;
                                call_args[0] = {Tag::Builder, fresh_sb, 0, 0, BufNone, false};
                            } else if (callee_role == NullWriterCtor) {
                                fresh_null_writer = writers->null_writer();
                                runtime->null_writer = fresh_null_writer;
                                call_args[0] = {Tag::Writer, fresh_null_writer, 0, 0, BufNone, false};
                            } else if (callee_role == SpanCtorRange) {
                                pending_span = {Tag::SpanVal, 0u, 0u, 0u, BufNone, false};
                                call_args[0] = {Tag::SpanAddr, 0u, 0u, 0u, BufNone, false};
                            } else if (callee_role == RthCtor) {
                                pending_rth_type = 0u;
                                call_args[0] = {Tag::TypeHandleAddr, 0u, 0u, 0u, BufNone, false};
                            } else if (callee_role == ThCtor) {
                                pending_th_addr = 0u;
                                call_args[0] = {Tag::NativeHandleAddr, 0u, 0u, 0u, BufNone, false};
                            } else if (callee_role == StackHandleCtor) {
                                pending_stack_handle = 0u;
                                call_args[0] = {Tag::StackHandleAddr, 0u, 0u, 0u, BufNone, false};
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
                            if (callee_role == SbCtorDefault || callee_role == SbCtorCopy)
                                push({Tag::Builder, fresh_sb, 0, 0, BufNone, false});
                            else if (callee_role == NullWriterCtor)
                                push({Tag::Writer, fresh_null_writer, 0, 0, BufNone, false});
                            else if (callee_role == SpanCtorRange) push(pending_span);
                            else if (callee_role == RthCtor) push({Tag::TypeHandleVal, pending_rth_type});
                            else if (callee_role == ThCtor) push({Tag::NativeHandleVal, pending_th_addr});
                            else if (callee_role == StackHandleCtor) push({Tag::StackHandleVal, pending_stack_handle});
                        } else if (callee_spec.result != Tag::Empty) {
                            push(ret);
                        }
                    }
                    break;
                }
                case 0x2a: {
                    Word ret{};
                    if (spec.result != Tag::Empty) ret = pop(spec.result);
                    require(!frame.top, "leftover operands on StringWriter return");
                    if (verify) {
                        ++returns;
                        fallthrough = false;
                    } else {
                        return ret;
                    }
                    break;
                }
                default:
                    require(false, "unsupported StringWriter instruction");
                }

                if (verify) {
                    if (fallthrough) merge(next_pc, frame);
                } else if (!jumped) {
                    pc = next_pc;
                }
            }
            if (verify) {
                require(returns > 0 || throws > 0, "StringWriter body has no reachable exit");
                return {};
            }
            fail_at(3, method, static_cast<uint32_t>(method.il_size), "missing StringWriter return");
            return {};
        }
    };

    CoreGraph(const Module& core) : image(&core.image) {
        require(linked_core_module(core), "expected CoreLib module for StringWriter");
        Binder binder{*this, core, core.tables};
        binder.resolve_types();
        binder.resolve_methods();
        for (unsigned i = 0; i < ManagedCount; ++i) binder.decode_body(static_cast<Role>(i));
        binder.load_resources();
        binder.verify_all();
    }
};

void LinkedStringWriter::CoreGraph::Binder::verify_all() {
    for (unsigned i = 0; i < ManagedCount; ++i) {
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

std::shared_ptr<const LinkedStringWriter::CoreGraph> LinkedStringWriter::build_graph(const Module& core) {
    return std::make_shared<CoreGraph>(core);
}

LinkedStringWriter::LinkedStringWriter(std::shared_ptr<const CoreGraph> graph, EntryKind kind,
                                       Type owner, Signature signature, uint32_t legacy_op)
    : graph_(std::move(graph)),
      kind_(kind),
      owner_(owner),
      signature_(std::move(signature)),
      legacy_op_(legacy_op) {}

const Image& LinkedStringWriter::image() const { return *graph_->image; }

const Method& LinkedStringWriter::target() const {
    return *graph_->bodies[CoreGraph::entry_role(kind_)].fn.method;
}

size_t LinkedStringWriter::bytes() const { return graph_->total_bytes; }

interp::Result LinkedStringWriter::execute(io_record::Writers& writers, Builders& builders,
                                           StringPool& strings, Chars& chars, Runtime& runtime,
                                           uint32_t receiver, uint32_t arg0, int32_t arg1, int32_t arg2,
                                           uint32_t span_index, uint32_t span_count,
                                           const interp::Options& options,
                                           LinkedListItem::Trace* trace, Fault* fault,
                                           uint32_t* out_handle) const {
    if (trace) trace->used = 0;
    if (fault) *fault = {};
    if (out_handle) *out_handle = 0;
    CoreGraph::Execution exec{*graph_, &writers, &builders, &strings, &chars, &runtime, &options, trace, fault};
    if (!options.max_depth) {
        exec.fail_at(7, target(), 0, "StringWriter call depth");
        return exec.result;
    }
    const auto role = CoreGraph::entry_role(kind_);
    std::array<CoreGraph::Word, 6> args{};
    args[0] = {CoreGraph::Tag::Writer, receiver, 0, 0, CoreGraph::BufNone, false};
    switch (kind_) {
    case EntryKind::CtorProvider:
        args[1] = {CoreGraph::Tag::Provider, arg0, 0, 0, CoreGraph::BufNone, false};
        break;
    case EntryKind::CtorBuilder:
        args[1] = {CoreGraph::Tag::Builder, arg0, 0, 0, CoreGraph::BufNone, false};
        break;
    case EntryKind::CtorBuilderProvider:
        args[1] = {CoreGraph::Tag::Builder, arg0, 0, 0, CoreGraph::BufNone, false};
        args[2] = {CoreGraph::Tag::Provider, static_cast<uint32_t>(arg1), 0, 0, CoreGraph::BufNone, false};
        break;
    case EntryKind::SetNewLine:
    case EntryKind::WriteString:
    case EntryKind::WriteLineString:
        args[1] = {CoreGraph::Tag::Text, arg0, 0, 0, CoreGraph::BufString, false};
        break;
    case EntryKind::WriteChar:
    case EntryKind::WriteLineChar:
        args[1] = {CoreGraph::Tag::I32, arg0, 0, 0, CoreGraph::BufNone, false};
        break;
    case EntryKind::WriteCharArray:
    case EntryKind::WriteLineCharArray:
        args[1] = {CoreGraph::Tag::CharArray, arg0, 0, 0, CoreGraph::BufCharArray, false};
        break;
    case EntryKind::WriteCharRange:
    case EntryKind::WriteLineCharRange:
        args[1] = {CoreGraph::Tag::CharArray, arg0, 0, 0, CoreGraph::BufCharArray, false};
        args[2] = {CoreGraph::Tag::I32, static_cast<uint32_t>(arg1), 0, 0, CoreGraph::BufNone, false};
        args[3] = {CoreGraph::Tag::I32, static_cast<uint32_t>(arg2), 0, 0, CoreGraph::BufNone, false};
        break;
    case EntryKind::WriteSpan:
    case EntryKind::WriteLineSpan:
        args[1] = {CoreGraph::Tag::SpanVal, span_index, arg0, span_count,
                   arg0 ? CoreGraph::BufCharArray : CoreGraph::BufNone, false};
        break;
    case EntryKind::WriteBuilder:
    case EntryKind::WriteLineBuilder:
        args[1] = {CoreGraph::Tag::Builder, arg0, 0, 0, CoreGraph::BufNone, false};
        break;
    default:
        break;
    }
    const auto ret = exec.execute_body(role, args, 1);
    if (!exec.result.status && out_handle &&
        (ret.tag == CoreGraph::Tag::Text || ret.tag == CoreGraph::Tag::Builder ||
         ret.tag == CoreGraph::Tag::Provider)) {
        *out_handle = static_cast<uint32_t>(ret.value);
    }
    return exec.result;
}
