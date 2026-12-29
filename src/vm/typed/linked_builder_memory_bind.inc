    // A view never hands a managed address to the caller. Validate even
    // the unvisited MemoryManager and type-equality branches before entry.
    void view_layout() const {
        check(core.classes.at(owner(AuxiliaryType)).base == owner(ValueType) &&
              core.classes.at(owner(TableType)).base == owner(ValueType) &&
              core.classes.at(owner(RangeType)).base == owner(ArgumentType) &&
              core.classes.at(owner(ArgumentType)).base == owner(SystemFaultType) &&
              core.classes.at(owner(ManagerType)).base == owner(ObjectType), "wrong character view hierarchy");
        metadata::TypeNode character;
        character.kind = metadata::ElementType::Char;
        metadata::validate_generic_constraints(core.pe, t, owner(ManagerType), {character});
    }

    static bool view_call(Role caller, Role target) {
        switch (caller) {
        case ViewTail: case ViewSlice: return target == ThrowNamed || target == ViewCtor;
        case ViewGetter:
            switch (target) {
            case NullReference: case FromHandle: case ViewEqual: case ViewGetType: case RawString:
            case AsCharacter: case AsText: case StringLength: case ObjectSize: case AsArray:
            case ArrayData: case AsManager: case ManagerSpan: case SpanReference: case SpanLength:
            case ThrowRange: case AddUnsigned: case ReadCtor: return true;
            default: return false;
            }
        case ViewEqual: return target == VirtualEqual;
        case ViewGetType: return target == ArrayTable || target == RuntimeClass || target == ViewKeep;
        case RuntimeClass: return target == ExposedClass || target == SlowClass;
        case ExposedClass: return target == AsAddress;
        case ObjectSize: return target == ArrayTable || target == HasSize;
        case ThrowRange: return target == SimpleRange;
        case ThrowNamed: return target == ArgumentName || target == NamedRange;
        case NamedRange: return target == RangeMessage || target == BaseNamed || target == SetResult;
        case SimpleRange: return target == RangeMessage || target == BaseRange || target == SetResult;
        case RangeMessage: return target == Resource;
        case BaseNamed: case BaseRange: return target == SystemFaultCtor || target == SetResult;
        default: return cursor_call(caller, target);
        }
    }

    bool view_spec(Role role, const Bytes& raw) const {
        switch (role) {
        case AsAddress: return raw == Bytes{10, 1, 24};
        case AsText: return raw == Bytes{10, 1, 14};
        case AsArray: return raw == Bytes{10, 1, 29, 19, 0};
        case AsManager: return signature_matches(raw, {10, 1, 21, 18, ManagerType, 1, 19, 0});
        case AsCharacter: return raw == Bytes{10, 2, 3, 19, 0};
        default: return raw == Bytes{10, 1, 19, 0};
        }
    }

    Field view_field(Role role, const Instruction& ins) const {
        const auto token = ins.operand;
        const auto row = token & mask;
        if (token >> 24 == 10) {
            if (role == ReadCtor || role == SpanLength)
                return span_field(role, ins);
            check(span_member(row, CharMemoryType, role) &&
                  (role == ViewCtor ? ins.op == 0x7d :
                   (role == ViewLength || role == ViewGetter || role == ViewTail || role == ViewSlice) &&
                   ins.op == 0x7b), "invalid character view field");
            const auto name = t.string(t.get(10, row, 1));
            const auto signature = blob(core, 10, row, 2);
            if (name == "_length" && signature == Bytes{6, 8}) return MemoryLength;
            check(role != ViewLength, "wrong memory length field");
            if (name == "_object" && signature == Bytes{6, 28}) return MemoryItems;
            if (name == "_index" && signature == Bytes{6, 8}) return MemoryIndex;
            unsupported("bad character memory field signature");
        }
        const auto found = core.owners.find(token);
        check(token >> 24 == 4 && found != core.owners.end(), "missing character view field");
        const auto name = t.string(t.get(4, row, 1));
        const auto sig = blob(core, 4, row, 2);
        const auto flags = t.get(4, row, 0);
        const auto type = found->second;
        if (type == owner(TableType) && ins.op == 0x7b) {
            if (role == RuntimeClass && flags == 6 && name == "AuxiliaryData" &&
                signature_matches(sig, {6, 15, 17, AuxiliaryType})) return AuxData;
            if (role == HasSize && flags == 1 && name == "Flags" && sig == Bytes{6, 9}) return ComponentFlags;
        }
        if (type == owner(AuxiliaryType) && role == ExposedClass && ins.op == 0x7c && flags == 1 &&
            name == "ExposedClassObjectRaw" && sig == Bytes{6, 24}) return ClassData;
        if (type == owner(ArgumentType) && role == BaseNamed && ins.op == 0x7d && flags == 0x21 &&
            name == "_paramName" && sig == Bytes{6, 14}) return ParamName;
        return cursor_field(role, ins);
    }

    uint32_t view_type(Role role, const Instruction& ins) const {
        if (ins.op == 0x75) {
            check(role == ViewEqual && ins.operand == owner(RuntimeType), "unexpected Type equality test");
        } else if (ins.op == 0x74) {
            check(role == ViewGetter && ins.operand == owner(StringType), "unexpected memory owner cast");
        } else {
            check(role == ViewGetter && ins.op == 0xd0, "unexpected view type handle");
            if (ins.operand >> 24 == 27) {
                check(blob(core, 27, ins.operand & mask, 0) == Bytes{19, 0}, "wrong memory element variable");
                return plan.character_type;
            }
            check(ins.operand == owner(CharType) || ins.operand == owner(StringType), "wrong view type handle");
        }
        return (ins.operand & mask) << 2;
    }
