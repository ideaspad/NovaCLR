    void span_layout(Scope type) const {
        const auto token = owner(type);
        const auto row = token & mask;
        check(core.classes.at(token).base == owner(ValueType), "invalid Span base");
        metadata::TypeNode element;
        element.kind = metadata::ElementType::Char;
        metadata::validate_generic_constraints(core.pe, t, token, {element});
        const auto end = row == t.count(2) ? t.count(4) + 1 : t.get(2, row + 1, 4);
        unsigned seen = 0;
        for (auto rid = t.get(2, row, 4); rid < end; ++rid) {
            const auto flags = t.get(4, rid, 0);
            if (flags & 0x10u) continue;
            check(seen < 2 && flags == (seen ? 0x21u : 0x23u) &&
                  t.string(t.get(4, rid, 1)) == (seen ? "_length" : "_reference") &&
                  blob(core, 4, rid, 2) == (seen ? Bytes{6, 8} : Bytes{6, 16, 19, 0}),
                  "invalid Span field layout");
            ++seen;
        }
        check(seen == 2, "incomplete Span layout");
    }

    // Resolve a local MemberRef on the exact closed span, accounting for
    // whether Char came from a TypeSpec, a declaring type or a method.
    bool span_member(uint32_t rid, Scope type, Role caller) const {
        if (!rid || rid > t.count(10)) return false;
        const auto parent = t.get(10, rid, 0);
        if ((parent & 7u) != 4) return false;
        const auto raw = blob(core, 27, parent >> 3, 0);
        if (caller == Repeat || caller == ExpandRepeat || caller == ExpandRef || caller == AppendView ||
            caller == ChunkCopy || caller == ArrayCopy || caller == Substring || caller == CursorCurrent ||
            caller == InsertView || caller == InsertSpanRepeat || caller == StringAsSpan ||
            caller == MakeRoom || caller == ReplaceChunk || caller == AppendMemory ||
            caller == AppendCore) return signature_matches(raw, {21, 17, type, 1, 3});
        if (caller == AsSpan || caller == ReadReference || caller == RepeatSpan ||
            caller == SpanReplace || caller == WriteReference)
            return signature_matches(raw, {21, 17, type, 1, 30, 0});
        return signature_matches(raw, {21, 17, type, 1, 19, 0});
    }

    Field span_field(Role role, const Instruction& ins) const {
        const auto rid = ins.operand & mask;
        const bool read = role == ReadCtor || role == ReadArray || role == ReadReference || role == ReadLength ||
                          role == ReadIsEmpty ||
                          (role == CopyTo && rid && rid <= t.count(10) && span_member(rid, ReadOnlyType, role));
        const auto type = read ? ReadOnlyType : SpanType;
        const bool store = role == ReadCtor || role == ReadArray || role == SpanCtor ||
                           role == ArrayCtor || role == RepeatCtor;
        check((store || role == SpanLength || role == CopyTo || role == ReadReference || role == ReadLength ||
               role == ReadIsEmpty || role == WriteReference || role == WriteSlice || role == SpanFill) &&
              ins.op == (store ? 0x7du : 0x7bu) && span_member(rid, type, role), "wrong Span field owner");
        const auto name = t.string(t.get(10, rid, 1));
        const auto sig = blob(core, 10, rid, 2);
        if (role != ReadLength && role != ReadIsEmpty && name == "_reference" && sig == Bytes{6, 16, 19, 0})
            return read ? ReadData : WriteData;
        check(role != ReadReference && role != WriteReference && name == "_length" && sig == Bytes{6, 8},
              "unsupported Span field");
        return read ? ReadCount : WriteCount;
    }

    static bool text_call(Role caller, Role target) {
        switch (caller) {
        case ReplaceChar: return target == Length || target == ReplaceCharRange;
        case ReplaceCharRange:
            return target == Length || target == IndexMessage || target == Range || target == Max ||
                   target == Min || target == RepeatSpan || target == SpanReplace;
        case SpanReplace:
            return target == SpanLength || target == BitwiseEquatable || target == WriteReference ||
                   target == AsUShort || target == AsOther || target == BitCastUShort || target == BitCastOther ||
                   target == ReplaceValue || target == ReplaceValueOther || target == ReplaceFallback;
        case ReplaceValue:
            return target == Vector128Accel || target == AddUnsigned || target == ComparerDefault ||
                   target == ComparerEqualsSlot;
        case InsertChar: return target == Length || target == IndexMessage || target == Range || target == InsertRef;
        case InsertText:
            return target == Length || target == IndexMessage || target == Range || target == RawString ||
                   target == StringLength || target == InsertRef;
        case InsertRepeat: return target == StringAsSpan || target == InsertSpanRepeat;
        case StringAsSpan: return target == RawString || target == StringLength || target == ReadCtor;
        case InsertArray:
            return target == Length || target == IndexMessage || target == Range || target == ArrayData ||
                   target == InsertRef;
        case InsertPart:
            return target == Length || target == IndexMessage || target == Range || target == NullThrow ||
                   target == Guard || target == InsertRef;
        case InsertView:
            return target == Length || target == IndexMessage || target == Range || target == ReadLength ||
                   target == ReadReference || target == InsertRef;
        case InsertRef: return target == MakeRoom || target == ReplaceChunk;
        case InsertSpanRepeat:
            return target == Guard || target == Length || target == IndexMessage || target == Range ||
                   target == ReadIsEmpty || target == ReadLength || target == MaxCapacity || target == Memory ||
                   target == MakeRoom || target == ReadReference || target == ReplaceChunk;
        case MakeRoom:
            return target == Length || target == Message || target == Range || target == Max ||
                   target == MakeChunk || target == Min || target == ReadArray || target == ImplicitSpan ||
                   target == CopyTo;
        case MakeChunk: return target == ObjectCtor || target == Allocate;
        case ReplaceChunk:
            return target == Min || target == ReadCtor || target == AsSpan || target == CopyTo ||
                   target == NextChunk || target == AddChar;
        case NextChunk: return target == FindChunk;
        case AppendBool: return target == BoolText || target == AppendText;
        case AppendMemory: return target == ViewGetter || target == AppendView;
        case AppendBuilder: return target == Length || target == AppendCore;
        case AppendBuilderSlice:
            return target == Guard || target == NullThrow || target == Length || target == IndexMessage ||
                   target == Range || target == AppendCore;
        case AppendCore:
            return target == Substring || target == AppendText || target == Length || target == CapacityMessage ||
                   target == Range || target == Min || target == Expand || target == RepeatCtor ||
                   target == ChunkCopy;
        case CapacityMessage: return target == Resource;
        case ClearBuilder: return target == SetLength;
        case SetLength:
            return target == Guard || target == MaxCapacity || target == Message || target == Range ||
                   target == Length || target == Repeat || target == FindChunk || target == Capacity ||
                   target == Min || target == Max || target == Allocate || target == PrefixCopy;
        case Repeat: return target == Guard || target == RepeatSpan || target == SpanFill || target == ExpandRepeat;
        case ExpandRepeat:
            return target == Length || target == CountMessage || target == Range || target == Expand ||
                   target == RepeatSpan || target == SpanFill;
        case RepeatSpan: return target == RepeatCtor;
        case SpanFill: return target == ScalarFill;
        case ScalarFill: return target == ContainsRefs || target == Accelerated || target == AddNative;
        case ChunkCopy:
            return target == Guard || target == Length || target == IndexMessage || target == Range ||
                   target == LongSourceMessage || target == ArgumentCtor || target == Min || target == ReadArray ||
                   target == WriteSlice || target == CopyTo;
        case ArrayCopy:
            return target == NullCheck || target == Guard || target == OffsetMessage || target == ArgumentCtor ||
                   target == ArrayCtor || target == WriteSlice || target == ChunkCopy;
        case InternalSlice: return target == MakeString || target == AddNative || target == BufferMove;
        case Snapshot:
            return target == Length || target == MakeString || target == StringLength ||
                   target == IndexMessage || target == Range || target == RawString ||
                   target == AddChar || target == ArrayData || target == BufferMove;
        case Substring:
            return target == Length || target == Guard || target == Range || target == StartMessage ||
                   target == LengthMessage || target == MakeString || target == RawString || target == StringLength ||
                   target == SpanCtor || target == ChunkCopy;
        case ReadArray: return target == ThrowRange || target == ArrayData || target == AddNative;
        case WriteSlice: return target == ThrowRange || target == AddNative || target == SpanCtor;
        case NullCheck: return target == NullThrow;
        case OffsetMessage: case LongSourceMessage: case StartMessage: case LengthMessage: return target == Resource;
        case MakeString: return target == StringTypeHandle || target == AsTable || target == AllocateString;
        case StringTypeHandle:
            return target == FromHandle || target == VirtualHandle || target == ToPointer || target == NativeCtor;
        case Line: case LineText: return target == AppendText;
        case AppendArray: return target == ArrayData || target == AppendRef;
        case AppendPart:
            return target == Guard || target == NullThrow || target == IndexMessage ||
                   target == Range || target == AppendRef;
        case AppendView: return target == ReadReference || target == ReadLength || target == AppendRef;
        case Slice:
            return target == Guard || target == NullThrow || target == StringLength || target == IndexMessage ||
                   target == Range || target == RawString || target == AddChar || target == AppendRef;
        case Guard: return target == Negative;
        case Negative: return target == NegativeMessage || target == FormatMessage || target == ActualCtor;
        case NullThrow: return target == NullCtor;
        case NegativeMessage: case IndexMessage: return target == Resource;
        case AppendText: return target == RawString || target == StringLength || target == AppendRef;
        case AppendRef: return target == ArrayData || target == AddChar || target == BufferMove || target == ExpandRef;
        case ExpandRef:
            return target == Length || target == CountMessage || target == Range || target == ReadCtor ||
                   target == AsSpan || target == CopyTo || target == Expand || target == AddChar || target == ImplicitSpan;
        case CountMessage: case ShortMessage: return target == Resource;
        case BufferMove:
            return target == ContainsRefs || target == AsByte || target == ByteMove || target == ReferenceMove;
        case CopyTo: return target == SpanLength || target == BufferMove || target == ThrowShort;
        case ImplicitSpan: return target == ArrayCtor;
        case AsSpan: case ArrayCtor: case RepeatCtor:
            return target == FromHandle || target == IsValue || target == ObjectGetType ||
                   target == TypeNotEqual || target == ThrowMismatch || target == ArrayData ||
                   (caller == RepeatCtor && (target == AddNative || target == ThrowRange)) ||
                   (caller == AsSpan && (target == AddNative || target == SpanCtor || target == ThrowRange));
        case IsValue: return target == VirtualValue;
        case ValueImpl:
            return target == GetNative || target == IsDescriptor || target == FromHandle || target == Subclass ||
                   target == AsTable || target == ValueFlag || target == KeepAlive;
        case GetNative: return target == NativeCtor;
        case ThrowShort: return target == ShortMessage || target == Argument;
        case ThrowRange: return target == DefaultRange || target == SimpleRange;
        case ThrowMismatch: return target == Mismatch;
        default: return false;
        }
    }

    static Bytes instantiation(Role caller, Role role) {
        if (role == StringTypeHandle) return {10, 1, 14};
        if (role == Guard) return {10, 1, 8};
        if (caller == ReadArray || caller == WriteSlice) return {10, 1, 19, 0};
        if (caller == AppendArray || caller == AppendView || caller == Snapshot || caller == InternalSlice ||
            caller == InsertArray || caller == InsertView || caller == InsertSpanRepeat ||
            caller == ReplaceCharRange || caller == ReplaceChunk || caller == MakeChunk)
            return {10, 1, 3};
        if (caller == SpanReplace) {
            if (role == AsUShort || role == BitCastUShort) return {10, 2, 30, 0, 7};
            if (role == ReplaceValue) return {10, 1, 7};
            return {10, 1, 30, 0};
        }
        if (role == RepeatSpan) return {10, 1, 3};
        if (caller == RepeatCtor || caller == SpanFill) return {10, 1, 19, 0};
        if (caller == Slice && role == AddChar) return {10, 1, 3};
        if (role == AsByte) return {10, 2, 30, 0, 5};
        if (role == Create) return {10, 1, 29, 30, 0};
        if (caller == CopyTo || caller == ArrayCtor) return {10, 1, 19, 0};
        if (caller == AppendRef || caller == ExpandRef || role == Allocate) return {10, 1, 3};
        return {10, 1, 30, 0};
    }

    void local_signature(Role role, const Method& method) const {
        if (!method.local_signature) {
            check(!method.local_count && role != SetLength && role != FindChunk && role != Repeat &&
                  role != ExpandRepeat && role != ScalarFill && role != ViewGetter &&
                  role != Append && role != Expand && role != Worker &&
                  role != CursorCtor && role != ChunkCount && role != CursorMove && role != SeriesMove &&
                  role != AppendRef && role != ExpandRef && role != AsSpan && role != ValueImpl &&
                  role != InternalSlice && role != Snapshot && role != Substring && role != MakeString &&
                  role != ChunkCopy && role != ArrayCopy &&
                  role != ReplaceCharRange && role != SpanReplace && role != ReplaceValue &&
                  role != InsertPart && role != InsertRef && role != InsertSpanRepeat &&
                  role != StringAsSpan && role != MakeRoom && role != ReplaceChunk && role != AppendCore,
                  "missing builder locals");
            return;
        }
        check(method.local_signature >> 24 == 17, "invalid builder local token");
        const auto local = blob(core, 17, method.local_signature & mask, 0);
        const bool shape =
            (role == ReplaceCharRange && signature_matches(local, {7, 7, 8, 8, 18, Builder, 8, 8, 8, 8})) ||
            (role == SpanReplace && local == Bytes{7, 1, 25}) ||
            (role == ReplaceValue && signature_matches(local, {
                7, 15, 25, 30, 0, 25, 25,
                21, 17, Vector128ElementType, 1, 30, 0, 21, 17, Vector128ElementType, 1, 30, 0,
                21, 17, Vector128ElementType, 1, 30, 0, 25,
                21, 17, Vector256ElementType, 1, 30, 0, 21, 17, Vector256ElementType, 1, 30, 0,
                21, 17, Vector256ElementType, 1, 30, 0, 25,
                21, 17, Vector512ElementType, 1, 30, 0, 21, 17, Vector512ElementType, 1, 30, 0,
                21, 17, Vector512ElementType, 1, 30, 0})) ||
            (role == InsertPart && local == Bytes{7, 1, 8}) ||
            (role == InsertRef && signature_matches(local, {7, 2, 18, Builder, 8})) ||
            (role == InsertSpanRepeat && signature_matches(local, {7, 4, 8, 10, 18, Builder, 8})) ||
            (role == StringAsSpan && signature_matches(local, {7, 1, 21, 17, ReadOnlyType, 1, 3})) ||
            (role == MakeRoom && signature_matches(local, {7, 5, 18, Builder, 8, 8, 8, 21, 17, ReadOnlyType, 1, 3})) ||
            (role == ReplaceChunk && signature_matches(local, {7, 2, 8, 21, 17, ReadOnlyType, 1, 3})) ||
            (role == AppendCore && local == Bytes{7, 1, 8}) ||
            (role == SetLength && signature_matches(local, {7, 4, 8, 18, Builder, 8, 29, 3})) ||
            (role == FindChunk && signature_matches(local, {7, 1, 18, Builder})) ||
            (role == Repeat && signature_matches(local, {7, 3, 29, 3, 8, 21, 17, SpanType, 1, 3})) ||
            (role == ExpandRepeat && signature_matches(local, {7, 5, 29, 3, 8, 8, 8, 21, 17, SpanType, 1, 3})) ||
            (role == ScalarFill && signature_matches(local, {7, 7, 25, 21, 17, VectorElementType, 1, 5,
                                                            16, 5, 25, 25, 25, 25})) ||
            (role == ViewGetter && signature_matches(local, {7, 6, 16, 19, 0, 8, 28, 25, 8, 21, 17, SpanType, 1, 19, 0})) ||
            ((role == CursorCtor || role == ChunkCount) && local == Bytes{7, 1, 8}) ||
            (role == CursorMove && signature_matches(local, {7, 1, 18, Builder})) ||
            (role == SeriesMove && local == Bytes{7, 2, 8, 8}) ||
            (role == ChunkCopy &&
             signature_matches(local, {7, 7, 18, Builder, 8, 8, 8, 8, 8, 21, 17, ReadOnlyType, 1, 3})) ||
            (role == ArrayCopy && signature_matches(local, {7, 1, 21, 17, SpanType, 1, 3})) ||
            (role == Snapshot && signature_matches(local, {7, 5, 14, 18, Builder, 29, 3, 8, 8})) ||
            (role == InternalSlice && local == Bytes{7, 1, 25}) ||
            (role == Substring && local == Bytes{7, 2, 8, 14}) ||
            (role == MakeString && signature_matches(local, {7, 1, 17, NativeHandleType})) ||
            ((role == Append || role == Expand) && local == Bytes{7, 2, 8, 29, 3}) ||
            (role == Worker && signature_matches(local, {7, 2, 17, Flags, 29, 30, 0})) ||
            (role == AppendRef && local == Bytes{7, 3, 29, 3, 8, 16, 3}) ||
            (role == ExpandRef && signature_matches(local, {7, 4, 8, 8, 8, 21, 17, ReadOnlyType, 1, 3})) ||
            (role == AsSpan && signature_matches(local, {7, 1, 21, 17, SpanType, 1, 30, 0})) ||
            (role == ValueImpl && signature_matches(local, {7, 1, 17, NativeHandleType}));
        check(shape && method.local_count == local[1], "wrong builder locals");
    }

    void type_operand(Role role, const Instruction& ins) const {
        if (role == ValueImpl) {
            check(ins.op == 0xd0 && ins.operand == owner(ValueType), "invalid ValueType token");
            return;
        }
        check(ins.operand >> 24 == 27, "expected closed TypeSpec");
        const auto raw = blob(core, 27, ins.operand & mask, 0);
        if (ins.op == 0xfe15) {
            check((role == CharMemoryCtor && signature_matches(raw, {21, 17, CharMemoryType, 1, 19, 0})) ||
                  (role == StringAsSpan && signature_matches(raw, {21, 17, ReadOnlyType, 1, 3})) ||
                  (role == ReadArray && signature_matches(raw, {21, 17, ReadOnlyType, 1, 19, 0})) ||
                  (role == AsSpan && signature_matches(raw, {21, 17, SpanType, 1, 30, 0})) ||
                  ((role == ArrayCtor || role == RepeatCtor) && signature_matches(raw, {21, 17, SpanType, 1, 19, 0})),
                  "invalid Span initialization");
        } else if (ins.op == 0xd0) {
            check((role == StringTypeHandle && raw == Bytes{30, 0}) ||
                  (role == Worker && raw == Bytes{29, 30, 0}) ||
                  (role == AsSpan && (raw == Bytes{30, 0} || raw == Bytes{29, 30, 0})) ||
                  ((role == ArrayCtor || role == RepeatCtor) && (raw == Bytes{19, 0} || raw == Bytes{29, 19, 0})),
                  "invalid handle operand");
        } else {
            check(((role == Allocate || ((role == BufferMove || role == SpanReplace) && ins.op == 0xfe1c)) &&
                   raw == Bytes{30, 0}),
                  "invalid allocation element");
        }
    }
