// LinkedStringCasing: original .NET 10 CoreLib IL execution for invariant string
// casing (ToUpperInvariant / ToLowerInvariant) and StringComparison operations
// (Equals, Compare, StartsWith, EndsWith, Contains, IndexOf, LastIndexOf).
// Included inside namespace novaclr::vm::typed from linked_scalar.cpp.

struct LinkedStringCasing::Program {
    enum Scope : uint8_t {
        SObject, SValueType, SEnum, SString, SChar, SByte, SInt16, SInt32, SIntPtr,
        SMath, SType, SRuntimeType, SRuntimeTypeHandle, SBitConverter,
        SRoSpan, SSpan, SValueTuple2, SBuffer, SSpanHelpers, SDontNegate, SINegator,
        SPackedHelpers, SMemExt, SSR, SThrowHelper, SStringComparison,
        SExcArg, SExcRes, SArgEx, SArgNullEx, SArgRangeEx, SIndexRangeEx,
        STextInfo, SGlobMode, SGlobSettings, SInvCasing, SSurrCasing, SOrdinal,
        SCharUniInfo, SCompareInfo, SCompareOptions, SCultureInfo,
        SUnicodeUtil, SUtf16Util, SUnsafe, SRuntimeHelpers, STypeHandle,
        SMemMarshal, SVector, SNumBase, SEqOps, SVec128, SVec256, SVec512, SSse2,
        SPrivateDetails, SScopeCount
    };

    enum Tag : uint8_t {
        Nil, Num, Wide, NativeCount, Text,
        CharRef, CharPtr, ByteRef, ShortRef, UShortRef, CharCellRef,
        ReadCharSpan, ReadCharSpanAddr, WriteCharSpan, WriteCharSpanAddr,
        ReadByteSpan, ReadByteSpanAddr,
        TupleU32I32, TupleAddr,
        TextInfoObj, CompareInfoObj, CultureInfoObj,
        TypeObj, HandleVal, HandleAddr, NativeHandleVal, NativeHandleAddr, NativeType,
        BoxedInt, ExceptionObj, NumAddress,
    };

    enum FieldKind : uint8_t {
        NoField,
        StringLengthField, StringFirstChar, StringEmptyField,
        BitConverterEndianField, IntPtrZeroField,
        TextInfoInvField, CompareInfoInvField, GlobSettingsInvField,
        SpanRefField, SpanLenField, RoSpanRefField, RoSpanLenField,
        TupleItem1Field, TupleItem2Field,
        RuntimeHandleTypeField, RuntimeTypeHandleField, TypeHandleAddrField,
        UniLevel1Field, UniLevel2Field, UniLevel3Field, UniUpperField, UniLowerField,
    };

    enum Role : uint16_t {
        // 17 public System.String roots
        ToLowerInv, ToUpperInv,
        EqualsInst, EqualsStat,
        Compare3, Compare6,
        StartsWith, EndsWith,
        ContainsStr, ContainsChar,
        IndexOfChar, IndexOf2, IndexOf3, IndexOf4,
        LastIndexOf2, LastIndexOf3, LastIndexOf4,

        // Managed System.String helpers
        StringLength, StringRawData, StringRawDataU8, StringFastAlloc,
        StringEqualsHelper, StringEqualsFoldNoLen, StringCompareOrd2, StringCompareOrd6,
        StringCheckComp, StringOrdOptions, StringTryGetSpan,
        StringIndexOfCharRaw, StringIndexOfCharFold,

        // TextInfo / GlobalizationMode / InvariantModeCasing / SurrogateCasing
        TextInfoToLower, TextInfoToUpper, GlobModeInv, GlobSettingsInv,
        InvToLowerChar, InvToUpperChar, InvToLowerStr, InvToUpperStr,
        InvToUpperSpan, InvToLowerSpan, InvGetScalar,
        InvCompareFold, InvIndexOfFold, InvLastIndexOfFold,
        SurrToUpper, SurrToLower, SurrEqual,

        // Ordinal / CompareInfo
        OrdCompareFold, OrdCompareFoldNonAscii, OrdEqualsFold, OrdEqualsFoldScalar,
        OrdIndexOf, OrdIndexOfFold, OrdLastIndexOfFold,
        CmpInfoLastIndexOf5, CmpInfoLastIndexOf3,

        // CharUnicodeInfo / UnicodeUtility / Utf16Utility / Char / Math / Primitives
        CuiToUpperChar, CuiToUpperUint, CuiToLowerChar, CuiToLowerUint, CuiTableOffset,
        CuiLevel1, CuiLevel2, CuiLevel3, CuiUpperVals, CuiLowerVals,
        UniGetScalar, UniGetSurrogates, UniValidCodePoint,
        Utf16AllU32, Utf16AllU64, Utf16FoldU32, Utf16FoldU64,
        CharIsAscii, CharIsAsciiLetter, CharIsAsciiLower, CharIsBetween,
        CharIsHighSurr, CharIsLowSurr, CharCompareTo,
        MathMin, Int16Eq, Int32IsNeg, DontNegate,

        // Type / RuntimeTypeHandle / TypeHandle
        TypeFromHandle, TypeEq, RuntimeTypeHandleProp,
        RuntimeHandleCtor, RuntimeHandleToIntPtr, RuntimeHandleVal,
        TypeHandleOfStr, TypeHandleCtor, TypeHandleAsMt,

        // ReadOnlySpan / Span / ValueTuple / MemoryExtensions / Buffer / SpanHelpers
        RoCharCtorRef, RoCharCtorRefLen, RoByteCtorPtrLen,
        RoCharItem, RoCharLen, RoCharIsEmpty, RoCharCopyTo, RoCharSlice1, RoCharSlice2,
        SpanCharCtorRefLen, SpanCharItem, SpanCharLen, SpanCharSlice1,
        ValueTupleCtor,
        MemAsSpan1, MemAsSpan2, MemIndexOfChar, MemLastIndexOfChar, MemSeqEqChar,
        BufferMemmoveChar, PackedIsSupported,
        ShIndexOfStr, ShLastIndexOfStr, ShSeqCompareChar,
        ShIndexOfChar, ShNonPackedIndexOfChar,
        ShIndexOfVal1, ShIndexOfVal2, ShNonPackedIndexOfVal,
        ShIndexOfAnyChar, ShIndexOfAnyVal1, ShIndexOfAnyVal2, ShNonPackedIndexOfAnyVal,
        ShLastIndexOfVal1, ShLastIndexOfVal2,

        // ThrowHelper & Argument*Exception helpers
        ArgNullThrowIfNull, ArgNullThrow, ArgRangeThrowIfNeg, ArgRangeThrowNeg,
        ThThrowArgNull, ThThrowArgEx, ThThrowArgRange0, ThThrowArgRange1, ThThrowArgRange2,
        ThThrowCountRange, ThThrowIndexRange, ThThrowDestTooShort,
        ThGetArgRange, ThGetArgEx, ThGetArgName, ThGetResStr,

        // Dynamic SR::get_* call marker (uses Edge::sr_index)
        SrGetterCall,

        // Leaf runtime services & sub-engines
        FastAllocateNative, SpanHelpersMemmove, SpanHelpersSeqEq,
        Vec128Acc, Vec256Acc, Vec512Acc, VecAcc, Sse2Sup,
        BitwiseEqChar, ContainsRefsChar,
        MmGetRefChar, MmGetRefByte,
        UnsafeAsCharByte, UnsafeAsCharShort, UnsafeAsByteShort, UnsafeAsByteUShort,
        UnsafeAsCharIdentity, UnsafeAsRefChar, UnsafeAreSameChar,
        UnsafeAddCharInt, UnsafeAddCharNint, UnsafeAddCharNuint,
        UnsafeAddShortInt, UnsafeAddShortNint, UnsafeAddShortNuint, UnsafeAddUShortNint,
        UnsafeAddByteOffCharNint, UnsafeAddByteOffByteNuint,
        UnsafeReadU16, UnsafeReadI32, UnsafeReadU32, UnsafeReadU64, UnsafeReadNuint,
        SrGetResource, SrFormat3,
        ArgExCtor, ArgNullCtor, ArgRange0Ctor, ArgRange1Ctor, ArgRange2Ctor, ArgRange3Ctor, IndexRangeCtor,

        // Unsupported-branch stubs (verified metadata, status 5 if ever executed)
        StubCultureCurrent, StubCultureCmpInfo, StubCaseCompCulture,
        StubCmpCompare3, StubCmpCompare7, StubCmpPrefix, StubCmpSuffix,
        StubCmpIndexOfChar, StubCmpIndexOfStr, StubTypeEquals,

        Count
    };

    struct Rule {
        Scope owner;
        const char* name;
        uint16_t flags;
        uint16_t impl;
        Tag result;
        std::initializer_list<Tag> args;
        bool managed;
        bool service;
        bool stub;
        bool allow_generic_owner;
    };

    static const Rule& rule(Role role) {
        static const std::array<Rule, Count> table{{
            // 17 System.String roots
            {SString, "ToLowerInvariant", 0x0086, 0x0000, Text, {Text}, true, false, false, false},
            {SString, "ToUpperInvariant", 0x0086, 0x0000, Text, {Text}, true, false, false, false},
            {SString, "Equals", 0x0086, 0x0000, Num, {Text, Text, Num}, true, false, false, false},
            {SString, "Equals", 0x0096, 0x0000, Num, {Text, Text, Num}, true, false, false, false},
            {SString, "Compare", 0x0096, 0x0000, Num, {Text, Text, Num}, true, false, false, false},
            {SString, "Compare", 0x0096, 0x0000, Num, {Text, Num, Text, Num, Num, Num}, true, false, false, false},
            {SString, "StartsWith", 0x0086, 0x0000, Num, {Text, Text, Num}, true, false, false, false},
            {SString, "EndsWith", 0x0086, 0x0000, Num, {Text, Text, Num}, true, false, false, false},
            {SString, "Contains", 0x0086, 0x0000, Num, {Text, Text, Num}, true, false, false, false},
            {SString, "Contains", 0x0086, 0x0000, Num, {Text, Num, Num}, true, false, false, false},
            {SString, "IndexOf", 0x0086, 0x0000, Num, {Text, Num, Num}, true, false, false, false},
            {SString, "IndexOf", 0x0086, 0x0000, Num, {Text, Text, Num}, true, false, false, false},
            {SString, "IndexOf", 0x0086, 0x0000, Num, {Text, Text, Num, Num}, true, false, false, false},
            {SString, "IndexOf", 0x0086, 0x0000, Num, {Text, Text, Num, Num, Num}, true, false, false, false},
            {SString, "LastIndexOf", 0x0086, 0x0000, Num, {Text, Text, Num}, true, false, false, false},
            {SString, "LastIndexOf", 0x0086, 0x0000, Num, {Text, Text, Num, Num}, true, false, false, false},
            {SString, "LastIndexOf", 0x0086, 0x0000, Num, {Text, Text, Num, Num, Num}, true, false, false, false},

            // Managed System.String helpers
            {SString, "get_Length", 0x0886, 0x0000, Num, {Text}, true, false, false, false},
            {SString, "GetRawStringData", 0x0083, 0x0000, CharRef, {Text}, true, false, false, false},
            {SString, "GetRawStringDataAsUInt8", 0x0083, 0x0000, ByteRef, {Text}, true, false, false, false},
            {SString, "FastAllocateString", 0x0093, 0x0000, Text, {NativeCount}, true, false, false, false},
            {SString, "EqualsHelper", 0x0091, 0x0100, Num, {Text, Text}, true, false, false, false},
            {SString, "EqualsOrdinalIgnoreCaseNoLengthCheck", 0x0091, 0x0000, Num, {Text, Text}, true, false, false, false},
            {SString, "CompareOrdinalHelper", 0x0091, 0x0000, Num, {Text, Text}, true, false, false, false},
            {SString, "CompareOrdinalHelper", 0x0091, 0x0100, Num, {Text, Num, Num, Text, Num, Num}, true, false, false, false},
            {SString, "CheckStringComparison", 0x0093, 0x0000, Nil, {Num}, true, false, false, false},
            {SString, "GetCompareOptionsFromOrdinalStringComparison", 0x0091, 0x0000, Num, {Num}, true, false, false, false},
            {SString, "TryGetSpan", 0x0083, 0x0100, Num, {Text, Num, Num, ReadCharSpanAddr}, true, false, false, false},
            {SString, "IndexOf", 0x0086, 0x0000, Num, {Text, Num}, true, false, false, false},
            {SString, "IndexOfCharOrdinalIgnoreCase", 0x0081, 0x0000, Num, {Text, Num}, true, false, false, false},

            // TextInfo / GlobalizationMode / InvariantModeCasing / SurrogateCasing
            {STextInfo, "ToLower", 0x0086, 0x0000, Text, {TextInfoObj, Text}, true, false, false, false},
            {STextInfo, "ToUpper", 0x0086, 0x0000, Text, {TextInfoObj, Text}, true, false, false, false},
            {SGlobMode, "get_Invariant", 0x0893, 0x0000, Num, {}, true, false, false, false},
            {SGlobSettings, "get_Invariant", 0x0893, 0x0000, Num, {}, true, false, false, false},
            {SInvCasing, "ToLower", 0x0093, 0x0100, Num, {Num}, true, false, false, false},
            {SInvCasing, "ToUpper", 0x0093, 0x0100, Num, {Num}, true, false, false, false},
            {SInvCasing, "ToLower", 0x0093, 0x0000, Text, {Text}, true, false, false, false},
            {SInvCasing, "ToUpper", 0x0093, 0x0000, Text, {Text}, true, false, false, false},
            {SInvCasing, "ToUpper", 0x0093, 0x0000, Nil, {ReadCharSpan, WriteCharSpan}, true, false, false, false},
            {SInvCasing, "ToLower", 0x0093, 0x0000, Nil, {ReadCharSpan, WriteCharSpan}, true, false, false, false},
            {SInvCasing, "GetScalar", 0x0091, 0x0100, TupleU32I32, {CharRef, Num, Num}, true, false, false, false},
            {SInvCasing, "CompareStringIgnoreCase", 0x0093, 0x0000, Num, {CharRef, Num, CharRef, Num}, true, false, false, false},
            {SInvCasing, "IndexOfIgnoreCase", 0x0093, 0x0000, Num, {ReadCharSpan, ReadCharSpan}, true, false, false, false},
            {SInvCasing, "LastIndexOfIgnoreCase", 0x0093, 0x0000, Num, {ReadCharSpan, ReadCharSpan}, true, false, false, false},
            {SSurrCasing, "ToUpper", 0x0093, 0x0100, Nil, {Num, Num, CharCellRef, CharCellRef}, true, false, false, false},
            {SSurrCasing, "ToLower", 0x0093, 0x0100, Nil, {Num, Num, CharCellRef, CharCellRef}, true, false, false, false},
            {SSurrCasing, "Equal", 0x0093, 0x0100, Num, {Num, Num, Num, Num}, true, false, false, false},

            // Ordinal / CompareInfo
            {SOrdinal, "CompareStringIgnoreCase", 0x0093, 0x0000, Num, {CharRef, Num, CharRef, Num}, true, false, false, false},
            {SOrdinal, "CompareStringIgnoreCaseNonAscii", 0x0093, 0x0000, Num, {CharRef, Num, CharRef, Num}, true, false, false, false},
            {SOrdinal, "EqualsIgnoreCase", 0x0093, 0x0100, Num, {CharRef, CharRef, Num}, true, false, false, false},
            {SOrdinal, "EqualsIgnoreCase_Scalar", 0x0093, 0x0000, Num, {CharRef, CharRef, Num}, true, false, false, false},
            {SOrdinal, "IndexOf", 0x0093, 0x0000, Num, {Text, Text, Num, Num, Num}, true, false, false, false},
            {SOrdinal, "IndexOfOrdinalIgnoreCase", 0x0093, 0x0000, Num, {ReadCharSpan, ReadCharSpan}, true, false, false, false},
            {SOrdinal, "LastIndexOfOrdinalIgnoreCase", 0x0093, 0x0000, Num, {ReadCharSpan, ReadCharSpan}, true, false, false, false},
            {SCompareInfo, "LastIndexOf", 0x0086, 0x0000, Num, {CompareInfoObj, Text, Text, Num, Num, Num}, true, false, false, false},
            {SCompareInfo, "LastIndexOf", 0x0086, 0x0000, Num, {CompareInfoObj, ReadCharSpan, ReadCharSpan, Num}, true, false, false, false},

            // CharUnicodeInfo / UnicodeUtility / Utf16Utility / Char / Math / Primitives
            {SCharUniInfo, "ToUpper", 0x0093, 0x0100, Num, {Num}, true, false, false, false},
            {SCharUniInfo, "ToUpper", 0x0093, 0x0100, Num, {Num}, true, false, false, false},
            {SCharUniInfo, "ToLower", 0x0093, 0x0100, Num, {Num}, true, false, false, false},
            {SCharUniInfo, "ToLower", 0x0093, 0x0100, Num, {Num}, true, false, false, false},
            {SCharUniInfo, "GetCategoryCasingTableOffsetNoBoundsChecks", 0x0091, 0x0100, NativeCount, {Num}, true, false, false, false},
            {SCharUniInfo, "get_CategoryCasingLevel1Index", 0x0891, 0x0000, ReadByteSpan, {}, true, false, false, false},
            {SCharUniInfo, "get_CategoryCasingLevel2Index", 0x0891, 0x0000, ReadByteSpan, {}, true, false, false, false},
            {SCharUniInfo, "get_CategoryCasingLevel3Index", 0x0891, 0x0000, ReadByteSpan, {}, true, false, false, false},
            {SCharUniInfo, "get_UppercaseValues", 0x0891, 0x0000, ReadByteSpan, {}, true, false, false, false},
            {SCharUniInfo, "get_LowercaseValues", 0x0891, 0x0000, ReadByteSpan, {}, true, false, false, false},
            {SUnicodeUtil, "GetScalarFromUtf16SurrogatePair", 0x0096, 0x0000, Num, {Num, Num}, true, false, false, false},
            {SUnicodeUtil, "GetUtf16SurrogatesFromSupplementaryPlaneScalar", 0x0096, 0x0100, Nil, {Num, CharCellRef, CharCellRef}, true, false, false, false},
            {SUnicodeUtil, "IsValidCodePoint", 0x0096, 0x0100, Num, {Num}, true, false, false, false},
            {SUtf16Util, "AllCharsInUInt32AreAscii", 0x0093, 0x0100, Num, {Num}, true, false, false, false},
            {SUtf16Util, "AllCharsInUInt64AreAscii", 0x0093, 0x0100, Num, {Wide}, true, false, false, false},
            {SUtf16Util, "UInt32OrdinalIgnoreCaseAscii", 0x0093, 0x0100, Num, {Num, Num}, true, false, false, false},
            {SUtf16Util, "UInt64OrdinalIgnoreCaseAscii", 0x0093, 0x0100, Num, {Wide, Wide}, true, false, false, false},
            {SChar, "IsAscii", 0x0096, 0x0000, Num, {Num}, true, false, false, false},
            {SChar, "IsAsciiLetter", 0x0096, 0x0000, Num, {Num}, true, false, false, false},
            {SChar, "IsAsciiLetterLower", 0x0096, 0x0000, Num, {Num}, true, false, false, false},
            {SChar, "IsBetween", 0x0096, 0x0000, Num, {Num, Num, Num}, true, false, false, false},
            {SChar, "IsHighSurrogate", 0x0096, 0x0000, Num, {Num}, true, false, false, false},
            {SChar, "IsLowSurrogate", 0x0096, 0x0000, Num, {Num}, true, false, false, false},
            {SChar, "CompareTo", 0x01e6, 0x0000, Num, {CharRef, Num}, true, false, false, false},
            {SMath, "Min", 0x0096, 0x0000, Num, {Num, Num}, true, false, false, false},
            {SInt16, "System.Numerics.IEqualityOperators<System.Int16,System.Int16,System.Boolean>.op_Equality", 0x0091, 0x0000, Num, {Num, Num}, true, false, false, false},
            {SInt32, "IsNegative", 0x0096, 0x0000, Num, {Num}, true, false, false, false},
            {SDontNegate, "NegateIfNeeded", 0x0096, 0x0000, Num, {Num}, true, false, false, true},

            // Type / RuntimeTypeHandle / TypeHandle
            {SType, "GetTypeFromHandle", 0x0096, 0x0000, TypeObj, {HandleVal}, true, false, false, false},
            {SType, "op_Equality", 0x0896, 0x0000, Num, {TypeObj, TypeObj}, true, false, false, false},
            {SRuntimeType, "get_TypeHandle", 0x08c6, 0x0000, HandleVal, {TypeObj}, true, false, false, false},
            {SRuntimeTypeHandle, ".ctor", 0x1883, 0x0000, Nil, {HandleAddr, TypeObj}, true, false, false, false},
            {SRuntimeTypeHandle, "ToIntPtr", 0x0096, 0x0000, NativeType, {HandleVal}, true, false, false, false},
            {SRuntimeTypeHandle, "get_Value", 0x0886, 0x0000, NativeType, {HandleAddr}, true, false, false, false},
            {STypeHandle, "TypeHandleOf", 0x0096, 0x0100, NativeHandleVal, {}, true, false, false, false},
            {STypeHandle, ".ctor", 0x1886, 0x0100, Nil, {NativeHandleAddr, NativeType}, true, false, false, false},
            {STypeHandle, "AsMethodTable", 0x0086, 0x0100, NativeType, {NativeHandleAddr}, true, false, false, false},

            // ReadOnlySpan / Span / ValueTuple / MemoryExtensions / Buffer / SpanHelpers
            {SRoSpan, ".ctor", 0x1886, 0x0100, Nil, {ReadCharSpanAddr, CharCellRef}, true, false, false, true},
            {SRoSpan, ".ctor", 0x1883, 0x0100, Nil, {ReadCharSpanAddr, CharRef, Num}, true, false, false, true},
            {SRoSpan, ".ctor", 0x1886, 0x0100, Nil, {ReadByteSpanAddr, ByteRef, Num}, true, false, false, true},
            {SRoSpan, "get_Item", 0x0886, 0x0100, CharRef, {ReadCharSpanAddr, Num}, true, false, false, true},
            {SRoSpan, "get_Length", 0x0886, 0x0000, Num, {ReadCharSpanAddr}, true, false, false, true},
            {SRoSpan, "get_IsEmpty", 0x0886, 0x0000, Num, {ReadCharSpanAddr}, true, false, false, true},
            {SRoSpan, "CopyTo", 0x0086, 0x0100, Nil, {ReadCharSpanAddr, WriteCharSpan}, true, false, false, true},
            {SRoSpan, "Slice", 0x0086, 0x0100, ReadCharSpan, {ReadCharSpanAddr, Num}, true, false, false, true},
            {SRoSpan, "Slice", 0x0086, 0x0100, ReadCharSpan, {ReadCharSpanAddr, Num, Num}, true, false, false, true},
            {SSpan, ".ctor", 0x1883, 0x0100, Nil, {WriteCharSpanAddr, CharRef, Num}, true, false, false, true},
            {SSpan, "get_Item", 0x0886, 0x0100, CharRef, {WriteCharSpanAddr, Num}, true, false, false, true},
            {SSpan, "get_Length", 0x0886, 0x0000, Num, {WriteCharSpanAddr}, true, false, false, true},
            {SSpan, "Slice", 0x0086, 0x0100, WriteCharSpan, {WriteCharSpanAddr, Num}, true, false, false, true},
            {SValueTuple2, ".ctor", 0x1886, 0x0000, Nil, {TupleAddr, Num, Num}, true, false, false, true},
            {SMemExt, "AsSpan", 0x0096, 0x0100, ReadCharSpan, {Text}, true, false, false, false},
            {SMemExt, "AsSpan", 0x0096, 0x0100, ReadCharSpan, {Text, Num}, true, false, false, false},
            {SMemExt, "IndexOf", 0x0096, 0x0100, Num, {ReadCharSpan, ReadCharSpan}, true, false, false, false},
            {SMemExt, "LastIndexOf", 0x0096, 0x0100, Num, {ReadCharSpan, ReadCharSpan}, true, false, false, false},
            {SMemExt, "SequenceEqual", 0x0096, 0x0100, Num, {ReadCharSpan, ReadCharSpan}, true, false, false, false},
            {SBuffer, "Memmove", 0x0093, 0x0100, Nil, {CharRef, CharRef, NativeCount}, true, false, false, false},
            {SPackedHelpers, "get_PackedIndexOfIsSupported", 0x0896, 0x0000, Num, {}, true, false, false, false},
            {SSpanHelpers, "IndexOf", 0x0096, 0x0000, Num, {CharRef, Num, CharRef, Num}, true, false, false, false},
            {SSpanHelpers, "LastIndexOf", 0x0096, 0x0000, Num, {CharRef, Num, CharRef, Num}, true, false, false, false},
            {SSpanHelpers, "SequenceCompareTo", 0x0096, 0x0000, Num, {CharRef, Num, CharRef, Num}, true, false, false, false},
            {SSpanHelpers, "IndexOfChar", 0x0093, 0x0100, Num, {CharRef, Num, Num}, true, false, false, false},
            {SSpanHelpers, "NonPackedIndexOfChar", 0x0093, 0x0100, Num, {CharRef, Num, Num}, true, false, false, false},
            {SSpanHelpers, "IndexOfValueType", 0x0093, 0x0100, Num, {ShortRef, Num, Num}, true, false, false, false},
            {SSpanHelpers, "IndexOfValueType", 0x0091, 0x0100, Num, {ShortRef, Num, Num}, true, false, false, false},
            {SSpanHelpers, "NonPackedIndexOfValueType", 0x0093, 0x0000, Num, {ShortRef, Num, Num}, true, false, false, false},
            {SSpanHelpers, "IndexOfAnyChar", 0x0093, 0x0100, Num, {CharRef, Num, Num, Num}, true, false, false, false},
            {SSpanHelpers, "IndexOfAnyValueType", 0x0093, 0x0100, Num, {ShortRef, Num, Num, Num}, true, false, false, false},
            {SSpanHelpers, "IndexOfAnyValueType", 0x0091, 0x0100, Num, {ShortRef, Num, Num, Num}, true, false, false, false},
            {SSpanHelpers, "NonPackedIndexOfAnyValueType", 0x0093, 0x0000, Num, {ShortRef, Num, Num, Num}, true, false, false, false},
            {SSpanHelpers, "LastIndexOfValueType", 0x0093, 0x0100, Num, {ShortRef, Num, Num}, true, false, false, false},
            {SSpanHelpers, "LastIndexOfValueType", 0x0091, 0x0000, Num, {ShortRef, Num, Num}, true, false, false, false},

            // ThrowHelper & Argument*Exception helpers
            {SArgNullEx, "ThrowIfNull", 0x0096, 0x0000, Nil, {Text, Text}, true, false, false, false},
            {SArgNullEx, "Throw", 0x0093, 0x0000, Nil, {Text}, true, false, false, false},
            {SArgRangeEx, "ThrowIfNegative", 0x0096, 0x0000, Nil, {Num, Text}, true, false, false, false},
            {SArgRangeEx, "ThrowNegative", 0x0091, 0x0000, Nil, {Num, Text}, true, false, false, false},
            {SThrowHelper, "ThrowArgumentNullException", 0x0093, 0x0000, Nil, {Num}, true, false, false, false},
            {SThrowHelper, "ThrowArgumentException", 0x0093, 0x0000, Nil, {Num, Num}, true, false, false, false},
            {SThrowHelper, "ThrowArgumentOutOfRangeException", 0x0093, 0x0000, Nil, {}, true, false, false, false},
            {SThrowHelper, "ThrowArgumentOutOfRangeException", 0x0093, 0x0000, Nil, {Num}, true, false, false, false},
            {SThrowHelper, "ThrowArgumentOutOfRangeException", 0x0093, 0x0000, Nil, {Num, Num}, true, false, false, false},
            {SThrowHelper, "ThrowCountArgumentOutOfRange_ArgumentOutOfRange_Count", 0x0093, 0x0000, Nil, {}, true, false, false, false},
            {SThrowHelper, "ThrowIndexOutOfRangeException", 0x0093, 0x0000, Nil, {}, true, false, false, false},
            {SThrowHelper, "ThrowArgumentException_DestinationTooShort", 0x0093, 0x0000, Nil, {}, true, false, false, false},
            {SThrowHelper, "GetArgumentOutOfRangeException", 0x0091, 0x0000, ExceptionObj, {Num, Num}, true, false, false, false},
            {SThrowHelper, "GetArgumentException", 0x0091, 0x0000, ExceptionObj, {Num, Num}, true, false, false, false},
            {SThrowHelper, "GetArgumentName", 0x0091, 0x0000, Text, {Num}, true, false, false, false},
            {SThrowHelper, "GetResourceString", 0x0091, 0x0000, Text, {Num}, true, false, false, false},

            // Dynamic SR::get_* call marker
            {SSR, "", 0x0893, 0x0000, Text, {}, true, false, false, false},

            // Leaf services & sub-engines
            {SString, "FastAllocateString", 0x0093, 0x1000, Text, {NativeType, NativeCount}, false, true, false, false},
            {SSpanHelpers, "Memmove", 0x0093, 0x0000, Nil, {ByteRef, ByteRef, NativeCount}, false, false, false, false},
            {SSpanHelpers, "SequenceEqual", 0x0096, 0x0000, Num, {ByteRef, ByteRef, NativeCount}, false, false, false, false},
            {SVec128, "get_IsHardwareAccelerated", 0x0896, 0x0000, Num, {}, false, true, false, false},
            {SVec256, "get_IsHardwareAccelerated", 0x0896, 0x0000, Num, {}, false, true, false, false},
            {SVec512, "get_IsHardwareAccelerated", 0x0896, 0x0000, Num, {}, false, true, false, false},
            {SVector, "get_IsHardwareAccelerated", 0x0896, 0x0000, Num, {}, false, true, false, false},
            {SSse2, "get_IsSupported", 0x0896, 0x0000, Num, {}, false, true, false, false},
            {SRuntimeHelpers, "IsBitwiseEquatable", 0x0093, 0x0000, Num, {}, false, true, false, false},
            {SRuntimeHelpers, "IsReferenceOrContainsReferences", 0x0096, 0x0000, Num, {}, false, true, false, false},
            {SMemMarshal, "GetReference", 0x0096, 0x0000, CharRef, {ReadCharSpan}, false, true, false, false},
            {SMemMarshal, "GetReference", 0x0096, 0x0000, ByteRef, {ReadByteSpan}, false, true, false, false},
            {SUnsafe, "As", 0x0096, 0x0100, ByteRef, {CharRef}, false, true, false, false},
            {SUnsafe, "As", 0x0096, 0x0100, ShortRef, {CharRef}, false, true, false, false},
            {SUnsafe, "As", 0x0096, 0x0100, ShortRef, {ByteRef}, false, true, false, false},
            {SUnsafe, "As", 0x0096, 0x0100, UShortRef, {ByteRef}, false, true, false, false},
            {SUnsafe, "As", 0x0096, 0x0100, CharRef, {CharRef}, false, true, false, false},
            {SUnsafe, "AsRef", 0x0096, 0x0100, CharRef, {CharCellRef}, false, true, false, false},
            {SUnsafe, "AreSame", 0x0096, 0x0100, Num, {CharRef, CharRef}, false, true, false, false},
            {SUnsafe, "Add", 0x0096, 0x0100, CharRef, {CharRef, Num}, false, true, false, false},
            {SUnsafe, "Add", 0x0096, 0x0100, CharRef, {CharRef, NativeCount}, false, true, false, false},
            {SUnsafe, "Add", 0x0096, 0x0100, CharRef, {CharRef, NativeCount}, false, true, false, false},
            {SUnsafe, "Add", 0x0096, 0x0100, ShortRef, {ShortRef, Num}, false, true, false, false},
            {SUnsafe, "Add", 0x0096, 0x0100, ShortRef, {ShortRef, NativeCount}, false, true, false, false},
            {SUnsafe, "Add", 0x0096, 0x0100, ShortRef, {ShortRef, NativeCount}, false, true, false, false},
            {SUnsafe, "Add", 0x0096, 0x0100, UShortRef, {UShortRef, NativeCount}, false, true, false, false},
            {SUnsafe, "AddByteOffset", 0x0096, 0x0100, CharRef, {CharRef, NativeCount}, false, true, false, false},
            {SUnsafe, "AddByteOffset", 0x0096, 0x0100, ByteRef, {ByteRef, NativeCount}, false, true, false, false},
            {SUnsafe, "ReadUnaligned", 0x0096, 0x0100, Num, {ByteRef}, false, true, false, false},
            {SUnsafe, "ReadUnaligned", 0x0096, 0x0100, Num, {ByteRef}, false, true, false, false},
            {SUnsafe, "ReadUnaligned", 0x0096, 0x0100, Num, {ByteRef}, false, true, false, false},
            {SUnsafe, "ReadUnaligned", 0x0096, 0x0100, Wide, {ByteRef}, false, true, false, false},
            {SUnsafe, "ReadUnaligned", 0x0096, 0x0100, NativeCount, {ByteRef}, false, true, false, false},
            {SSR, "GetResourceString", 0x0093, 0x0000, Text, {Text}, false, true, false, false},
            {SSR, "Format", 0x0093, 0x0000, Text, {Text, Text, BoxedInt}, false, true, false, false},
            {SArgEx, ".ctor", 0x1886, 0x0000, Nil, {Text, Text}, false, true, false, false},
            {SArgNullEx, ".ctor", 0x1886, 0x0000, Nil, {Text}, false, true, false, false},
            {SArgRangeEx, ".ctor", 0x1886, 0x0000, Nil, {}, false, true, false, false},
            {SArgRangeEx, ".ctor", 0x1886, 0x0000, Nil, {Text}, false, true, false, false},
            {SArgRangeEx, ".ctor", 0x1886, 0x0000, Nil, {Text, Text}, false, true, false, false},
            {SArgRangeEx, ".ctor", 0x1886, 0x0000, Nil, {Text, BoxedInt, Text}, false, true, false, false},
            {SIndexRangeEx, ".ctor", 0x1886, 0x0000, Nil, {}, false, true, false, false},

            // Unsupported-branch stubs (culture-aware modes 0..3; status 5 at runtime if reached)
            {SCultureInfo, "get_CurrentCulture", 0x0896, 0x0000, CultureInfoObj, {}, false, false, true, false},
            {SCultureInfo, "get_CompareInfo", 0x09c6, 0x0000, CompareInfoObj, {CultureInfoObj}, false, false, true, false},
            {SString, "GetCaseCompareOfComparisonCulture", 0x0093, 0x0000, Num, {Num}, false, false, true, false},
            {SCompareInfo, "Compare", 0x0086, 0x0000, Num, {CompareInfoObj, Text, Text, Num}, false, false, true, false},
            {SCompareInfo, "Compare", 0x0086, 0x0000, Num, {CompareInfoObj, Text, Num, Num, Text, Num, Num, Num}, false, false, true, false},
            {SCompareInfo, "IsPrefix", 0x0086, 0x0000, Num, {CompareInfoObj, Text, Text, Num}, false, false, true, false},
            {SCompareInfo, "IsSuffix", 0x0086, 0x0000, Num, {CompareInfoObj, Text, Text, Num}, false, false, true, false},
            {SCompareInfo, "IndexOf", 0x0086, 0x0000, Num, {CompareInfoObj, Text, Num, Num}, false, false, true, false},
            {SCompareInfo, "IndexOf", 0x0086, 0x0000, Num, {CompareInfoObj, Text, Text, Num, Num, Num}, false, false, true, false},
            {SType, "Equals", 0x01c6, 0x0000, Num, {TypeObj, TypeObj}, false, false, true, false},
        }};
        return table[role];
    }

    static bool is_zero_intrinsic(Role r) {
        return r == Vec128Acc || r == Vec256Acc || r == Vec512Acc || r == VecAcc || r == Sse2Sup ||
               r == ContainsRefsChar;
    }

    static bool is_one_intrinsic(Role r) {
        return r == BitwiseEqChar;
    }

    static bool is_managed(Role r) { return rule(r).managed; }
    static bool is_service(Role r) { return rule(r).service; }
    static bool is_stub(Role r) { return rule(r).stub; }

    struct Edge {
        Role target = Count;
        FieldKind field = NoField;
        uint32_t token = 0;
        uint32_t sr_index = UINT32_MAX;
        std::u16string literal;
    };

    struct Body {
        Function fn{};
        std::vector<Edge> edges;
        std::vector<uint8_t> reachable;
    };

    const Module& core;
    Role root = Count;
    size_t total_bytes = 0;
    uint32_t string_type_token = 0;
    uint32_t int16_type_token = 0;
    uint32_t byte_type_token = 0;
    uint32_t runtime_type_token = 0;
    std::array<uint32_t, SScopeCount> scopes{};
    std::array<Body, Count> bodies{};
    std::array<bool, Count> active{};
    std::vector<Body> sr_bodies{};
    std::map<uint32_t, uint32_t> sr_index_by_token{};
    std::array<std::vector<uint8_t>, 5> uni_tables{};
    std::unique_ptr<LinkedByteMove> move{};
    std::unique_ptr<LinkedSpanOrder> equal{};

    explicit Program(const Module& module, uint32_t declaration);
    struct Binder;
    struct Execution;
};

LinkedStringCasing::LinkedStringCasing(const Module& core, uint32_t declaration)
    : program_(std::make_shared<Program>(core, declaration)) {}

const Method& LinkedStringCasing::target() const {
    return *program_->bodies[program_->root].fn.method;
}

const Image& LinkedStringCasing::image() const {
    return program_->core.image;
}

size_t LinkedStringCasing::bytes() const {
    return program_->total_bytes;
}

bool LinkedStringCasing::returns_string() const {
    return program_->root == Program::ToLowerInv || program_->root == Program::ToUpperInv;
}

bool LinkedStringCasing::is_instance() const {
    const auto r = program_->root;
    return r != Program::EqualsStat && r != Program::Compare3 && r != Program::Compare6;
}

uint8_t LinkedStringCasing::parameter_count() const {
    return static_cast<uint8_t>(target().parameter_count);
}
