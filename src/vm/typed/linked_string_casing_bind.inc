// Metadata-driven CoreLib IL binder for LinkedStringCasing.
// Resolves all CoreLib scopes, MethodDefs, MemberRefs, MethodSpecs, FieldRVAs,
// InterfaceImpl/MethodImpl mappings, and dead-arm proofs strictly from metadata.

struct LinkedStringCasing::Program::Binder {
    static constexpr uint32_t rid_mask = 0x00ffffffu;

    class Slots {
    public:
        Slots(const Module& module, metadata::FileRange range)
            : bytes_(module.image.bytes, range), pos_(range.offset), end_(range.offset + range.size) {}

        bool take(std::initializer_list<uint8_t> tags) {
            if (tags.size() > end_ - pos_) return false;
            auto next = pos_;
            for (const auto tag : tags) {
                if (bytes_.read8(next++) != tag) return false;
            }
            pos_ = next;
            return true;
        }

        bool end() const { return pos_ == end_; }

        uint32_t definition() {
            const auto coded = metadata::accessor::compressed(bytes_, pos_);
            const auto rid = coded >> 2;
            return (coded & 3u) || !rid || rid > rid_mask ? 0u : 0x02000000u | rid;
        }

    private:
        metadata::ByteReader bytes_;
        size_t pos_;
        size_t end_;
    };

    static bool named(const Module& module, uint32_t token, std::string_view ns, std::string_view name) {
        const auto& tb = module.tables;
        const auto row = token & rid_mask;
        return (token >> 24) == 2 && row && row <= tb.count(2) &&
               tb.string(tb.get(2, row, 1)) == name && tb.string(tb.get(2, row, 2)) == ns;
    }

    Program& plan;
    const Module& core;
    const metadata::Tables& t;
    std::array<bool, Count> queued{};
    std::vector<Role> work{};

    static void fail(int32_t status, const char* reason) {
        throw ParseError{status, 0, reason};
    }

    static bool is_exact_type(const Module& m, uint32_t td, std::string_view ns, std::string_view nm,
                              uint32_t attr, std::string_view base_ns, std::string_view base_nm,
                              uint32_t enclosing = 0) {
        const auto it = m.classes.find(td);
        if (it == m.classes.end() || !named(m, td, ns, nm)) return false;
        const auto& cls = it->second;
        if (cls.attributes != attr || cls.enclosing != enclosing) return false;
        if (base_nm.empty()) return cls.base == 0;
        return named(m, cls.base, base_ns, base_nm);
    }

    void resolve_scopes() {
        auto& sc = plan.scopes;
        sc.fill(0);
        auto find_top = [&](std::string_view ns, std::string_view nm, uint32_t attr,
                            std::string_view base_nm, bool generic = false,
                            std::string_view base_ns = "System") -> uint32_t {
            for (const auto& [tok, cls] : core.classes) {
                if (cls.enclosing || cls.generic != generic) continue;
                if (is_exact_type(core, tok, ns, nm, attr, base_ns, base_nm, 0)) return tok;
            }
            fail(5, "missing CoreLib type for string casing");
            return 0;
        };
        auto find_nested = [&](uint32_t enc, std::string_view nm, uint32_t attr,
                               std::string_view base_nm, bool generic = false,
                               std::string_view base_ns = "System") -> uint32_t {
            for (const auto& [tok, cls] : core.classes) {
                if (cls.enclosing != enc || cls.generic != generic) continue;
                if (is_exact_type(core, tok, "", nm, attr, base_ns, base_nm, enc)) return tok;
            }
            fail(5, "missing nested CoreLib type for string casing");
            return 0;
        };

        sc[SObject] = find_top("System", "Object", 0x102001u, "");
        sc[SValueType] = find_top("System", "ValueType", 0x102081u, "Object");
        sc[SEnum] = find_top("System", "Enum", 0x102081u, "ValueType");
        sc[SString] = find_top("System", "String", 0x102101u, "Object");
        sc[SChar] = find_top("System", "Char", 0x102109u, "ValueType");
        sc[SByte] = find_top("System", "Byte", 0x102109u, "ValueType");
        sc[SInt16] = find_top("System", "Int16", 0x102109u, "ValueType");
        sc[SInt32] = find_top("System", "Int32", 0x102109u, "ValueType");
        sc[SIntPtr] = find_top("System", "IntPtr", 0x102109u, "ValueType");
        sc[SMath] = find_top("System", "Math", 0x100181u, "Object");
        sc[SType] = find_top("System", "Type", 0x100081u, "MemberInfo", false, "System.Reflection");
        sc[SRuntimeType] = find_top("System", "RuntimeType", 0x100100u, "TypeInfo", false, "System.Reflection");
        sc[SRuntimeTypeHandle] = find_top("System", "RuntimeTypeHandle", 0x100109u, "ValueType");
        sc[SBitConverter] = find_top("System", "BitConverter", 0x100181u, "Object");
        sc[SRoSpan] = find_top("System", "ReadOnlySpan`1", 0x100109u, "ValueType", true);
        sc[SSpan] = find_top("System", "Span`1", 0x100109u, "ValueType", true);
        sc[SValueTuple2] = find_top("System", "ValueTuple`2", 0x102101u, "ValueType", true);
        sc[SBuffer] = find_top("System", "Buffer", 0x100181u, "Object");
        sc[SSpanHelpers] = find_top("System", "SpanHelpers", 0x100180u, "Object");
        sc[SDontNegate] = find_nested(sc[SSpanHelpers], "DontNegate`1", 0x10010du, "ValueType", true);
        sc[SINegator] = find_nested(sc[SSpanHelpers], "INegator`1", 0x1000a5u, "", true);
        sc[SPackedHelpers] = find_top("System", "PackedSpanHelpers", 0x100180u, "Object");
        sc[SMemExt] = find_top("System", "MemoryExtensions", 0x100181u, "Object");
        sc[SSR] = find_top("System", "SR", 0x100180u, "Object");
        sc[SThrowHelper] = find_top("System", "ThrowHelper", 0x100180u, "Object");
        sc[SStringComparison] = find_top("System", "StringComparison", 0x000101u, "Enum");
        sc[SExcArg] = find_top("System", "ExceptionArgument", 0x000100u, "Enum");
        sc[SExcRes] = find_top("System", "ExceptionResource", 0x000100u, "Enum");
        sc[SArgEx] = find_top("System", "ArgumentException", 0x102001u, "SystemException");
        sc[SArgNullEx] = find_top("System", "ArgumentNullException", 0x102001u, "ArgumentException");
        sc[SArgRangeEx] = find_top("System", "ArgumentOutOfRangeException", 0x102001u, "ArgumentException");
        sc[SIndexRangeEx] = find_top("System", "IndexOutOfRangeException", 0x102101u, "SystemException");
        sc[STextInfo] = find_top("System.Globalization", "TextInfo", 0x100101u, "Object");
        sc[SGlobMode] = find_top("System.Globalization", "GlobalizationMode", 0x100180u, "Object");
        sc[SGlobSettings] = find_nested(sc[SGlobMode], "Settings", 0x100183u, "Object");
        sc[SInvCasing] = find_top("System.Globalization", "InvariantModeCasing", 0x100180u, "Object");
        sc[SSurrCasing] = find_top("System.Globalization", "SurrogateCasing", 0x100180u, "Object");
        sc[SOrdinal] = find_top("System.Globalization", "Ordinal", 0x100180u, "Object");
        sc[SCharUniInfo] = find_top("System.Globalization", "CharUnicodeInfo", 0x100181u, "Object");
        sc[SCompareInfo] = find_top("System.Globalization", "CompareInfo", 0x102101u, "Object");
        sc[SCompareOptions] = find_top("System.Globalization", "CompareOptions", 0x000101u, "Enum");
        sc[SCultureInfo] = find_top("System.Globalization", "CultureInfo", 0x100001u, "Object");
        sc[SUnicodeUtil] = find_top("System.Text", "UnicodeUtility", 0x100180u, "Object");
        sc[SUtf16Util] = find_top("System.Text.Unicode", "Utf16Utility", 0x100180u, "Object");
        sc[SUnsafe] = find_top("System.Runtime.CompilerServices", "Unsafe", 0x100181u, "Object");
        sc[SRuntimeHelpers] = find_top("System.Runtime.CompilerServices", "RuntimeHelpers", 0x100181u, "Object");
        sc[STypeHandle] = find_top("System.Runtime.CompilerServices", "TypeHandle", 0x100108u, "ValueType");
        sc[SMemMarshal] = find_top("System.Runtime.InteropServices", "MemoryMarshal", 0x100181u, "Object");
        sc[SVector] = find_top("System.Numerics", "Vector", 0x100181u, "Object");
        sc[SNumBase] = find_top("System.Numerics", "INumberBase`1", 0x1000a1u, "", true);
        sc[SEqOps] = find_top("System.Numerics", "IEqualityOperators`3", 0x1000a1u, "", true);
        sc[SVec128] = find_top("System.Runtime.Intrinsics", "Vector128", 0x100181u, "Object");
        sc[SVec256] = find_top("System.Runtime.Intrinsics", "Vector256", 0x100181u, "Object");
        sc[SVec512] = find_top("System.Runtime.Intrinsics", "Vector512", 0x100181u, "Object");
        sc[SSse2] = find_top("System.Runtime.Intrinsics.X86", "Sse2", 0x100081u, "Sse", false, "System.Runtime.Intrinsics.X86");
        sc[SPrivateDetails] = find_top("", "<PrivateImplementationDetails>", 0x100100u, "Object");

        plan.string_type_token = sc[SString];
        plan.int16_type_token = sc[SInt16];
        plan.byte_type_token = sc[SByte];
        plan.runtime_type_token = sc[SRuntimeType];
    }

    uint32_t owner_of(uint32_t member_tok) const {
        const auto it = core.owners.find(member_tok);
        if (it == core.owners.end()) fail(3, "missing CoreLib member owner");
        return it->second;
    }

    const Method& method_def(uint32_t tok) const {
        const auto row = tok & rid_mask;
        if ((tok >> 24) != 6 || !row || row > core.image.methods.size())
            fail(3, "invalid CoreLib MethodDef");
        return core.image.methods[row - 1];
    }

    bool match_generic_inst(Slots& sig, uint8_t kind, uint32_t td, uint8_t arity,
                            std::initializer_list<uint8_t> args) const {
        if (!sig.take({0x15, kind}) || sig.definition() != td || !sig.take({arity})) return false;
        for (const auto a : args) {
            if (!sig.take({a})) return false;
        }
        return true;
    }

    bool is_ro_span(Slots& sig, uint8_t elem) const {
        return match_generic_inst(sig, 0x11, plan.scopes[SRoSpan], 1, {elem});
    }

    bool is_span(Slots& sig, uint8_t elem) const {
        return match_generic_inst(sig, 0x11, plan.scopes[SSpan], 1, {elem});
    }

    bool is_val_type(Slots& sig, Scope sc) const {
        return sig.take({0x11}) && sig.definition() == plan.scopes[sc];
    }

    bool is_cls_type(Slots& sig, Scope sc) const {
        return sig.take({0x12}) && sig.definition() == plan.scopes[sc];
    }

    bool match_sig(Role role, const Method& m) const {
        Slots sig(core, {m.signature_offset, m.signature_size});
        switch (role) {
        case ToLowerInv: case ToUpperInv:
            return sig.take({0x20, 0, 0x0e}) && sig.end();
        case EqualsInst:
            return sig.take({0x20, 2, 2, 0x0e}) && is_val_type(sig, SStringComparison) && sig.end();
        case EqualsStat:
            return sig.take({0x00, 3, 2, 0x0e, 0x0e}) && is_val_type(sig, SStringComparison) && sig.end();
        case Compare3:
            return sig.take({0x00, 3, 8, 0x0e, 0x0e}) && is_val_type(sig, SStringComparison) && sig.end();
        case Compare6:
            return sig.take({0x00, 6, 8, 0x0e, 8, 0x0e, 8, 8}) && is_val_type(sig, SStringComparison) && sig.end();
        case StartsWith: case EndsWith: case ContainsStr:
            return sig.take({0x20, 2, 2, 0x0e}) && is_val_type(sig, SStringComparison) && sig.end();
        case ContainsChar:
            return sig.take({0x20, 2, 2, 3}) && is_val_type(sig, SStringComparison) && sig.end();
        case IndexOfChar:
            return sig.take({0x20, 2, 8, 3}) && is_val_type(sig, SStringComparison) && sig.end();
        case IndexOf2: case LastIndexOf2:
            return sig.take({0x20, 2, 8, 0x0e}) && is_val_type(sig, SStringComparison) && sig.end();
        case IndexOf3: case LastIndexOf3:
            return sig.take({0x20, 3, 8, 0x0e, 8}) && is_val_type(sig, SStringComparison) && sig.end();
        case IndexOf4: case LastIndexOf4:
            return sig.take({0x20, 4, 8, 0x0e, 8, 8}) && is_val_type(sig, SStringComparison) && sig.end();

        case StringLength: return sig.take({0x20, 0, 8}) && sig.end();
        case StringRawData: return sig.take({0x20, 0, 0x10, 3}) && sig.end();
        case StringRawDataU8: return sig.take({0x20, 0, 0x10, 5}) && sig.end();
        case StringFastAlloc: return sig.take({0x00, 1, 0x0e, 0x18}) && sig.end();
        case StringEqualsHelper: case StringEqualsFoldNoLen:
            return sig.take({0x00, 2, 2, 0x0e, 0x0e}) && sig.end();
        case StringCompareOrd2: return sig.take({0x00, 2, 8, 0x0e, 0x0e}) && sig.end();
        case StringCompareOrd6: return sig.take({0x00, 6, 8, 0x0e, 8, 8, 0x0e, 8, 8}) && sig.end();
        case StringCheckComp: return sig.take({0x00, 1, 1}) && is_val_type(sig, SStringComparison) && sig.end();
        case StringOrdOptions:
            return sig.take({0x00, 1}) && is_val_type(sig, SCompareOptions) &&
                   is_val_type(sig, SStringComparison) && sig.end();
        case StringTryGetSpan:
            return sig.take({0x20, 3, 2, 8, 8, 0x10}) && is_ro_span(sig, 3) && sig.end();
        case StringIndexOfCharRaw: case StringIndexOfCharFold:
            return sig.take({0x20, 1, 8, 3}) && sig.end();

        case TextInfoToLower: case TextInfoToUpper:
            return sig.take({0x20, 1, 0x0e, 0x0e}) && sig.end();
        case GlobModeInv: case GlobSettingsInv: case PackedIsSupported:
        case Vec128Acc: case Vec256Acc: case Vec512Acc: case VecAcc: case Sse2Sup:
            return sig.take({0x00, 0, 2}) && sig.end();
        case InvToLowerChar: case InvToUpperChar:
        case CuiToUpperChar: case CuiToLowerChar:
            return sig.take({0x00, 1, 3, 3}) && sig.end();
        case InvToLowerStr: case InvToUpperStr:
            return sig.take({0x00, 1, 0x0e, 0x0e}) && sig.end();
        case InvToUpperSpan: case InvToLowerSpan:
            return sig.take({0x00, 2, 1}) && is_ro_span(sig, 3) && is_span(sig, 3) && sig.end();
        case InvGetScalar:
            return sig.take({0x00, 3}) &&
                   match_generic_inst(sig, 0x11, plan.scopes[SValueTuple2], 2, {9, 8}) &&
                   sig.take({0x10, 3, 8, 8}) && sig.end();
        case InvCompareFold: case OrdCompareFold: case OrdCompareFoldNonAscii:
        case ShIndexOfStr: case ShLastIndexOfStr: case ShSeqCompareChar:
            return sig.take({0x00, 4, 8, 0x10, 3, 8, 0x10, 3, 8}) && sig.end();
        case InvIndexOfFold: case InvLastIndexOfFold:
        case OrdIndexOfFold: case OrdLastIndexOfFold:
            return sig.take({0x00, 2, 8}) && is_ro_span(sig, 3) && is_ro_span(sig, 3) && sig.end();
        case SurrToUpper: case SurrToLower:
            return sig.take({0x00, 4, 1, 3, 3, 0x10, 3, 0x10, 3}) && sig.end();
        case SurrEqual:
            return sig.take({0x00, 4, 2, 3, 3, 3, 3}) && sig.end();

        case OrdEqualsFold: case OrdEqualsFoldScalar:
            return sig.take({0x00, 3, 2, 0x10, 3, 0x10, 3, 8}) && sig.end();
        case OrdIndexOf:
            return sig.take({0x00, 5, 8, 0x0e, 0x0e, 8, 8, 2}) && sig.end();
        case CmpInfoLastIndexOf5:
            return sig.take({0x20, 5, 8, 0x0e, 0x0e, 8, 8}) && is_val_type(sig, SCompareOptions) && sig.end();
        case CmpInfoLastIndexOf3:
            return sig.take({0x20, 3, 8}) && is_ro_span(sig, 3) && is_ro_span(sig, 3) &&
                   is_val_type(sig, SCompareOptions) && sig.end();

        case CuiToUpperUint: case CuiToLowerUint:
            return sig.take({0x00, 1, 9, 9}) && sig.end();
        case CuiTableOffset:
            return sig.take({0x00, 1, 0x19, 9}) && sig.end();
        case CuiLevel1: case CuiLevel2: case CuiLevel3: case CuiUpperVals: case CuiLowerVals:
            return sig.take({0x00, 0}) && is_ro_span(sig, 5) && sig.end();
        case UniGetScalar: return sig.take({0x00, 2, 9, 9, 9}) && sig.end();
        case UniGetSurrogates: return sig.take({0x00, 3, 1, 9, 0x10, 3, 0x10, 3}) && sig.end();
        case UniValidCodePoint: case Utf16AllU32: return sig.take({0x00, 1, 2, 9}) && sig.end();
        case Utf16AllU64: return sig.take({0x00, 1, 2, 0x0b}) && sig.end();
        case Utf16FoldU32: return sig.take({0x00, 2, 2, 9, 9}) && sig.end();
        case Utf16FoldU64: return sig.take({0x00, 2, 2, 0x0b, 0x0b}) && sig.end();
        case CharIsAscii: case CharIsAsciiLetter: case CharIsAsciiLower:
        case CharIsHighSurr: case CharIsLowSurr:
            return sig.take({0x00, 1, 2, 3}) && sig.end();
        case CharIsBetween: return sig.take({0x00, 3, 2, 3, 3, 3}) && sig.end();
        case CharCompareTo: return sig.take({0x20, 1, 8, 3}) && sig.end();
        case MathMin: return sig.take({0x00, 2, 8, 8, 8}) && sig.end();
        case Int16Eq: return sig.take({0x00, 2, 2, 6, 6}) && sig.end();
        case Int32IsNeg: return sig.take({0x00, 1, 2, 8}) && sig.end();
        case DontNegate: return sig.take({0x00, 1, 2, 2}) && sig.end();

        case TypeFromHandle:
            return sig.take({0x00, 1}) && is_cls_type(sig, SType) && is_val_type(sig, SRuntimeTypeHandle) && sig.end();
        case TypeEq:
            return sig.take({0x00, 2, 2}) && is_cls_type(sig, SType) && is_cls_type(sig, SType) && sig.end();
        case RuntimeTypeHandleProp:
            return sig.take({0x20, 0}) && is_val_type(sig, SRuntimeTypeHandle) && sig.end();
        case RuntimeHandleCtor:
            return sig.take({0x20, 1, 1}) && is_cls_type(sig, SRuntimeType) && sig.end();
        case RuntimeHandleToIntPtr:
            return sig.take({0x00, 1, 0x18}) && is_val_type(sig, SRuntimeTypeHandle) && sig.end();
        case RuntimeHandleVal:
            return sig.take({0x20, 0, 0x18}) && sig.end();
        case TypeHandleOfStr:
            return sig.take({0x10, 1, 0}) && is_val_type(sig, STypeHandle) && sig.end();
        case TypeHandleCtor:
            return sig.take({0x20, 1, 1, 0x0f, 1}) && sig.end();
        case TypeHandleAsMt:
            return sig.take({0x20, 0, 0x0f, 0x11}) && sig.definition() != 0 && sig.end();

        case RoCharCtorRef:
            return sig.take({0x20, 1, 1, 0x10, 0x13, 0}) && sig.end();
        case RoCharCtorRefLen: case SpanCharCtorRefLen:
            return sig.take({0x20, 2, 1, 0x10, 0x13, 0, 8}) && sig.end();
        case RoByteCtorPtrLen:
            return sig.take({0x20, 2, 1, 0x0f, 1, 8}) && sig.end();
        case RoCharItem:
            return sig.take({0x20, 1, 0x1f}) && sig.definition() != 0 && sig.take({0x10, 0x13, 0, 8}) && sig.end();
        case SpanCharItem:
            return sig.take({0x20, 1, 0x10, 0x13, 0, 8}) && sig.end();
        case RoCharLen: case SpanCharLen:
            return sig.take({0x20, 0, 8}) && sig.end();
        case RoCharIsEmpty:
            return sig.take({0x20, 0, 2}) && sig.end();
        case RoCharCopyTo:
            return sig.take({0x20, 1, 1, 0x15, 0x11}) && sig.definition() == plan.scopes[SSpan] &&
                   sig.take({1, 0x13, 0}) && sig.end();
        case RoCharSlice1:
            return sig.take({0x20, 1, 0x15, 0x11}) && sig.definition() == plan.scopes[SRoSpan] &&
                   sig.take({1, 0x13, 0, 8}) && sig.end();
        case RoCharSlice2:
            return sig.take({0x20, 2, 0x15, 0x11}) && sig.definition() == plan.scopes[SRoSpan] &&
                   sig.take({1, 0x13, 0, 8, 8}) && sig.end();
        case SpanCharSlice1:
            return sig.take({0x20, 1, 0x15, 0x11}) && sig.definition() == plan.scopes[SSpan] &&
                   sig.take({1, 0x13, 0, 8}) && sig.end();
        case ValueTupleCtor:
            return sig.take({0x20, 2, 1, 0x13, 0, 0x13, 1}) && sig.end();

        case MemAsSpan1:
            return sig.take({0x00, 1}) && is_ro_span(sig, 3) && sig.take({0x0e}) && sig.end();
        case MemAsSpan2:
            return sig.take({0x00, 2}) && is_ro_span(sig, 3) && sig.take({0x0e, 8}) && sig.end();
        case MemIndexOfChar: case MemLastIndexOfChar:
            return sig.take({0x10, 1, 2, 8}) &&
                   match_generic_inst(sig, 0x11, plan.scopes[SRoSpan], 1, {0x1e, 0}) &&
                   match_generic_inst(sig, 0x11, plan.scopes[SRoSpan], 1, {0x1e, 0}) && sig.end();
        case MemSeqEqChar:
            return sig.take({0x10, 1, 2, 2}) &&
                   match_generic_inst(sig, 0x11, plan.scopes[SRoSpan], 1, {0x1e, 0}) &&
                   match_generic_inst(sig, 0x11, plan.scopes[SRoSpan], 1, {0x1e, 0}) && sig.end();
        case BufferMemmoveChar:
            return sig.take({0x10, 1, 3, 1, 0x10, 0x1e, 0, 0x10, 0x1e, 0, 0x19}) && sig.end();
        case ShIndexOfChar: case ShNonPackedIndexOfChar:
            return sig.take({0x00, 3, 8, 0x10, 3, 3, 8}) && sig.end();
        case ShIndexOfVal1: case ShLastIndexOfVal1:
            return sig.take({0x10, 1, 3, 8, 0x10, 0x1e, 0, 0x1e, 0, 8}) && sig.end();
        case ShIndexOfVal2: case ShNonPackedIndexOfVal: case ShLastIndexOfVal2:
            return sig.take({0x10, 2, 3, 8, 0x10, 0x1e, 0, 0x1e, 0, 8}) && sig.end();
        case ShIndexOfAnyChar:
            return sig.take({0x00, 4, 8, 0x10, 3, 3, 3, 8}) && sig.end();
        case ShIndexOfAnyVal1:
            return sig.take({0x10, 1, 4, 8, 0x10, 0x1e, 0, 0x1e, 0, 0x1e, 0, 8}) && sig.end();
        case ShIndexOfAnyVal2: case ShNonPackedIndexOfAnyVal:
            return sig.take({0x10, 2, 4, 8, 0x10, 0x1e, 0, 0x1e, 0, 0x1e, 0, 8}) && sig.end();

        case ArgNullThrowIfNull: return sig.take({0x00, 2, 1, 0x1c, 0x0e}) && sig.end();
        case ArgNullThrow: return sig.take({0x00, 1, 1, 0x0e}) && sig.end();
        case ArgRangeThrowIfNeg: case ArgRangeThrowNeg:
            return sig.take({0x10, 1, 2, 1, 0x1e, 0, 0x0e}) && sig.end();
        case ThThrowArgNull: case ThThrowArgRange1:
            return sig.take({0x00, 1, 1}) && is_val_type(sig, SExcArg) && sig.end();
        case ThThrowArgEx:
            return sig.take({0x00, 2, 1}) && is_val_type(sig, SExcRes) && is_val_type(sig, SExcArg) && sig.end();
        case ThThrowArgRange2:
            return sig.take({0x00, 2, 1}) && is_val_type(sig, SExcArg) && is_val_type(sig, SExcRes) && sig.end();
        case ThThrowArgRange0: case ThThrowCountRange: case ThThrowIndexRange: case ThThrowDestTooShort:
            return sig.take({0x00, 0, 1}) && sig.end();
        case ThGetArgRange:
            return sig.take({0x00, 2}) && is_cls_type(sig, SArgRangeEx) &&
                   is_val_type(sig, SExcArg) && is_val_type(sig, SExcRes) && sig.end();
        case ThGetArgEx:
            return sig.take({0x00, 2}) && is_cls_type(sig, SArgEx) &&
                   is_val_type(sig, SExcRes) && is_val_type(sig, SExcArg) && sig.end();
        case ThGetArgName:
            return sig.take({0x00, 1, 0x0e}) && is_val_type(sig, SExcArg) && sig.end();
        case ThGetResStr:
            return sig.take({0x00, 1, 0x0e}) && is_val_type(sig, SExcRes) && sig.end();

        case FastAllocateNative:
            return sig.take({0x00, 2, 0x0e, 0x0f, 0x11}) && sig.definition() != 0 && sig.take({0x18}) && sig.end();
        case SpanHelpersMemmove:
            return sig.take({0x00, 3, 1, 0x10, 5, 0x10, 5, 0x19}) && sig.end();
        case SpanHelpersSeqEq:
            return sig.take({0x00, 3, 2, 0x10, 5, 0x10, 5, 0x19}) && sig.end();
        case BitwiseEqChar: case ContainsRefsChar:
            return sig.take({0x10, 1, 0, 2}) && sig.end();
        case MmGetRefChar: case MmGetRefByte:
            return sig.take({0x10, 1, 1, 0x10, 0x1e, 0}) &&
                   match_generic_inst(sig, 0x11, plan.scopes[SRoSpan], 1, {0x1e, 0}) && sig.end();
        case UnsafeAsCharByte: case UnsafeAsCharShort: case UnsafeAsByteShort: case UnsafeAsByteUShort:
        case UnsafeAsCharIdentity:
            return sig.take({0x10, 2, 1, 0x10, 0x1e, 1, 0x10, 0x1e, 0}) && sig.end();
        case UnsafeAsRefChar:
            return sig.take({0x10, 1, 1, 0x10, 0x1e, 0, 0x10, 0x1e, 0}) && sig.end();
        case UnsafeAreSameChar:
            return sig.take({0x10, 1, 2, 2, 0x10, 0x1e, 0, 0x10, 0x1e, 0}) && sig.end();
        case UnsafeAddCharInt: case UnsafeAddShortInt:
            return sig.take({0x10, 1, 2, 0x10, 0x1e, 0, 0x10, 0x1e, 0, 8}) && sig.end();
        case UnsafeAddCharNint: case UnsafeAddShortNint: case UnsafeAddUShortNint:
        case UnsafeAddByteOffCharNint:
            return sig.take({0x10, 1, 2, 0x10, 0x1e, 0, 0x10, 0x1e, 0, 0x18}) && sig.end();
        case UnsafeAddCharNuint: case UnsafeAddShortNuint: case UnsafeAddByteOffByteNuint:
            return sig.take({0x10, 1, 2, 0x10, 0x1e, 0, 0x10, 0x1e, 0, 0x19}) && sig.end();
        case UnsafeReadU16: case UnsafeReadI32: case UnsafeReadU32: case UnsafeReadU64: case UnsafeReadNuint:
            return sig.take({0x10, 1, 1, 0x1e, 0, 0x10, 5}) && sig.end();
        case SrGetResource: return sig.take({0x00, 1, 0x0e, 0x0e}) && sig.end();
        case SrFormat3: return sig.take({0x00, 3, 0x0e, 0x0e, 0x1c, 0x1c}) && sig.end();
        case ArgExCtor: case ArgRange2Ctor: return sig.take({0x20, 2, 1, 0x0e, 0x0e}) && sig.end();
        case ArgNullCtor: case ArgRange1Ctor: return sig.take({0x20, 1, 1, 0x0e}) && sig.end();
        case ArgRange0Ctor: case IndexRangeCtor: return sig.take({0x20, 0, 1}) && sig.end();
        case ArgRange3Ctor: return sig.take({0x20, 3, 1, 0x0e, 0x1c, 0x0e}) && sig.end();

        case StubCultureCurrent: return sig.take({0x00, 0}) && is_cls_type(sig, SCultureInfo) && sig.end();
        case StubCultureCmpInfo: return sig.take({0x20, 0}) && is_cls_type(sig, SCompareInfo) && sig.end();
        case StubCaseCompCulture:
            return sig.take({0x00, 1}) && is_val_type(sig, SCompareOptions) &&
                   is_val_type(sig, SStringComparison) && sig.end();
        case StubCmpCompare3:
            return sig.take({0x20, 3, 8, 0x0e, 0x0e}) && is_val_type(sig, SCompareOptions) && sig.end();
        case StubCmpCompare7:
            return sig.take({0x20, 7, 8, 0x0e, 8, 8, 0x0e, 8, 8}) && is_val_type(sig, SCompareOptions) && sig.end();
        case StubCmpPrefix: case StubCmpSuffix:
            return sig.take({0x20, 3, 2, 0x0e, 0x0e}) && is_val_type(sig, SCompareOptions) && sig.end();
        case StubCmpIndexOfChar:
            return sig.take({0x20, 3, 8, 0x0e, 3}) && is_val_type(sig, SCompareOptions) && sig.end();
        case StubCmpIndexOfStr:
            return sig.take({0x20, 5, 8, 0x0e, 0x0e, 8, 8}) && is_val_type(sig, SCompareOptions) && sig.end();
        case StubTypeEquals:
            return sig.take({0x20, 1, 2}) && is_cls_type(sig, SType) && sig.end();

        default: return false;
        }
    }

    void check_zero_intrinsic_body(Role role, const Method& m) const {
        if (!m.rva || m.il_size != 6 || m.local_count || m.has_sections)
            fail(5, "invalid string casing hardware intrinsic");
        Function tmp{};
        tmp.method = &m;
        tmp.origin = &core.image;
        decode(core, tmp);
        const auto& code = tmp.code;
        if (role == BitwiseEqChar) {
            if (code.size() != 2 || code[0].op != 0x73 || code[1].op != 0x7a)
                fail(5, "tampered IsBitwiseEquatable intrinsic");
            return;
        }
        if (code.size() != 2 || code[0].op != 0x28 || code[1].op != 0x2a)
            fail(5, "invalid string casing hardware intrinsic body");
        uint32_t callee = code[0].operand;
        if ((callee >> 24) == 0x2b) {
            const auto rid = callee & rid_mask;
            if (!rid || rid > t.count(0x2b)) fail(5, "invalid intrinsic MethodSpec");
            const auto base = t.get(0x2b, rid, 0);
            if ((base & 1u) != 0) fail(5, "invalid intrinsic MethodSpec base");
            callee = 0x06000000u | (base >> 1);
        }
        if (callee != m.token) fail(5, "tampered string casing hardware intrinsic");
    }

    void verify_and_register(Role role, uint32_t method_tok) {
        const auto& m = method_def(method_tok);
        const auto& spec = rule(role);
        if (owner_of(method_tok) != plan.scopes[spec.owner] || m.name != spec.name ||
            m.flags != spec.flags || m.impl_flags != spec.impl || !match_sig(role, m))
            fail(5, "incompatible CoreLib method in string casing");
        if (is_zero_intrinsic(role) || is_one_intrinsic(role)) check_zero_intrinsic_body(role, m);
        if (plan.active[role]) {
            if (plan.bodies[role].fn.method->token != method_tok)
                fail(5, "conflicting CoreLib method token in string casing");
            return;
        }
        plan.active[role] = true;
        plan.bodies[role].fn.method = &m;
        plan.bodies[role].fn.origin = &core.image;
        plan.bodies[role].fn.owner = plan.scopes[spec.owner];
        if (role == SpanHelpersMemmove) {
            plan.move = std::make_unique<LinkedByteMove>(core, m);
            plan.total_bytes += plan.move->bytes();
        } else if (role == SpanHelpersSeqEq) {
            plan.equal = std::make_unique<LinkedSpanOrder>(core, m, LinkedSpanOrder::ByteEquality{});
            plan.total_bytes += plan.equal->bytes();
        } else if (spec.managed) {
            if (!m.rva || !m.il_size || m.has_sections)
                fail(5, "non-IL CoreLib body in string casing");
            if (!queued[role]) {
                queued[role] = true;
                work.push_back(role);
            }
        }
    }

    uint32_t register_sr_getter(uint32_t method_tok) {
        const auto found = plan.sr_index_by_token.find(method_tok);
        if (found != plan.sr_index_by_token.end()) return found->second;
        const auto& m = method_def(method_tok);
        Slots sig(core, {m.signature_offset, m.signature_size});
        if (owner_of(method_tok) != plan.scopes[SSR] || m.flags != 0x0893u || m.impl_flags != 0 ||
            m.name.rfind("get_", 0) != 0 || !sig.take({0x00, 0, 0x0e}) || !sig.end() ||
            !m.rva || !m.il_size || m.has_sections || m.local_count)
            fail(5, "invalid CoreLib SR getter in string casing");
        Body body{};
        body.fn.method = &m;
        body.fn.origin = &core.image;
        body.fn.owner = plan.scopes[SSR];
        decode(core, body.fn);
        body.edges.resize(body.fn.code.size());
        body.reachable.assign(body.fn.code.size(), 1);
        if (body.fn.code.size() != 3 || body.fn.code[0].op != 0x72 ||
            body.fn.code[1].op != 0x28 || body.fn.code[2].op != 0x2a)
            fail(5, "unexpected CoreLib SR getter shape");
        body.edges[0].literal = metadata::UserStringHeap(core.pe).read(body.fn.code[0].operand, 0);
        verify_and_register(SrGetResource, body.fn.code[1].operand);
        body.edges[1].target = SrGetResource;
        plan.total_bytes += m.il_size;
        const auto idx = static_cast<uint32_t>(plan.sr_bodies.size());
        plan.sr_bodies.push_back(std::move(body));
        plan.sr_index_by_token.emplace(method_tok, idx);
        return idx;
    }

    Role match_root(uint32_t tok) const {
        const auto& m = method_def(tok);
        if (owner_of(tok) != plan.scopes[SString]) fail(5, "non-String casing root");
        for (int i = ToLowerInv; i <= LastIndexOf4; ++i) {
            const auto r = static_cast<Role>(i);
            const auto& sp = rule(r);
            if (m.name == sp.name && m.flags == sp.flags && m.impl_flags == sp.impl && match_sig(r, m))
                return r;
        }
        fail(5, "unsupported String casing root");
        return Count;
    }

    uint32_t find_method_on(Scope sc, std::string_view name, Role role) const {
        const auto td = plan.scopes[sc];
        for (const auto& m : core.image.methods) {
            if (owner_of(m.token) == td && m.name == name &&
                m.flags == rule(role).flags && m.impl_flags == rule(role).impl && match_sig(role, m))
                return m.token;
        }
        fail(5, "missing CoreLib method on scope");
        return 0;
    }

    uint32_t resolve_constrained(uint32_t constraint, uint32_t member_tok, Role& out_role) const {
        // Resolve constrained static interface calls (Int16::op_Equality, Int32::IsNegative,
        // DontNegate<short>::NegateIfNeeded) via CoreLib MethodImpl / InterfaceImpl / MethodDef.
        const auto mrid = member_tok & rid_mask;
        if ((member_tok >> 24) != 0x0a || !mrid || mrid > t.count(0x0a))
            fail(5, "invalid constrained MemberRef");
        const auto mname = t.string(t.get(0x0a, mrid, 1));
        if (mname == "IsNegative") {
            out_role = Int32IsNeg;
            return find_method_on(SInt32, "IsNegative", Int32IsNeg);
        }
        if (mname == "NegateIfNeeded") {
            out_role = DontNegate;
            return find_method_on(SDontNegate, "NegateIfNeeded", DontNegate);
        }
        if (mname == "op_Equality") {
            (void)constraint;
            // Verify call-site MemberRef targets IEqualityOperators<!!0, !!0, bool>.op_Equality.
            const auto call_parent = t.get(0x0a, mrid, 0);
            const auto call_ts = call_parent >> 3;
            if ((call_parent & 7u) != 4u || !call_ts || call_ts > t.count(0x1b))
                fail(5, "invalid op_Equality MemberRef parent");
            Slots cts(core, t.blob(t.get(0x1b, call_ts, 0)));
            Slots csig(core, t.blob(t.get(0x0a, mrid, 2)));
            if (!cts.take({0x15, 0x12}) || cts.definition() != plan.scopes[SEqOps] ||
                !cts.take({3, 0x1e, 0, 0x1e, 0, 2}) || !cts.end() ||
                !csig.take({0, 2, 0x13, 2, 0x13, 0, 0x13, 1}) || !csig.end())
                fail(5, "invalid op_Equality interface declaration");
            // Verify MethodImpl table (25) maps Int16's explicit op_Equality to
            // IEqualityOperators<Int16, Int16, bool>.op_Equality.
            const auto int16_rid = plan.scopes[SInt16] & rid_mask;
            for (uint32_t row = 1; row <= t.count(25); ++row) {
                if (t.get(25, row, 0) != int16_rid) continue;
                const auto body_ci = t.get(25, row, 1);
                const auto decl_ci = t.get(25, row, 2);
                if ((body_ci & 1u) != 0 || (decl_ci & 1u) != 1u) continue;
                const auto decl_rid = decl_ci >> 1;
                if (!decl_rid || decl_rid > t.count(0x0a)) continue;
                if (t.string(t.get(0x0a, decl_rid, 1)) != "op_Equality") continue;
                const auto dparent = t.get(0x0a, decl_rid, 0);
                const auto dts_rid = dparent >> 3;
                if ((dparent & 7u) != 4u || !dts_rid || dts_rid > t.count(0x1b)) continue;
                Slots dts(core, t.blob(t.get(0x1b, dts_rid, 0)));
                Slots dsig(core, t.blob(t.get(0x0a, decl_rid, 2)));
                if (!dts.take({0x15, 0x12}) || dts.definition() != plan.scopes[SEqOps] ||
                    !dts.take({3, 6, 6, 2}) || !dts.end() ||
                    !dsig.take({0, 2, 0x13, 2, 0x13, 0, 0x13, 1}) || !dsig.end())
                    continue;
                const auto body_tok = 0x06000000u | (body_ci >> 1);
                const auto& bm = method_def(body_tok);
                if (match_sig(Int16Eq, bm)) {
                    out_role = Int16Eq;
                    return body_tok;
                }
            }
            fail(5, "missing Int16 op_Equality MethodImpl");
        }
        fail(5, "unsupported constrained call in string casing");
        return 0;
    }

    Role resolve_call(Role caller, const Instruction& ins, uint32_t& out_tok, uint32_t& out_sr) {
        out_tok = 0;
        out_sr = UINT32_MAX;
        const auto tok = ins.operand;
        const auto tbl = tok >> 24;
        const auto rid = tok & rid_mask;

        if (ins.constraint) {
            Role r = Count;
            out_tok = resolve_constrained(ins.constraint, tok, r);
            return r;
        }

        if (tbl == 6) {
            const auto& m = method_def(tok);
            const auto own = owner_of(tok);
            if (own == plan.scopes[SSR] && m.name.rfind("get_", 0) == 0) {
                out_sr = register_sr_getter(tok);
                return SrGetterCall;
            }
            if (own == plan.scopes[SType] && m.name == "get_TypeHandle" && ins.op == 0x6f) {
                // Virtual call on RuntimeType dispatches to RuntimeType::get_TypeHandle.
                out_tok = find_method_on(SRuntimeType, "get_TypeHandle", RuntimeTypeHandleProp);
                return RuntimeTypeHandleProp;
            }
            for (unsigned i = 0; i < Count; ++i) {
                const auto r = static_cast<Role>(i);
                if (r == SrGetterCall) continue;
                const auto& sp = rule(r);
                if (plan.scopes[sp.owner] == own && m.name == sp.name &&
                    m.flags == sp.flags && m.impl_flags == sp.impl && match_sig(r, m)) {
                    out_tok = tok;
                    return r;
                }
            }
            fail(5, "unsupported CoreLib MethodDef call in string casing");
        }

        if (tbl == 0x2b) {
            if (!rid || rid > t.count(0x2b)) fail(3, "invalid MethodSpec");
            const auto base_ci = t.get(0x2b, rid, 0);
            if ((base_ci & 1u) != 0) fail(5, "non-MethodDef MethodSpec in string casing");
            const auto base_tok = 0x06000000u | (base_ci >> 1);
            const auto& m = method_def(base_tok);
            const auto own = owner_of(base_tok);
            Slots inst(core, t.blob(t.get(0x2b, rid, 1)));
            out_tok = base_tok;

            if (own == plan.scopes[STypeHandle] && m.name == "TypeHandleOf" &&
                inst.take({0x0a, 1, 0x0e}) && inst.end())
                return TypeHandleOfStr;
            if (own == plan.scopes[SBuffer] && m.name == "Memmove" &&
                (inst.take({0x0a, 1, 0x13, 0}) || inst.take({0x0a, 1, 3})) && inst.end())
                return BufferMemmoveChar;
            if (own == plan.scopes[SArgRangeEx] && m.name == "ThrowIfNegative" &&
                inst.take({0x0a, 1, 8}) && inst.end())
                return ArgRangeThrowIfNeg;
            if (own == plan.scopes[SArgRangeEx] && m.name == "ThrowNegative" &&
                inst.take({0x0a, 1, 0x1e, 0}) && inst.end())
                return ArgRangeThrowNeg;
            if (own == plan.scopes[SRuntimeHelpers] && m.name == "IsBitwiseEquatable" &&
                inst.take({0x0a, 1, 0x1e, 0}) && inst.end())
                return BitwiseEqChar;
            if (own == plan.scopes[SRuntimeHelpers] && m.name == "IsReferenceOrContainsReferences" &&
                (inst.take({0x0a, 1, 0x13, 0}) || inst.take({0x0a, 1, 0x1e, 0})) && inst.end())
                return ContainsRefsChar;
            if (own == plan.scopes[SMemExt] && m.name == "IndexOf" &&
                inst.take({0x0a, 1, 3}) && inst.end())
                return MemIndexOfChar;
            if (own == plan.scopes[SMemExt] && m.name == "LastIndexOf" &&
                inst.take({0x0a, 1, 3}) && inst.end())
                return MemLastIndexOfChar;
            if (own == plan.scopes[SMemExt] && m.name == "SequenceEqual" &&
                inst.take({0x0a, 1, 3}) && inst.end())
                return MemSeqEqChar;
            if (own == plan.scopes[SSpanHelpers]) {
                if (m.name == "IndexOfValueType" && inst.take({0x0a, 1, 6}) && inst.end())
                    return ShIndexOfVal1;
                if (m.name == "IndexOfValueType" && inst.take({0x0a, 2, 0x1e, 0, 0x15, 0x11}) &&
                    inst.definition() == plan.scopes[SDontNegate] && inst.take({1, 0x1e, 0}) && inst.end())
                    return ShIndexOfVal2;
                if (m.name == "NonPackedIndexOfValueType") {
                    if (inst.take({0x0a, 2, 0x1e, 0, 0x1e, 1}) && inst.end())
                        return ShNonPackedIndexOfVal;
                    Slots i2(core, t.blob(t.get(0x2b, rid, 1)));
                    if (i2.take({0x0a, 2, 6, 0x15, 0x11}) &&
                        i2.definition() == plan.scopes[SDontNegate] && i2.take({1, 6}) && i2.end())
                        return ShNonPackedIndexOfVal;
                }
                if (m.name == "IndexOfAnyValueType" && inst.take({0x0a, 1, 6}) && inst.end())
                    return ShIndexOfAnyVal1;
                if (m.name == "IndexOfAnyValueType" && inst.take({0x0a, 2, 0x1e, 0, 0x15, 0x11}) &&
                    inst.definition() == plan.scopes[SDontNegate] && inst.take({1, 0x1e, 0}) && inst.end())
                    return ShIndexOfAnyVal2;
                if (m.name == "NonPackedIndexOfAnyValueType" &&
                    inst.take({0x0a, 2, 0x1e, 0, 0x1e, 1}) && inst.end())
                    return ShNonPackedIndexOfAnyVal;
                if (m.name == "LastIndexOfValueType" && inst.take({0x0a, 1, 6}) && inst.end())
                    return ShLastIndexOfVal1;
                if (m.name == "LastIndexOfValueType" && inst.take({0x0a, 2, 0x1e, 0, 0x15, 0x11}) &&
                    inst.definition() == plan.scopes[SDontNegate] && inst.take({1, 0x1e, 0}) && inst.end())
                    return ShLastIndexOfVal2;
            }
            if (own == plan.scopes[SMemMarshal] && m.name == "GetReference") {
                if ((inst.take({0x0a, 1, 3}) || inst.take({0x0a, 1, 0x1e, 0})) && inst.end())
                    return MmGetRefChar;
                Slots i2(core, t.blob(t.get(0x2b, rid, 1)));
                if (i2.take({0x0a, 1, 5}) && i2.end()) return MmGetRefByte;
            }
            if (own == plan.scopes[SUnsafe]) {
                if (m.name == "As") {
                    if ((inst.take({0x0a, 2, 3, 5}) || inst.take({0x0a, 2, 0x1e, 0, 5})) && inst.end())
                        return UnsafeAsCharByte;
                    Slots i2(core, t.blob(t.get(0x2b, rid, 1)));
                    if (i2.take({0x0a, 2, 3, 6}) && i2.end()) return UnsafeAsCharShort;
                    Slots i3(core, t.blob(t.get(0x2b, rid, 1)));
                    if (i3.take({0x0a, 2, 5, 6}) && i3.end()) return UnsafeAsByteShort;
                    Slots i4(core, t.blob(t.get(0x2b, rid, 1)));
                    if (i4.take({0x0a, 2, 5, 7}) && i4.end()) return UnsafeAsByteUShort;
                    Slots i5(core, t.blob(t.get(0x2b, rid, 1)));
                    if (i5.take({0x0a, 2, 0x1e, 0, 3}) && i5.end()) return UnsafeAsCharIdentity;
                }
                if (m.name == "AsRef" && inst.take({0x0a, 1, 0x13, 0}) && inst.end())
                    return UnsafeAsRefChar;
                if (m.name == "AreSame" && inst.take({0x0a, 1, 3}) && inst.end())
                    return UnsafeAreSameChar;
                if (m.name == "Add") {
                    const bool is_int = match_sig(UnsafeAddCharInt, m);
                    const bool is_nint = match_sig(UnsafeAddCharNint, m);
                    const bool is_nuint = match_sig(UnsafeAddCharNuint, m);
                    const bool is_short_ctx = (caller == ShNonPackedIndexOfVal || caller == ShNonPackedIndexOfAnyVal ||
                                               caller == ShLastIndexOfVal2 || caller == CuiToUpperChar ||
                                               caller == CuiToLowerChar);
                    if (inst.take({0x0a, 1, 3}) && inst.end()) {
                        if (is_int) return UnsafeAddCharInt;
                        if (is_nint) return UnsafeAddCharNint;
                        if (is_nuint) return UnsafeAddCharNuint;
                    }
                    Slots i2(core, t.blob(t.get(0x2b, rid, 1)));
                    if (i2.take({0x0a, 1, 6}) && i2.end()) {
                        if (is_int) return UnsafeAddShortInt;
                        if (is_nint) return UnsafeAddShortNint;
                        if (is_nuint) return UnsafeAddShortNuint;
                    }
                    Slots i3(core, t.blob(t.get(0x2b, rid, 1)));
                    if (i3.take({0x0a, 1, 7}) && i3.end() && is_nint) return UnsafeAddUShortNint;
                    Slots i4(core, t.blob(t.get(0x2b, rid, 1)));
                    if ((i4.take({0x0a, 1, 0x13, 0}) || i4.take({0x0a, 1, 0x1e, 0})) && i4.end()) {
                        if (is_short_ctx) {
                            if (is_int) return UnsafeAddShortInt;
                            if (is_nint) return UnsafeAddShortNint;
                            if (is_nuint) return UnsafeAddShortNuint;
                        }
                        if (is_int) return UnsafeAddCharInt;
                        if (is_nint) return UnsafeAddCharNint;
                        if (is_nuint) return UnsafeAddCharNuint;
                    }
                }
                if (m.name == "AddByteOffset") {
                    if (inst.take({0x0a, 1, 3}) && inst.end() && match_sig(UnsafeAddByteOffCharNint, m))
                        return UnsafeAddByteOffCharNint;
                    Slots i2(core, t.blob(t.get(0x2b, rid, 1)));
                    if (i2.take({0x0a, 1, 5}) && i2.end() && match_sig(UnsafeAddByteOffByteNuint, m))
                        return UnsafeAddByteOffByteNuint;
                }
                if (m.name == "ReadUnaligned") {
                    if (inst.take({0x0a, 1, 7}) && inst.end()) return UnsafeReadU16;
                    Slots i2(core, t.blob(t.get(0x2b, rid, 1)));
                    if (i2.take({0x0a, 1, 8}) && i2.end()) return UnsafeReadI32;
                    Slots i3(core, t.blob(t.get(0x2b, rid, 1)));
                    if (i3.take({0x0a, 1, 9}) && i3.end()) return UnsafeReadU32;
                    Slots i4(core, t.blob(t.get(0x2b, rid, 1)));
                    if (i4.take({0x0a, 1, 0x0b}) && i4.end()) return UnsafeReadU64;
                    Slots i5(core, t.blob(t.get(0x2b, rid, 1)));
                    if (i5.take({0x0a, 1, 0x19}) && i5.end()) return UnsafeReadNuint;
                }
            }
            fail(5, "unsupported MethodSpec in string casing");
        }

        if (tbl == 0x0a) {
            if (!rid || rid > t.count(0x0a)) fail(3, "invalid MemberRef");
            const auto parent_ci = t.get(0x0a, rid, 0);
            if ((parent_ci & 7u) != 4u) fail(5, "non-TypeSpec MemberRef in string casing");
            const auto ts_rid = parent_ci >> 3;
            if (!ts_rid || ts_rid > t.count(0x1b)) fail(3, "invalid TypeSpec");
            Slots ts(core, t.blob(t.get(0x1b, ts_rid, 0)));
            const auto mname = t.string(t.get(0x0a, rid, 1));
            Slots msig(core, t.blob(t.get(0x0a, rid, 2)));
            if (!ts.take({0x15, 0x11})) fail(5, "unsupported TypeSpec parent in string casing");
            const auto td = ts.definition();
            if (td == plan.scopes[SRoSpan]) {
                const bool is_char_or_t = (ts.take({1, 3}) || ts.take({1, 0x13, 0}) || ts.take({1, 0x1e, 0})) && ts.end();
                Slots ts2(core, t.blob(t.get(0x1b, ts_rid, 0)));
                const bool is_byte = ts2.take({0x15, 0x11}) && ts2.definition() == td && ts2.take({1, 5}) && ts2.end();
                if (is_byte && mname == ".ctor" && msig.take({0x20, 2, 1, 0x0f, 1, 8}) && msig.end()) {
                    out_tok = find_method_on(SRoSpan, ".ctor", RoByteCtorPtrLen);
                    return RoByteCtorPtrLen;
                }
                if (is_char_or_t) {
                    if (mname == ".ctor" && msig.take({0x20, 1, 1, 0x10, 0x13, 0}) && msig.end()) {
                        out_tok = find_method_on(SRoSpan, ".ctor", RoCharCtorRef);
                        return RoCharCtorRef;
                    }
                    if (mname == ".ctor" && msig.take({0x20, 2, 1, 0x10, 0x13, 0, 8}) && msig.end()) {
                        out_tok = find_method_on(SRoSpan, ".ctor", RoCharCtorRefLen);
                        return RoCharCtorRefLen;
                    }
                    if (mname == "get_Item" && msig.take({0x20, 1, 0x1f}) && msig.definition() != 0 &&
                        msig.take({0x10, 0x13, 0, 8}) && msig.end()) {
                        out_tok = find_method_on(SRoSpan, "get_Item", RoCharItem);
                        return RoCharItem;
                    }
                    if (mname == "get_Length" && msig.take({0x20, 0, 8}) && msig.end()) {
                        out_tok = find_method_on(SRoSpan, "get_Length", RoCharLen);
                        return RoCharLen;
                    }
                    if (mname == "get_IsEmpty" && msig.take({0x20, 0, 2}) && msig.end()) {
                        out_tok = find_method_on(SRoSpan, "get_IsEmpty", RoCharIsEmpty);
                        return RoCharIsEmpty;
                    }
                    if (mname == "CopyTo" && msig.take({0x20, 1, 1, 0x15, 0x11}) &&
                        msig.definition() == plan.scopes[SSpan] && msig.take({1, 0x13, 0}) && msig.end()) {
                        out_tok = find_method_on(SRoSpan, "CopyTo", RoCharCopyTo);
                        return RoCharCopyTo;
                    }
                    if (mname == "Slice" && msig.take({0x20, 1, 0x15, 0x11}) &&
                        msig.definition() == plan.scopes[SRoSpan] && msig.take({1, 0x13, 0, 8}) && msig.end()) {
                        out_tok = find_method_on(SRoSpan, "Slice", RoCharSlice1);
                        return RoCharSlice1;
                    }
                    if (mname == "Slice" && msig.take({0x20, 2, 0x15, 0x11}) &&
                        msig.definition() == plan.scopes[SRoSpan] && msig.take({1, 0x13, 0, 8, 8}) && msig.end()) {
                        out_tok = find_method_on(SRoSpan, "Slice", RoCharSlice2);
                        return RoCharSlice2;
                    }
                }
            } else if (td == plan.scopes[SSpan]) {
                if ((ts.take({1, 3}) || ts.take({1, 0x13, 0})) && ts.end()) {
                    if (mname == ".ctor" && msig.take({0x20, 2, 1, 0x10, 0x13, 0, 8}) && msig.end()) {
                        out_tok = find_method_on(SSpan, ".ctor", SpanCharCtorRefLen);
                        return SpanCharCtorRefLen;
                    }
                    if (mname == "get_Item" && msig.take({0x20, 1, 0x10, 0x13, 0, 8}) && msig.end()) {
                        out_tok = find_method_on(SSpan, "get_Item", SpanCharItem);
                        return SpanCharItem;
                    }
                    if (mname == "get_Length" && msig.take({0x20, 0, 8}) && msig.end()) {
                        out_tok = find_method_on(SSpan, "get_Length", SpanCharLen);
                        return SpanCharLen;
                    }
                    if (mname == "Slice" && msig.take({0x20, 1, 0x15, 0x11}) &&
                        msig.definition() == plan.scopes[SSpan] && msig.take({1, 0x13, 0, 8}) && msig.end()) {
                        out_tok = find_method_on(SSpan, "Slice", SpanCharSlice1);
                        return SpanCharSlice1;
                    }
                }
            } else if (td == plan.scopes[SValueTuple2]) {
                if (ts.take({2, 9, 8}) && ts.end() && mname == ".ctor" &&
                    msig.take({0x20, 2, 1, 0x13, 0, 0x13, 1}) && msig.end()) {
                    out_tok = find_method_on(SValueTuple2, ".ctor", ValueTupleCtor);
                    return ValueTupleCtor;
                }
            }
            fail(5, "unsupported MemberRef in string casing");
        }
        fail(5, "unsupported call token in string casing");
        return Count;
    }

    FieldKind resolve_field(Role caller, uint32_t tok, uint32_t op) {
        const auto tbl = tok >> 24;
        const auto rid = tok & rid_mask;
        if (tbl == 4) {
            if (!rid || rid > t.count(4)) fail(3, "invalid FieldDef");
            const auto own = owner_of(tok);
            const auto fflags = t.get(4, rid, 0);
            const auto fnm = t.string(t.get(4, rid, 1));
            Slots fsig(core, t.blob(t.get(4, rid, 2)));
            if (own == plan.scopes[SString]) {
                if (fnm == "_stringLength" && fflags == 0xa1u && fsig.take({6, 8}) && fsig.end())
                    return StringLengthField;
                if (fnm == "_firstChar" && fflags == 0x81u && fsig.take({6, 3}) && fsig.end())
                    return StringFirstChar;
                if (fnm == "Empty" && fflags == 0x36u && fsig.take({6, 0x0e}) && fsig.end())
                    return StringEmptyField;
            } else if (own == plan.scopes[SBitConverter] && fnm == "IsLittleEndian" &&
                       fflags == 0x36u && fsig.take({6, 2}) && fsig.end()) {
                return BitConverterEndianField;
            } else if (own == plan.scopes[SIntPtr] && fnm == "Zero" &&
                       fflags == 0x36u && fsig.take({6, 0x18}) && fsig.end()) {
                return IntPtrZeroField;
            } else if (own == plan.scopes[STextInfo] && fnm == "Invariant" &&
                       fflags == 0x33u && fsig.take({6}) && is_cls_type(fsig, STextInfo) && fsig.end()) {
                return TextInfoInvField;
            } else if (own == plan.scopes[SCompareInfo] && fnm == "Invariant" &&
                       fflags == 0x33u && fsig.take({6}) && is_cls_type(fsig, SCompareInfo) && fsig.end()) {
                return CompareInfoInvField;
            } else if (own == plan.scopes[SGlobSettings] && fnm == "<Invariant>k__BackingField" &&
                       fflags == 0x31u && fsig.take({6, 2}) && fsig.end()) {
                return GlobSettingsInvField;
            } else if (own == plan.scopes[SRuntimeTypeHandle] && fnm == "m_type" &&
                       fflags == 0x03u && fsig.take({6}) && is_cls_type(fsig, SRuntimeType) && fsig.end()) {
                return RuntimeHandleTypeField;
            } else if (own == plan.scopes[SRuntimeType] && fnm == "m_handle" &&
                       fflags == 0x03u && fsig.take({6, 0x18}) && fsig.end()) {
                return RuntimeTypeHandleField;
            } else if (own == plan.scopes[STypeHandle] && fnm == "m_asTAddr" &&
                       fflags == 0x21u && fsig.take({6, 0x0f, 1}) && fsig.end()) {
                return TypeHandleAddrField;
            } else if (own == plan.scopes[SPrivateDetails] && op == 0x7f && (fflags & 0x110u) == 0x110u) {
                size_t table_idx = 5;
                uint32_t expected_len = 0;
                if (caller == CuiLevel1) { table_idx = 0; expected_len = 0x880u; }
                else if (caller == CuiLevel2) { table_idx = 1; expected_len = 0x1b00u; }
                else if (caller == CuiLevel3) { table_idx = 2; expected_len = 0x30f0u; }
                else if (caller == CuiUpperVals) { table_idx = 3; expected_len = 0x1e2u; }
                else if (caller == CuiLowerVals) { table_idx = 4; expected_len = 0x1e2u; }
                else fail(5, "unexpected FieldRVA table in string casing");
                plan.uni_tables[table_idx] =
                    metadata::read_core_byte_data(core.pe, core.tables, tok, expected_len);
                if (plan.uni_tables[table_idx].size() != expected_len)
                    fail(5, "invalid CharUnicodeInfo table size");
                return static_cast<FieldKind>(UniLevel1Field + table_idx);
            }
            fail(5, "unsupported FieldDef in string casing");
        }
        if (tbl == 0x0a) {
            if (!rid || rid > t.count(0x0a)) fail(3, "invalid Field MemberRef");
            const auto parent_ci = t.get(0x0a, rid, 0);
            if ((parent_ci & 7u) != 4u) fail(5, "non-TypeSpec field MemberRef");
            const auto ts_rid = parent_ci >> 3;
            if (!ts_rid || ts_rid > t.count(0x1b)) fail(3, "invalid field TypeSpec");
            Slots ts(core, t.blob(t.get(0x1b, ts_rid, 0)));
            const auto fnm = t.string(t.get(0x0a, rid, 1));
            Slots fsig(core, t.blob(t.get(0x0a, rid, 2)));
            if (!ts.take({0x15, 0x11})) fail(5, "unsupported field TypeSpec");
            const auto td = ts.definition();
            if (td == plan.scopes[SRoSpan] && ts.take({1, 0x13, 0}) && ts.end()) {
                if (fnm == "_reference" && fsig.take({6, 0x10, 0x13, 0}) && fsig.end()) return RoSpanRefField;
                if (fnm == "_length" && fsig.take({6, 8}) && fsig.end()) return RoSpanLenField;
            } else if (td == plan.scopes[SSpan] && ts.take({1, 0x13, 0}) && ts.end()) {
                if (fnm == "_reference" && fsig.take({6, 0x10, 0x13, 0}) && fsig.end()) return SpanRefField;
                if (fnm == "_length" && fsig.take({6, 8}) && fsig.end()) return SpanLenField;
            } else if (td == plan.scopes[SValueTuple2] &&
                       (ts.take({2, 9, 8}) || ts.take({2, 0x13, 0, 0x13, 1})) && ts.end()) {
                if (fnm == "Item1" && fsig.take({6, 0x13, 0}) && fsig.end()) return TupleItem1Field;
                if (fnm == "Item2" && fsig.take({6, 0x13, 1}) && fsig.end()) return TupleItem2Field;
            }
            fail(5, "unsupported field MemberRef in string casing");
        }
        fail(5, "unsupported field token in string casing");
        return NoField;
    }

    int try_const_call(Role caller, const Instruction& ins, uint32_t& tok, uint32_t& sr) {
        if (ins.op != 0x28 && ins.op != 0x6f) return -1;
        const auto target = resolve_call(caller, ins, tok, sr);
        if (is_zero_intrinsic(target) || target == PackedIsSupported) {
            verify_and_register(target, tok);
            return 0;
        }
        if (is_one_intrinsic(target) || target == GlobModeInv || target == GlobSettingsInv) {
            verify_and_register(target, tok);
            return 1;
        }
        return -1;
    }

    void bind_body(Role role) {
        auto& body = plan.bodies[role];
        const auto& m = *body.fn.method;
        decode(core, body.fn);
        const auto& code = body.fn.code;
        if (code.empty()) fail(5, "empty CoreLib IL body in string casing");
        body.edges.resize(code.size());
        body.reachable.assign(code.size(), 0);
        plan.total_bytes += m.il_size;

        // Verify PackedIsSupported / GlobModeInv / GlobSettingsInv exact trivial constant-forwarding shapes
        // so any tamper to their return values is caught before dead-arm pruning relies on them.
        if (role == PackedIsSupported) {
            if (code.size() != 2 || code[0].op != 0x28 || code[1].op != 0x2a)
                fail(5, "tampered PackedSpanHelpers.get_PackedIndexOfIsSupported");
        } else if (role == GlobModeInv) {
            if (code.size() != 2 || code[0].op != 0x28 || code[1].op != 0x2a)
                fail(5, "tampered GlobalizationMode.get_Invariant");
        } else if (role == GlobSettingsInv) {
            if (code.size() != 2 || code[0].op != 0x7e || code[1].op != 0x2a)
                fail(5, "tampered GlobalizationMode+Settings.get_Invariant");
        }

        // BFS reachability with provably-dead branch elimination.
        std::vector<uint32_t> q{0};
        body.reachable[0] = 1;
        auto mark = [&](uint32_t pc) {
            if (pc >= code.size()) fail(3, "branch out of range in string casing");
            if (!body.reachable[pc]) {
                body.reachable[pc] = 1;
                q.push_back(pc);
            }
        };

        for (size_t qi = 0; qi < q.size(); ++qi) {
            const auto pc = q[qi];
            const auto& ins = code[pc];
            const auto op = ins.op;

            // Prune provably-constant calls followed immediately by brfalse/brtrue.
            if ((op == 0x28 || op == 0x6f) && pc + 1 < code.size()) {
                const auto next_op = code[pc + 1].op;
                if (next_op == 0x2c || next_op == 0x39 || next_op == 0x2d || next_op == 0x3a) {
                    uint32_t ctok = 0, csr = UINT32_MAX;
                    const int cval = try_const_call(role, ins, ctok, csr);
                    if (cval >= 0) {
                        const bool br_true = (next_op == 0x2d || next_op == 0x3a);
                        const bool taken = (cval != 0) == br_true;
                        body.reachable[pc + 1] = 1;
                        mark(taken ? code[pc + 1].target : pc + 2);
                        continue;
                    }
                }
            }
            // Prune `sizeof T; ldc.i4.1/2; bne.un` in MemoryExtensions<char> (sizeof(char)==2).
            if (op == 0xfe1c && (role == MemIndexOfChar || role == MemLastIndexOfChar) && pc + 2 < code.size()) {
                const auto op1 = code[pc + 1].op;
                const auto op2 = code[pc + 2].op;
                if ((op1 == 0x17 || op1 == 0x18) && (op2 == 0x33 || op2 == 0x40)) {
                    body.reachable[pc + 1] = 1;
                    body.reachable[pc + 2] = 1;
                    mark(op1 == 0x17 ? code[pc + 2].target : pc + 3);
                    continue;
                }
            }
            // Prune `ldsfld BitConverter.IsLittleEndian; brtrue -> target` on x64 little-endian.
            if (op == 0x7e && (role == CuiToUpperChar || role == CuiToUpperUint ||
                               role == CuiToLowerChar || role == CuiToLowerUint) && pc + 1 < code.size()) {
                if (resolve_field(role, ins.operand, op) == BitConverterEndianField &&
                    (code[pc + 1].op == 0x2d || code[pc + 1].op == 0x3a)) {
                    body.reachable[pc + 1] = 1;
                    mark(code[pc + 1].target);
                    continue;
                }
            }

            if (op == 0x2a || op == 0x7a) continue;
            if (op == 0x2b || op == 0x38) {
                mark(ins.target);
            } else if (op == 0x45) {
                for (const auto tgt : ins.targets) mark(tgt);
                mark(pc + 1);
            } else if ((op >= 0x2c && op <= 0x37) || (op >= 0x39 && op <= 0x44)) {
                mark(ins.target);
                mark(pc + 1);
            } else {
                mark(pc + 1);
            }
        }

        // Bind edges on all reachable instructions.
        for (size_t i = 0; i < code.size(); ++i) {
            if (!body.reachable[i]) continue;
            const auto& ins = code[i];
            auto& edge = body.edges[i];
            const auto op = ins.op;
            if (op == 0x28 || op == 0x6f || op == 0x73) {
                uint32_t ctok = 0, csr = UINT32_MAX;
                const auto target = resolve_call(role, ins, ctok, csr);
                edge.target = target;
                edge.sr_index = csr;
                if (target != SrGetterCall) verify_and_register(target, ctok);
            } else if (op == 0x7b || op == 0x7c || op == 0x7d || op == 0x7e || op == 0x7f) {
                edge.field = resolve_field(role, ins.operand, op);
            } else if (op == 0x72) {
                edge.literal = metadata::UserStringHeap(core.pe).read(ins.operand, 0);
            } else if (op == 0xd0) {
                // ldtoken: TypeDef (Byte/String/Int16) or TypeSpec (generic T in TypeHandleOf<string> / SpanHelpers<short>).
                if (role == TypeHandleOfStr) {
                    edge.token = plan.string_type_token;
                } else if (role == ShNonPackedIndexOfAnyVal) {
                    if ((ins.operand >> 24) == 2 && ins.operand == plan.byte_type_token)
                        edge.token = plan.byte_type_token;
                    else if ((ins.operand >> 24) == 0x1b)
                        edge.token = plan.int16_type_token;
                    else
                        fail(5, "unexpected ldtoken in NonPackedIndexOfAnyValueType");
                } else {
                    fail(5, "unexpected ldtoken in string casing");
                }
            } else if (op == 0x75) {
                // isinst RuntimeType in Type::op_Equality
                if (role != TypeEq || ins.operand != plan.runtime_type_token)
                    fail(5, "unexpected isinst in string casing");
                edge.token = ins.operand;
            } else if (op == 0xfe1c) {
                // sizeof T in MemoryExtensions<char> / Buffer.Memmove<char>
                if ((role != MemIndexOfChar && role != MemLastIndexOfChar &&
                     role != MemSeqEqChar && role != BufferMemmoveChar) ||
                    (ins.operand >> 24) != 0x1b)
                    fail(5, "unexpected sizeof in string casing");
                const auto ts_rid = ins.operand & rid_mask;
                if (!ts_rid || ts_rid > t.count(0x1b)) fail(3, "invalid sizeof TypeSpec");
                Slots ts(core, t.blob(t.get(0x1b, ts_rid, 0)));
                if (!(ts.take({0x1e, 0}) || ts.take({0x13, 0})) || !ts.end())
                    fail(5, "unsupported sizeof TypeSpec in string casing");
                edge.token = 2;
            } else if (op == 0x71) {
                // ldobj T in SpanHelpers generic short search
                if ((role != ShNonPackedIndexOfVal && role != ShNonPackedIndexOfAnyVal &&
                     role != ShLastIndexOfVal2) || (ins.operand >> 24) != 0x1b)
                    fail(5, "unexpected ldobj in string casing");
                const auto ts_rid = ins.operand & rid_mask;
                if (!ts_rid || ts_rid > t.count(0x1b)) fail(3, "invalid ldobj TypeSpec");
                Slots ts(core, t.blob(t.get(0x1b, ts_rid, 0)));
                if (!ts.take({0x1e, 0}) || !ts.end())
                    fail(5, "unsupported ldobj TypeSpec in string casing");
            } else if (op == 0xfe15 || op == 0x81) {
                // initobj / stobj ReadOnlySpan<char> in TryGetSpan / AsSpan
                if ((ins.operand >> 24) != 0x1b) fail(5, "unexpected span obj op in string casing");
                const auto ts_rid = ins.operand & rid_mask;
                if (!ts_rid || ts_rid > t.count(0x1b)) fail(3, "invalid span obj TypeSpec");
                Slots ts(core, t.blob(t.get(0x1b, ts_rid, 0)));
                if (!is_ro_span(ts, 3) || !ts.end())
                    fail(5, "unsupported span obj TypeSpec in string casing");
            } else if (op == 0x8c) {
                // box T in ArgumentOutOfRangeException::ThrowNegative<int>
                if (role != ArgRangeThrowNeg || (ins.operand >> 24) != 0x1b)
                    fail(5, "unexpected box in string casing");
            }
        }
    }

    void build(uint32_t declaration) {
        resolve_scopes();
        plan.root = match_root(declaration);
        verify_and_register(plan.root, declaration);
        for (size_t i = 0; i < work.size(); ++i) bind_body(work[i]);
    }
};
