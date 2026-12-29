    // A chunk reference is an ordinal in exactly one builder. The many-
    // chunk path additionally owns an array and a shared traversal index.
    void cursor_layout() const {
        const auto& types = core.classes;
        check(types.at(owner(CursorType)).enclosing == owner(Builder) &&
              types.at(owner(CursorType)).base == owner(ValueType) &&
              types.at(owner(SeriesType)).enclosing == owner(CursorType) &&
              types.at(owner(SeriesType)).base == owner(ObjectType) &&
              types.at(owner(CharMemoryType)).base == owner(ValueType) &&
              types.at(owner(InvalidType)).base == owner(SystemFaultType) &&
              types.at(owner(SystemFaultType)).base == owner(FaultType) &&
              types.at(owner(FaultType)).base == owner(ObjectType), "wrong cursor hierarchy");
        metadata::TypeNode character;
        character.kind = metadata::ElementType::Char;
        metadata::validate_generic_constraints(core.pe, t, owner(CharMemoryType), {character});
        struct Member {
            std::string_view name;
            uint32_t flags;
            std::vector<uint16_t> signature;
        };
        const auto check_layout = [&](Scope type, std::initializer_list<Member> expected) {
            const auto row = owner(type) & mask;
            const auto end = row == t.count(2) ? t.count(4) + 1 : t.get(2, row + 1, 4);
            auto item = expected.begin();
            for (auto i = t.get(2, row, 4); i < end; ++i) {
                const auto flags = t.get(4, i, 0);
                if (flags & 0x10u) continue;
                check(item != expected.end() && item->flags == flags &&
                      t.string(t.get(4, i, 1)) == item->name &&
                      signature_matches(blob(core, 4, i, 2), item->signature), "invalid cursor field layout");
                ++item;
            }
            check(item == expected.end(), "missing cursor field");
        };
        check_layout(CursorType, {{"_firstChunk", 0x21, {6, 18, Builder}}, {"_currentChunk", 1, {6, 18, Builder}},
                                  {"_manyChunks", 0x21, {6, 18, SeriesType}}});
        check_layout(SeriesType, {{"_chunks", 0x21, {6, 29, 18, Builder}}, {"_chunkPos", 1, {6, 8}}});
        check_layout(CharMemoryType, {{"_object", 0x23, {6, 28}}, {"_index", 0x23, {6, 8}},
                                      {"_length", 0x23, {6, 8}}});
    }

    static bool cursor_call(Role caller, Role target) {
        switch (caller) {
        case CursorCreate: return target == CursorCtor;
        case CursorCtor: return target == ChunkCount || target == SeriesCtor;
        case SeriesCtor: case FaultInit: return target == ObjectCtor;
        case CursorMove: return target == SeriesMove;
        case CursorCurrent: return target == InvalidThrow || target == CharMemoryCtor;
        case CharMemoryCtor: return target == ThrowRange;
        case InvalidThrow: return target == InvalidMessage || target == InvalidCtor;
        case InvalidMessage: case DefaultMessage: return target == Resource;
        case InvalidCtor: return target == DefaultMessage || target == SystemFaultCtor || target == SetResult;
        case SystemFaultCtor: return target == FaultCtor || target == SetResult;
        case FaultCtor: return target == FaultInit;
        default: return false;
        }
    }

    Field cursor_field(Role role, const Instruction& ins) const {
        const auto token = ins.operand;
        const auto row = token & mask;
        const bool load = ins.op == 0x7b;
        const bool store = ins.op == 0x7d;
        if (token >> 24 == 10) {
            check(role == CharMemoryCtor && store && span_member(row, CharMemoryType, role),
                  "unexpected memory field reference");
            const auto name = t.string(t.get(10, row, 1));
            const auto sig = blob(core, 10, row, 2);
            if (name == "_object" && sig == Bytes{6, 28}) return MemoryItems;
            if (name == "_index" && sig == Bytes{6, 8}) return MemoryIndex;
            if (name == "_length" && sig == Bytes{6, 8}) return MemoryLength;
            unsupported("invalid chunk memory field");
        }
        const auto found = core.owners.find(token);
        check(token >> 24 == 4 && found != core.owners.end(), "missing cursor field definition");
        const auto type = found->second;
        const auto name = t.string(t.get(4, row, 1));
        if (type == owner(Builder) && load) {
            if (name == "m_ChunkPrevious" &&
                (role == CursorMove || role == ChunkCount || role == SeriesCtor)) return Previous;
            if (name == "m_ChunkChars" && role == CursorCurrent) return Chars;
            if (name == "m_ChunkLength" && role == CursorCurrent) return Used;
        }
        if (type == owner(CursorType)) {
            if ((role == CursorCtor && store) || (role == CursorMove && load)) {
                if (name == "_firstChunk") return CursorFirst;
                if (name == "_manyChunks") return CursorSeries;
            }
            if (name == "_currentChunk" && (role == CursorMove || (role == CursorCtor && store) ||
                (role == CursorCurrent && load))) return CursorItem;
        }
        if (type == owner(SeriesType)) {
            if (name == "_chunks" && ((role == SeriesCtor && (load || store)) ||
                (role == SeriesMove && load))) return Items;
            if (name == "_chunkPos" && ((role == SeriesCtor && store) ||
                (role == SeriesMove && (load || store)))) return Position;
        }
        if (type == owner(FaultType) && store) {
            const auto sig = blob(core, 4, row, 2);
            const auto flags = t.get(4, row, 0);
            if (role == FaultCtor && name == "_message" && flags == 3 && sig == Bytes{6, 14}) return ErrorText;
            if (role == FaultInit && name == "_xcode" && flags == 0x21 && sig == Bytes{6, 8}) return ErrorCode;
            if ((role == FaultInit || role == SetResult) && name == "_HResult" &&
                flags == 1 && sig == Bytes{6, 8}) return ErrorResult;
        }
        unsupported("invalid builder cursor field");
    }
