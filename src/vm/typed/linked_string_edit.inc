// Original .NET 10 CoreLib IL execution for System.String.CopyTo(int, char[], int, int),
// System.String.Insert(int, string), System.String.Replace(char, char), and
// System.String.Replace(string, string). Pending strings and CopyTo slices publish only on return.

struct LinkedStringEdit::Program {
    static constexpr uint32_t mask = 0xffffffu;

    enum Scope : uint16_t {
        StringType = 256, ObjectType, ValueType, CharType, Int16Type, UInt16Type,
        Int32Type, UInt32Type, ByteType, ArrayType, BufferType, SpanHelpersType,
        PackedSpanHelpersType, MemoryExtensionsType, ReadOnlySpanType, SpanType,
        MemoryMarshalType, UnsafeType, HelpersType, TypeHandleType, MethodTableType,
        StackHandleType, TypeClass, TypeInfoType, RuntimeType, RuntimeTypeHandleType,
        GcType, GcFlagsType, MathType, SrType, ThrowHelperType, ArgNameType,
        ExceptionType, SystemExceptionType, ArgumentType, ArgNullType, ArgRangeType,
        OomType, IndexRangeType, MismatchType,
        EqualityComparerType, GenericComparerType, IEquatableType,
        ValueListType, ArrayPoolType, SharedPoolType, TlsArrayType, PartitionsType,
        PoolEventType, AllocReasonType, DropReasonType, PoolUtilType, EventSourceType,
        BitOpsType, LzcntType, X86BaseType, Sse2Type,
        Vector128Type, Vector256Type, Vector512Type,
        DontNegateType, INegatorType, InAttributeType, PrivateImplType, ScopeEnd
    };

    enum Role : uint8_t {
        // Roots
        CopyTo, Insert, ReplaceChar, ReplaceString,
        // String helpers & allocation
        StringLength, StringChars, StringRaw, StringRawU16, StringEmptyTest, StringCopySpan,
        FastAllocate, FastAllocateNative,
        TypeHandleOf, TypeHandleCtor, TypeHandleAsTable, TypeHandleIsDesc,
        FromHandle, VirtualTypeHandle, RuntimeTypeHandleGet, RuntimeHandleCtor,
        RuntimeHandleToPtr, RuntimeHandleValue,
        // Buffer / Memmove / Unsafe / MemoryMarshal
        BufferMoveChar, BufferMoveInt, ContainsRefs,
        UnsafeAsCharByte, UnsafeAsCharShort, UnsafeAsCharU16, UnsafeAsIntByte, UnsafeAsObjIntArray,
        UnsafeAddCharInt, UnsafeAddCharNint, UnsafeAddShortNuint, UnsafeAddU16Nuint,
        UnsafeAddIntNint, UnsafeAddByteNint,
        ArrayDataChar, ArrayDataInt, SpanHelpersMove, BulkMoveBarrier,
        // Guards, ThrowHelper, SR, Exceptions
        ThrowIfNull, ThrowNull, ThrowIfNullOrEmpty, ThrowNullOrEmpty,
        ThrowIfNegativeInt, ThrowNegativeInt, IntIsNegative,
        ThrowIfGreaterInt, ThrowGreaterInt, IntCompareTo,
        ThrowIfGreaterUInt, ThrowGreaterUInt, UIntCompareTo,
        ThrowOomTooLong, ThrowDestShort, ThrowIndexRange, ThrowRangeDefault,
        ThrowRangeArg, ThrowNullArg, ThrowMismatch, ThrowPtrType, GetArgName,
        SrGetResource, SrFormat3, SrFormat4,
        SrEmptyString, SrMustNonNeg, SrMustLessEq, SrStringTooLong, SrDestTooShort, SrNotFromPool,
        NullCtor, ArgCtor, RangeActualCtor, RangeDefaultCtor, RangeNamedCtor,
        OomCtor, IndexCtor, MismatchCtor,
        // Search & ReplaceValueType
        StringIndexOfChar, SpanIndexOfChar, SpanNonPackedIndexOfChar,
        SpanIndexOfVal1, SpanIndexOfVal2, SpanNonPackedVal,
        Int16Eq, DontNegateBool, PackedSupported, Sse2Supported,
        Vec128Accel, Vec256Accel, Vec512Accel,
        ReplaceValueU16, ComparerDefault, ComparerEqualsSlot, GenericComparerEquals, UInt16Equals,
        // ReplaceString / ReplaceHelper / ValueListBuilder / Spans / Pool / BitOps / GC
        ReplaceHelper, SpanIndexOfChars, SpanSequenceEqual,
        VlbCtor, VlbLength, VlbAppend, VlbAddResize, VlbGrow, VlbAsSpan, VlbDispose,
        SpanIntPtrCtor, SpanIntArrCtor, SpanIntRefCtor, SpanIntLength, SpanIntItem,
        SpanIntCopyTo, SpanIntSlice2, SpanIntFromArr, SpanIntToRo,
        RoIntRefCtor, RoIntLength, RoIntItem,
        SpanCharRefCtor, SpanCharLength, SpanCharSlice1,
        RoCharRefCtor, RoCharCopyTo,
        MemExtAsSpan2, MemExtAsSpan3,
        RoBytePtrCtor, RoByteItem,
        MathMax, PoolShared, PoolRentSlot, PoolReturnSlot, PoolReturnRef,
        SharedRent, SharedReturn, TlsSlotCtor,
        SelectBucket, MaxBucketSize, Log2, Log2Fallback, Log2DeBruijn,
        LzcntSupported, X86BaseSupported, EventIsEnabled,
        GcAllocUninit, GcAllocWorker, StackHandleCreate, StackHandleCtor,
        UnsafeAsPtr, GcAllocNewArray,
        TypeIsValue, TypeIsValueImpl, RuntimeIsValueImpl, RuntimeNativeHandle,
        MethodTableIsValue, GcKeepAlive,
        // Verified unreachable stubs on closed primitive paths
        ObjGetType, TypeNeq, TypeSubclass,
        ObjHashCode, SharedGetId, EvRented, EvAllocated, EvReturned, EvDropped,
        PartTryPop, PartTryPush, SharedInitTls, SharedCreatePart, ArrayEmpty, ArrayClear,
        Count
    };

    enum Tag : uint8_t {
        Nil, Num, Wide, NativeCount, Text, CharArray, IntArray, AnyArray,
        CharRef, ShortRef, UShortRef, ByteRef, IntRef, Ptr,
        NumAddress, UnitAddress, CellRef, CellPtr,
        WriteCharSpan, WriteCharSpanAddr, ReadCharSpan, ReadCharSpanAddr,
        WriteIntSpan, WriteIntSpanAddr, ReadIntSpan, ReadIntSpanAddr,
        ReadByteSpan, ReadByteSpanAddr,
        VlbAddr, PoolObj, TlsArray, TlsSlotAddr, TlsSlotVal,
        PartitionsArray, PartitionObj, EventLog,
        Comparer, BoxedInt, BoxedUInt, BoxedU16, ExceptionObj,
        TypeObj, HandleVal, HandleAddr, NativeHandleVal, NativeHandleAddr,
        NativeType, StackHandleVal, StackHandleAddr
    };

    enum Field : uint8_t {
        FieldNone, StringLengthField, StringFirstChar, StringEmpty,
        SpanRefField, SpanLenField, RoSpanRefField, RoSpanLenField,
        VlbSpanField, VlbPoolField, VlbPosField,
        PoolSharedField, SharedTlsField, SharedBucketsField,
        TlsSlotArrayField, TlsSlotStampField,
        EventLogField, EventEnabledField,
        ComparerDefaultField,
        RuntimeHandleTypeField, RuntimeTypeHandleField,
        TypeHandleAddrField, MethodTableFlagsField, StackHandlePtrField,
        Log2DeBruijnField
    };

    struct Rule {
        Scope scope;
        std::string_view name;
        uint16_t flags;
        uint16_t impl;
        Tag result;
        std::vector<Tag> args;
        std::vector<uint16_t> raw;
    };

    static const Rule& rule(Role role) {
        static const std::array<Rule, Count> rules = {{
            // Roots
            {StringType, "CopyTo", 0x86, 0, Nil, {Text, Num, CharArray, Num, Num},
                {0x20, 4, 1, 8, 29, 3, 8, 8}},
            {StringType, "Insert", 0x86, 0, Text, {Text, Num, Text},
                {0x20, 2, 14, 8, 14}},
            {StringType, "Replace", 0x86, 0, Text, {Text, Num, Num},
                {0x20, 2, 14, 3, 3}},
            {StringType, "Replace", 0x86, 0, Text, {Text, Text, Text},
                {0x20, 2, 14, 14, 14}},

            // String helpers & allocation
            {StringType, "get_Length", 0x886, 0, Num, {Text}, {0x20, 0, 8}},
            {StringType, "get_Chars", 0x886, 0, Num, {Text, Num}, {0x20, 1, 3, 8}},
            {StringType, "GetRawStringData", 0x83, 0, CharRef, {Text}, {0x20, 0, 16, 3}},
            {StringType, "GetRawStringDataAsUInt16", 0x83, 0, UShortRef, {Text}, {0x20, 0, 16, 7}},
            {StringType, "IsNullOrEmpty", 0x96, 0, Num, {Text}, {0, 1, 2, 14}},
            {StringType, "CopyTo", 0x86, 0x100, Nil, {Text, WriteCharSpan},
                {0x20, 1, 1, 21, 17, SpanType, 1, 3}},
            {StringType, "FastAllocateString", 0x93, 0, Text, {NativeCount}, {0, 1, 14, 24}},
            {StringType, "FastAllocateString", 0x93, 0x1000, Text, {NativeType, NativeCount},
                {0, 2, 14, 15, 17, MethodTableType, 24}},
            {TypeHandleType, "TypeHandleOf", 0x96, 0x100, NativeHandleVal, {},
                {16, 1, 0, 17, TypeHandleType}},
            {TypeHandleType, ".ctor", 0x1886, 0x100, Nil, {NativeHandleAddr, NativeType},
                {0x20, 1, 1, 15, 1}},
            {TypeHandleType, "AsMethodTable", 0x86, 0x100, NativeType, {NativeHandleAddr},
                {0x20, 0, 15, 17, MethodTableType}},
            {TypeHandleType, "get_IsTypeDesc", 0x886, 0x100, Num, {NativeHandleAddr},
                {0x20, 0, 2}},
            {TypeClass, "GetTypeFromHandle", 0x96, 0, TypeObj, {HandleVal},
                {0, 1, 18, TypeClass, 17, RuntimeTypeHandleType}},
            {TypeClass, "get_TypeHandle", 0x9c6, 0, HandleVal, {TypeObj},
                {0x20, 0, 17, RuntimeTypeHandleType}},
            {RuntimeType, "get_TypeHandle", 0x8c6, 0, HandleVal, {TypeObj},
                {0x20, 0, 17, RuntimeTypeHandleType}},
            {RuntimeTypeHandleType, ".ctor", 0x1883, 0, Nil, {HandleAddr, TypeObj},
                {0x20, 1, 1, 18, RuntimeType}},
            {RuntimeTypeHandleType, "ToIntPtr", 0x96, 0, NativeType, {HandleVal},
                {0, 1, 24, 17, RuntimeTypeHandleType}},
            {RuntimeTypeHandleType, "get_Value", 0x886, 0, NativeType, {HandleAddr},
                {0x20, 0, 24}},

            // Buffer / Memmove / Unsafe / MemoryMarshal
            {BufferType, "Memmove", 0x93, 0x100, Nil, {CharRef, CharRef, NativeCount},
                {16, 1, 3, 1, 16, 30, 0, 16, 30, 0, 25}},
            {BufferType, "Memmove", 0x93, 0x100, Nil, {IntRef, IntRef, NativeCount},
                {16, 1, 3, 1, 16, 30, 0, 16, 30, 0, 25}},
            {HelpersType, "IsReferenceOrContainsReferences", 0x96, 0, Num, {}, {16, 1, 0, 2}},
            {UnsafeType, "As", 0x96, 0x100, ByteRef, {CharRef},
                {16, 2, 1, 16, 30, 1, 16, 30, 0}},
            {UnsafeType, "As", 0x96, 0x100, ShortRef, {CharRef},
                {16, 2, 1, 16, 30, 1, 16, 30, 0}},
            {UnsafeType, "As", 0x96, 0x100, UShortRef, {CharRef},
                {16, 2, 1, 16, 30, 1, 16, 30, 0}},
            {UnsafeType, "As", 0x96, 0x100, ByteRef, {IntRef},
                {16, 2, 1, 16, 30, 1, 16, 30, 0}},
            {UnsafeType, "As", 0x96, 0x100, IntArray, {AnyArray},
                {16, 1, 1, 30, 0, 28}},
            {UnsafeType, "Add", 0x96, 0x100, CharRef, {CharRef, Num},
                {16, 1, 2, 16, 30, 0, 16, 30, 0, 8}},
            {UnsafeType, "Add", 0x96, 0x100, CharRef, {CharRef, NativeCount},
                {16, 1, 2, 16, 30, 0, 16, 30, 0, 24}},
            {UnsafeType, "Add", 0x96, 0x100, ShortRef, {ShortRef, NativeCount},
                {16, 1, 2, 16, 30, 0, 16, 30, 0, 25}},
            {UnsafeType, "Add", 0x96, 0x100, UShortRef, {UShortRef, NativeCount},
                {16, 1, 2, 16, 30, 0, 16, 30, 0, 25}},
            {UnsafeType, "Add", 0x96, 0x100, IntRef, {IntRef, NativeCount},
                {16, 1, 2, 16, 30, 0, 16, 30, 0, 24}},
            {UnsafeType, "Add", 0x96, 0x100, ByteRef, {ByteRef, NativeCount},
                {16, 1, 2, 16, 30, 0, 16, 30, 0, 24}},
            {MemoryMarshalType, "GetArrayDataReference", 0x96, 0, CharRef, {CharArray},
                {16, 1, 1, 16, 30, 0, 29, 30, 0}},
            {MemoryMarshalType, "GetArrayDataReference", 0x96, 0, IntRef, {IntArray},
                {16, 1, 1, 16, 30, 0, 29, 30, 0}},
            {SpanHelpersType, "Memmove", 0x93, 0, Nil, {ByteRef, ByteRef, NativeCount},
                {0, 3, 1, 16, 5, 16, 5, 25}},
            {BufferType, "BulkMoveWithWriteBarrier", 0x93, 0, Nil, {ByteRef, ByteRef, NativeCount},
                {0, 3, 1, 16, 5, 16, 5, 25}},

            // Guards, ThrowHelper, SR, Exceptions
            {ArgNullType, "ThrowIfNull", 0x96, 0, Nil, {CharArray, Text}, {0, 2, 1, 28, 14}},
            {ArgNullType, "Throw", 0x93, 0, Nil, {Text}, {0, 1, 1, 14}},
            {ArgumentType, "ThrowIfNullOrEmpty", 0x96, 0, Nil, {Text, Text}, {0, 2, 1, 14, 14}},
            {ArgumentType, "ThrowNullOrEmptyException", 0x91, 0, Nil, {Text, Text}, {0, 2, 1, 14, 14}},
            {ArgRangeType, "ThrowIfNegative", 0x96, 0, Nil, {Num, Text}, {16, 1, 2, 1, 30, 0, 14}},
            {ArgRangeType, "ThrowNegative", 0x91, 0, Nil, {Num, Text}, {16, 1, 2, 1, 30, 0, 14}},
            {Int32Type, "IsNegative", 0x96, 0, Num, {Num}, {0, 1, 2, 8}},
            {ArgRangeType, "ThrowIfGreaterThan", 0x96, 0, Nil, {Num, Num, Text},
                {16, 1, 3, 1, 30, 0, 30, 0, 14}},
            {ArgRangeType, "ThrowGreater", 0x91, 0, Nil, {Num, Num, Text},
                {16, 1, 3, 1, 30, 0, 30, 0, 14}},
            {Int32Type, "CompareTo", 0x1e6, 0, Num, {NumAddress, Num}, {0x20, 1, 8, 8}},
            {ArgRangeType, "ThrowIfGreaterThan", 0x96, 0, Nil, {Num, Num, Text},
                {16, 1, 3, 1, 30, 0, 30, 0, 14}},
            {ArgRangeType, "ThrowGreater", 0x91, 0, Nil, {Num, Num, Text},
                {16, 1, 3, 1, 30, 0, 30, 0, 14}},
            {UInt32Type, "CompareTo", 0x1e6, 0, Num, {NumAddress, Num}, {0x20, 1, 8, 9}},
            {ThrowHelperType, "ThrowOutOfMemoryException_StringTooLong", 0x93, 0, Nil, {}, {0, 0, 1}},
            {ThrowHelperType, "ThrowArgumentException_DestinationTooShort", 0x93, 0, Nil, {}, {0, 0, 1}},
            {ThrowHelperType, "ThrowIndexOutOfRangeException", 0x93, 0, Nil, {}, {0, 0, 1}},
            {ThrowHelperType, "ThrowArgumentOutOfRangeException", 0x93, 0, Nil, {}, {0, 0, 1}},
            {ThrowHelperType, "ThrowArgumentOutOfRangeException", 0x93, 0, Nil, {Num},
                {0, 1, 1, 17, ArgNameType}},
            {ThrowHelperType, "ThrowArgumentNullException", 0x93, 0, Nil, {Num},
                {0, 1, 1, 17, ArgNameType}},
            {ThrowHelperType, "ThrowArrayTypeMismatchException", 0x93, 0, Nil, {}, {0, 0, 1}},
            {ThrowHelperType, "ThrowInvalidTypeWithPointersNotSupported", 0x93, 0, Nil, {TypeObj},
                {0, 1, 1, 18, TypeClass}},
            {ThrowHelperType, "GetArgumentName", 0x91, 0, Text, {Num}, {0, 1, 14, 17, ArgNameType}},
            {SrType, "GetResourceString", 0x93, 0, Text, {Text}, {0, 1, 14, 14}},
            {SrType, "Format", 0x93, 0, Text, {Text, Text, BoxedInt}, {0, 3, 14, 14, 28, 28}},
            {SrType, "Format", 0x93, 0, Text, {Text, Text, BoxedInt, BoxedInt}, {0, 4, 14, 14, 28, 28, 28}},
            {SrType, "get_Argument_EmptyString", 0x893, 0, Text, {}, {0, 0, 14}},
            {SrType, "get_ArgumentOutOfRange_Generic_MustBeNonNegative", 0x893, 0, Text, {}, {0, 0, 14}},
            {SrType, "get_ArgumentOutOfRange_Generic_MustBeLessOrEqual", 0x893, 0, Text, {}, {0, 0, 14}},
            {SrType, "get_OutOfMemory_StringTooLong", 0x893, 0, Text, {}, {0, 0, 14}},
            {SrType, "get_Argument_DestinationTooShort", 0x893, 0, Text, {}, {0, 0, 14}},
            {SrType, "get_ArgumentException_BufferNotFromPool", 0x893, 0, Text, {}, {0, 0, 14}},
            {ArgNullType, ".ctor", 0x1886, 0, ExceptionObj, {Text}, {0x20, 1, 1, 14}},
            {ArgumentType, ".ctor", 0x1886, 0, ExceptionObj, {Text, Text}, {0x20, 2, 1, 14, 14}},
            {ArgRangeType, ".ctor", 0x1886, 0, ExceptionObj, {Text, BoxedInt, Text},
                {0x20, 3, 1, 14, 28, 14}},
            {ArgRangeType, ".ctor", 0x1886, 0, ExceptionObj, {}, {0x20, 0, 1}},
            {ArgRangeType, ".ctor", 0x1886, 0, ExceptionObj, {Text}, {0x20, 1, 1, 14}},
            {OomType, ".ctor", 0x1886, 0, ExceptionObj, {Text}, {0x20, 1, 1, 14}},
            {IndexRangeType, ".ctor", 0x1886, 0, ExceptionObj, {}, {0x20, 0, 1}},
            {MismatchType, ".ctor", 0x1886, 0, ExceptionObj, {}, {0x20, 0, 1}},

            // Search & ReplaceValueType
            {StringType, "IndexOf", 0x86, 0, Num, {Text, Num}, {0x20, 1, 8, 3}},
            {SpanHelpersType, "IndexOfChar", 0x93, 0x100, Num, {CharRef, Num, Num},
                {0, 3, 8, 16, 3, 3, 8}},
            {SpanHelpersType, "NonPackedIndexOfChar", 0x93, 0x100, Num, {CharRef, Num, Num},
                {0, 3, 8, 16, 3, 3, 8}},
            {SpanHelpersType, "IndexOfValueType", 0x93, 0x100, Num, {ShortRef, Num, Num},
                {16, 1, 3, 8, 16, 30, 0, 30, 0, 8}},
            {SpanHelpersType, "IndexOfValueType", 0x91, 0x100, Num, {ShortRef, Num, Num},
                {16, 2, 3, 8, 16, 30, 0, 30, 0, 8}},
            {SpanHelpersType, "NonPackedIndexOfValueType", 0x93, 0, Num, {ShortRef, Num, Num},
                {16, 2, 3, 8, 16, 30, 0, 30, 0, 8}},
            {Int16Type, "System.Numerics.IEqualityOperators<System.Int16,System.Int16,System.Boolean>.op_Equality",
                0x91, 0, Num, {Num, Num}, {0, 2, 2, 6, 6}},
            {DontNegateType, "NegateIfNeeded", 0x96, 0, Num, {Num}, {0, 1, 2, 2}},
            {PackedSpanHelpersType, "get_PackedIndexOfIsSupported", 0x896, 0, Num, {}, {0, 0, 2}},
            {Sse2Type, "get_IsSupported", 0x896, 0, Num, {}, {0, 0, 2}},
            {Vector128Type, "get_IsHardwareAccelerated", 0x896, 0, Num, {}, {0, 0, 2}},
            {Vector256Type, "get_IsHardwareAccelerated", 0x896, 0, Num, {}, {0, 0, 2}},
            {Vector512Type, "get_IsHardwareAccelerated", 0x896, 0, Num, {}, {0, 0, 2}},
            {SpanHelpersType, "ReplaceValueType", 0x96, 0, Nil,
                {UShortRef, UShortRef, Num, Num, NativeCount},
                {16, 1, 5, 1, 16, 30, 0, 16, 30, 0, 30, 0, 30, 0, 25}},
            {EqualityComparerType, "get_Default", 0x896, 0, Comparer, {},
                {0, 0, 21, 18, EqualityComparerType, 1, 19, 0}},
            {EqualityComparerType, "Equals", 0x5c6, 0, Num, {Comparer, Num, Num},
                {0x20, 2, 2, 19, 0, 19, 0}},
            {GenericComparerType, "Equals", 0xc6, 0x100, Num, {Comparer, Num, Num},
                {0x20, 2, 2, 19, 0, 19, 0}},
            {UInt16Type, "Equals", 0x1e6, 0, Num, {UnitAddress, Num}, {0x20, 1, 2, 7}},

            // ReplaceString / ReplaceHelper / ValueListBuilder / Spans / Pool / BitOps / GC
            {StringType, "ReplaceHelper", 0x81, 0, Text, {Text, Num, Text, ReadIntSpan},
                {0x20, 3, 14, 8, 14, 21, 17, ReadOnlySpanType, 1, 8}},
            {SpanHelpersType, "IndexOf", 0x96, 0, Num, {CharRef, Num, CharRef, Num},
                {0, 4, 8, 16, 3, 8, 16, 3, 8}},
            {SpanHelpersType, "SequenceEqual", 0x96, 0, Num, {ByteRef, ByteRef, NativeCount},
                {0, 3, 2, 16, 5, 16, 5, 25}},
            {ValueListType, ".ctor", 0x1886, 0, Nil, {VlbAddr, WriteIntSpan},
                {0x20, 1, 1, 21, 17, SpanType, 1, 19, 0}},
            {ValueListType, "get_Length", 0x886, 0, Num, {VlbAddr}, {0x20, 0, 8}},
            {ValueListType, "Append", 0x86, 0x100, Nil, {VlbAddr, Num}, {0x20, 1, 1, 19, 0}},
            {ValueListType, "AddWithResize", 0x81, 8, Nil, {VlbAddr, Num}, {0x20, 1, 1, 19, 0}},
            {ValueListType, "Grow", 0x81, 0, Nil, {VlbAddr, Num}, {0x20, 1, 1, 8}},
            {ValueListType, "AsSpan", 0x86, 0, ReadIntSpan, {VlbAddr},
                {0x20, 0, 21, 17, ReadOnlySpanType, 1, 19, 0}},
            {ValueListType, "Dispose", 0x86, 0x100, Nil, {VlbAddr}, {0x20, 0, 1}},
            {SpanType, ".ctor", 0x1886, 0x100, Nil, {WriteIntSpanAddr, Ptr, Num},
                {0x20, 2, 1, 15, 1, 8}},
            {SpanType, ".ctor", 0x1886, 0x100, Nil, {WriteIntSpanAddr, IntArray},
                {0x20, 1, 1, 29, 19, 0}},
            {SpanType, ".ctor", 0x1883, 0x100, Nil, {WriteIntSpanAddr, IntRef, Num},
                {0x20, 2, 1, 16, 19, 0, 8}},
            {SpanType, "get_Length", 0x886, 0, Num, {WriteIntSpanAddr}, {0x20, 0, 8}},
            {SpanType, "get_Item", 0x886, 0x100, IntRef, {WriteIntSpanAddr, Num},
                {0x20, 1, 16, 19, 0, 8}},
            {SpanType, "CopyTo", 0x86, 0x100, Nil, {WriteIntSpanAddr, WriteIntSpan},
                {0x20, 1, 1, 21, 17, SpanType, 1, 19, 0}},
            {SpanType, "Slice", 0x86, 0x100, WriteIntSpan, {WriteIntSpanAddr, Num, Num},
                {0x20, 2, 21, 17, SpanType, 1, 19, 0, 8, 8}},
            {SpanType, "op_Implicit", 0x896, 0, WriteIntSpan, {IntArray},
                {0, 1, 21, 17, SpanType, 1, 19, 0, 29, 19, 0}},
            {SpanType, "op_Implicit", 0x896, 0, ReadIntSpan, {WriteIntSpan},
                {0, 1, 21, 17, ReadOnlySpanType, 1, 19, 0, 21, 17, SpanType, 1, 19, 0}},
            {ReadOnlySpanType, ".ctor", 0x1883, 0x100, Nil, {ReadIntSpanAddr, IntRef, Num},
                {0x20, 2, 1, 16, 19, 0, 8}},
            {ReadOnlySpanType, "get_Length", 0x886, 0, Num, {ReadIntSpanAddr}, {0x20, 0, 8}},
            {ReadOnlySpanType, "get_Item", 0x886, 0x100, IntRef, {ReadIntSpanAddr, Num},
                {0x20, 1, 31, InAttributeType, 16, 19, 0, 8}},
            {SpanType, ".ctor", 0x1883, 0x100, Nil, {WriteCharSpanAddr, CharRef, Num},
                {0x20, 2, 1, 16, 19, 0, 8}},
            {SpanType, "get_Length", 0x886, 0, Num, {WriteCharSpanAddr}, {0x20, 0, 8}},
            {SpanType, "Slice", 0x86, 0x100, WriteCharSpan, {WriteCharSpanAddr, Num},
                {0x20, 1, 21, 17, SpanType, 1, 19, 0, 8}},
            {ReadOnlySpanType, ".ctor", 0x1883, 0x100, Nil, {ReadCharSpanAddr, CharRef, Num},
                {0x20, 2, 1, 16, 19, 0, 8}},
            {ReadOnlySpanType, "CopyTo", 0x86, 0x100, Nil, {ReadCharSpanAddr, WriteCharSpan},
                {0x20, 1, 1, 21, 17, SpanType, 1, 19, 0}},
            {MemoryExtensionsType, "AsSpan", 0x96, 0x100, ReadCharSpan, {Text, Num},
                {0, 2, 21, 17, ReadOnlySpanType, 1, 3, 14, 8}},
            {MemoryExtensionsType, "AsSpan", 0x96, 0x100, ReadCharSpan, {Text, Num, Num},
                {0, 3, 21, 17, ReadOnlySpanType, 1, 3, 14, 8, 8}},
            {ReadOnlySpanType, ".ctor", 0x1886, 0x100, Nil, {ReadByteSpanAddr, Ptr, Num},
                {0x20, 2, 1, 15, 1, 8}},
            {ReadOnlySpanType, "get_Item", 0x886, 0x100, ByteRef, {ReadByteSpanAddr, Num},
                {0x20, 1, 31, InAttributeType, 16, 19, 0, 8}},
            {MathType, "Max", 0x96, 0, Num, {Num, Num}, {0, 2, 8, 8, 8}},
            {ArrayPoolType, "get_Shared", 0x896, 0, PoolObj, {},
                {0, 0, 21, 18, ArrayPoolType, 1, 19, 0}},
            {ArrayPoolType, "Rent", 0x5c6, 0, IntArray, {PoolObj, Num}, {0x20, 1, 29, 19, 0, 8}},
            {ArrayPoolType, "Return", 0x5c6, 0, Nil, {PoolObj, IntArray, Num},
                {0x20, 2, 1, 29, 19, 0, 2}},
            {ArrayPoolType, "Return", 0x83, 0, Nil, {PoolObj, IntArray, Num},
                {0x20, 2, 1, 29, 19, 0, 8}},
            {SharedPoolType, "Rent", 0xc6, 0, IntArray, {PoolObj, Num}, {0x20, 1, 29, 19, 0, 8}},
            {SharedPoolType, "Return", 0xc6, 0, Nil, {PoolObj, IntArray, Num},
                {0x20, 2, 1, 29, 19, 0, 2}},
            {TlsArrayType, ".ctor", 0x1886, 0, Nil, {TlsSlotAddr, IntArray},
                {0x20, 1, 1, 18, ArrayType}},
            {PoolUtilType, "SelectBucketIndex", 0x93, 0x100, Num, {Num}, {0, 1, 8, 8}},
            {PoolUtilType, "GetMaxSizeForBucket", 0x93, 0x100, Num, {Num}, {0, 1, 8, 8}},
            {BitOpsType, "Log2", 0x96, 0x100, Num, {Num}, {0, 1, 8, 9}},
            {BitOpsType, "Log2SoftwareFallback", 0x91, 0, Num, {Num}, {0, 1, 8, 9}},
            {BitOpsType, "get_Log2DeBruijn", 0x891, 0, ReadByteSpan, {},
                {0, 0, 21, 17, ReadOnlySpanType, 1, 5}},
            {LzcntType, "get_IsSupported", 0x896, 0, Num, {}, {0, 0, 2}},
            {X86BaseType, "get_IsSupported", 0x896, 0, Num, {}, {0, 0, 2}},
            {EventSourceType, "IsEnabled", 0x86, 0, Num, {EventLog}, {0x20, 0, 2}},
            {GcType, "AllocateUninitializedArray", 0x96, 0x100, IntArray, {Num, Num},
                {16, 1, 2, 29, 30, 0, 8, 2}},
            {GcType, "<AllocateUninitializedArray>g__AllocateNewArrayWorker|77_0", 0x93, 8,
                IntArray, {Num, Num}, {16, 1, 2, 29, 30, 0, 8, 2}},
            {StackHandleType, "Create", 0x93, 0, StackHandleVal, {CellRef},
                {16, 1, 1, 17, StackHandleType, 16, 30, 0}},
            {StackHandleType, ".ctor", 0x1881, 0, Nil, {StackHandleAddr, CellPtr},
                {0x20, 1, 1, 15, 1}},
            {UnsafeType, "AsPointer", 0x96, 0x100, CellPtr, {CellRef},
                {16, 1, 1, 15, 1, 16, 30, 0}},
            {GcType, "AllocateNewArray", 0x2091, 0x80, Nil, {NativeType, Num, Num, StackHandleVal},
                {0, 4, 1, 24, 8, 17, GcFlagsType, 17, StackHandleType}},
            {TypeClass, "get_IsValueType", 0x886, 0, Num, {TypeObj}, {0x20, 0, 2}},
            {TypeClass, "IsValueTypeImpl", 0x1c4, 0, Num, {TypeObj}, {0x20, 0, 2}},
            {RuntimeType, "IsValueTypeImpl", 0xc4, 0, Num, {TypeObj}, {0x20, 0, 2}},
            {RuntimeType, "GetNativeTypeHandle", 0x83, 0, NativeHandleVal, {TypeObj},
                {0x20, 0, 17, TypeHandleType}},
            {MethodTableType, "get_IsValueType", 0x886, 0, Num, {NativeType}, {0x20, 0, 2}},
            {GcType, "KeepAlive", 0x96, 8, Nil, {TypeObj}, {0, 1, 1, 28}},

            // Verified unreachable stubs on closed primitive paths
            {ObjectType, "GetType", 0x86, 0, TypeObj, {IntArray}, {0x20, 0, 18, TypeClass}},
            {TypeClass, "op_Inequality", 0x896, 0, Num, {TypeObj, TypeObj},
                {0, 2, 2, 18, TypeClass, 18, TypeClass}},
            {TypeClass, "IsSubclassOf", 0x1c6, 0, Num, {TypeObj, TypeObj},
                {0x20, 1, 2, 18, TypeClass}},
            {ObjectType, "GetHashCode", 0x1c6, 0, Num, {IntArray}, {0x20, 0, 8}},
            {SharedPoolType, "get_Id", 0x881, 0, Num, {PoolObj}, {0x20, 0, 8}},
            {PoolEventType, "BufferRented", 0x83, 0, Nil, {EventLog, Num, Num, Num, Num},
                {0x20, 4, 1, 8, 8, 8, 8}},
            {PoolEventType, "BufferAllocated", 0x83, 0, Nil, {EventLog, Num, Num, Num, Num, Num},
                {0x20, 5, 1, 8, 8, 8, 8, 17, AllocReasonType}},
            {PoolEventType, "BufferReturned", 0x83, 0, Nil, {EventLog, Num, Num, Num},
                {0x20, 3, 1, 8, 8, 8}},
            {PoolEventType, "BufferDropped", 0x83, 0, Nil, {EventLog, Num, Num, Num, Num, Num},
                {0x20, 5, 1, 8, 8, 8, 8, 17, DropReasonType}},
            {PartitionsType, "TryPop", 0x86, 0x100, AnyArray, {PartitionObj},
                {0x20, 0, 18, ArrayType}},
            {PartitionsType, "TryPush", 0x86, 0x100, Num, {PartitionObj, AnyArray},
                {0x20, 1, 2, 18, ArrayType}},
            {SharedPoolType, "InitializeTlsBucketsAndTrimming", 0x81, 0, TlsArray, {PoolObj},
                {0x20, 0, 29, 17, TlsArrayType}},
            {SharedPoolType, "CreatePerCorePartitions", 0x81, 0, PartitionObj, {PoolObj, Num},
                {0x20, 1, 18, PartitionsType, 8}},
            {ArrayType, "Empty", 0x96, 0, IntArray, {}, {16, 1, 0, 29, 30, 0}},
            {ArrayType, "Clear", 0x96, 0, Nil, {IntArray}, {0, 1, 1, 18, ArrayType}},
        }};
        return rules.at(role);
    }

    struct Edge {
        Role target = Count;
        Field field = FieldNone;
        uint32_t token = 0;
        std::u16string literal;
    };

    struct Body {
        Function fn;
        std::vector<Edge> edges;
        std::vector<uint8_t> reachable;
    };

    const Module& core;
    Role root = Count;
    std::array<Body, Count> bodies{};
    std::array<uint8_t, Count> active{};
    std::unique_ptr<LinkedByteMove> move;
    std::unique_ptr<LinkedSpanOrder> equal;
    std::vector<uint8_t> log2_debruijn;
    uint32_t string_type_token = 0;
    uint32_t value_type_token = 0;
    uint32_t tls_array_type_token = 0;
    size_t bytes = 0;

    static bool is_stub(Role role) {
        return role == BulkMoveBarrier || role == PoolReturnRef ||
               role == ThrowNullArg || role == ThrowMismatch || role == ThrowPtrType ||
               (role >= ObjGetType && role <= ArrayClear);
    }

    static bool is_zero_intrinsic(Role role) {
        return role == Sse2Supported || role == Vec128Accel || role == Vec256Accel ||
               role == Vec512Accel || role == LzcntSupported || role == X86BaseSupported;
    }

    static bool is_service(Role role) {
        switch (role) {
        case FastAllocateNative:
        case ContainsRefs:
        case UnsafeAsCharByte: case UnsafeAsCharShort: case UnsafeAsCharU16:
        case UnsafeAsIntByte: case UnsafeAsObjIntArray:
        case UnsafeAddCharInt: case UnsafeAddCharNint: case UnsafeAddShortNuint:
        case UnsafeAddU16Nuint: case UnsafeAddIntNint: case UnsafeAddByteNint:
        case ArrayDataChar: case ArrayDataInt:
        case SrGetResource: case SrFormat3: case SrFormat4:
        case NullCtor: case ArgCtor: case RangeActualCtor: case RangeDefaultCtor:
        case RangeNamedCtor: case OomCtor: case IndexCtor: case MismatchCtor:
        case Sse2Supported: case Vec128Accel: case Vec256Accel: case Vec512Accel:
        case LzcntSupported: case X86BaseSupported:
        case UnsafeAsPtr: case GcAllocNewArray:
            return true;
        default:
            return is_stub(role);
        }
    }

    static bool is_virtual_slot(Role role) {
        return role == VirtualTypeHandle || role == ComparerEqualsSlot ||
               role == PoolRentSlot || role == PoolReturnSlot || role == TypeIsValueImpl;
    }

    static bool is_delegated(Role role) {
        return role == SpanHelpersMove || role == SpanSequenceEqual;
    }

    static bool managed(Role role) {
        return !is_service(role) && !is_virtual_slot(role) && !is_delegated(role);
    }

    struct Binder;
    struct Execution;

    Program(const Module& module, uint32_t declaration);
};

LinkedStringEdit::LinkedStringEdit(const Module& core, uint32_t declaration)
    : program_(std::make_shared<Program>(core, declaration)) {}

const Method& LinkedStringEdit::target() const {
    return *program_->bodies[program_->root].fn.method;
}

const Image& LinkedStringEdit::image() const {
    return *program_->bodies[program_->root].fn.origin;
}

size_t LinkedStringEdit::bytes() const { return program_->bytes; }

bool LinkedStringEdit::copy_to_array() const { return program_->root == Program::CopyTo; }
