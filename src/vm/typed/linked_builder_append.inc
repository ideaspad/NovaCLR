// Decode StringBuilder reads and writes against the same allocation and field
// projections. Each invocation borrows a bounded UTF-16 source and a
// writable staged tail. No byref or span can escape the invocation.
bool LinkedBuilderAppend::accepts(const Module& source, uint32_t member, const MemberIdentity& ref) {
    if (member >> 24 != 10 || ref.type != "System.Text.StringBuilder" || !core_reference(ref)) return false;
    const auto& bytes = ref.signature;
    if (ref.name == "set_Length") return bytes == Bytes{32, 1, 1, 8};
    if (ref.name == "ToString") return bytes == Bytes{32, 0, 14} || bytes == Bytes{32, 2, 14, 8, 8};
    if (ref.name == "CopyTo") {
        if (bytes == Bytes{32, 4, 1, 8, 29, 3, 8, 8}) return true;
        if (bytes.size() < 10 || bytes[0] != 32 || bytes[1] != 3 ||
            bytes[2] != 1 || bytes[3] != 8 || bytes[4] != 21 || bytes[5] != 17) return false;
        size_t offset = 6;
        const auto span = metadata::accessor::compressed(metadata::ByteReader(bytes), offset);
        return (span & 3u) == 1 && (span >> 2) && (span >> 2) <= source.tables.count(1) &&
               runtime_type(source, span >> 2, "Span`1") && offset + 3 == bytes.size() &&
               bytes[offset] == 1 && bytes[offset + 1] == 3 && bytes[offset + 2] == 8;
    }
    const bool line = ref.name == "AppendLine";
    const bool clear = ref.name == "Clear";
    const bool replace = ref.name == "Replace";
    const bool insert = ref.name == "Insert";
    if (!line && !clear && !replace && !insert && ref.name != "Append") return false;
    if (bytes.size() < 4 || bytes[0] != 0x20 || bytes[2] != 0x12) return false;
    const auto parent = source.tables.get(10, member & 0xffffffu, 0);
    size_t pos = 3;
    if ((parent & 7u) != 1 || !(parent >> 3) || (parent >> 3) > source.tables.count(1) ||
        metadata::accessor::compressed(metadata::ByteReader(bytes), pos) != (((parent >> 3) << 2) | 1u)) return false;
    if (clear) return !bytes[1] && pos == bytes.size();
    if (replace) {
        if (pos + bytes[1] != bytes.size()) return false;
        return (bytes[1] == 2 && bytes[pos] == 3 && bytes[pos + 1] == 3) ||
               (bytes[1] == 4 && bytes[pos] == 3 && bytes[pos + 1] == 3 &&
                bytes[pos + 2] == 8 && bytes[pos + 3] == 8);
    }
    if (insert) {
        if (pos >= bytes.size() || bytes[pos] != 8) return false;
        ++pos;
        if (bytes[1] == 2 && pos + 1 == bytes.size()) return bytes[pos] == 3 || bytes[pos] == 14;
        if (bytes[1] == 3 && pos + 2 == bytes.size()) return bytes[pos] == 14 && bytes[pos + 1] == 8;
        if (pos + 2 <= bytes.size() && bytes[pos] == 29 && bytes[pos + 1] == 3) {
            return (bytes[1] == 2 && pos + 2 == bytes.size()) ||
                   (bytes[1] == 4 && pos + 4 == bytes.size() && bytes[pos + 2] == 8 && bytes[pos + 3] == 8);
        }
        if (bytes[1] != 2 || pos + 5 > bytes.size() || bytes[pos] != 21 || bytes[pos + 1] != 17) return false;
        pos += 2;
        const auto type = metadata::accessor::compressed(metadata::ByteReader(bytes), pos);
        return (type & 3u) == 1 && (type >> 2) && (type >> 2) <= source.tables.count(1) &&
               runtime_type(source, type >> 2, "ReadOnlySpan`1") && pos + 2 == bytes.size() &&
               bytes[pos] == 1 && bytes[pos + 1] == 3;
    }
    if (pos + bytes[1] == bytes.size()) {
        if (bytes[1] == 2) return !line && bytes[pos] == 3 && bytes[pos + 1] == 8;
        if (!bytes[1]) return line;
        if (bytes[1] == 1) return bytes[pos] == 14 || (!line && (bytes[pos] == 3 || bytes[pos] == 2));
        return !line && bytes[1] == 3 && bytes[pos] == 14 && bytes[pos + 1] == 8 && bytes[pos + 2] == 8;
    }
    if (line || pos + 2 > bytes.size()) return false;
    if (bytes[pos] == 18) {
        ++pos;
        const auto type = metadata::accessor::compressed(metadata::ByteReader(bytes), pos);
        if ((type & 3u) != 1 || !(type >> 2) || (type >> 2) > source.tables.count(1) ||
            !runtime_type(source, type >> 2, "StringBuilder", "System.Text")) return false;
        return (bytes[1] == 1 && pos == bytes.size()) ||
               (bytes[1] == 3 && pos + 2 == bytes.size() && bytes[pos] == 8 && bytes[pos + 1] == 8);
    }
    if (bytes[pos] == 29 && bytes[pos + 1] == 3) {
        return (bytes[1] == 1 && pos + 2 == bytes.size()) ||
               (bytes[1] == 3 && pos + 4 == bytes.size() && bytes[pos + 2] == 8 && bytes[pos + 3] == 8);
    }
    if (bytes[1] != 1 || bytes[pos] != 21 || bytes[pos + 1] != 17 || pos + 5 > bytes.size()) return false;
    pos += 2;
    const auto type = metadata::accessor::compressed(metadata::ByteReader(bytes), pos);
    return (type & 3u) == 1 && (type >> 2) && (type >> 2) <= source.tables.count(1) &&
           (runtime_type(source, type >> 2, "ReadOnlySpan`1") ||
            runtime_type(source, type >> 2, "ReadOnlyMemory`1")) &&
           pos + 2 == bytes.size() && bytes[pos] == 1 && bytes[pos + 1] == 3;
}

struct LinkedBuilderAppend::Program {
    static constexpr uint32_t mask = 0xffffffu;
    enum Scope : uint16_t {
        Builder = 256, ObjectType, Gc, Flags, Math, ResourceType, RangeType, MemoryType,
        TypeClass, TypeInfo, RuntimeType, TypeHandle, StackHandle, Helpers, UnsafeType,
        StringType, BufferType, MemoryMarshalType, ReadOnlyType, SpanType, Extensions, SpanHelpers,
        ThrowHelper, ValueType, CharType, NativeHandleType, TableType, ArgumentType, ArrayMismatchType,
        NullType, IntType, CursorType, SeriesType, CharMemoryType, FaultType, SystemFaultType,
        InvalidType, ManagerType, AuxiliaryType, ArgumentNameType, VectorType, VectorElementType, ArrayType,
        BooleanType, Vector128Type, Vector128ElementType, Vector256ElementType, Vector512ElementType,
        EqualityComparerType, GenericEqualityComparerType, IEquatableType, UInt16Type, ScopeEnd
    };
    enum Role : uint8_t {
        Append, WithExpansion, Expand, Copy, Length, ObjectCtor, Min, Max, Message, Allocate, Worker,
        FromHandle, GetHandle, HandleCtor, ToPointer, GetValue, Create, StackCtor,
        Resource, Range, Memory, ContainsRefs, AsPointer, NewArray, VirtualHandle,
        AppendText, RawString, StringLength, AppendRef, ExpandRef, CountMessage, BufferMove,
        ReadCtor, SpanCtor, AsSpan, ImplicitSpan, ArrayCtor, SpanLength, CopyTo, IsValue, ValueImpl,
        GetNative, NativeCtor, IsDescriptor, AsTable, ValueFlag, KeepAlive,
        ThrowRange, ThrowMismatch, ThrowShort, ShortMessage,
        ArrayData, AddChar, AddNative, AsByte, ByteMove, DefaultRange, Mismatch, Argument,
        VirtualValue, ReferenceMove, ObjectGetType, TypeNotEqual, Subclass,
        Line, LineText, Slice, Guard, IsNegative, Negative, NullThrow, NegativeMessage, IndexMessage,
        ActualCtor, NullCtor, FormatMessage, AppendArray, AppendPart, AppendView, ReadReference, ReadLength,
        ChunkCopy, ArrayCopy, Substring, ReadArray, WriteSlice, NullCheck, OffsetMessage, LongSourceMessage,
        StartMessage, LengthMessage, MakeString, StringTypeHandle, ArgumentCtor, AllocateString,
        Snapshot, ObjectSlot, CursorCreate, CursorCtor, ChunkCount, SeriesCtor,
        CursorCopy, CursorMove, SeriesMove, CursorCurrent, CharMemoryCtor, InvalidThrow,
        InvalidMessage, InvalidCtor, DefaultMessage, SystemFaultCtor, FaultCtor,
        FaultInit, SetResult,
        ViewLength, ViewGetter, ViewTail, ViewSlice, ViewCtor,
        ViewEqual, ViewGetType, RuntimeClass, ExposedClass, ObjectSize, HasSize, ViewKeep,
        ThrowNamed, ArgumentName, NamedRange, SimpleRange, RangeMessage, BaseNamed, BaseRange,
        NullReference, AsCharacter, AsText, AsArray, AsManager, AddUnsigned, ArrayTable,
        AsAddress, VirtualEqual, SlowClass, ManagerSpan, SpanReference, InternalSlice,
        ClearBuilder, SetLength, FindChunk, Capacity, MaxCapacity, Repeat, ExpandRepeat,
        RepeatSpan, RepeatCtor, SpanFill, ScalarFill, Accelerated, PrefixCopy,
        ReplaceChar, ReplaceCharRange, SpanReplace, WriteReference, ReplaceValue,
        ComparerDefault, GenericComparerEquals, UInt16Equals,
        InsertChar, InsertText, InsertRepeat, InsertArray, InsertPart, InsertView,
        InsertRef, InsertSpanRepeat, StringAsSpan, ReadIsEmpty, MakeRoom, MakeChunk, ReplaceChunk, NextChunk,
        AppendBool, BoolText, AppendMemory, AppendBuilder, AppendBuilderSlice, AppendCore, CapacityMessage,
        BitwiseEquatable, AsUShort, AsOther, BitCastUShort, BitCastOther,
        ReplaceValueOther, ReplaceFallback, Vector128Accel, ComparerEqualsSlot, IEquatableEquals,
        Count
    };
    enum Tag : uint8_t {
        Nil, Num, Wide, Ref, Vec, Extent, Text, BoxedInt, ExceptionObject, TypeObject, Handle, HandleAddress,
        NativeType, Cell, CellPointer, StackAddress, StackObject,
        CharRef, ByteRef, NativeCount, ReadSpan, ReadAddress, WriteSpan, WriteAddress, NativeHandle, NativeAddress,
        CursorAddress, CursorValue, SeriesRef, SeriesArray, NullRef, CurrentAddress, MemoryAddress, MemoryValue,
        TableAddress, AuxiliaryAddress, ClassSlot, ClassPointer, ManagerObject,
        Comparer, UnitAddress, RefAddress, IntAddress, BoolAddress
    };
    enum Field : uint8_t {
        Chars, Previous, Used, Offset, Maximum, RawType, TypeValue, Address,
        FirstChar, StringCount, ReadData, ReadCount, WriteData, WriteCount, RawAddress, TableFlags, EmptyString,
        CursorFirst, CursorItem, CursorSeries, Items, Position, MemoryItems, MemoryIndex, MemoryLength,
        ErrorText, ErrorCode, ErrorResult, ParamName, AuxData, ClassData, ComponentFlags,
        ComparerField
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
        // The signature uses symbolic local TypeDefs for coded tokens.
        static const std::array<Rule, Count> rules = {{
            {Builder, "Append", 0x86, 0, Ref, {Ref, Num}, {0x20, 1, 0x12, Builder, 3}},
            {Builder, "AppendWithExpansion", 0x81, 8, Nil, {Ref, Num}, {0x20, 1, 1, 3}},
            {Builder, "ExpandByABlock", 0x81, 0, Nil, {Ref, Num}, {0x20, 1, 1, 8}},
            {Builder, ".ctor", 0x1881, 0, Nil, {Ref, Ref}, {0x20, 1, 1, 0x12, Builder}},
            {Builder, "get_Length", 0x886, 0, Num, {Ref}, {0x20, 0, 8}},
            {ObjectType, ".ctor", 0x1886, 0, Nil, {Ref}, {0x20, 0, 1}},
            {Math, "Min", 0x96, 0, Num, {Num, Num}, {0, 2, 8, 8, 8}},
            {Math, "Max", 0x96, 0, Num, {Num, Num}, {0, 2, 8, 8, 8}},
            {ResourceType, "get_ArgumentOutOfRange_SmallCapacity", 0x893, 0, Text, {}, {0, 0, 14}},
            {Gc, "AllocateUninitializedArray", 0x96, 0x100, Vec, {Num, Num}, {16, 1, 2, 29, 30, 0, 8, 2}},
            {Gc, "<AllocateUninitializedArray>g__AllocateNewArrayWorker|77_0", 0x93, 8,
                Vec, {Num, Num}, {16, 1, 2, 29, 30, 0, 8, 2}},
            {TypeClass, "GetTypeFromHandle", 0x96, 0, TypeObject, {Handle}, {0, 1, 18, TypeClass, 17, TypeHandle}},
            {RuntimeType, "get_TypeHandle", 0x8c6, 0, Handle, {TypeObject}, {32, 0, 17, TypeHandle}},
            {TypeHandle, ".ctor", 0x1883, 0, Nil, {HandleAddress, TypeObject}, {32, 1, 1, 18, RuntimeType}},
            {TypeHandle, "ToIntPtr", 0x96, 0, NativeType, {Handle}, {0, 1, 24, 17, TypeHandle}},
            {TypeHandle, "get_Value", 0x886, 0, NativeType, {HandleAddress}, {32, 0, 24}},
            {StackHandle, "Create", 0x93, 0, StackObject, {Cell}, {16, 1, 1, 17, StackHandle, 16, 30, 0}},
            {StackHandle, ".ctor", 0x1881, 0, Nil, {StackAddress, CellPointer}, {32, 1, 1, 15, 1}},
            {ResourceType, "GetResourceString", 0x93, 0, Text, {Text}, {0, 1, 14, 14}},
            {RangeType, ".ctor", 0x1886, 0, ExceptionObject, {Text, Text}, {32, 2, 1, 14, 14}},
            {MemoryType, ".ctor", 0x1886, 0, ExceptionObject, {}, {32, 0, 1}},
            {Helpers, "IsReferenceOrContainsReferences", 0x96, 0, Num, {}, {16, 1, 0, 2}},
            {UnsafeType, "AsPointer", 0x96, 0x100, CellPointer, {Cell}, {16, 1, 1, 15, 1, 16, 30, 0}},
            {Gc, "AllocateNewArray", 0x2091, 0x80, Nil, {NativeType, Num, Num, StackObject},
                {0, 4, 1, 24, 8, 17, Flags, 17, StackHandle}},
            {TypeClass, "get_TypeHandle", 0x9c6, 0, Handle, {TypeObject}, {32, 0, 17, TypeHandle}},
            {Builder, "Append", 0x86, 0, Ref, {Ref, Text}, {32, 1, 18, Builder, 14}},
            {StringType, "GetRawStringData", 0x83, 0, CharRef, {Text}, {32, 0, 16, 3}},
            {StringType, "get_Length", 0x886, 0, Num, {Text}, {32, 0, 8}},
            {Builder, "Append", 0x81, 0, Nil, {Ref, CharRef, Num}, {32, 2, 1, 16, 3, 8}},
            {Builder, "AppendWithExpansion", 0x81, 0, Nil, {Ref, CharRef, Num}, {32, 2, 1, 16, 3, 8}},
            {ResourceType, "get_ArgumentOutOfRange_LengthGreaterThanCapacity", 0x893, 0, Text, {}, {0, 0, 14}},
            {BufferType, "Memmove", 0x93, 0x100, Nil, {CharRef, CharRef, NativeCount},
                {16, 1, 3, 1, 16, 30, 0, 16, 30, 0, 25}},
            {ReadOnlyType, ".ctor", 0x1883, 0x100, Nil, {ReadAddress, CharRef, Num}, {32, 2, 1, 16, 19, 0, 8}},
            {SpanType, ".ctor", 0x1883, 0x100, Nil, {WriteAddress, CharRef, Num}, {32, 2, 1, 16, 19, 0, 8}},
            {Extensions, "AsSpan", 0x96, 0x100, WriteSpan, {Vec, Num}, {16, 1, 2, 21, 17, SpanType, 1, 30, 0, 29, 30, 0, 8}},
            {SpanType, "op_Implicit", 0x896, 0, WriteSpan, {Vec}, {0, 1, 21, 17, SpanType, 1, 19, 0, 29, 19, 0}},
            {SpanType, ".ctor", 0x1886, 0x100, Nil, {WriteAddress, Vec}, {32, 1, 1, 29, 19, 0}},
            {SpanType, "get_Length", 0x886, 0, Num, {WriteAddress}, {32, 0, 8}},
            {ReadOnlyType, "CopyTo", 0x86, 0x100, Nil, {ReadAddress, WriteSpan}, {32, 1, 1, 21, 17, SpanType, 1, 19, 0}},
            {TypeClass, "get_IsValueType", 0x886, 0, Num, {TypeObject}, {32, 0, 2}},
            {RuntimeType, "IsValueTypeImpl", 0xc4, 0, Num, {TypeObject}, {32, 0, 2}},
            {RuntimeType, "GetNativeTypeHandle", 0x83, 0, NativeHandle, {TypeObject}, {32, 0, 17, NativeHandleType}},
            {NativeHandleType, ".ctor", 0x1886, 0x100, Nil, {NativeAddress, NativeType}, {32, 1, 1, 15, 1}},
            {NativeHandleType, "get_IsTypeDesc", 0x886, 0x100, Num, {NativeAddress}, {32, 0, 2}},
            {NativeHandleType, "AsMethodTable", 0x86, 0x100, NativeType, {NativeAddress}, {32, 0, 15, 17, TableType}},
            {TableType, "get_IsValueType", 0x886, 0, Num, {NativeType}, {32, 0, 2}},
            {Gc, "KeepAlive", 0x96, 8, Nil, {TypeObject}, {0, 1, 1, 28}},
            {ThrowHelper, "ThrowArgumentOutOfRangeException", 0x93, 0, Nil, {}, {0, 0, 1}},
            {ThrowHelper, "ThrowArrayTypeMismatchException", 0x93, 0, Nil, {}, {0, 0, 1}},
            {ThrowHelper, "ThrowArgumentException_DestinationTooShort", 0x93, 0, Nil, {}, {0, 0, 1}},
            {ResourceType, "get_Argument_DestinationTooShort", 0x893, 0, Text, {}, {0, 0, 14}},
            {MemoryMarshalType, "GetArrayDataReference", 0x96, 0, CharRef, {Vec}, {16, 1, 1, 16, 30, 0, 29, 30, 0}},
            {UnsafeType, "Add", 0x96, 0x100, CharRef, {CharRef, Num}, {16, 1, 2, 16, 30, 0, 16, 30, 0, 8}},
            {UnsafeType, "Add", 0x96, 0x100, CharRef, {CharRef, NativeCount}, {16, 1, 2, 16, 30, 0, 16, 30, 0, 24}},
            {UnsafeType, "As", 0x96, 0x100, ByteRef, {CharRef}, {16, 2, 1, 16, 30, 1, 16, 30, 0}},
            {SpanHelpers, "Memmove", 0x93, 0, Nil, {ByteRef, ByteRef, NativeCount}, {0, 3, 1, 16, 5, 16, 5, 25}},
            {RangeType, ".ctor", 0x1886, 0, ExceptionObject, {}, {32, 0, 1}},
            {ArrayMismatchType, ".ctor", 0x1886, 0, ExceptionObject, {}, {32, 0, 1}},
            {ArgumentType, ".ctor", 0x1886, 0, ExceptionObject, {Text, Text}, {32, 2, 1, 14, 14}},
            {TypeClass, "IsValueTypeImpl", 0x1c4, 0, Num, {TypeObject}, {32, 0, 2}},
            // These non-Char calls must be unreachable for a closed primitive.
            // Check their metadata, and refuse execution if the IL selects one.
            {BufferType, "BulkMoveWithWriteBarrier", 0x93, 0, Nil, {ByteRef, ByteRef, NativeCount},
                {0, 3, 1, 16, 5, 16, 5, 25}},
            {ObjectType, "GetType", 0x86, 0, TypeObject, {Vec}, {32, 0, 18, TypeClass}},
            {TypeClass, "op_Inequality", 0x896, 0, Num, {TypeObject, TypeObject}, {0, 2, 2, 18, TypeClass, 18, TypeClass}},
            {TypeClass, "IsSubclassOf", 0x1c6, 0, Num, {TypeObject, TypeObject}, {32, 1, 2, 18, TypeClass}},
            {Builder, "AppendLine", 0x86, 0, Ref, {Ref}, {32, 0, 18, Builder}},
            {Builder, "AppendLine", 0x86, 0, Ref, {Ref, Text}, {32, 1, 18, Builder, 14}},
            {Builder, "Append", 0x86, 0, Ref, {Ref, Text, Num, Num}, {32, 3, 18, Builder, 14, 8, 8}},
            {RangeType, "ThrowIfNegative", 0x96, 0, Nil, {Num, Text}, {16, 1, 2, 1, 30, 0, 14}},
            {IntType, "IsNegative", 0x96, 0, Num, {Num}, {0, 1, 2, 8}},
            {RangeType, "ThrowNegative", 0x91, 0, Nil, {Num, Text}, {16, 1, 2, 1, 30, 0, 14}},
            {NullType, "Throw", 0x93, 0, Nil, {Text}, {0, 1, 1, 14}},
            {ResourceType, "get_ArgumentOutOfRange_Generic_MustBeNonNegative", 0x893, 0, Text, {}, {0, 0, 14}},
            {ResourceType, "get_ArgumentOutOfRange_IndexMustBeLessOrEqual", 0x893, 0, Text, {}, {0, 0, 14}},
            {RangeType, ".ctor", 0x1886, 0, ExceptionObject, {Text, BoxedInt, Text}, {32, 3, 1, 14, 28, 14}},
            {NullType, ".ctor", 0x1886, 0, ExceptionObject, {Text}, {32, 1, 1, 14}},
            {ResourceType, "Format", 0x93, 0, Text, {Text, Text, BoxedInt}, {0, 3, 14, 14, 28, 28}},
            {Builder, "Append", 0x86, 0, Ref, {Ref, Vec}, {32, 1, 18, Builder, 29, 3}},
            {Builder, "Append", 0x86, 0, Ref, {Ref, Vec, Num, Num}, {32, 3, 18, Builder, 29, 3, 8, 8}},
            {Builder, "Append", 0x86, 0, Ref, {Ref, ReadSpan}, {32, 1, 18, Builder, 21, 17, ReadOnlyType, 1, 3}},
            {MemoryMarshalType, "GetReference", 0x96, 0, CharRef, {ReadSpan},
                {16, 1, 1, 16, 30, 0, 21, 17, ReadOnlyType, 1, 30, 0}},
            {ReadOnlyType, "get_Length", 0x886, 0, Num, {ReadAddress}, {32, 0, 8}},
            {Builder, "CopyTo", 0x86, 0, Nil, {Ref, Num, WriteSpan, Num}, {32, 3, 1, 8, 21, 17, SpanType, 1, 3, 8}},
            {Builder, "CopyTo", 0x86, 0, Nil, {Ref, Num, Vec, Num, Num}, {32, 4, 1, 8, 29, 3, 8, 8}},
            {Builder, "ToString", 0x86, 0, Text, {Ref, Num, Num}, {32, 2, 14, 8, 8}},
            {ReadOnlyType, ".ctor", 0x1886, 0x100, Nil, {ReadAddress, Vec, Num, Num}, {32, 3, 1, 29, 19, 0, 8, 8}},
            {SpanType, "Slice", 0x86, 0x100, WriteSpan, {WriteAddress, Num}, {32, 1, 21, 17, SpanType, 1, 19, 0, 8}},
            {NullType, "ThrowIfNull", 0x96, 0, Nil, {Vec, Text}, {0, 2, 1, 28, 14}},
            {ResourceType, "get_ArgumentOutOfRange_OffsetOut", 0x893, 0, Text, {}, {0, 0, 14}},
            {ResourceType, "get_Arg_LongerThanSrcString", 0x893, 0, Text, {}, {0, 0, 14}},
            {ResourceType, "get_ArgumentOutOfRange_StartIndexLargerThanLength", 0x893, 0, Text, {}, {0, 0, 14}},
            {ResourceType, "get_ArgumentOutOfRange_IndexLength", 0x893, 0, Text, {}, {0, 0, 14}},
            {StringType, "FastAllocateString", 0x93, 0, Text, {NativeCount}, {0, 1, 14, 24}},
            {NativeHandleType, "TypeHandleOf", 0x96, 0x100, NativeHandle, {}, {16, 1, 0, 17, NativeHandleType}},
            {ArgumentType, ".ctor", 0x1886, 0, ExceptionObject, {Text}, {32, 1, 1, 14}},
            {StringType, "FastAllocateString", 0x93, 0x1000, Text, {NativeType, NativeCount},
                {0, 2, 14, 15, 17, TableType, 24}},
            {Builder, "ToString", 0xc6, 0, Text, {Ref}, {32, 0, 14}},
            {ObjectType, "ToString", 0x1c6, 0, Text, {Ref}, {32, 0, 14}},
            {Builder, "GetChunks", 0x86, 0, CursorValue, {Ref}, {32, 0, 17, CursorType}},
            {CursorType, ".ctor", 0x1883, 0, Nil, {CursorAddress, Ref}, {32, 1, 1, 18, Builder}},
            {CursorType, "ChunkCount", 0x91, 0, Num, {Ref}, {0, 1, 8, 18, Builder}},
            {SeriesType, ".ctor", 0x1886, 0, Nil, {SeriesRef, Ref, Num}, {32, 2, 1, 18, Builder, 8}},
            {CursorType, "GetEnumerator", 0x86, 0, CursorValue, {CursorAddress}, {32, 0, 17, CursorType}},
            {CursorType, "MoveNext", 0x86, 0, Num, {CursorAddress}, {32, 0, 2}},
            {SeriesType, "MoveNext", 0x86, 0, Num, {SeriesRef, CurrentAddress}, {32, 1, 2, 16, 18, Builder}},
            {CursorType, "get_Current", 0x886, 0, MemoryValue,
                {CursorAddress}, {32, 0, 21, 17, CharMemoryType, 1, 3}},
            {CharMemoryType, ".ctor", 0x1886, 0x100, Nil,
                {MemoryAddress, Vec, Num, Num}, {32, 3, 1, 29, 19, 0, 8, 8}},
            {ThrowHelper, "ThrowInvalidOperationException_InvalidOperation_EnumOpCantHappen",
                0x93, 0, Nil, {}, {0, 0, 1}},
            {ResourceType, "get_InvalidOperation_EnumOpCantHappen", 0x893, 0, Text, {}, {0, 0, 14}},
            {InvalidType, ".ctor", 0x1886, 0, Nil, {ExceptionObject, Text}, {32, 1, 1, 14}},
            {ResourceType, "get_Arg_InvalidOperationException", 0x893, 0, Text, {}, {0, 0, 14}},
            {SystemFaultType, ".ctor", 0x1886, 0, Nil, {ExceptionObject, Text}, {32, 1, 1, 14}},
            {FaultType, ".ctor", 0x1886, 0, Nil, {ExceptionObject, Text}, {32, 1, 1, 14}},
            {FaultType, ".ctor", 0x1886, 0, Nil, {ExceptionObject}, {32, 0, 1}},
            {FaultType, "set_HResult", 0x886, 0, Nil, {ExceptionObject, Num}, {32, 1, 1, 8}},
            {CharMemoryType, "get_Length", 0x886, 0, Num, {MemoryAddress}, {32, 0, 8}},
            {CharMemoryType, "get_Span", 0x886, 0x100, ReadSpan, {MemoryAddress},
                {32, 0, 21, 17, ReadOnlyType, 1, 19, 0}},
            {CharMemoryType, "Slice", 0x86, 0x100, MemoryValue, {MemoryAddress, Num},
                {32, 1, 21, 17, CharMemoryType, 1, 19, 0, 8}},
            {CharMemoryType, "Slice", 0x86, 0x100, MemoryValue, {MemoryAddress, Num, Num},
                {32, 2, 21, 17, CharMemoryType, 1, 19, 0, 8, 8}},
            {CharMemoryType, ".ctor", 0x1883, 0x100, Nil, {MemoryAddress, Vec, Num, Num}, {32, 3, 1, 28, 8, 8}},
            {TypeClass, "op_Equality", 0x896, 0, Num, {TypeObject, TypeObject}, {0, 2, 2, 18, TypeClass, 18, TypeClass}},
            {ObjectType, "GetType", 0x86, 0, TypeObject, {Vec}, {32, 0, 18, TypeClass}},
            {TypeHandle, "GetRuntimeType", 0x93, 0x100, TypeObject, {TableAddress},
                {0, 1, 18, RuntimeType, 15, 17, TableType}},
            {AuxiliaryType, "get_ExposedClassObject", 0x886, 0, TypeObject, {AuxiliaryAddress}, {32, 0, 18, RuntimeType}},
            {Helpers, "ObjectHasComponentSize", 0x93, 0x100, Num, {Vec}, {0, 1, 2, 28}},
            {TableType, "get_HasComponentSize", 0x886, 0, Num, {TableAddress}, {32, 0, 2}},
            {Gc, "KeepAlive", 0x96, 8, Nil, {Vec}, {0, 1, 1, 28}},
            {ThrowHelper, "ThrowArgumentOutOfRangeException", 0x93, 0, Nil, {Num}, {0, 1, 1, 17, ArgumentNameType}},
            {ThrowHelper, "GetArgumentName", 0x91, 0, Text, {Num}, {0, 1, 14, 17, ArgumentNameType}},
            {RangeType, ".ctor", 0x1886, 0, Nil, {ExceptionObject, Text}, {32, 1, 1, 14}},
            {RangeType, ".ctor", 0x1886, 0, Nil, {ExceptionObject}, {32, 0, 1}},
            {ResourceType, "get_Arg_ArgumentOutOfRangeException", 0x893, 0, Text, {}, {0, 0, 14}},
            {ArgumentType, ".ctor", 0x1886, 0, Nil, {ExceptionObject, Text, Text}, {32, 2, 1, 14, 14}},
            {ArgumentType, ".ctor", 0x1886, 0, Nil, {ExceptionObject, Text}, {32, 1, 1, 14}},
            {UnsafeType, "NullRef", 0x96, 0x100, CharRef, {}, {16, 1, 0, 16, 30, 0}},
            {UnsafeType, "As", 0x96, 0x100, CharRef, {CharRef}, {16, 2, 1, 16, 30, 1, 16, 30, 0}},
            {UnsafeType, "As", 0x96, 0x100, Text, {Vec}, {16, 1, 1, 30, 0, 28}},
            {UnsafeType, "As", 0x96, 0x100, Vec, {Vec}, {16, 1, 1, 30, 0, 28}},
            {UnsafeType, "As", 0x96, 0x100, ManagerObject, {Vec}, {16, 1, 1, 30, 0, 28}},
            {UnsafeType, "Add", 0x96, 0x100, CharRef, {CharRef, NativeCount}, {16, 1, 2, 16, 30, 0, 16, 30, 0, 25}},
            {Helpers, "GetMethodTable", 0x93, 0, TableAddress, {Vec}, {0, 1, 15, 17, TableType, 28}},
            {UnsafeType, "AsPointer", 0x96, 0x100, ClassPointer, {ClassSlot}, {16, 1, 1, 15, 1, 16, 30, 0}},
            // These calls are unreachable for already loaded primitive arrays and strings.
            {TypeClass, "Equals", 0x1c6, 0, Num, {TypeObject, TypeObject}, {32, 1, 2, 18, TypeClass}},
            {TypeHandle, "GetRuntimeTypeFromHandleSlow", 0x91, 8, TypeObject, {TableAddress}, {0, 1, 18, RuntimeType, 24}},
            {ManagerType, "GetSpan", 0x5c6, 0, WriteSpan, {ManagerObject}, {32, 0, 21, 17, SpanType, 1, 19, 0}},
            {MemoryMarshalType, "GetReference", 0x96, 0, CharRef, {WriteSpan},
                {16, 1, 1, 16, 30, 0, 21, 17, SpanType, 1, 30, 0}},
            {StringType, "InternalSubString", 0x81, 0, Text, {Text, Num, Num}, {32, 2, 14, 8, 8}},
            {Builder, "Clear", 0x86, 0, Ref, {Ref}, {32, 0, 18, Builder}},
            {Builder, "set_Length", 0x886, 0, Nil, {Ref, Num}, {32, 1, 1, 8}},
            {Builder, "FindChunkForIndex", 0x81, 0, Ref, {Ref, Num}, {32, 1, 18, Builder, 8}},
            {Builder, "get_Capacity", 0x886, 0, Num, {Ref}, {32, 0, 8}},
            {Builder, "get_MaxCapacity", 0x886, 0, Num, {Ref}, {32, 0, 8}},
            {Builder, "Append", 0x86, 0, Ref, {Ref, Num, Num}, {32, 2, 18, Builder, 3, 8}},
            {Builder, "AppendWithExpansion", 0x81, 0, Nil, {Ref, Num, Num}, {32, 2, 1, 3, 8}},
            {Extensions, "AsSpan", 0x96, 0x100, WriteSpan, {Vec, Num, Num},
                {16, 1, 3, 21, 17, SpanType, 1, 30, 0, 29, 30, 0, 8, 8}},
            {SpanType, ".ctor", 0x1886, 0x100, Nil, {WriteAddress, Vec, Num, Num}, {32, 3, 1, 29, 19, 0, 8, 8}},
            {SpanType, "Fill", 0x86, 0x100, Nil, {WriteAddress, Num}, {32, 1, 1, 19, 0}},
            {SpanHelpers, "Fill", 0x96, 0, Nil, {CharRef, NativeCount, Num}, {16, 1, 3, 1, 16, 30, 0, 25, 30, 0}},
            {VectorType, "get_IsHardwareAccelerated", 0x896, 0, Num, {}, {0, 0, 2}},
            {ArrayType, "Copy", 0x96, 0, Nil, {Vec, Vec, Num}, {0, 3, 1, 18, ArrayType, 18, ArrayType, 8}},
            // Replace (char) family.
            {Builder, "Replace", 0x86, 0, Ref, {Ref, Num, Num}, {32, 2, 18, Builder, 3, 3}},
            {Builder, "Replace", 0x86, 0, Ref, {Ref, Num, Num, Num, Num}, {32, 4, 18, Builder, 3, 3, 8, 8}},
            {Extensions, "Replace", 0x96, 0x100, Nil, {WriteSpan, Num, Num},
                {16, 1, 3, 1, 21, 17, SpanType, 1, 30, 0, 30, 0, 30, 0}},
            {MemoryMarshalType, "GetReference", 0x96, 0, CharRef, {WriteSpan},
                {16, 1, 1, 16, 30, 0, 21, 17, SpanType, 1, 30, 0}},
            {SpanHelpers, "ReplaceValueType", 0x96, 0, Nil, {CharRef, CharRef, Num, Num, NativeCount},
                {16, 1, 5, 1, 16, 30, 0, 16, 30, 0, 30, 0, 30, 0, 25}},
            {EqualityComparerType, "get_Default", 0x896, 0, Comparer, {},
                {0, 0, 21, 18, EqualityComparerType, 1, 19, 0}},
            {GenericEqualityComparerType, "Equals", 0xc6, 0x100, Num, {Comparer, Num, Num},
                {32, 2, 2, 19, 0, 19, 0}},
            {UInt16Type, "Equals", 0x1e6, 0, Num, {UnitAddress, Num}, {32, 1, 2, 7}},
            // Insert family.
            {Builder, "Insert", 0x86, 0, Ref, {Ref, Num, Num}, {32, 2, 18, Builder, 8, 3}},
            {Builder, "Insert", 0x86, 0, Ref, {Ref, Num, Text}, {32, 2, 18, Builder, 8, 14}},
            {Builder, "Insert", 0x86, 0, Ref, {Ref, Num, Text, Num}, {32, 3, 18, Builder, 8, 14, 8}},
            {Builder, "Insert", 0x86, 0, Ref, {Ref, Num, Vec}, {32, 2, 18, Builder, 8, 29, 3}},
            {Builder, "Insert", 0x86, 0, Ref, {Ref, Num, Vec, Num, Num}, {32, 4, 18, Builder, 8, 29, 3, 8, 8}},
            {Builder, "Insert", 0x86, 0, Ref, {Ref, Num, ReadSpan},
                {32, 2, 18, Builder, 8, 21, 17, ReadOnlyType, 1, 3}},
            {Builder, "Insert", 0x81, 0, Nil, {Ref, Num, CharRef, Num}, {32, 3, 1, 8, 16, 3, 8}},
            {Builder, "Insert", 0x81, 0, Ref, {Ref, Num, ReadSpan, Num},
                {32, 3, 18, Builder, 8, 21, 17, ReadOnlyType, 1, 3, 8}},
            {Extensions, "AsSpan", 0x96, 0x100, ReadSpan, {Text},
                {0, 1, 21, 17, ReadOnlyType, 1, 3, 14}},
            {ReadOnlyType, "get_IsEmpty", 0x886, 0, Num, {ReadAddress}, {32, 0, 2}},
            {Builder, "MakeRoom", 0x81, 0, Nil, {Ref, Num, Num, RefAddress, IntAddress, Num},
                {32, 5, 1, 8, 8, 16, 18, Builder, 16, 8, 2}},
            {Builder, ".ctor", 0x1881, 0, Nil, {Ref, Num, Num, Ref}, {32, 3, 1, 8, 8, 18, Builder}},
            {Builder, "ReplaceInPlaceAtChunk", 0x81, 0, Nil, {Ref, RefAddress, IntAddress, CharRef, Num},
                {32, 4, 1, 16, 18, Builder, 16, 8, 16, 3, 8}},
            {Builder, "Next", 0x81, 0, Ref, {Ref, Ref}, {32, 1, 18, Builder, 18, Builder}},
            // Append (bool, ReadOnlyMemory<char>, StringBuilder) family.
            {Builder, "Append", 0x86, 0, Ref, {Ref, Num}, {32, 1, 18, Builder, 2}},
            {BooleanType, "ToString", 0xc6, 0, Text, {BoolAddress}, {32, 0, 14}},
            {Builder, "Append", 0x86, 0, Ref, {Ref, MemoryValue},
                {32, 1, 18, Builder, 21, 17, CharMemoryType, 1, 3}},
            {Builder, "Append", 0x86, 0, Ref, {Ref, Ref}, {32, 1, 18, Builder, 18, Builder}},
            {Builder, "Append", 0x86, 0, Ref, {Ref, Ref, Num, Num}, {32, 3, 18, Builder, 18, Builder, 8, 8}},
            {Builder, "AppendCore", 0x81, 0, Ref, {Ref, Ref, Num, Num}, {32, 3, 18, Builder, 18, Builder, 8, 8}},
            {ResourceType, "get_ArgumentOutOfRange_Capacity", 0x893, 0, Text, {}, {0, 0, 14}},
            // Replace services, capability intrinsics, virtual slots, and unreachable arms.
            {Helpers, "IsBitwiseEquatable", 0x93, 0, Num, {}, {16, 1, 0, 2}},
            {UnsafeType, "As", 0x96, 0x100, CharRef, {CharRef}, {16, 2, 1, 16, 30, 1, 16, 30, 0}},
            {UnsafeType, "As", 0x96, 0x100, CharRef, {CharRef}, {16, 2, 1, 16, 30, 1, 16, 30, 0}},
            {UnsafeType, "BitCast", 0x96, 0x100, Num, {Num}, {16, 2, 1, 30, 1, 30, 0}},
            {UnsafeType, "BitCast", 0x96, 0x100, Num, {Num}, {16, 2, 1, 30, 1, 30, 0}},
            {SpanHelpers, "ReplaceValueType", 0x96, 0, Nil, {CharRef, CharRef, Num, Num, NativeCount},
                {16, 1, 5, 1, 16, 30, 0, 16, 30, 0, 30, 0, 30, 0, 25}},
            {SpanHelpers, "Replace", 0x96, 0, Nil, {CharRef, CharRef, Num, Num, NativeCount},
                {16, 1, 5, 1, 16, 30, 0, 16, 30, 0, 30, 0, 30, 0, 25}},
            {Vector128Type, "get_IsHardwareAccelerated", 0x896, 0, Num, {}, {0, 0, 2}},
            {EqualityComparerType, "Equals", 0x5c6, 0, Num, {Comparer, Num, Num}, {32, 2, 2, 19, 0, 19, 0}},
            {IEquatableType, "Equals", 0x5c6, 0, Num, {UnitAddress, Num}, {32, 1, 2, 19, 0}}
        }};
        return rules.at(role);
    }

    struct Edge {
        Role target = Count;
        Field field = Chars;
        uint32_t type_handle = 0;
        std::u16string text;
    };
    struct Body {
        Function fn;
        std::vector<Edge> edges;
    };
    const Module& core;
    std::array<Body, Count> bodies{};
    size_t bytes = 0;
    Role root = Append;
    Signature entry_signature{{Kind::Builder}, {}, true};
    uint32_t character_type = 0, string_type = 0;
    std::shared_ptr<const LinkedTextMove> move;
    bool cursor() const { return root >= CursorCreate && root <= CursorCurrent; }
    bool byte_allocation() const { return root == Allocate; }
    bool projection() const { return root >= ViewLength && root <= ViewSlice; }
    bool resizing() const { return root == SetLength || root == ClearBuilder || root == Repeat; }
    bool replacing() const { return root == ReplaceChar || root == ReplaceCharRange; }
    bool inserting() const { return root >= InsertChar && root <= InsertView; }
    bool appending_bool() const { return root == AppendBool; }
    bool appending_memory() const { return root == AppendMemory; }
    bool appending_builder() const { return root == AppendBuilder || root == AppendBuilderSlice; }
    bool text() const { return root != Append && !cursor() && !byte_allocation() && !projection(); }
    bool view_dependency(Role role) const {
        if (role == root) return true;
        if (root == ViewLength) return false;
        const bool slice = root == ViewTail || root == ViewSlice;
        switch (role) {
        case ObjectCtor: case SystemFaultCtor: case FaultCtor: case FaultInit: case SetResult:
        case Resource: case RangeMessage: return true;
        case ViewCtor: case ThrowNamed: case ArgumentName: case NamedRange: case BaseNamed: return slice;
        case ReadCtor: case ThrowRange: case SimpleRange: case BaseRange: return !slice;
        case RawString: case StringLength: case ArrayData: case FromHandle: case SpanLength:
            return root == ViewGetter;
        default:
            return root == ViewGetter && ((role >= ViewEqual && role <= ViewKeep) ||
                                           (role >= NullReference && role <= SpanReference));
        }
    }
    bool sliced() const { return root == Slice || root == AppendPart; }
    bool borrowed() const {
        return root == AppendArray || root == AppendPart || root == AppendView ||
               root == AppendMemory || root == InsertChar || root == InsertArray ||
               root == InsertPart || root == InsertView;
    }
    bool returns_text() const { return root == Substring || root == Snapshot; }
    bool reading() const { return root == ChunkCopy || root == ArrayCopy || returns_text() || cursor(); }
    bool replace_dependency(Role role) const {
        if (role == ReplaceChar) return root == ReplaceChar;
        if ((role >= ReplaceCharRange && role <= UInt16Equals) ||
            (role >= BitwiseEquatable && role <= IEquatableEquals)) return true;
        switch (role) {
        case Length: case Min: case Max: case Resource: case Range: case IndexMessage:
        case RepeatSpan: case RepeatCtor: case SpanLength: case FromHandle: case IsValue:
        case VirtualValue: case ValueImpl: case GetNative: case NativeCtor: case IsDescriptor:
        case AsTable: case ValueFlag: case KeepAlive: case ObjectGetType: case TypeNotEqual:
        case Subclass: case ThrowMismatch: case Mismatch: case ThrowRange: case DefaultRange:
        case ArrayData: case AddNative: case AddUnsigned: return true;
        default: return false;
        }
    }
    bool insert_dependency(Role role) const {
        if (role >= InsertChar && role <= InsertView) return role == root;
        if (role == InsertRef) return root != InsertRepeat;
        if (role == InsertSpanRepeat || role == StringAsSpan || role == ReadIsEmpty) return root == InsertRepeat;
        if (role >= MakeRoom && role <= NextChunk) return true;
        if (role >= Length && role <= VirtualHandle) return true;
        if (role >= BufferMove && role <= Subclass) return true;
        switch (role) {
        case FindChunk: case MaxCapacity: case IndexMessage: case ReadArray: case RawString:
        case StringLength: case ReadReference: case ReadLength:
        case Guard: case IsNegative: case Negative: case NegativeMessage: case FormatMessage:
        case ActualCtor: case NullThrow: case NullCtor: return true;
        default: return false;
        }
    }
    bool append_builder_dependency(Role role) const {
        if (role == AppendBuilder || role == AppendBuilderSlice) return role == root;
        if (role == AppendCore || role == CapacityMessage) return true;
        if (role >= Expand && role <= BufferMove) return true;
        if (role >= ReadCtor && role <= Subclass) return true;
        if (role >= Guard && role <= FormatMessage) return true;
        if (role == RepeatCtor || role == ChunkCopy || role == Substring ||
            role == ReadArray || role == WriteSlice || role == LongSourceMessage ||
            role == StartMessage || role == LengthMessage || role == MakeString ||
            role == StringTypeHandle || role == ArgumentCtor || role == AllocateString) return true;
        return false;
    }
    bool append_memory_dependency(Role role) const {
        if (role == AppendMemory || role == AppendView || role == ReadReference || role == ReadLength) return true;
        if (role >= Expand && role <= VirtualHandle) return true;
        if (role >= AppendRef && role <= Subclass) return role != DefaultRange;
        // ViewGetter closure for ReadOnlyMemory<char>.get_Span.
        switch (role) {
        case ViewGetter: case ObjectCtor: case SystemFaultCtor: case FaultCtor: case FaultInit:
        case SetResult: case Resource: case RangeMessage: case ThrowRange: case SimpleRange:
        case BaseRange: case RawString: case StringLength: return true;
        default:
            return (role >= ViewEqual && role <= ViewKeep) || (role >= NullReference && role <= SpanReference);
        }
    }
    bool append_bool_dependency(Role role) const {
        if (role == AppendBool || role == BoolText) return true;
        if (role >= Expand && role <= VirtualHandle) return true;
        return role >= AppendText && role <= Subclass;
    }
    bool cursor_dependency(Role role) const {
        if (role == root) return true;
        if (root == CursorCreate)
            return role == CursorCtor || role == ChunkCount || role == SeriesCtor || role == ObjectCtor;
        if (root == CursorMove) return role == SeriesMove;
        if (root == CursorCurrent)
            return (role >= CharMemoryCtor && role <= SetResult) || role == Resource || role == ObjectCtor ||
                   role == ThrowRange || role == DefaultRange;
        return false;
    }
    bool read_dependency(Role role) const {
        switch (role) {
        case Length: case IndexMessage: case Range: case Resource:
        case BufferMove: case ContainsRefs: case AsByte: case ByteMove:
        case ReferenceMove: case ArrayData: return true;
        case FromHandle: case NativeCtor: case AsTable: return root == ArrayCopy || returns_text();
        case RawString: case StringLength: case MakeString: case StringTypeHandle:
        case AllocateString: case GetHandle: case HandleCtor: case VirtualHandle:
        case ToPointer: case GetValue: return returns_text();
        case Snapshot: case ObjectSlot: case AddChar: return root == Snapshot;
        default: break;
        }
        if (root == Snapshot) return false;
        switch (role) {
        case ChunkCopy: case ReadArray: case WriteSlice: case Min: case LongSourceMessage:
        case Guard: case IsNegative: case Negative: case NegativeMessage: case ActualCtor:
        case FormatMessage: case ArgumentCtor: case Argument: case DefaultRange:
        case SpanCtor: case SpanLength: case CopyTo: case AddNative: case ThrowRange:
        case ThrowShort: case ShortMessage: return true;
        case ArrayCopy: case ArrayCtor: case NullCheck: case NullThrow: case NullCtor: case OffsetMessage:
        case IsValue: case ValueImpl: case GetNative: case IsDescriptor: case ValueFlag: case KeepAlive:
        case VirtualValue: case ObjectGetType: case TypeNotEqual: case Subclass: case ThrowMismatch:
        case Mismatch: return root == ArrayCopy;
        case Substring: case StartMessage: case LengthMessage: return root == Substring;
        default: return false;
        }
    }
    bool resize_dependency(Role role) const {
        if (role == ClearBuilder) return root == ClearBuilder;
        if ((role >= SetLength && role <= MaxCapacity) || role == PrefixCopy) return root != Repeat;
        if (role >= Repeat && role <= Accelerated) return true;
        if (role >= Expand && role <= VirtualHandle) return true;
        switch (role) {
        case Guard: case IsNegative: case Negative: case NegativeMessage: case FormatMessage: case ActualCtor:
        case CountMessage: case ArrayData: case AddNative:
        case IsValue: case VirtualValue: case ValueImpl: case GetNative: case NativeCtor: case IsDescriptor:
        case AsTable: case ValueFlag: case KeepAlive: case ObjectGetType: case TypeNotEqual: case Subclass:
        case ThrowMismatch: case Mismatch: case ThrowRange: case DefaultRange: return true;
        default: return false;
        }
    }
    bool uses(Role role) const {
        if (root == InternalSlice) {
            switch (role) {
            case InternalSlice: case MakeString: case StringTypeHandle: case AllocateString:
            case FromHandle: case VirtualHandle: case GetHandle: case HandleCtor: case ToPointer: case GetValue:
            case NativeCtor: case AsTable: case AddNative: case BufferMove: case ContainsRefs:
            case AsByte: case ByteMove: case ReferenceMove: return true;
            default: return false;
            }
        }
        if (replacing()) return replace_dependency(role);
        if (inserting()) return insert_dependency(role);
        if (appending_builder()) return append_builder_dependency(role);
        if (appending_memory()) return append_memory_dependency(role);
        if (appending_bool()) return append_bool_dependency(role);
        if (resizing()) return resize_dependency(role);
        if (byte_allocation())
            return (role >= Allocate && role <= StackCtor) || (role >= ContainsRefs && role <= VirtualHandle);
        if (projection()) return view_dependency(role);
        if (cursor()) return cursor_dependency(role);
        if (reading()) return read_dependency(role);
        if (role >= ChunkCopy) return false;
        if (role >= ReadReference) return root == AppendView;
        if (role >= AppendArray) return root == role;
        if (role >= Guard) return sliced();
        if (role == Line || role == LineText) return root == role;
        if (role == Slice) return root == Slice;
        if (borrowed() && (role == AppendText || role == RawString || role == StringLength)) return false;
        if (role == AppendText && root == Slice) return false;
        if (role == Append || role == WithExpansion) return !text();
        return role < AppendText || text();
    }
    static bool managed(Role role) {
        return (role >= ReplaceChar && role <= CapacityMessage) ||
               (role >= ClearBuilder && role <= ScalarFill) ||
               (role >= CursorCreate && role < NullReference) || role == InternalSlice ||
               role == Snapshot || role < Resource ||
               (role >= AppendText && role < ArrayData) ||
               (role >= Line && role < ActualCtor) || (role >= AppendArray && role < ArgumentCtor);
    }
    struct Binder;
    struct Execution;
    Program(const Module& module, const Method& entry, Role initial = Append);
};
