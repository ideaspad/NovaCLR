// Included in novaclr::vm by managed_calls.cpp. Validate every edge in the
// definition image before publishing a call. TypeDefs in a pattern stand for
// their full compressed TypeDefOrRef encoding, never a short name or raw RID.
namespace {
namespace pair_binding {
using Graph = typed::PairCollection;
using Pattern = std::vector<uint32_t>;
constexpr uint32_t mask = 0xffffffu;

void require(bool ok, const char* error) {
    if (!ok) throw ParseError{4, 0, error};
}

struct Definitions {
    const Module& core;
    const metadata::Tables& tables;
    uint32_t dictionary, pair;

    bool match(metadata::FileRange blob, const Pattern& pattern) const {
        typed::Shape probe(core.view(), blob);
        for (const auto item : pattern) {
            if (item <= 0xff) {
                if (!probe.take({static_cast<uint8_t>(item)})) return false;
            } else {
                uint32_t token = 0;
                if (!probe.type_def(token) || token != item) return false;
            }
        }
        return probe.end();
    }

    bool spec(uint32_t rid, const Pattern& type) const {
        return rid && rid <= tables.count(27) && match(tables.blob(tables.get(27, rid, 0)), type);
    }

    uint32_t interface_spec(uint32_t type, const Pattern& pattern) const {
        uint32_t result = 0;
        for (uint32_t i = 1; i <= tables.count(9); ++i) {
            if (tables.get(9, i, 0) != (type & mask)) continue;
            const auto path = tables.get(9, i, 1);
            if ((path & 3u) != 2 || !spec(path >> 2, pattern)) continue;
            require(!result, "duplicate pair collection interface");
            result = path >> 2;
        }
        require(result != 0, "missing pair collection interface");
        return result;
    }

    const Method& method(uint32_t type, std::string_view name, const Pattern& signature,
                         uint32_t flags, uint32_t impl = 0) const {
        const Method* found = nullptr;
        const auto rid = type & mask;
        for (auto i = core.first(rid); i < core.first(rid + 1); ++i) {
            const auto& candidate = core.image.methods.at(i - 1);
            if (candidate.name != name || !match(tables.blob(tables.get(6, i, 4)), signature)) continue;
            require(!found && candidate.token == (0x06000000u | i) && candidate.flags == flags &&
                    candidate.impl_flags == impl && core.view().owners.at(candidate.token) == type &&
                    ((flags & 0x400u) ? !candidate.rva : candidate.rva != 0), "invalid pair collection target");
            found = &candidate;
        }
        require(found != nullptr, "missing pair collection target");
        return *found;
    }

    void member(uint32_t token, const Pattern& owner, std::string_view name, const Pattern& signature) const {
        const auto rid = token & mask;
        require(token >> 24 == 10 && rid && rid <= tables.count(10), "invalid dictionary member token");
        const auto parent = tables.get(10, rid, 0);
        require((parent & 7u) == 4 && spec(parent >> 3, owner) && tables.string(tables.get(10, rid, 1)) == name &&
                match(tables.blob(tables.get(10, rid, 2)), signature), "wrong dictionary member");
    }

    uint32_t field(uint32_t type, std::string_view name, const Pattern& shape, uint32_t flags) const {
        const auto rid = type & mask;
        const auto end = rid == tables.count(2) ? tables.count(4) + 1 : tables.get(2, rid + 1, 4);
        uint32_t result = 0;
        for (auto i = tables.get(2, rid, 4); i < end; ++i) {
            if (tables.string(tables.get(4, i, 1)) != name) continue;
            require(!result && tables.get(4, i, 0) == flags && match(tables.blob(tables.get(4, i, 2)), shape),
                    "invalid dictionary field");
            result = i;
        }
        require(result != 0, "unknown dictionary field");
        return result;
    }

    Pattern dictionary_type() const { return {0x15,0x12,dictionary,2,0x13,0,0x13,1}; }
    Pattern pair_type() const { return {0x15,0x11,pair,2,0x13,0,0x13,1}; }
};

struct Binder : Definitions {
    Graph& graph;
    uint32_t collection;
    uint32_t comparer = 0, equality = 0, equatable = 0, integer = 0, behavior = 0, unsafe = 0;

    // The interface has one VAR. Its implementing method takes the nested
    // value type KeyValuePair<!0,!1>. A byte comparison of these two blobs
    // would discard the substitution and would also admit the wrong slots.
    const Method& implementation(std::string_view name, bool property, bool count, bool insert) const {
        const Pattern declaration = property ? Pattern{0x20,0,count ? 8u : 2u} :
                                               Pattern{0x20,1,insert ? 1u : 2u,0x13,0};
        const auto& slot = method(collection, name, declaration, property ? 0x0dc6u : 0x05c6u);
        const auto contract = interface_spec(dictionary, {0x15,0x12,collection,1,0x15,0x11,pair,2,0x13,0,0x13,1});
        uint32_t explicit_body = 0;
        for (uint32_t i = 1; i <= tables.count(25); ++i) {
            if (tables.get(25, i, 0) != (dictionary & mask)) continue;
            const auto decl = tables.get(25, i, 2);
            const auto rid = decl >> 1;
            if (decl & 1u) {
                if (tables.get(10, rid, 0) != ((contract << 3) | 4u) ||
                    tables.string(tables.get(10, rid, 1)) != name) continue;
                require(match(tables.blob(tables.get(10, rid, 2)), declaration), "wrong pair declaration");
            } else if ((0x06000000u | rid) != slot.token) continue;
            const auto body = tables.get(25, i, 1);
            require(!count && !explicit_body && !(body & 1u) && (body >> 1) && (body >> 1) <= tables.count(6),
                    "invalid dictionary MethodImpl");
            explicit_body = 0x06000000u | (body >> 1);
        }
        if (count) return method(dictionary, name, declaration, 0x09e6u);
        const Pattern shape = property ? declaration :
            Pattern{0x20,1,insert ? 1u : 2u,0x15,0x11,pair,2,0x13,0,0x13,1};
        const auto full = "System.Collections.Generic.ICollection<System.Collections.Generic.KeyValuePair<TKey,TValue>>." +
                          std::string(name);
        const auto& target = method(dictionary, full, shape, property ? 0x09e1u : 0x01e1u);
        require(target.token == explicit_body, "wrong dictionary MethodImpl body");
        return target;
    }

    void bind(Graph::Target target, const Method& m, uint32_t peak,
              std::initializer_list<uint32_t> ops, bool byref = false) {
        auto& node = graph.methods[target];
        auto& fn = node.fn;
        require(!fn.method && !m.has_sections && m.il_size && m.il_size <= 128 &&
                m.max_stack >= peak && m.max_stack <= 8, "invalid pair method bounds");
        if (byref) {
            const auto rid = m.local_signature & mask;
            require(m.local_count == 1 && (m.local_signature >> 24) == 17 && rid && rid <= tables.count(17) &&
                    match(tables.blob(tables.get(17, rid, 0)), {7,1,0x10,0x13,1}), "invalid dictionary ref local");
            fn.locals.push_back({typed::Kind::ByRef, 8});
        } else require(!m.local_signature && !m.local_count, "unexpected pair locals");
        fn.owner = core.view().owners.at(m.token);
        fn.origin = &core.image;
        fn.method = &m;
        if (target == Graph::Entry) fn.signature = graph.signature;
        if (fn.owner == dictionary || fn.owner == pair)
            fn.declaring_arguments = {{typed::Kind::I32}, {typed::Kind::I32}};
        else if (fn.owner == comparer || fn.owner == equality) fn.declaring_arguments = {{typed::Kind::I32}};
        typed::decode(core.view(), fn);
        require(fn.code.size() == ops.size(), "unsupported pair collection body length");
        size_t pos = 0;
        for (auto op : ops) {
            const auto& ins = fn.code[pos++];
            require(ins.op == op && !ins.is_volatile && !ins.alignment && !ins.tail && !ins.read_only &&
                    (!ins.constraint || (target == Graph::Equals && ins.op == 0x6f)) &&
                    (ins.op != 0x0f || ins.operand == 1), "unsupported pair collection instruction");
        }
        node.targets.assign(fn.code.size(), Graph::Size);
        graph.bytes += m.il_size;
    }

    const typed::Instruction& at(Graph::Target target, size_t i) const {
        return graph.methods[target].fn.code.at(i);
    }

    void edge(Graph::Target from, size_t index, Graph::Target to, const Pattern& owner,
              std::string_view name, const Pattern& shape) {
        const auto& ins = at(from, index);
        require(ins.op == 0x28 || ins.op == 0x6f, "invalid dictionary call site");
        member(ins.operand, owner, name, shape);
        graph.methods[from].targets.at(index) = to;
    }

    void pair_getter(Graph::Target target) {
        const bool key = target == Graph::Key;
        const auto part = key ? 0u : 1u;
        const auto name = key ? "key" : "value";
        bind(target, method(pair, key ? "get_Key" : "get_Value", {0x20,0,0x13,part}, 0x0886u),
             1, {2,0x7b,0x2a});
        member(at(target, 1).operand, pair_type(), name, {6,0x13,part});
        field(pair, name, {6,0x13,part}, 0x21);
    }

    void insertion() {
        const auto& add = method(dictionary, "Add", {0x20,2,1,0x13,0,0x13,1}, 0x01e6u);
        bind(Graph::Add, add, 4, {2,3,4,0x18,0x28,0x26,0x2a});
        const Pattern signature{0x20,3,2,0x13,0,0x13,1,0x11,behavior};
        graph.methods[Graph::TryInsert].fn.method = &method(dictionary, "TryInsert", signature, 0x81u);
        edge(Graph::Add, 4, Graph::TryInsert, dictionary_type(), "TryInsert", signature);
        // The existing throwing insertion policy can only implement this
        // literal after its identity is verified against InsertionBehavior.
        field(behavior, "value__", {6,5}, 0x606);
        const auto literal = field(behavior, "ThrowOnExisting", {6,0x11,behavior}, 0x8056);
        bool found = false;
        for (uint32_t i = 1; i <= tables.count(11); ++i) {
            if (tables.get(11, i, 1) != (literal << 2)) continue;
            const auto value = tables.blob(tables.get(11, i, 2));
            require(!found && tables.get(11, i, 0) == 5 && value.size == 1, "invalid insertion policy");
            graph.throw_behavior = core.image.bytes.at(value.offset);
            found = true;
        }
        require(found && graph.throw_behavior == at(Graph::Add, 3).operand, "unsupported insertion behavior");
    }

    void comparison(bool value_sites = true) {
        // The existing Int32 default comparer supplies the backing object.
        // Validate its concrete override and constrained IEquatable<Int32>
        // receiver before executing the getter and equality bodies.
        const auto base = tables.get(2, equality & mask, 3);
        require((base & 3u) == 2 && spec(base >> 2, {0x15,0x12,comparer,1,0x13,0}),
                "wrong default comparer base");
        interface_spec(integer, {0x15,0x12,equatable,1,8});
        const Pattern getter{0,0,0x15,0x12,comparer,1,0x13,0};
        bind(Graph::DefaultComparer, method(comparer, "get_Default", getter, 0x0896u), 1, {0x7e,0x2a});
        const Pattern field_type{6,0x15,0x12,comparer,1,0x13,0};
        field(comparer, "<Default>k__BackingField", field_type, 0x31);
        member(at(Graph::DefaultComparer, 0).operand, {0x15,0x12,comparer,1,0x13,0},
               "<Default>k__BackingField", field_type);
        const Pattern compare{0x20,2,2,0x13,0,0x13,0};
        const Pattern owner{0x15,0x12,comparer,1,0x13,1};
        method(comparer, "Equals", compare, 0x05c6u);
        if (value_sites) {
            edge(Graph::Entry, 8, Graph::DefaultComparer, owner, "get_Default", getter);
            edge(Graph::Entry, 13, Graph::Equals, owner, "Equals", compare);
        }
        bind(Graph::Equals, method(equality, "Equals", compare, 0xc6u, 0x100u), 2,
             {3,0x8c,0x2c,4,0x8c,0x2c,0x0f,4,0x6f,0x2a,0x16,0x2a,4,0x8c,0x2c,0x16,0x2a,0x17,0x2a});
        const auto variable = [&](uint32_t token) {
            return token >> 24 == 27 && spec(token & mask, {0x13,0});
        };
        require(variable(at(Graph::Equals, 1).operand) && variable(at(Graph::Equals, 4).operand) &&
                variable(at(Graph::Equals, 13).operand) && variable(at(Graph::Equals, 8).constraint) &&
                at(Graph::Equals, 2).target == 12 && at(Graph::Equals, 5).target == 10 &&
                at(Graph::Equals, 14).target == 17, "invalid comparer branch or constrained receiver");
        method(equatable, "Equals", {0x20,1,2,0x13,0}, 0x05c6u);
        edge(Graph::Equals, 8, Graph::IntEquals, {0x15,0x12,equatable,1,0x13,0}, "Equals",
             {0x20,1,2,0x13,0});
        bind(Graph::IntEquals, method(integer, "Equals", {0x20,1,2,8}, 0x01e6u), 2, {2,0x4a,3,0xfe01,0x2a});
    }

    void lookup(bool remove) {
        const auto& call = at(Graph::Entry, 6);
        const auto rid = call.operand & mask;
        require(call.operand >> 24 == 43 && rid && rid <= tables.count(43) &&
                match(tables.blob(tables.get(43, rid, 1)), {0x0a,1,0x13,1}), "invalid byref intrinsic argument");
        const auto& intrinsic = method(unsafe, "IsNullRef", {0x10,1,1,2,0x10,0x1e,0}, 0x96u, 0x100u);
        require(tables.get(43, rid, 0) == ((intrinsic.token & mask) << 1), "wrong byref intrinsic");
        graph.methods[Graph::IsNull].fn.method = &intrinsic;
        graph.methods[Graph::Entry].targets.at(6) = Graph::IsNull;
        const Pattern find{0x20,1,0x10,0x13,1,0x13,0};
        graph.methods[Graph::Find].fn.method = &method(dictionary, "FindValue", find, 0x83u);
        edge(Graph::Entry, 3, Graph::Find, dictionary_type(), "FindValue", find);
        const auto token = at(Graph::Entry, 10).operand;
        const auto failure = remove ? 22u : 17u;
        require(token >> 24 == 27 && spec(token & mask, {0x13,1}) &&
                at(Graph::Entry, 7).target == failure && at(Graph::Entry, 14).target == failure,
                "wrong pair lookup branch or dereference");
        edge(Graph::Entry, 12, Graph::Value, pair_type(), "get_Value", {0x20,0,0x13,1});
        if (remove) {
            const Pattern erase{0x20,1,2,0x13,0};
            graph.methods[Graph::Remove].fn.method = &method(dictionary, "Remove", erase, 0x01e6u);
            edge(Graph::Entry, 17, Graph::Key, pair_type(), "get_Key", {0x20,0,0x13,0});
            edge(Graph::Entry, 18, Graph::Remove, dictionary_type(), "Remove", erase);
        }
        comparison();
    }

    void build(std::string_view name) {
        const bool count = name == "get_Count";
        const bool property = count || name == "get_IsReadOnly";
        const bool insert = name == "Add";
        const auto& target = implementation(name, property, count, insert);
        graph.image = &core.image;
        graph.signature.instance = true;
        if (!insert) graph.signature.result = {typed::Kind::I32};
        if (!property) graph.signature.parameters.push_back({typed::Kind::IntPair});
        if (count) {
            bind(Graph::Entry, target, 2, {2,0x7b,2,0x7b,0x59,0x2a});
            graph.used_field = at(Graph::Entry, 1).operand;
            graph.free_field = at(Graph::Entry, 3).operand;
            member(graph.used_field, dictionary_type(), "_count", {6,8});
            member(graph.free_field, dictionary_type(), "_freeCount", {6,8});
            field(dictionary, "_count", {6,8}, 1);
            field(dictionary, "_freeCount", {6,8}, 1);
            return;
        }
        if (property) {
            bind(Graph::Entry, target, 1, {0x16,0x2a});
            return;
        }
        pair_getter(Graph::Key);
        pair_getter(Graph::Value);
        if (insert) {
            bind(Graph::Entry, target, 3, {2,0x0f,0x28,0x0f,0x28,0x28,0x2a});
            edge(Graph::Entry, 4, Graph::Value, pair_type(), "get_Value", {0x20,0,0x13,1});
            edge(Graph::Entry, 5, Graph::Add, dictionary_type(), "Add", {0x20,2,1,0x13,0,0x13,1});
            insertion();
        } else if (name == "Remove") {
            bind(Graph::Entry, target, 3, {2,0x0f,0x28,0x28,0x0a,6,0x28,0x2d,0x28,6,0x71,0x0f,0x28,0x6f,
                0x2c,2,0x0f,0x28,0x28,0x26,0x17,0x2a,0x16,0x2a}, true);
            lookup(true);
        } else {
            bind(Graph::Entry, target, 3, {2,0x0f,0x28,0x28,0x0a,6,0x28,0x2d,0x28,6,0x71,0x0f,0x28,0x6f,
                0x2c,0x17,0x2a,0x16,0x2a}, true);
            lookup(false);
        }
        edge(Graph::Entry, 2, Graph::Key, pair_type(), "get_Key", {0x20,0,0x13,0});
    }
};
}  // namespace pair_binding
}  // namespace

const typed::PairCollection* ManagedCalls::pair_collection(const Image& source, uint32_t token) const {
    if (!index_) return nullptr;
    const auto found = index_->pair_collections.find({&source, token});
    return found == index_->pair_collections.end() ? nullptr : found->second.get();
}

const typed::PairCollection* ManagedCalls::bind_pair_collection(const typed::Module& source, uint32_t token) {
    const auto& t = source.tables;
    const auto row = token & 0xffffffu;
    if (token >> 24 != 10 || !row || row > t.count(10)) return nullptr;
    const auto parent = t.get(10, row, 0);
    if ((parent & 7u) != 4 || !(parent >> 3) || (parent >> 3) > t.count(27)) return nullptr;
    const auto name = t.string(t.get(10, row, 1));
    const bool count = name == "get_Count";
    const bool property = count || name == "get_IsReadOnly";
    if (!property && name != "Add" && name != "Contains" && name != "Remove") return nullptr;
    typed::Shape owner(source, t.blob(t.get(27, parent >> 3, 0)));
    if (!owner.take({0x15,0x12}) || !owner.runtime("ICollection`1", typed::map_namespace) ||
        !owner.take({1}) || !typed::int_pair_shape(source, owner, 0) || !owner.end()) return nullptr;
    typed::Shape sig(source, t.blob(t.get(10, row, 2)));
    if (!(property ? sig.end({0x20,0,static_cast<uint8_t>(count ? 8 : 2)}) :
                     sig.end({0x20,1,static_cast<uint8_t>(name == "Add" ? 1 : 2),0x13,0})))
        throw ParseError{4, 0, "invalid dictionary collection signature"};
    if (const auto* cached = pair_collection(source.image, token)) return cached;
    for (const auto dependency : {"System.Runtime", "System.Private.CoreLib"}) {
        if (std::none_of(images_.begin(), images_.end(), [&](const Image* image) {
            return image->assembly_name == dependency;
        })) throw ParseError{5, 0, "missing dictionary collection dependency"};
    }
    if (!index_) index_ = std::make_unique<Index>(images_);
    auto& index = *index_;
    if (!index.by_image.count(&source.image)) throw ParseError{4, 0, "unregistered dictionary source"};
    const auto dictionary = index.catalog.resolve(core_identity, "System.Collections.Generic.Dictionary`2");
    const auto& core = *index.modules.at(dictionary.module);
    if (core.module_init || !typed::linked_core_module(core.view())) throw ParseError{4, 0, "wrong dictionary core"};
    const auto resolve = [&](std::string_view type, bool facade = false) {
        const auto path = index.catalog.resolve(facade ? runtime_identity : core_identity, type);
        if (path.module != dictionary.module) throw ParseError{4, 0, "wrong dictionary interface origin"};
        return 0x02000000u | path.type_rid;
    };
    const auto map = 0x02000000u | dictionary.type_rid;
    const auto pair = resolve("System.Collections.Generic.KeyValuePair`2", true);
    const auto contract = resolve("System.Collections.Generic.ICollection`1", true);
    if (core.view().classes.at(map).attributes != 0x102001u || core.view().classes.at(pair).attributes != 0x102109u ||
        !core.view().classes.at(contract).is_interface || core.signatures().type_arity(map) != 2 ||
        core.signatures().type_arity(pair) != 2 || core.signatures().type_arity(contract) != 1)
        throw ParseError{4, 0, "invalid dictionary collection shape"};
    metadata::TypeNode integer;
    integer.kind = metadata::ElementType::I4;
    metadata::validate_generic_constraints(core.pe, core.tables, map, {integer, integer});
    metadata::validate_generic_constraints(core.pe, core.tables, pair, {integer, integer});
    metadata::TypeNode value;
    value.kind = metadata::ElementType::ValueType;
    value.type_token = pair;
    metadata::TypeNode item;
    item.kind = metadata::ElementType::GenericInst;
    item.children = {value, integer, integer};
    metadata::validate_generic_constraints(core.pe, core.tables, contract, {item});
    auto graph = std::make_unique<typed::PairCollection>();
    pair_binding::Binder binder{{core, core.tables, map, pair}, *graph, contract};
    if (name == "Add") binder.behavior = resolve("System.Collections.Generic.InsertionBehavior");
    if (name == "Contains" || name == "Remove") {
        binder.comparer = resolve("System.Collections.Generic.EqualityComparer`1");
        binder.equality = resolve("System.Collections.Generic.GenericEqualityComparer`1");
        binder.equatable = resolve("System.IEquatable`1");
        binder.integer = resolve("System.Int32");
        binder.unsafe = resolve("System.Runtime.CompilerServices.Unsafe");
    }
    binder.build(name);
    return index.pair_collections.emplace(std::make_pair(&source.image, token), std::move(graph)).first->second.get();
}
