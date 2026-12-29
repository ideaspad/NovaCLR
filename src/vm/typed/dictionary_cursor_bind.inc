// Included in novaclr::vm after pair_collection_bind.inc. Use the same
// MemberRef, signature, FieldDef and MethodDef checks as the pair interface.
namespace {
namespace pair_binding {

struct CursorBinder : Definitions {
    using C = typed::DictionaryCursor;
    C& graph;
    uint32_t cursor, entry, view;

    bool keys() const { return graph.projection == C::Keys; }
    uint32_t part() const { return keys() ? 0u : 1u; }
    Pattern view_type() const { return {0x15,0x12,view,2,0x13,0,0x13,1}; }

    Pattern cursor_type() const { return {0x15,0x11,cursor,2,0x13,0,0x13,1}; }
    Pattern entry_type() const { return {0x15,0x11,entry,2,0x13,0,0x13,1}; }

    void bind(C::Target target, const Method& m, uint32_t peak, std::initializer_list<uint32_t> ops) {
        auto& body = graph.bodies[target];
        auto& fn = body.fn;
        require(!fn.method && !m.has_sections && m.il_size && m.il_size <= (target == C::ArgumentName ? 2048u : 256u) &&
                m.max_stack >= peak && m.max_stack <= 8, "invalid dictionary cursor method bounds");
        if (target == C::Advance) {
            const auto rid = m.local_signature & mask;
            require(m.local_count == 2 && (m.local_signature >> 24) == 17 && rid && rid <= tables.count(17) &&
                    match(tables.blob(tables.get(17, rid, 0)), {7,2,0x10,0x15,0x11,entry,2,0x13,0,0x13,1,8}),
                    "invalid dictionary cursor local types");
            fn.locals = {{typed::Kind::ByRef, entry}, {typed::Kind::I32}};
        } else if (target == C::ViewGetter) {
            const auto rid = m.local_signature & mask;
            require(m.local_count == 1 && (m.local_signature >> 24) == 17 && rid && rid <= tables.count(17) &&
                    match(tables.blob(tables.get(17, rid, 0)), {7,1,0x15,0x12,view,2,0x13,0,0x13,1}),
                    "invalid dictionary view local type");
            fn.locals = {{typed::Kind::IntMap, graph.family()}};
        } else require(!m.local_signature && !m.local_count, "unexpected dictionary cursor locals");
        fn.owner = core.view().owners.at(m.token);
        fn.origin = &core.image;
        fn.method = &m;
        if (fn.owner == cursor || fn.owner == dictionary || fn.owner == pair || fn.owner == view)
            fn.declaring_arguments = {{typed::Kind::I32}, {typed::Kind::I32}};
        typed::decode(core.view(), fn);
        if (target == C::ArgumentName) {
            // ThrowHelper.GetArgumentName dispatches through a switch over
            // ExceptionArgument. Verify every arm and the default branch.
            require(fn.code.size() >= 5 && fn.code[0].op == 2 && fn.code[1].op == 0x45 &&
                    fn.code[2].op == 0x38 && fn.code.size() == 5 + 2 * fn.code[1].targets.size() &&
                    fn.code[2].target == fn.code.size() - 2, "invalid dictionary argument-name switch");
            for (size_t i = 3; i < fn.code.size(); i += 2) {
                const auto slot = (i - 3) / 2;
                require(fn.code[i].op == 0x72 && fn.code[i+1].op == 0x2a &&
                        (slot == fn.code[1].targets.size() || fn.code[1].targets[slot] == i),
                        "invalid dictionary argument-name target");
            }
        } else {
            require(fn.code.size() == ops.size(), "unsupported dictionary cursor body length");
            size_t pos = 0;
            for (const auto op : ops)
                require(fn.code[pos++].op == op, "unsupported dictionary cursor instruction");
        }
        for (const auto& ins : fn.code) {
            require(!ins.is_volatile && !ins.alignment && !ins.tail && !ins.read_only && !ins.constraint,
                    "unsupported dictionary cursor prefix");
            if (ins.op != 0x72 || graph.literals.count(ins.operand)) continue;
            auto text = metadata::UserStringHeap(core.pe).read(ins.operand, m.il_offset + ins.il + 1, 256);
            graph.literal_units += text.size();
            graph.literals.emplace(ins.operand, std::move(text));
        }
        body.fields.assign(fn.code.size(), C::None);
        body.calls.assign(fn.code.size(), C::Size);
        graph.bytes += m.il_size;
    }

    const typed::Instruction& at(C::Target target, size_t index) const {
        return graph.bodies[target].fn.code.at(index);
    }

    void access(C::Field slot, uint32_t owner, std::string_view name, const Pattern& shape, uint32_t flags,
                std::initializer_list<std::pair<C::Target, size_t>> sites) {
        const auto type = owner == dictionary ? dictionary_type() : owner == cursor ? cursor_type() :
                          owner == view ? view_type() : owner == pair ? pair_type() : entry_type();
        field(owner, name, shape, flags);
        for (const auto& site : sites) {
            const auto& ins = at(site.first, site.second);
            require(ins.op == 0x7b || ins.op == 0x7c || ins.op == 0x7d, "wrong dictionary field site");
            member(ins.operand, type, name, shape);
            auto& bound = graph.bodies[site.first].fields.at(site.second);
            require(bound == C::None, "duplicate dictionary cursor field binding");
            bound = slot;
        }
    }

    void fields() {
        // A scalar cursor omits the three instructions which write the
        // return mode and the three which finish constructing a pair.
        const auto skip = view ? 3u : 0u;
        const Pattern owner{6,0x15,0x12,dictionary,2,0x13,0,0x13,1};
        access(C::Dictionary, cursor, "_dictionary", owner, 0x21,
               {{C::Construct,2},{C::Advance,3},{C::Advance,9},{C::Advance,38-skip},{C::Advance,43-skip}});
        access(C::Version, cursor, "_version", {6,8}, 0x21, {{C::Construct,6},{C::Advance,1}});
        access(C::Index, cursor, "_index", {6,8}, 1,
               {{C::Construct,9},{C::Advance,13},{C::Advance,18},{C::Advance,36-skip},{C::Advance,47-skip}});
        const Pattern item = view ? Pattern{6,0x13,part()} : Pattern{6,0x15,0x11,pair,2,0x13,0,0x13,1};
        access(C::Item, cursor, !view ? "_current" : keys() ? "_currentKey" : "_currentValue", item, 1,
               {{C::Construct,14-skip},{C::Advance,32-skip},{C::Advance,49-skip},{C::Current,1}});
        access(C::MapVersion, dictionary, "_version", {6,8}, 1, {{C::Construct,5},{C::Advance,4}});
        access(C::Count, dictionary, "_count", {6,8}, 1, {{C::Advance,39-skip},{C::Advance,44-skip}});
        access(C::Entries, dictionary, "_entries", {6,0x1d,0x15,0x11,entry,2,0x13,0,0x13,1}, 1, {{C::Advance,10}});
        access(C::Link, entry, "next", {6,8}, 6, {{C::Advance,23}});
        if (view) {
            access(keys() ? C::EntryKey : C::EntryValue, entry, keys() ? "key" : "value",
                   {6,0x13,part()}, 6, {{C::Advance,28}});
            access(C::ViewDictionary, view, "_dictionary", owner, 0x21,
                   {{C::Create,1},{C::ViewCtor,8},{C::ViewCount,1}});
            access(C::ViewCache, dictionary, keys() ? "_keys" : "_values",
                   {6,0x15,0x12,view,2,0x13,0,0x13,1}, 1, {{C::ViewGetter,1},{C::ViewGetter,10}});
            access(C::Count, dictionary, "_count", {6,8}, 1, {{C::MapCount,1}});
            access(C::FreeCount, dictionary, "_freeCount", {6,8}, 1, {{C::MapCount,3}});
        } else {
            access(C::ReturnType, cursor, "_getEnumeratorRetType", {6,8}, 0x21, {{C::Construct,12}});
            access(C::EntryKey, entry, "key", {6,0x13,0}, 6, {{C::Advance,28}});
            access(C::EntryValue, entry, "value", {6,0x13,1}, 6, {{C::Advance,30}});
            access(C::PairKey, pair, "key", {6,0x13,0}, 0x21, {{C::MakePair,2}});
            access(C::PairValue, pair, "value", {6,0x13,1}, 0x21, {{C::MakePair,5}});
        }
    }

    void dispose_slot(uint32_t disposable) const {
        require(core.view().classes.at(disposable).is_interface, "invalid dictionary cursor Dispose contract");
        const auto& slot = method(disposable, "Dispose", {0x20,0,1}, 0x05c6u);
        uint32_t matches = 0;
        for (uint32_t i = 1; i <= tables.count(9); ++i)
            if (tables.get(9, i, 0) == (cursor & mask) && tables.get(9, i, 1) == ((disposable & mask) << 2))
                ++matches;
        require(matches == 1, "missing or ambiguous dictionary cursor Dispose interface");
        // The constrained call and the direct one share an implicit slot.
        for (uint32_t i = 1; i <= tables.count(25); ++i) {
            if (tables.get(25, i, 0) != (cursor & mask)) continue;
            const auto decl = tables.get(25, i, 2);
            const auto rid = decl >> 1;
            if (decl & 1u)
                require(tables.string(tables.get(10, rid, 1)) != "Dispose", "explicit cursor Dispose member");
            else require(rid != (slot.token & mask), "explicit cursor Dispose slot");
        }
    }

    void failure(uint32_t helper, uint32_t resources, uint32_t exception) {
        const auto& failed = method(helper, "ThrowInvalidOperationException_InvalidOperation_EnumFailedVersion",
                                    {0,0,1}, 0x93);
        const auto& text = method(resources, "get_InvalidOperation_EnumFailedVersion", {0,0,0x0e}, 0x893);
        bind(C::VersionError, failed, 1, {0x28,0x73,0x7a});
        bind(C::VersionText, text, 1, {0x72,0x28,0x2a});
        graph.bodies[C::LoadResource].fn.method = &method(resources, "GetResourceString", {0,1,0x0e,0x0e}, 0x93);
        graph.bodies[C::NewException].fn.method = &method(exception, ".ctor", {0x20,1,1,0x0e}, 0x1886);
        direct(C::Advance, 6, C::VersionError);
        direct(C::VersionError, 0, C::VersionText);
        direct(C::VersionError, 1, C::NewException);
        direct(C::VersionText, 1, C::LoadResource);
    }

    void direct(C::Target from, size_t index, C::Target to) {
        const auto& ins = at(from, index);
        require((ins.op == 0x28 || ins.op == 0x73) && ins.operand == graph.bodies[to].fn.method->token,
                "invalid dictionary direct call");
        graph.bodies[from].calls.at(index) = to;
    }

    void null_argument(uint32_t argument, uint32_t helper, uint32_t exception) {
        const auto& empty = method(helper, "ThrowArgumentNullException", {0,1,1,0x11,argument}, 0x93);
        const auto& label = method(helper, "GetArgumentName", {0,1,0x0e,0x11,argument}, 0x91);
        bind(C::NullError, empty, 1, {2,0x28,0x73,0x7a});
        bind(C::ArgumentName, label, 1, {});
        graph.bodies[C::NewNullException].fn.method = &method(exception, ".ctor", {0x20,1,1,0x0e}, 0x1886);
        direct(C::ViewCtor, 5, C::NullError);
        direct(C::NullError, 1, C::ArgumentName);
        direct(C::NullError, 2, C::NewNullException);

        field(argument, "value__", {6,8}, 0x606);
        const auto literal = field(argument, "dictionary", {6,0x11,argument}, 0x8056);
        const auto arg = at(C::ViewCtor, 4).operand;
        bool found = false;
        for (uint32_t i = 1; i <= tables.count(11); ++i) {
            if (tables.get(11, i, 1) != literal << 2) continue;
            const auto data = tables.blob(tables.get(11, i, 2));
            require(!found && tables.get(11, i, 0) == 8 && data.size == 4, "invalid dictionary argument literal");
            for (uint32_t j = 0; j < 4; ++j)
                require(core.image.bytes.at(data.offset + j) == ((arg >> (8 * j)) & 0xffu),
                        "wrong dictionary argument literal");
            found = true;
        }
        require(found && arg < at(C::ArgumentName, 1).targets.size(), "missing dictionary argument literal");
    }

    void collection(uint32_t object, uint32_t collection_type, uint32_t iterator) {
        interface_spec(view, {0x15,0x12,collection_type,1,0x13,part()});
        interface_spec(cursor, {0x15,0x12,iterator,1,0x13,part()});
        const auto getter = keys() ? "get_Keys" : "get_Values";
        const Pattern ctor{0x20,1,1,0x15,0x12,dictionary,2,0x13,0,0x13,1};
        bind(C::ViewGetter, method(dictionary, getter, {0x20,0,0x15,0x12,view,2,0x13,0,0x13,1}, 0x886),
             3, {2,0x7b,0x25,0x2d,0x26,2,2,0x73,0x25,0x0a,0x7d,6,0x2a});
        bind(C::ViewCtor, method(view, ".ctor", ctor, 0x1886), 2, {2,0x28,3,0x2d,0x17,0x28,2,3,0x7d,0x2a});
        bind(C::ObjectCtor, method(object, ".ctor", {0x20,0,1}, 0x1886), 0, {0x2a});
        member(at(C::ViewGetter, 7).operand, view_type(), ".ctor", ctor);
        graph.bodies[C::ViewGetter].calls.at(7) = C::ViewCtor;
        direct(C::ViewCtor, 1, C::ObjectCtor);
        require(at(C::ViewGetter, 3).target == 12 && at(C::ViewCtor, 3).target == 6,
                "invalid dictionary collection branch");

        const Pattern count{0x20,0,8};
        bind(C::ViewCount, method(view, "get_Count", count, 0x09e6), 1, {2,0x7b,0x6f,0x2a});
        bind(C::MapCount, method(dictionary, "get_Count", count, 0x09e6), 2, {2,0x7b,2,0x7b,0x59,0x2a});
        member(at(C::ViewCount, 2).operand, dictionary_type(), "get_Count", count);
        graph.bodies[C::ViewCount].calls.at(2) = C::MapCount;

        bind(C::Create, method(view, "GetEnumerator", {0x20,0,0x15,0x11,cursor,2,0x13,0,0x13,1}, 0x86),
             1, {2,0x7b,0x73,0x2a});
        bind(C::Construct, method(cursor, ".ctor", ctor, 0x1883), 2,
             {2,3,0x7d,2,3,0x7b,0x7d,2,0x16,0x7d,2,0x7c,0xfe15,0x2a});
        member(at(C::Create, 2).operand, cursor_type(), ".ctor", ctor);
        bind(C::Current, method(cursor, "get_Current", {0x20,0,0x13,part()}, 0x09e6), 1, {2,0x7b,0x2a});
        bind(C::Advance, method(cursor, "MoveNext", {0x20,0,2}, 0x01e6), 4,
             {2,0x7b,2,0x7b,0x7b,0x2e,0x28,0x2b,2,0x7b,0x7b,2,2,0x7b,0x0b,7,0x17,0x58,0x7d,7,
              0x8f,0x0a,6,0x7b,0x15,0x32,2,6,0x7b,0x7d,0x17,0x2a,2,0x7b,2,0x7b,0x7b,
              0x37,2,2,0x7b,0x7b,0x17,0x58,0x7d,2,0x7c,0xfe15,0x16,0x2a});
    }

    void pairs() {
        const Pattern cursor_ctor{0x20,2,1,0x15,0x12,dictionary,2,0x13,0,0x13,1,8};
        const Pattern pair_ctor{0x20,2,1,0x13,0,0x13,1};
        bind(C::Create, method(dictionary, "GetEnumerator", {0x20,0,0x15,0x11,cursor,2,0x13,0,0x13,1}, 0x86),
             2, {2,0x18,0x73,0x2a});
        bind(C::Construct, method(cursor, ".ctor", cursor_ctor, 0x1883), 2,
             {2,3,0x7d,2,3,0x7b,0x7d,2,0x16,0x7d,2,4,0x7d,2,0x7c,0xfe15,0x2a});
        bind(C::MakePair, method(pair, ".ctor", pair_ctor, 0x1886), 2, {2,3,0x7d,2,4,0x7d,0x2a});
        bind(C::Current, method(cursor, "get_Current", {0x20,0,0x15,0x11,pair,2,0x13,0,0x13,1}, 0x09e6),
             1, {2,0x7b,0x2a});
        bind(C::Advance, method(cursor, "MoveNext", {0x20,0,2}, 0x01e6), 4,
             {2,0x7b,2,0x7b,0x7b,0x2e,0x28,0x2b,2,0x7b,0x7b,2,2,0x7b,0x0b,7,0x17,0x58,0x7d,7,
              0x8f,0x0a,6,0x7b,0x15,0x32,2,6,0x7b,6,0x7b,0x73,0x7d,0x17,0x2a,2,0x7b,2,0x7b,0x7b,
              0x37,2,2,0x7b,0x7b,0x17,0x58,0x7d,2,0x7c,0xfe15,0x16,0x2a});
        member(at(C::Create,2).operand, cursor_type(), ".ctor", cursor_ctor);
        member(at(C::Advance,31).operand, pair_type(), ".ctor", pair_ctor);
        graph.bodies[C::Advance].calls.at(31) = C::MakePair;
    }

    void build(uint32_t disposable) {
        graph.module = &core.view();
        graph.image = &core.image;
        dispose_slot(disposable);
        if (!view) pairs();
        bind(C::Dispose, method(cursor, "Dispose", {0x20,0,1}, 0x01e6), 0, {0x2a});
        fields();
        graph.bodies[C::Create].calls.at(2) = C::Construct;
        const auto test = view ? 32u : 35u;
        require(at(C::Advance,5).target == test && at(C::Advance,7).target == test &&
                at(C::Advance,25).target == test && at(C::Advance,test+5).target == 8,
                "invalid dictionary cursor branch or exception target");
        const auto type = [&](uint32_t token, const Pattern& expected) {
            return token >> 24 == 27 && spec(token & mask, expected);
        };
        const auto item = view ? Pattern{0x13,part()} : pair_type();
        require(type(at(C::Construct, view ? 12 : 15).operand, item) && type(at(C::Advance,test+15).operand, item) &&
                type(at(C::Advance,20).operand, entry_type()), "invalid dictionary cursor address type");
    }
};

}  // namespace pair_binding
}  // namespace

const typed::DictionaryCursor* ManagedCalls::dictionary_cursor(const typed::Call& call) const {
    const auto part = typed::DictionaryCursor::select(call);
    if (!index_ || part == typed::DictionaryCursor::Variants) return nullptr;
    return index_->dictionary_cursors[part].get();
}

const typed::DictionaryCursor* ManagedCalls::bind_dictionary_cursor(const typed::Module& source,
                                                                     const typed::Call& call) {
    using Cursor = typed::DictionaryCursor;
    if (Cursor::entry(call) == Cursor::Size) return nullptr;
    const auto part = Cursor::select(call);
    // Keep the pre-existing standalone projection for registries without a
    // CoreLib. A registered definition must bind completely before execution.
    if (std::none_of(images_.begin(), images_.end(), [](const Image* image) {
        return image->assembly_name == "System.Private.CoreLib";
    })) return nullptr;
    if (!index_) index_ = std::make_unique<Index>(images_);
    auto& index = *index_;
    if (!index.by_image.count(&source.image)) throw ParseError{4, 0, "unregistered dictionary cursor source"};
    auto& cached = index.dictionary_cursors[part];
    if (cached) return cached.get();
    const auto dictionary = index.catalog.resolve(core_identity, "System.Collections.Generic.Dictionary`2");
    const auto& core = *index.modules.at(dictionary.module);
    if (core.module_init || core.identity != core_identity || !typed::linked_core_module(core.view()))
        throw ParseError{4, 0, "invalid dictionary cursor module"};
    const auto resolve = [&](std::string_view name) {
        const auto type = index.catalog.resolve(core_identity, name);
        if (type.module != dictionary.module) throw ParseError{4, 0, "wrong dictionary cursor type origin"};
        return 0x02000000u | type.type_rid;
    };
    const auto& t = core.tables;
    const auto value_type = resolve("System.ValueType");
    const auto object = resolve("System.Object");
    const auto nested = [&](uint32_t owner, std::string_view name, uint32_t flags, uint32_t base) {
        uint32_t rid = 0;
        for (uint32_t i = 1; i <= t.count(41); ++i) {
            if (t.get(41, i, 1) != (owner & 0xffffffu)) continue;
            const auto child = t.get(41, i, 0);
            if (t.string(t.get(2, child, 1)) != name) continue;
            if (rid || !t.string(t.get(2, child, 2)).empty() || t.get(2, child, 0) != flags ||
                t.get(2, child, 3) != ((base & 0xffffffu) << 2))
                throw ParseError{4, 0, "invalid dictionary nested type"};
            rid = child;
        }
        if (!rid) throw ParseError{4, 0, "missing dictionary nested type"};
        return 0x02000000u | rid;
    };
    const auto map = 0x02000000u | dictionary.type_rid;
    const auto pair = resolve("System.Collections.Generic.KeyValuePair`2");
    const auto view = part == Cursor::Pairs ? 0u :
        nested(map, part == Cursor::Keys ? "KeyCollection" : "ValueCollection", 0x100102, object);
    const auto cursor = nested(view ? view : map, "Enumerator", 0x10010a, value_type);
    const auto entry = nested(map, "Entry", 0x10010b, value_type);
    if (core.view().classes.at(map).attributes != 0x102001u || core.view().classes.at(pair).attributes != 0x102109u)
        throw ParseError{4, 0, "invalid dictionary cursor owner"};
    metadata::TypeNode integer;
    integer.kind = metadata::ElementType::I4;
    for (auto type : {map, pair, cursor, entry, view}) {
        if (!type) continue;
        if (core.signatures().type_arity(type) != 2) throw ParseError{4, 0, "invalid dictionary cursor arity"};
        metadata::validate_generic_constraints(core.pe, core.tables, type, {integer, integer});
    }
    auto graph = std::make_unique<typed::DictionaryCursor>();
    graph->projection = part;
    pair_binding::CursorBinder binder{{core, core.tables, map, pair}, *graph, cursor, entry, view};
    if (view) {
        binder.collection(object, resolve("System.Collections.Generic.ICollection`1"),
                          resolve("System.Collections.Generic.IEnumerator`1"));
        binder.null_argument(resolve("System.ExceptionArgument"), resolve("System.ThrowHelper"),
                             resolve("System.ArgumentNullException"));
    }
    binder.build(resolve("System.IDisposable"));
    binder.failure(resolve("System.ThrowHelper"), resolve("System.SR"), resolve("System.InvalidOperationException"));
    cached = std::move(graph);
    return cached.get();
}
