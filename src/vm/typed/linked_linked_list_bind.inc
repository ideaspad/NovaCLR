// Included in novaclr::vm by managed_calls.cpp.
// Binds and verifies the complete .NET 10.0.14 System.Collections.dll +
// System.Private.CoreLib.dll IL graph for System.Collections.Generic.LinkedList<T>,
// LinkedListNode<T>, and LinkedList<T>.Enumerator (T in {Int32, String}).
// Zero native fallbacks: every method body, field, branch, EH clause, call edge,
// assembly identity, and public key token is verified against the loaded images.
namespace {
namespace linked_list_binding {

using Graph = typed::LinkedLinkedList;
using T = Graph::Target;
using F = Graph::Field;
using Pattern = std::vector<uint32_t>;
constexpr uint32_t mask = 0xffffffu;

void require(bool ok, const char* error) {
    if (!ok) throw ParseError{5, 0, error};
}

// Match a compressed signature/TypeSpec blob against a pattern where:
//   item <= 0xff: literal byte
//   item >> 24 == 0x02: TypeDef token
//   item >> 24 == 0x01: TypeRef token
bool match_blob(const typed::Module& mod, metadata::FileRange blob, const Pattern& pattern) {
    typed::Shape probe(mod, blob);
    for (const auto item : pattern) {
        if (item <= 0xffu) {
            if (!probe.take({static_cast<uint8_t>(item)})) return false;
        } else if ((item >> 24) == 2u) {
            uint32_t token = 0;
            if (!probe.type_def(token) || token != item) return false;
        } else if ((item >> 24) == 1u) {
            uint32_t token = 0;
            if (!probe.type_ref(token) || token != item) return false;
        } else {
            return false;
        }
    }
    return probe.end();
}

uint32_t find_type_def(const Module& mod, std::string_view ns, std::string_view name, uint32_t enclosing = 0) {
    const auto& t = mod.tables;
    uint32_t found = 0;
    for (uint32_t rid = 1; rid <= t.count(2); ++rid) {
        if (t.string(t.get(2, rid, 1)) != name || t.string(t.get(2, rid, 2)) != ns) continue;
        const uint32_t tok = 0x02000000u | rid;
        const auto enc = mod.view().classes.at(tok).enclosing;
        if (enc != enclosing) continue;
        require(!found, "duplicate linked list TypeDef");
        found = tok;
    }
    require(found != 0, "missing linked list TypeDef");
    return found;
}

uint32_t find_type_ref(const Module& mod, const metadata::AssemblyCatalog& catalog,
                       size_t expected_module, uint32_t expected_def_rid,
                       std::string_view ns, std::string_view name) {
    const auto& t = mod.tables;
    uint32_t found = 0;
    for (uint32_t rid = 1; rid <= t.count(1); ++rid) {
        if (t.string(t.get(1, rid, 1)) != name || t.string(t.get(1, rid, 2)) != ns) continue;
        const uint32_t tok = 0x01000000u | rid;
        const auto path = metadata::read_reference_path(t, tok);
        const auto resolved = catalog.resolve(mod.index, path.assembly_ref, path.type);
        if (resolved.module != expected_module || resolved.type_rid != expected_def_rid) continue;
        require(!found, "duplicate linked list TypeRef");
        found = tok;
    }
    require(found != 0, "missing linked list TypeRef");
    return found;
}

const Method& find_method(const Module& mod, uint32_t type, std::string_view name,
                          const Pattern& sig, uint32_t flags, uint32_t impl = 0,
                          bool allow_abstract = false) {
    const auto& t = mod.tables;
    const Method* found = nullptr;
    const auto rid = type & mask;
    for (auto i = mod.first(rid); i < mod.first(rid + 1); ++i) {
        const auto& m = mod.image.methods.at(i - 1);
        if (m.name != name || !match_blob(mod.view(), t.blob(t.get(6, i, 4)), sig)) continue;
        require(!found && m.token == (0x06000000u | i) && m.flags == flags &&
                m.impl_flags == impl && mod.view().owners.at(m.token) == type &&
                (allow_abstract ? !m.rva : m.rva != 0),
                "invalid linked list MethodDef");
        found = &m;
    }
    require(found != nullptr, "missing linked list MethodDef");
    return *found;
}

uint32_t find_field(const Module& mod, uint32_t type, std::string_view name,
                    const Pattern& sig, uint32_t flags) {
    const auto& t = mod.tables;
    const auto rid = type & mask;
    const auto end = rid == t.count(2) ? t.count(4) + 1 : t.get(2, rid + 1, 4);
    uint32_t found = 0;
    for (auto i = t.get(2, rid, 4); i < end; ++i) {
        if (t.string(t.get(4, i, 1)) != name) continue;
        require(!found && t.get(4, i, 0) == flags &&
                match_blob(mod.view(), t.blob(t.get(4, i, 2)), sig),
                "invalid linked list FieldDef");
        found = 0x04000000u | i;
    }
    require(found != 0, "missing linked list FieldDef");
    return found;
}

bool match_spec(const Module& mod, uint32_t rid, const Pattern& pat) {
    const auto& t = mod.tables;
    return rid && rid <= t.count(27) && match_blob(mod.view(), t.blob(t.get(27, rid, 0)), pat);
}

void check_member_ts(const Module& mod, uint32_t token, const Pattern& owner_ts,
                     std::string_view name, const Pattern& sig) {
    const auto& t = mod.tables;
    const auto rid = token & mask;
    require((token >> 24) == 10 && rid && rid <= t.count(10), "invalid linked list MemberRef");
    const auto parent = t.get(10, rid, 0);
    require((parent & 7u) == 4u && match_spec(mod, parent >> 3, owner_ts) &&
            t.string(t.get(10, rid, 1)) == name &&
            match_blob(mod.view(), t.blob(t.get(10, rid, 2)), sig),
            "wrong linked list TypeSpec MemberRef");
}

void check_member_tr(const Module& mod, uint32_t token, uint32_t owner_tr,
                     std::string_view name, const Pattern& sig) {
    const auto& t = mod.tables;
    const auto rid = token & mask;
    require((token >> 24) == 10 && rid && rid <= t.count(10), "invalid linked list TypeRef MemberRef");
    const auto parent = t.get(10, rid, 0);
    require((parent & 7u) == 1u && (0x01000000u | (parent >> 3)) == owner_tr &&
            t.string(t.get(10, rid, 1)) == name &&
            match_blob(mod.view(), t.blob(t.get(10, rid, 2)), sig),
            "wrong linked list TypeRef MemberRef");
}

// Parse ECMA-335 II.25.4.5/6 method data sections directly for verified BCL bodies.
void decode_bcl_handlers(const Module& mod, typed::Function& fn) {
    const auto& m = *fn.method;
    const auto& bytes = mod.image.bytes;
    const auto align4 = [](uint32_t v) { return (v + 3u) & ~3u; };
    const auto r16 = [&](uint32_t off) -> uint16_t {
        require(off + 2u <= bytes.size(), "truncated BCL EH header");
        return static_cast<uint16_t>(bytes[off] | (uint16_t{bytes[off + 1]} << 8));
    };
    const auto r32 = [&](uint32_t off) -> uint32_t {
        require(off + 4u <= bytes.size(), "truncated BCL EH clause");
        return uint32_t{bytes[off]} | (uint32_t{bytes[off + 1]} << 8) |
               (uint32_t{bytes[off + 2]} << 16) | (uint32_t{bytes[off + 3]} << 24);
    };
    const auto il_to_pc = [&](uint32_t il_off) -> uint32_t {
        if (il_off == m.il_size) return static_cast<uint32_t>(fn.code.size());
        for (size_t i = 0; i < fn.code.size(); ++i)
            if (fn.code[i].il == il_off) return static_cast<uint32_t>(i);
        require(false, "invalid BCL EH instruction offset");
        return 0;
    };
    uint32_t pos = align4(static_cast<uint32_t>(m.il_offset + m.il_size));
    require(pos + 4u <= bytes.size(), "missing BCL EH section");
    const uint8_t kind = bytes[pos];
    require((kind & 0x3fu) == 0x01u && (kind & 0x80u) == 0u, "unsupported BCL EH section kind");
    const bool fat = (kind & 0x40u) != 0u;
    const uint32_t data_size = fat ? (r32(pos) >> 8) : bytes[pos + 1];
    require(data_size >= 4u && pos + data_size <= bytes.size(), "invalid BCL EH section size");
    const uint32_t entry_size = fat ? 24u : 12u;
    require((data_size - 4u) % entry_size == 0u, "misaligned BCL EH clauses");
    const uint32_t count = (data_size - 4u) / entry_size;
    pos += 4u;
    for (uint32_t i = 0; i < count; ++i) {
        uint32_t flags = 0, try_off = 0, try_len = 0, h_off = 0, h_len = 0, tok = 0;
        if (fat) {
            flags   = r32(pos);
            try_off = r32(pos + 4);
            try_len = r32(pos + 8);
            h_off   = r32(pos + 12);
            h_len   = r32(pos + 16);
            tok     = r32(pos + 20);
        } else {
            flags   = r16(pos);
            try_off = r16(pos + 2);
            try_len = bytes[pos + 4];
            h_off   = r16(pos + 5);
            h_len   = bytes[pos + 7];
            tok     = r32(pos + 8);
        }
        pos += entry_size;
        require(flags == 0u || flags == 2u, "unsupported BCL EH clause flags");
        fn.handlers.push_back(typed::Handler{
            il_to_pc(try_off), il_to_pc(try_off + try_len),
            il_to_pc(h_off), il_to_pc(h_off + h_len),
            flags == 0u ? tok : 0u, UINT32_MAX, false
        });
    }
}

struct GraphBinder {
    const Module& col;
    const Module& core;
    const metadata::AssemblyCatalog& catalog;
    Graph& graph;
    uint8_t element;

    // System.Collections.dll TypeDefs
    uint32_t td_list = 0, td_node = 0, td_enum = 0, td_sr = 0, td_fx_sr = 0;
    // System.Collections.dll TypeRefs -> CoreLib
    uint32_t tr_object = 0, tr_argnull = 0, tr_argoor = 0, tr_arg = 0, tr_invalidop = 0;
    uint32_t tr_eqcomp = 0, tr_ienum_t = 0, tr_ienumerator_t = 0, tr_ienumerator = 0;
    uint32_t tr_idisposable = 0, tr_type = 0, tr_resmgr = 0, tr_int32 = 0, tr_mmre = 0;
    // System.Private.CoreLib.dll TypeDefs
    uint32_t core_object = 0, core_argnull = 0, core_argoor = 0, core_arg = 0, core_invalidop = 0;
    uint32_t core_eqcomp = 0, core_geneq = 0, core_iequatable = 0, core_inumber = 0;
    uint32_t core_int32 = 0, core_string = 0, core_sr = 0;
    uint32_t core_ienum_t = 0, core_ienumerator_t = 0, core_ienumerator = 0, core_idisposable = 0;
    uint32_t core_type = 0, core_resmgr = 0, core_mmre = 0;

    // Checked FieldDefs
    uint32_t fd_col_sr_using = 0, fd_col_sr_mgr = 0, fd_core_sr_using = 0;

    Pattern list_ts() const { return {0x15, 0x12, td_list, 1, 0x13, 0}; }
    Pattern node_ts() const { return {0x15, 0x12, td_node, 1, 0x13, 0}; }
    Pattern enum_ts() const { return {0x15, 0x11, td_enum, 1, 0x13, 0}; }
    Pattern col_eq_ts() const { return {0x15, 0x12, tr_eqcomp, 1, 0x13, 0}; }
    Pattern col_ienum_ts() const { return {0x15, 0x12, tr_ienum_t, 1, 0x13, 0}; }
    Pattern col_ienumerator_ts() const { return {0x15, 0x12, tr_ienumerator_t, 1, 0x13, 0}; }
    Pattern core_eq_ts() const { return {0x15, 0x12, core_eqcomp, 1, 0x13, 0}; }
    Pattern core_iequatable_ts() const { return {0x15, 0x12, core_iequatable, 1, 0x13, 0}; }
    Pattern core_inumber_ts() const { return {0x15, 0x12, core_inumber, 1, 0x1e, 0}; }

    static Pattern concat(Pattern a, const Pattern& b) {
        a.insert(a.end(), b.begin(), b.end());
        return a;
    }

    void bind_body(T target, const Module& mod, const Method& m,
                   std::initializer_list<uint32_t> ops,
                   const Pattern& local_sig = {},
                   bool expect_eh = false,
                   size_t allowed_constraint_pc = SIZE_MAX) {
        auto& body = graph.bodies[target];
        auto& fn = body.fn;
        require(!fn.method && m.il_size && m.il_size <= 512 && m.max_stack <= 8,
                "invalid linked list body bounds");
        require(m.has_sections == expect_eh, "unexpected linked list EH sections");
        if (local_sig.empty()) {
            require(!m.local_signature && !m.local_count, "unexpected linked list locals");
        } else {
            const auto rid = m.local_signature & mask;
            require((m.local_signature >> 24) == 17 && rid && rid <= mod.tables.count(17) &&
                    match_blob(mod.view(), mod.tables.blob(mod.tables.get(17, rid, 0)), local_sig),
                    "invalid linked list local signature");
        }
        fn.owner = mod.view().owners.at(m.token);
        fn.origin = &mod.image;
        fn.method = &m;
        body.image = &mod.image;
        typed::decode(mod.view(), fn);
        if (expect_eh) decode_bcl_handlers(mod, fn);
        require(fn.code.size() == ops.size(), "unsupported linked list body length");
        size_t pos = 0;
        for (const auto expected_op : ops) {
            const auto& ins = fn.code[pos];
            require(ins.op == expected_op && !ins.is_volatile && !ins.alignment &&
                    !ins.tail && !ins.read_only &&
                    ((pos == allowed_constraint_pc) ? ins.constraint != 0 : !ins.constraint),
                    "unsupported linked list instruction");
            if (ins.op == 0x72) {
                auto& lits = (&mod == &col) ? graph.collections_literals : graph.core_literals;
                if (!lits.count(ins.operand)) {
                    auto text = metadata::UserStringHeap(mod.pe).read(ins.operand, m.il_offset + ins.il + 1, 256);
                    graph.literal_units += text.size();
                    lits.emplace(ins.operand, std::move(text));
                }
            }
            ++pos;
        }
        body.fields.assign(fn.code.size(), F::NoField);
        body.calls.assign(fn.code.size(), T::Size);
        graph.bytes += m.il_size;
    }

    void bind_service(T target, const Module& mod, const Method& m) {
        auto& body = graph.bodies[target];
        require(!body.fn.method, "duplicate linked list service");
        body.fn.method = &m;
        body.fn.owner = mod.view().owners.at(m.token);
        body.fn.origin = &mod.image;
        body.image = &mod.image;
    }

    const typed::Instruction& ins_at(T target, size_t pc) const {
        return graph.bodies[target].fn.code.at(pc);
    }

    void set_branch(T target, size_t pc, uint32_t expected_target) const {
        require(ins_at(target, pc).target == expected_target, "unexpected linked list branch target");
    }

    void set_field(T target, size_t pc, F slot, const Module& mod,
                   const Pattern& owner_ts, std::string_view name, const Pattern& sig) {
        const auto& ins = ins_at(target, pc);
        require(ins.op == 0x7b || ins.op == 0x7c || ins.op == 0x7d, "invalid linked list field op");
        check_member_ts(mod, ins.operand, owner_ts, name, sig);
        auto& dst = graph.bodies[target].fields.at(pc);
        require(dst == F::NoField, "duplicate linked list field binding");
        dst = slot;
    }

    void set_static_field_def(T target, size_t pc, F slot, uint32_t expected_fd) {
        const auto& ins = ins_at(target, pc);
        require((ins.op == 0x7e || ins.op == 0x80) && ins.operand == expected_fd,
                "invalid linked list static field def");
        auto& dst = graph.bodies[target].fields.at(pc);
        require(dst == F::NoField, "duplicate linked list static field binding");
        dst = slot;
    }

    void set_call_ts(T from, size_t pc, T to, const Module& mod,
                     const Pattern& owner_ts, std::string_view name, const Pattern& sig) {
        const auto& ins = ins_at(from, pc);
        require(ins.op == 0x28 || ins.op == 0x6f || ins.op == 0x73, "invalid linked list call op");
        check_member_ts(mod, ins.operand, owner_ts, name, sig);
        auto& dst = graph.bodies[from].calls.at(pc);
        require(dst == T::Size, "duplicate linked list call binding");
        dst = to;
    }

    void set_call_tr(T from, size_t pc, T to, const Module& mod,
                     uint32_t owner_tr, std::string_view name, const Pattern& sig) {
        const auto& ins = ins_at(from, pc);
        require(ins.op == 0x28 || ins.op == 0x6f || ins.op == 0x73, "invalid linked list call op");
        check_member_tr(mod, ins.operand, owner_tr, name, sig);
        auto& dst = graph.bodies[from].calls.at(pc);
        require(dst == T::Size, "duplicate linked list call binding");
        dst = to;
    }

    void set_call_def(T from, size_t pc, T to, uint32_t expected_token) {
        const auto& ins = ins_at(from, pc);
        require((ins.op == 0x28 || ins.op == 0x6f || ins.op == 0x73) && ins.operand == expected_token,
                "invalid linked list MethodDef call");
        auto& dst = graph.bodies[from].calls.at(pc);
        require(dst == T::Size, "duplicate linked list MethodDef call binding");
        dst = to;
    }

    void resolve_types() {
        // System.Collections.dll TypeDefs
        td_list  = find_type_def(col, "System.Collections.Generic", "LinkedList`1");
        td_node  = find_type_def(col, "System.Collections.Generic", "LinkedListNode`1");
        td_enum  = find_type_def(col, "", "Enumerator", td_list);
        td_sr    = find_type_def(col, "System", "SR");
        td_fx_sr = find_type_def(col, "FxResources.System.Collections", "SR");
        graph.fx_sr_type = td_fx_sr;

        // System.Private.CoreLib.dll TypeDefs
        core_object        = find_type_def(core, "System", "Object");
        core_argnull       = find_type_def(core, "System", "ArgumentNullException");
        core_argoor        = find_type_def(core, "System", "ArgumentOutOfRangeException");
        core_arg           = find_type_def(core, "System", "ArgumentException");
        core_invalidop     = find_type_def(core, "System", "InvalidOperationException");
        core_eqcomp        = find_type_def(core, "System.Collections.Generic", "EqualityComparer`1");
        core_geneq         = find_type_def(core, "System.Collections.Generic", "GenericEqualityComparer`1");
        core_iequatable    = find_type_def(core, "System", "IEquatable`1");
        core_inumber       = find_type_def(core, "System.Numerics", "INumberBase`1");
        core_int32         = find_type_def(core, "System", "Int32");
        core_string        = find_type_def(core, "System", "String");
        core_sr            = find_type_def(core, "System", "SR");
        core_ienum_t       = find_type_def(core, "System.Collections.Generic", "IEnumerable`1");
        core_ienumerator_t = find_type_def(core, "System.Collections.Generic", "IEnumerator`1");
        core_ienumerator   = find_type_def(core, "System.Collections", "IEnumerator");
        core_idisposable   = find_type_def(core, "System", "IDisposable");
        core_type          = find_type_def(core, "System", "Type");
        core_resmgr        = find_type_def(core, "System.Resources", "ResourceManager");
        core_mmre          = find_type_def(core, "System.Resources", "MissingManifestResourceException");

        // System.Collections.dll TypeRefs verified against pinned CoreLib
        const auto tr = [&](uint32_t core_td, std::string_view ns, std::string_view name) {
            return find_type_ref(col, catalog, core.index, core_td & mask, ns, name);
        };
        tr_object        = tr(core_object, "System", "Object");
        tr_argnull       = tr(core_argnull, "System", "ArgumentNullException");
        tr_argoor        = tr(core_argoor, "System", "ArgumentOutOfRangeException");
        tr_arg           = tr(core_arg, "System", "ArgumentException");
        tr_invalidop     = tr(core_invalidop, "System", "InvalidOperationException");
        tr_eqcomp        = tr(core_eqcomp, "System.Collections.Generic", "EqualityComparer`1");
        tr_ienum_t       = tr(core_ienum_t, "System.Collections.Generic", "IEnumerable`1");
        tr_ienumerator_t = tr(core_ienumerator_t, "System.Collections.Generic", "IEnumerator`1");
        tr_ienumerator   = tr(core_ienumerator, "System.Collections", "IEnumerator");
        tr_idisposable   = tr(core_idisposable, "System", "IDisposable");
        tr_type          = tr(core_type, "System", "Type");
        tr_resmgr        = tr(core_resmgr, "System.Resources", "ResourceManager");
        tr_int32         = tr(core_int32, "System", "Int32");
        tr_mmre          = tr(core_mmre, "System.Resources", "MissingManifestResourceException");

        // Verify Enumerator implements IDisposable without explicit MethodImpl override
        const auto& ct = col.tables;
        bool has_disposable = false;
        for (uint32_t i = 1; i <= ct.count(9); ++i) {
            if (ct.get(9, i, 0) != (td_enum & mask)) continue;
            const auto iface = ct.get(9, i, 1);
            if ((iface & 3u) == 1u && (0x01000000u | (iface >> 2)) == tr_idisposable) {
                has_disposable = true;
                break;
            }
        }
        require(has_disposable, "LinkedList.Enumerator missing IDisposable");
        for (uint32_t i = 1; i <= ct.count(25); ++i) {
            if (ct.get(25, i, 0) != (td_enum & mask)) continue;
            const auto decl = ct.get(25, i, 2);
            if ((decl & 1u) && (decl >> 1) <= ct.count(10)) {
                const auto p = ct.get(10, decl >> 1, 0);
                require(!((p & 7u) == 1u && (0x01000000u | (p >> 3)) == tr_idisposable &&
                          ct.string(ct.get(10, decl >> 1, 1)) == "Dispose"),
                        "unexpected explicit LinkedList.Enumerator.Dispose override");
            }
        }

        // Verify GenericEqualityComparer<T> extends EqualityComparer<T> and T implements IEquatable<T>
        const auto geneq_base = core.tables.get(2, core_geneq & mask, 3);
        require((geneq_base & 3u) == 2u && match_spec(core, geneq_base >> 2, core_eq_ts()),
                "wrong GenericEqualityComparer base");
        const uint32_t item_td = element == 8u ? core_int32 : core_string;
        bool has_equatable = false;
        for (uint32_t i = 1; i <= core.tables.count(9); ++i) {
            if (core.tables.get(9, i, 0) != (item_td & mask)) continue;
            const auto iface = core.tables.get(9, i, 1);
            if ((iface & 3u) == 2u && match_spec(core, iface >> 2, {0x15, 0x12, core_iequatable, 1, element})) {
                has_equatable = true;
                break;
            }
        }
        require(has_equatable, "missing IEquatable<T> on element type");

        // Verify physical FieldDefs in System.Collections.dll & CoreLib
        find_field(col, td_list, "head", concat({6}, node_ts()), 0x3);
        find_field(col, td_list, "count", {6, 8}, 0x3);
        find_field(col, td_list, "version", {6, 8}, 0x3);
        find_field(col, td_node, "list", concat({6}, list_ts()), 0x3);
        find_field(col, td_node, "next", concat({6}, node_ts()), 0x3);
        find_field(col, td_node, "prev", concat({6}, node_ts()), 0x3);
        find_field(col, td_node, "item", {6, 0x13, 0}, 0x3);
        find_field(col, td_enum, "_list", concat({6}, list_ts()), 0x21);
        find_field(col, td_enum, "_node", concat({6}, node_ts()), 0x1);
        find_field(col, td_enum, "_version", {6, 8}, 0x21);
        find_field(col, td_enum, "_current", {6, 0x13, 0}, 0x1);
        find_field(col, td_enum, "_index", {6, 8}, 0x1);
        fd_col_sr_using = find_field(col, td_sr, "s_usingResourceKeys", {6, 2}, 0x31);
        fd_col_sr_mgr   = find_field(col, td_sr, "s_resourceManager", {6, 0x12, tr_resmgr}, 0x11);
        fd_core_sr_using = find_field(core, core_sr, "s_usingResourceKeys", {6, 2}, 0x31);
        find_field(core, core_eqcomp, "<Default>k__BackingField", concat({6}, core_eq_ts()), 0x31);
    }

    void bind_core_methods() {
        const auto& m_obj_ctor = find_method(core, core_object, ".ctor", {0x20, 0, 1}, 0x1886);
        bind_body(T::CoreObjectCtor, core, m_obj_ctor, {0x2a});

        // Terminal services in CoreLib
        const auto& m_type_get = find_method(core, core_type, "GetTypeFromHandle",
            {0, 1, 0x12, core_type, 0x11, find_type_def(core, "System", "RuntimeTypeHandle")}, 0x96);
        bind_service(T::ServiceTypeGetTypeFromHandle, core, m_type_get);

        const auto& m_rm_ctor = find_method(core, core_resmgr, ".ctor", {0x20, 1, 1, 0x12, core_type}, 0x1886);
        bind_service(T::ServiceResourceManagerCtor, core, m_rm_ctor);

        const auto& m_rm_get = find_method(core, core_resmgr, "GetString", {0x20, 1, 0x0e, 0x0e}, 0x1c6);
        bind_service(T::ServiceResourceManagerGetString, core, m_rm_get);

        const auto& m_core_internal_res = find_method(core, core_sr, "InternalGetResourceString",
            {0, 1, 0x0e, 0x0e}, 0x91);
        bind_service(T::ServiceCoreInternalResource, core, m_core_internal_res);

        const auto& m_core_sr_fmt2 = find_method(core, core_sr, "Format",
            {0, 3, 0x0e, 0x0e, 0x1c, 0x1c}, 0x93);
        bind_service(T::ServiceCoreSrFormat2, core, m_core_sr_fmt2);

        const auto& m_new_invop = find_method(core, core_invalidop, ".ctor", {0x20, 1, 1, 0x0e}, 0x1886);
        bind_service(T::ServiceNewInvalidOp, core, m_new_invop);

        const auto& m_new_argnull = find_method(core, core_argnull, ".ctor", {0x20, 1, 1, 0x0e}, 0x1886);
        bind_service(T::ServiceNewArgNull, core, m_new_argnull);

        const auto& m_new_arg = find_method(core, core_arg, ".ctor", {0x20, 1, 1, 0x0e}, 0x1886);
        bind_service(T::ServiceNewArg, core, m_new_arg);

        const auto& m_new_argoor3 = find_method(core, core_argoor, ".ctor", {0x20, 3, 1, 0x0e, 0x1c, 0x0e}, 0x1886);
        bind_service(T::ServiceNewArgOor3, core, m_new_argoor3);

        const auto& m_enum_open = find_method(core, core_ienum_t, "GetEnumerator",
            {0x20, 0, 0x15, 0x12, core_ienumerator_t, 1, 0x13, 0}, 0x5c6, 0, true);
        bind_service(T::ServiceEnumOpen, core, m_enum_open);

        const auto& m_enum_move = find_method(core, core_ienumerator, "MoveNext", {0x20, 0, 2}, 0x5c6, 0, true);
        bind_service(T::ServiceEnumMoveNext, core, m_enum_move);

        const auto& m_enum_cur = find_method(core, core_ienumerator_t, "get_Current", {0x20, 0, 0x13, 0}, 0xdc6, 0, true);
        bind_service(T::ServiceEnumCurrent, core, m_enum_cur);

        const auto& m_enum_disp = find_method(core, core_idisposable, "Dispose", {0x20, 0, 1}, 0x5c6, 0, true);
        bind_service(T::ServiceEnumDispose, core, m_enum_disp);

        // ArgumentNullException::Throw & ThrowIfNull
        const auto& m_an_throw = find_method(core, core_argnull, "Throw", {0, 1, 1, 0x0e}, 0x93);
        bind_body(T::CoreArgNullThrow, core, m_an_throw, {0x02, 0x73, 0x7a});
        set_call_def(T::CoreArgNullThrow, 1, T::ServiceNewArgNull, m_new_argnull.token);

        const auto& m_an_tif = find_method(core, core_argnull, "ThrowIfNull", {0, 2, 1, 0x1c, 0x0e}, 0x96);
        bind_body(T::CoreArgNullThrowIfNull, core, m_an_tif, {0x02, 0x2d, 0x03, 0x28, 0x2a});
        set_branch(T::CoreArgNullThrowIfNull, 1, 4);
        set_call_def(T::CoreArgNullThrowIfNull, 3, T::CoreArgNullThrow, m_an_throw.token);

        // CoreLib System.SR helpers for ThrowNegative
        const auto& m_core_sr_using = find_method(core, core_sr, "UsingResourceKeys", {0, 0, 2}, 0x93);
        bind_body(T::CoreSrUsingResourceKeys, core, m_core_sr_using, {0x7e, 0x2a});
        set_static_field_def(T::CoreSrUsingResourceKeys, 0, F::CoreSrUsingKeys, fd_core_sr_using);

        const auto& m_core_sr_get = find_method(core, core_sr, "GetResourceString", {0, 1, 0x0e, 0x0e}, 0x93);
        bind_body(T::CoreSrGetResourceString, core, m_core_sr_get,
                  {0x28, 0x2c, 0x02, 0x2a, 0x14, 0x0a, 0x02, 0x28, 0x0a, 0xde, 0x26, 0xde, 0x06, 0x2a},
                  {7, 1, 0x0e}, true);
        set_call_def(T::CoreSrGetResourceString, 0, T::CoreSrUsingResourceKeys, m_core_sr_using.token);
        set_branch(T::CoreSrGetResourceString, 1, 4);
        set_call_def(T::CoreSrGetResourceString, 7, T::ServiceCoreInternalResource, m_core_internal_res.token);
        set_branch(T::CoreSrGetResourceString, 9, 12);
        set_branch(T::CoreSrGetResourceString, 11, 12);
        {
            const auto& hs = graph.bodies[T::CoreSrGetResourceString].fn.handlers;
            require(hs.size() == 1 && hs[0].begin == 6 && hs[0].end == 10 &&
                    hs[0].handler == 10 && hs[0].handler_end == 12 &&
                    hs[0].catch_type == core_mmre, "invalid CoreLib SR.GetResourceString EH");
        }

        const auto& m_core_sr_nonneg = find_method(core, core_sr,
            "get_ArgumentOutOfRange_Generic_MustBeNonNegative", {0, 0, 0x0e}, 0x893);
        bind_body(T::CoreSrMustBeNonNegative, core, m_core_sr_nonneg, {0x72, 0x28, 0x2a});
        set_call_def(T::CoreSrMustBeNonNegative, 1, T::CoreSrGetResourceString, m_core_sr_get.token);

        // Int32::IsNegative, ArgumentOutOfRangeException::ThrowNegative & ThrowIfNegative
        const auto& m_i32_neg = find_method(core, core_int32, "IsNegative", {0, 1, 2, 8}, 0x96);
        bind_body(T::CoreIntIsNegative, core, m_i32_neg, {0x02, 0x16, 0xfe04, 0x2a});

        const auto& m_oor_tn = find_method(core, core_argoor, "ThrowNegative", {0x10, 1, 2, 1, 0x1e, 0, 0x0e}, 0x91);
        bind_body(T::CoreArgOorThrowNegative, core, m_oor_tn,
                  {0x03, 0x02, 0x8c, 0x28, 0x03, 0x02, 0x8c, 0x28, 0x73, 0x7a});
        require((ins_at(T::CoreArgOorThrowNegative, 2).operand >> 24) == 27 &&
                match_spec(core, ins_at(T::CoreArgOorThrowNegative, 2).operand & mask, {0x1e, 0}) &&
                (ins_at(T::CoreArgOorThrowNegative, 6).operand >> 24) == 27 &&
                match_spec(core, ins_at(T::CoreArgOorThrowNegative, 6).operand & mask, {0x1e, 0}),
                "invalid ThrowNegative box operand");
        set_call_def(T::CoreArgOorThrowNegative, 3, T::CoreSrMustBeNonNegative, m_core_sr_nonneg.token);
        set_call_def(T::CoreArgOorThrowNegative, 7, T::ServiceCoreSrFormat2, m_core_sr_fmt2.token);
        set_call_def(T::CoreArgOorThrowNegative, 8, T::ServiceNewArgOor3, m_new_argoor3.token);

        const auto& m_oor_tifn = find_method(core, core_argoor, "ThrowIfNegative",
                                             {0x10, 1, 2, 1, 0x1e, 0, 0x0e}, 0x96);
        bind_body(T::CoreArgOorThrowIfNegative, core, m_oor_tifn,
                  {0x02, 0x28, 0x2c, 0x02, 0x03, 0x28, 0x2a}, {}, false, 1);
        require((ins_at(T::CoreArgOorThrowIfNegative, 1).constraint >> 24) == 27 &&
                match_spec(core, ins_at(T::CoreArgOorThrowIfNegative, 1).constraint & mask, {0x1e, 0}),
                "invalid ThrowIfNegative constraint");
        set_call_ts(T::CoreArgOorThrowIfNegative, 1, T::CoreIntIsNegative, core,
                    core_inumber_ts(), "IsNegative", {0, 1, 2, 0x13, 0});
        set_branch(T::CoreArgOorThrowIfNegative, 2, 6);
        {
            const auto ms = ins_at(T::CoreArgOorThrowIfNegative, 5).operand;
            const auto rid = ms & mask;
            require((ms >> 24) == 43 && rid && rid <= core.tables.count(43) &&
                    core.tables.get(43, rid, 0) == ((m_oor_tn.token & mask) << 1) &&
                    match_blob(core.view(), core.tables.blob(core.tables.get(43, rid, 1)), {0x0a, 1, 0x1e, 0}),
                    "invalid ThrowIfNegative ThrowNegative MethodSpec");
            graph.bodies[T::CoreArgOorThrowIfNegative].calls.at(5) = T::CoreArgOorThrowNegative;
        }

        // EqualityComparer<T>::get_Default, GenericEqualityComparer<T>::Equals, and T::Equals
        const auto& m_eq_def = find_method(core, core_eqcomp, "get_Default",
                                           concat({0, 0}, core_eq_ts()), 0x896);
        bind_body(T::CoreEqDefault, core, m_eq_def, {0x7e, 0x2a});
        check_member_ts(core, ins_at(T::CoreEqDefault, 0).operand, core_eq_ts(),
                        "<Default>k__BackingField", concat({6}, core_eq_ts()));
        graph.bodies[T::CoreEqDefault].fields.at(0) = F::CoreEqDefaultField;

        const auto& m_eq_eq = find_method(core, core_geneq, "Equals", {0x20, 2, 2, 0x13, 0, 0x13, 0}, 0xc6, 0x100);
        bind_body(T::CoreEqEquals, core, m_eq_eq,
                  {0x03, 0x8c, 0x2c, 0x04, 0x8c, 0x2c, 0x0f, 0x04, 0x6f, 0x2a,
                   0x16, 0x2a, 0x04, 0x8c, 0x2c, 0x16, 0x2a, 0x17, 0x2a}, {}, false, 8);
        const auto core_var0 = [&](uint32_t tok) {
            return (tok >> 24) == 27 && match_spec(core, tok & mask, {0x13, 0});
        };
        require(core_var0(ins_at(T::CoreEqEquals, 1).operand) &&
                core_var0(ins_at(T::CoreEqEquals, 4).operand) &&
                core_var0(ins_at(T::CoreEqEquals, 13).operand) &&
                core_var0(ins_at(T::CoreEqEquals, 8).constraint) &&
                ins_at(T::CoreEqEquals, 6).operand == 1u,
                "invalid GenericEqualityComparer.Equals operands");
        set_branch(T::CoreEqEquals, 2, 12);
        set_branch(T::CoreEqEquals, 5, 10);
        set_branch(T::CoreEqEquals, 14, 17);
        set_call_ts(T::CoreEqEquals, 8, T::CoreItemEquals, core,
                    core_iequatable_ts(), "Equals", {0x20, 1, 2, 0x13, 0});

        if (element == 8u) {
            const auto& m_i32_eq = find_method(core, core_int32, "Equals", {0x20, 1, 2, 8}, 0x1e6);
            bind_body(T::CoreItemEquals, core, m_i32_eq, {0x02, 0x4a, 0x03, 0xfe01, 0x2a});
        } else {
            const auto& m_str_len = find_method(core, core_string, "get_Length", {0x20, 0, 8}, 0x886);
            bind_service(T::ServiceStringLength, core, m_str_len);
            const auto& m_str_hlp = find_method(core, core_string, "EqualsHelper", {0, 2, 2, 0x0e, 0x0e}, 0x91, 0x100);
            bind_service(T::ServiceStringEqualsHelper, core, m_str_hlp);

            const auto& m_str_eq = find_method(core, core_string, "Equals", {0x20, 1, 2, 0x0e}, 0x1e6);
            bind_body(T::CoreItemEquals, core, m_str_eq,
                      {0x02, 0x03, 0x33, 0x17, 0x2a,
                       0x03, 0x2d, 0x16, 0x2a,
                       0x02, 0x28, 0x03, 0x6f, 0x2e, 0x16, 0x2a,
                       0x02, 0x03, 0x28, 0x2a});
            set_branch(T::CoreItemEquals, 2, 5);
            set_branch(T::CoreItemEquals, 6, 9);
            set_call_def(T::CoreItemEquals, 10, T::ServiceStringLength, m_str_len.token);
            set_call_def(T::CoreItemEquals, 12, T::ServiceStringLength, m_str_len.token);
            set_branch(T::CoreItemEquals, 13, 16);
            set_call_def(T::CoreItemEquals, 18, T::ServiceStringEqualsHelper, m_str_hlp.token);
        }
    }

    void bind_collections_sr() {
        const auto& m_using = find_method(col, td_sr, "UsingResourceKeys", {0, 0, 2}, 0x93);
        bind_body(T::SrUsingResourceKeys, col, m_using, {0x7e, 0x2a});
        set_static_field_def(T::SrUsingResourceKeys, 0, F::ColSrUsingKeys, fd_col_sr_using);

        const auto& m_rm = find_method(col, td_sr, "get_ResourceManager", {0, 0, 0x12, tr_resmgr}, 0x893);
        bind_body(T::SrGetResourceManager, col, m_rm,
                  {0x7e, 0x25, 0x2d, 0x26, 0xd0, 0x28, 0x73, 0x25, 0x80, 0x2a});
        set_static_field_def(T::SrGetResourceManager, 0, F::ColSrManager, fd_col_sr_mgr);
        set_branch(T::SrGetResourceManager, 2, 9);
        require(ins_at(T::SrGetResourceManager, 4).operand == td_fx_sr,
                "invalid FxResources.System.Collections.SR ldtoken");
        set_call_tr(T::SrGetResourceManager, 5, T::ServiceTypeGetTypeFromHandle, col, tr_type,
                    "GetTypeFromHandle", {0, 1, 0x12, tr_type, 0x11,
                    find_type_ref(col, catalog, core.index,
                                  find_type_def(core, "System", "RuntimeTypeHandle") & mask,
                                  "System", "RuntimeTypeHandle")});
        set_call_tr(T::SrGetResourceManager, 6, T::ServiceResourceManagerCtor, col, tr_resmgr,
                    ".ctor", {0x20, 1, 1, 0x12, tr_type});
        set_static_field_def(T::SrGetResourceManager, 8, F::ColSrManager, fd_col_sr_mgr);

        const auto& m_get = find_method(col, td_sr, "GetResourceString", {0, 1, 0x0e, 0x0e}, 0x91);
        bind_body(T::SrGetResourceString, col, m_get,
                  {0x28, 0x2c, 0x02, 0x2a, 0x14, 0x0a, 0x28, 0x02, 0x6f, 0x0a, 0xde, 0x26, 0xde, 0x06, 0x2a},
                  {7, 1, 0x0e}, true);
        set_call_def(T::SrGetResourceString, 0, T::SrUsingResourceKeys, m_using.token);
        set_branch(T::SrGetResourceString, 1, 4);
        set_call_def(T::SrGetResourceString, 6, T::SrGetResourceManager, m_rm.token);
        set_call_tr(T::SrGetResourceString, 8, T::ServiceResourceManagerGetString, col, tr_resmgr,
                    "GetString", {0x20, 1, 0x0e, 0x0e});
        set_branch(T::SrGetResourceString, 10, 13);
        set_branch(T::SrGetResourceString, 12, 13);
        {
            const auto& hs = graph.bodies[T::SrGetResourceString].fn.handlers;
            require(hs.size() == 1 && hs[0].begin == 6 && hs[0].end == 11 &&
                    hs[0].handler == 11 && hs[0].handler_end == 13 &&
                    hs[0].catch_type == tr_mmre, "invalid Collections SR.GetResourceString EH");
        }

        const auto sr_prop = [&](T target, std::string_view name) {
            const auto& m = find_method(col, td_sr, name, {0, 0, 0x0e}, 0x893);
            bind_body(target, col, m, {0x72, 0x28, 0x2a});
            set_call_def(target, 1, T::SrGetResourceString, m_get.token);
        };
        sr_prop(T::SrLinkedListEmpty, "get_LinkedListEmpty");
        sr_prop(T::SrLinkedListNodeIsAttached, "get_LinkedListNodeIsAttached");
        sr_prop(T::SrExternalLinkedListNode, "get_ExternalLinkedListNode");
        sr_prop(T::SrBiggerThanCollection, "get_ArgumentOutOfRange_BiggerThanCollection");
        sr_prop(T::SrInsufficientSpace, "get_Arg_InsufficientSpace");
        sr_prop(T::SrEnumFailedVersion, "get_InvalidOperation_EnumFailedVersion");
    }

    void bind_node_and_enum() {
        const auto f_list_head = concat({6}, node_ts());
        const auto f_list_i32  = Pattern{6, 8};
        const auto f_node_list = concat({6}, list_ts());
        const auto f_node_node = concat({6}, node_ts());
        const auto f_item      = Pattern{6, 0x13, 0};

        // LinkedListNode<T>::.ctor(T)
        bind_body(T::NodeCtorValue, col,
                  find_method(col, td_node, ".ctor", {0x20, 1, 1, 0x13, 0}, 0x1886),
                  {0x02, 0x28, 0x02, 0x03, 0x7d, 0x2a});
        set_call_tr(T::NodeCtorValue, 1, T::CoreObjectCtor, col, tr_object, ".ctor", {0x20, 0, 1});
        set_field(T::NodeCtorValue, 4, F::NodeItem, col, node_ts(), "item", f_item);

        // LinkedListNode<T>::.ctor(LinkedList<T>, T)
        bind_body(T::NodeCtorInternal, col,
                  find_method(col, td_node, ".ctor", concat({0x20, 2, 1}, concat(list_ts(), {0x13, 0})), 0x1883),
                  {0x02, 0x28, 0x02, 0x03, 0x7d, 0x02, 0x04, 0x7d, 0x2a});
        set_call_tr(T::NodeCtorInternal, 1, T::CoreObjectCtor, col, tr_object, ".ctor", {0x20, 0, 1});
        set_field(T::NodeCtorInternal, 4, F::NodeList, col, node_ts(), "list", f_node_list);
        set_field(T::NodeCtorInternal, 7, F::NodeItem, col, node_ts(), "item", f_item);

        // LinkedListNode<T>::get_List
        bind_body(T::NodeGetList, col,
                  find_method(col, td_node, "get_List", concat({0x20, 0}, list_ts()), 0x886),
                  {0x02, 0x7b, 0x2a});
        set_field(T::NodeGetList, 1, F::NodeList, col, node_ts(), "list", f_node_list);

        // LinkedListNode<T>::get_Next
        bind_body(T::NodeGetNext, col,
                  find_method(col, td_node, "get_Next", concat({0x20, 0}, node_ts()), 0x886),
                  {0x02, 0x7b, 0x2c, 0x02, 0x7b, 0x02, 0x7b, 0x7b, 0x2e, 0x02, 0x7b, 0x2a, 0x14, 0x2a});
        set_field(T::NodeGetNext, 1, F::NodeNext, col, node_ts(), "next", f_node_node);
        set_branch(T::NodeGetNext, 2, 12);
        set_field(T::NodeGetNext, 4, F::NodeNext, col, node_ts(), "next", f_node_node);
        set_field(T::NodeGetNext, 6, F::NodeList, col, node_ts(), "list", f_node_list);
        set_field(T::NodeGetNext, 7, F::ListHead, col, list_ts(), "head", f_list_head);
        set_branch(T::NodeGetNext, 8, 12);
        set_field(T::NodeGetNext, 10, F::NodeNext, col, node_ts(), "next", f_node_node);

        // LinkedListNode<T>::get_Previous
        bind_body(T::NodeGetPrevious, col,
                  find_method(col, td_node, "get_Previous", concat({0x20, 0}, node_ts()), 0x886),
                  {0x02, 0x7b, 0x2c, 0x02, 0x02, 0x7b, 0x7b, 0x2e, 0x02, 0x7b, 0x2a, 0x14, 0x2a});
        set_field(T::NodeGetPrevious, 1, F::NodePrev, col, node_ts(), "prev", f_node_node);
        set_branch(T::NodeGetPrevious, 2, 11);
        set_field(T::NodeGetPrevious, 5, F::NodeList, col, node_ts(), "list", f_node_list);
        set_field(T::NodeGetPrevious, 6, F::ListHead, col, list_ts(), "head", f_list_head);
        set_branch(T::NodeGetPrevious, 7, 11);
        set_field(T::NodeGetPrevious, 9, F::NodePrev, col, node_ts(), "prev", f_node_node);

        // LinkedListNode<T>::get_Value / set_Value / Invalidate
        bind_body(T::NodeGetValue, col,
                  find_method(col, td_node, "get_Value", {0x20, 0, 0x13, 0}, 0x886),
                  {0x02, 0x7b, 0x2a});
        set_field(T::NodeGetValue, 1, F::NodeItem, col, node_ts(), "item", f_item);

        bind_body(T::NodeSetValue, col,
                  find_method(col, td_node, "set_Value", {0x20, 1, 1, 0x13, 0}, 0x886),
                  {0x02, 0x03, 0x7d, 0x2a});
        set_field(T::NodeSetValue, 2, F::NodeItem, col, node_ts(), "item", f_item);

        bind_body(T::NodeInvalidate, col,
                  find_method(col, td_node, "Invalidate", {0x20, 0, 1}, 0x83),
                  {0x02, 0x14, 0x7d, 0x02, 0x14, 0x7d, 0x02, 0x14, 0x7d, 0x2a});
        set_field(T::NodeInvalidate, 2, F::NodeList, col, node_ts(), "list", f_node_list);
        set_field(T::NodeInvalidate, 5, F::NodeNext, col, node_ts(), "next", f_node_node);
        set_field(T::NodeInvalidate, 8, F::NodePrev, col, node_ts(), "prev", f_node_node);

        // LinkedList<T>+Enumerator::.ctor(LinkedList<T>)
        bind_body(T::EnumCtor, col,
                  find_method(col, td_enum, ".ctor", concat({0x20, 1, 1}, list_ts()), 0x1883),
                  {0x02, 0x03, 0x7d, 0x02, 0x03, 0x7b, 0x7d, 0x02, 0x03, 0x7b, 0x7d,
                   0x02, 0x7c, 0xfe15, 0x02, 0x16, 0x7d, 0x2a});
        set_field(T::EnumCtor, 2, F::EnumList, col, enum_ts(), "_list", f_node_list);
        set_field(T::EnumCtor, 5, F::ListVersion, col, list_ts(), "version", f_list_i32);
        set_field(T::EnumCtor, 6, F::EnumVersion, col, enum_ts(), "_version", f_list_i32);
        set_field(T::EnumCtor, 9, F::ListHead, col, list_ts(), "head", f_list_head);
        set_field(T::EnumCtor, 10, F::EnumNode, col, enum_ts(), "_node", f_node_node);
        set_field(T::EnumCtor, 12, F::EnumCurrent, col, enum_ts(), "_current", f_item);
        require((ins_at(T::EnumCtor, 13).operand >> 24) == 27 &&
                match_spec(col, ins_at(T::EnumCtor, 13).operand & mask, {0x13, 0}),
                "invalid Enumerator.ctor initobj");
        set_field(T::EnumCtor, 16, F::EnumIndex, col, enum_ts(), "_index", f_list_i32);

        // LinkedList<T>+Enumerator::get_Current
        bind_body(T::EnumGetCurrent, col,
                  find_method(col, td_enum, "get_Current", {0x20, 0, 0x13, 0}, 0x9e6),
                  {0x02, 0x7b, 0x2a});
        set_field(T::EnumGetCurrent, 1, F::EnumCurrent, col, enum_ts(), "_current", f_item);

        // LinkedList<T>+Enumerator::MoveNext
        bind_body(T::EnumMoveNext, col,
                  find_method(col, td_enum, "MoveNext", {0x20, 0, 2}, 0x1e6),
                  {0x02, 0x7b, 0x02, 0x7b, 0x7b, 0x2e, 0x28, 0x73, 0x7a,
                   0x02, 0x7b, 0x2d, 0x02, 0x02, 0x7b, 0x6f, 0x17, 0x58, 0x7d, 0x16, 0x2a,
                   0x02, 0x02, 0x7b, 0x17, 0x58, 0x7d,
                   0x02, 0x02, 0x7b, 0x7b, 0x7d,
                   0x02, 0x02, 0x7b, 0x7b, 0x7d,
                   0x02, 0x7b, 0x02, 0x7b, 0x7b, 0x33, 0x02, 0x14, 0x7d, 0x17, 0x2a});
        set_field(T::EnumMoveNext, 1, F::EnumVersion, col, enum_ts(), "_version", f_list_i32);
        set_field(T::EnumMoveNext, 3, F::EnumList, col, enum_ts(), "_list", f_node_list);
        set_field(T::EnumMoveNext, 4, F::ListVersion, col, list_ts(), "version", f_list_i32);
        set_branch(T::EnumMoveNext, 5, 9);
        set_call_def(T::EnumMoveNext, 6, T::SrEnumFailedVersion, graph.bodies[T::SrEnumFailedVersion].fn.method->token);
        set_call_tr(T::EnumMoveNext, 7, T::ServiceNewInvalidOp, col, tr_invalidop, ".ctor", {0x20, 1, 1, 0x0e});
        set_field(T::EnumMoveNext, 10, F::EnumNode, col, enum_ts(), "_node", f_node_node);
        set_branch(T::EnumMoveNext, 11, 21);
        set_field(T::EnumMoveNext, 14, F::EnumList, col, enum_ts(), "_list", f_node_list);
        set_call_ts(T::EnumMoveNext, 15, T::GetCount, col, list_ts(), "get_Count", {0x20, 0, 8});
        set_field(T::EnumMoveNext, 18, F::EnumIndex, col, enum_ts(), "_index", f_list_i32);
        set_field(T::EnumMoveNext, 23, F::EnumIndex, col, enum_ts(), "_index", f_list_i32);
        set_field(T::EnumMoveNext, 26, F::EnumIndex, col, enum_ts(), "_index", f_list_i32);
        set_field(T::EnumMoveNext, 29, F::EnumNode, col, enum_ts(), "_node", f_node_node);
        set_field(T::EnumMoveNext, 30, F::NodeItem, col, node_ts(), "item", f_item);
        set_field(T::EnumMoveNext, 31, F::EnumCurrent, col, enum_ts(), "_current", f_item);
        set_field(T::EnumMoveNext, 34, F::EnumNode, col, enum_ts(), "_node", f_node_node);
        set_field(T::EnumMoveNext, 35, F::NodeNext, col, node_ts(), "next", f_node_node);
        set_field(T::EnumMoveNext, 36, F::EnumNode, col, enum_ts(), "_node", f_node_node);
        set_field(T::EnumMoveNext, 38, F::EnumNode, col, enum_ts(), "_node", f_node_node);
        set_field(T::EnumMoveNext, 40, F::EnumList, col, enum_ts(), "_list", f_node_list);
        set_field(T::EnumMoveNext, 41, F::ListHead, col, list_ts(), "head", f_list_head);
        set_branch(T::EnumMoveNext, 42, 46);
        set_field(T::EnumMoveNext, 45, F::EnumNode, col, enum_ts(), "_node", f_node_node);

        // LinkedList<T>+Enumerator::Dispose
        bind_body(T::EnumDispose, col, find_method(col, td_enum, "Dispose", {0x20, 0, 1}, 0x1e6), {0x2a});
    }

    void bind_list_methods() {
        const auto f_list_head = concat({6}, node_ts());
        const auto f_list_i32  = Pattern{6, 8};
        const auto f_node_list = concat({6}, list_ts());
        const auto f_node_node = concat({6}, node_ts());
        const auto f_item      = Pattern{6, 0x13, 0};

        const auto sig_node_ret = concat({0x20, 0}, node_ts());
        const auto sig_val_node = concat({0x20, 1}, concat(node_ts(), {0x13, 0}));
        const auto sig_node_void = concat({0x20, 1, 1}, node_ts());
        const auto sig_node_static_void = concat({0x00, 1, 1}, node_ts());
        const auto sig_2node_void = concat({0x20, 2, 1}, concat(node_ts(), node_ts()));
        const auto sig_node_val_node = concat({0x20, 2}, concat(node_ts(), concat(node_ts(), {0x13, 0})));
        const auto sig_node_ctor2 = concat({0x20, 2, 1}, concat(list_ts(), {0x13, 0}));
        const auto sig_an_tif = Pattern{0, 2, 1, 0x1c, 0x0e};
        const auto sig_invop = Pattern{0x20, 1, 1, 0x0e};
        const auto col_var0 = [&](uint32_t tok) {
            return (tok >> 24) == 27 && match_spec(col, tok & mask, {0x13, 0});
        };

        // 1. .ctor()
        bind_body(T::ListCtor, col, find_method(col, td_list, ".ctor", {0x20, 0, 1}, 0x1886),
                  {0x02, 0x28, 0x2a});
        set_call_tr(T::ListCtor, 1, T::CoreObjectCtor, col, tr_object, ".ctor", {0x20, 0, 1});

        // 2. .ctor(IEnumerable<T>)
        bind_body(T::ListCtorEnumerable, col,
                  find_method(col, td_list, ".ctor", concat({0x20, 1, 1}, col_ienum_ts()), 0x1886),
                  {0x02, 0x28, 0x03, 0x72, 0x28, 0x03, 0x6f, 0x0a, 0x2b,
                   0x06, 0x6f, 0x0b, 0x02, 0x07, 0x28, 0x26,
                   0x06, 0x6f, 0x2d, 0xde,
                   0x06, 0x2c, 0x06, 0x6f, 0xdc, 0x2a},
                  concat({7, 2}, concat(col_ienumerator_ts(), {0x13, 0})), true);
        set_call_tr(T::ListCtorEnumerable, 1, T::CoreObjectCtor, col, tr_object, ".ctor", {0x20, 0, 1});
        set_call_tr(T::ListCtorEnumerable, 4, T::CoreArgNullThrowIfNull, col, tr_argnull, "ThrowIfNull", sig_an_tif);
        set_call_ts(T::ListCtorEnumerable, 6, T::ServiceEnumOpen, col, col_ienum_ts(),
                    "GetEnumerator", concat({0x20, 0}, col_ienumerator_ts()));
        set_branch(T::ListCtorEnumerable, 8, 16);
        set_call_ts(T::ListCtorEnumerable, 10, T::ServiceEnumCurrent, col, col_ienumerator_ts(),
                    "get_Current", {0x20, 0, 0x13, 0});
        set_call_ts(T::ListCtorEnumerable, 14, T::AddLastValue, col, list_ts(), "AddLast", sig_val_node);
        set_call_tr(T::ListCtorEnumerable, 17, T::ServiceEnumMoveNext, col, tr_ienumerator, "MoveNext", {0x20, 0, 2});
        set_branch(T::ListCtorEnumerable, 18, 9);
        set_branch(T::ListCtorEnumerable, 19, 25);
        set_branch(T::ListCtorEnumerable, 21, 24);
        set_call_tr(T::ListCtorEnumerable, 23, T::ServiceEnumDispose, col, tr_idisposable, "Dispose", {0x20, 0, 1});
        {
            const auto& hs = graph.bodies[T::ListCtorEnumerable].fn.handlers;
            require(hs.size() == 1 && hs[0].begin == 8 && hs[0].end == 20 &&
                    hs[0].handler == 20 && hs[0].handler_end == 25 &&
                    !hs[0].catch_type && !hs[0].fault && hs[0].filter == UINT32_MAX,
                    "invalid LinkedList(IEnumerable) Finally EH");
        }

        // 3. get_Count / get_First / get_Last
        bind_body(T::GetCount, col, find_method(col, td_list, "get_Count", {0x20, 0, 8}, 0x9e6),
                  {0x02, 0x7b, 0x2a});
        set_field(T::GetCount, 1, F::ListCount, col, list_ts(), "count", f_list_i32);

        bind_body(T::GetFirst, col, find_method(col, td_list, "get_First", sig_node_ret, 0x886),
                  {0x02, 0x7b, 0x2a});
        set_field(T::GetFirst, 1, F::ListHead, col, list_ts(), "head", f_list_head);

        bind_body(T::GetLast, col, find_method(col, td_list, "get_Last", sig_node_ret, 0x886),
                  {0x02, 0x7b, 0x25, 0x2d, 0x26, 0x14, 0x2a, 0x7b, 0x2a});
        set_field(T::GetLast, 1, F::ListHead, col, list_ts(), "head", f_list_head);
        set_branch(T::GetLast, 3, 7);
        set_field(T::GetLast, 7, F::NodePrev, col, node_ts(), "prev", f_node_node);

        // 4. AddAfter(Node, T) & AddAfter(Node, Node)
        bind_body(T::AddAfterValue, col, find_method(col, td_list, "AddAfter", sig_node_val_node, 0x86),
                  {0x02, 0x03, 0x28, 0x03, 0x7b, 0x04, 0x73, 0x0a, 0x02, 0x03, 0x7b, 0x06, 0x28, 0x06, 0x2a},
                  concat({7, 1}, node_ts()));
        set_call_ts(T::AddAfterValue, 2, T::ValidateNode, col, list_ts(), "ValidateNode", sig_node_void);
        set_field(T::AddAfterValue, 4, F::NodeList, col, node_ts(), "list", f_node_list);
        set_call_ts(T::AddAfterValue, 6, T::NodeCtorInternal, col, node_ts(), ".ctor", sig_node_ctor2);
        set_field(T::AddAfterValue, 10, F::NodeNext, col, node_ts(), "next", f_node_node);
        set_call_ts(T::AddAfterValue, 12, T::InternalInsertNodeBefore, col, list_ts(),
                    "InternalInsertNodeBefore", sig_2node_void);

        bind_body(T::AddAfterNode, col, find_method(col, td_list, "AddAfter", sig_2node_void, 0x86),
                  {0x02, 0x03, 0x28, 0x04, 0x28, 0x02, 0x03, 0x7b, 0x04, 0x28, 0x04, 0x02, 0x7d, 0x2a});
        set_call_ts(T::AddAfterNode, 2, T::ValidateNode, col, list_ts(), "ValidateNode", sig_node_void);
        set_call_ts(T::AddAfterNode, 4, T::ValidateNewNode, col, list_ts(), "ValidateNewNode", sig_node_static_void);
        set_field(T::AddAfterNode, 7, F::NodeNext, col, node_ts(), "next", f_node_node);
        set_call_ts(T::AddAfterNode, 9, T::InternalInsertNodeBefore, col, list_ts(),
                    "InternalInsertNodeBefore", sig_2node_void);
        set_field(T::AddAfterNode, 12, F::NodeList, col, node_ts(), "list", f_node_list);

        // 5. AddBefore(Node, T) & AddBefore(Node, Node)
        bind_body(T::AddBeforeValue, col, find_method(col, td_list, "AddBefore", sig_node_val_node, 0x86),
                  {0x02, 0x03, 0x28, 0x03, 0x7b, 0x04, 0x73, 0x0a, 0x02, 0x03, 0x06, 0x28,
                   0x03, 0x02, 0x7b, 0x33, 0x02, 0x06, 0x7d, 0x06, 0x2a},
                  concat({7, 1}, node_ts()));
        set_call_ts(T::AddBeforeValue, 2, T::ValidateNode, col, list_ts(), "ValidateNode", sig_node_void);
        set_field(T::AddBeforeValue, 4, F::NodeList, col, node_ts(), "list", f_node_list);
        set_call_ts(T::AddBeforeValue, 6, T::NodeCtorInternal, col, node_ts(), ".ctor", sig_node_ctor2);
        set_call_ts(T::AddBeforeValue, 11, T::InternalInsertNodeBefore, col, list_ts(),
                    "InternalInsertNodeBefore", sig_2node_void);
        set_field(T::AddBeforeValue, 14, F::ListHead, col, list_ts(), "head", f_list_head);
        set_branch(T::AddBeforeValue, 15, 19);
        set_field(T::AddBeforeValue, 18, F::ListHead, col, list_ts(), "head", f_list_head);

        bind_body(T::AddBeforeNode, col, find_method(col, td_list, "AddBefore", sig_2node_void, 0x86),
                  {0x02, 0x03, 0x28, 0x04, 0x28, 0x02, 0x03, 0x04, 0x28,
                   0x04, 0x02, 0x7d, 0x03, 0x02, 0x7b, 0x33, 0x02, 0x04, 0x7d, 0x2a});
        set_call_ts(T::AddBeforeNode, 2, T::ValidateNode, col, list_ts(), "ValidateNode", sig_node_void);
        set_call_ts(T::AddBeforeNode, 4, T::ValidateNewNode, col, list_ts(), "ValidateNewNode", sig_node_static_void);
        set_call_ts(T::AddBeforeNode, 8, T::InternalInsertNodeBefore, col, list_ts(),
                    "InternalInsertNodeBefore", sig_2node_void);
        set_field(T::AddBeforeNode, 11, F::NodeList, col, node_ts(), "list", f_node_list);
        set_field(T::AddBeforeNode, 14, F::ListHead, col, list_ts(), "head", f_list_head);
        set_branch(T::AddBeforeNode, 15, 19);
        set_field(T::AddBeforeNode, 18, F::ListHead, col, list_ts(), "head", f_list_head);

        // 6. AddFirst(T) & AddFirst(Node)
        bind_body(T::AddFirstValue, col, find_method(col, td_list, "AddFirst", sig_val_node, 0x86),
                  {0x02, 0x03, 0x73, 0x0a, 0x02, 0x7b, 0x2d, 0x02, 0x06, 0x28, 0x2b,
                   0x02, 0x02, 0x7b, 0x06, 0x28, 0x02, 0x06, 0x7d, 0x06, 0x2a},
                  concat({7, 1}, node_ts()));
        set_call_ts(T::AddFirstValue, 2, T::NodeCtorInternal, col, node_ts(), ".ctor", sig_node_ctor2);
        set_field(T::AddFirstValue, 5, F::ListHead, col, list_ts(), "head", f_list_head);
        set_branch(T::AddFirstValue, 6, 11);
        set_call_ts(T::AddFirstValue, 9, T::InternalInsertNodeToEmptyList, col, list_ts(),
                    "InternalInsertNodeToEmptyList", sig_node_void);
        set_branch(T::AddFirstValue, 10, 19);
        set_field(T::AddFirstValue, 13, F::ListHead, col, list_ts(), "head", f_list_head);
        set_call_ts(T::AddFirstValue, 15, T::InternalInsertNodeBefore, col, list_ts(),
                    "InternalInsertNodeBefore", sig_2node_void);
        set_field(T::AddFirstValue, 18, F::ListHead, col, list_ts(), "head", f_list_head);

        bind_body(T::AddFirstNode, col, find_method(col, td_list, "AddFirst", sig_node_void, 0x86),
                  {0x03, 0x28, 0x02, 0x7b, 0x2d, 0x02, 0x03, 0x28, 0x2b,
                   0x02, 0x02, 0x7b, 0x03, 0x28, 0x02, 0x03, 0x7d, 0x03, 0x02, 0x7d, 0x2a});
        set_call_ts(T::AddFirstNode, 1, T::ValidateNewNode, col, list_ts(), "ValidateNewNode", sig_node_static_void);
        set_field(T::AddFirstNode, 3, F::ListHead, col, list_ts(), "head", f_list_head);
        set_branch(T::AddFirstNode, 4, 9);
        set_call_ts(T::AddFirstNode, 7, T::InternalInsertNodeToEmptyList, col, list_ts(),
                    "InternalInsertNodeToEmptyList", sig_node_void);
        set_branch(T::AddFirstNode, 8, 17);
        set_field(T::AddFirstNode, 11, F::ListHead, col, list_ts(), "head", f_list_head);
        set_call_ts(T::AddFirstNode, 13, T::InternalInsertNodeBefore, col, list_ts(),
                    "InternalInsertNodeBefore", sig_2node_void);
        set_field(T::AddFirstNode, 16, F::ListHead, col, list_ts(), "head", f_list_head);
        set_field(T::AddFirstNode, 19, F::NodeList, col, node_ts(), "list", f_node_list);

        // 7. AddLast(T) & AddLast(Node)
        bind_body(T::AddLastValue, col, find_method(col, td_list, "AddLast", sig_val_node, 0x86),
                  {0x02, 0x03, 0x73, 0x0a, 0x02, 0x7b, 0x2d, 0x02, 0x06, 0x28, 0x2b,
                   0x02, 0x02, 0x7b, 0x06, 0x28, 0x06, 0x2a},
                  concat({7, 1}, node_ts()));
        set_call_ts(T::AddLastValue, 2, T::NodeCtorInternal, col, node_ts(), ".ctor", sig_node_ctor2);
        set_field(T::AddLastValue, 5, F::ListHead, col, list_ts(), "head", f_list_head);
        set_branch(T::AddLastValue, 6, 11);
        set_call_ts(T::AddLastValue, 9, T::InternalInsertNodeToEmptyList, col, list_ts(),
                    "InternalInsertNodeToEmptyList", sig_node_void);
        set_branch(T::AddLastValue, 10, 16);
        set_field(T::AddLastValue, 13, F::ListHead, col, list_ts(), "head", f_list_head);
        set_call_ts(T::AddLastValue, 15, T::InternalInsertNodeBefore, col, list_ts(),
                    "InternalInsertNodeBefore", sig_2node_void);

        bind_body(T::AddLastNode, col, find_method(col, td_list, "AddLast", sig_node_void, 0x86),
                  {0x03, 0x28, 0x02, 0x7b, 0x2d, 0x02, 0x03, 0x28, 0x2b,
                   0x02, 0x02, 0x7b, 0x03, 0x28, 0x03, 0x02, 0x7d, 0x2a});
        set_call_ts(T::AddLastNode, 1, T::ValidateNewNode, col, list_ts(), "ValidateNewNode", sig_node_static_void);
        set_field(T::AddLastNode, 3, F::ListHead, col, list_ts(), "head", f_list_head);
        set_branch(T::AddLastNode, 4, 9);
        set_call_ts(T::AddLastNode, 7, T::InternalInsertNodeToEmptyList, col, list_ts(),
                    "InternalInsertNodeToEmptyList", sig_node_void);
        set_branch(T::AddLastNode, 8, 14);
        set_field(T::AddLastNode, 11, F::ListHead, col, list_ts(), "head", f_list_head);
        set_call_ts(T::AddLastNode, 13, T::InternalInsertNodeBefore, col, list_ts(),
                    "InternalInsertNodeBefore", sig_2node_void);
        set_field(T::AddLastNode, 16, F::NodeList, col, node_ts(), "list", f_node_list);

        // 8. Clear
        bind_body(T::Clear, col, find_method(col, td_list, "Clear", {0x20, 0, 1}, 0x1e6),
                  {0x02, 0x7b, 0x0a, 0x2b, 0x06, 0x0b, 0x06, 0x6f, 0x0a, 0x07, 0x6f, 0x06, 0x2d,
                   0x02, 0x14, 0x7d, 0x02, 0x16, 0x7d, 0x02, 0x02, 0x7b, 0x17, 0x58, 0x7d, 0x2a},
                  concat({7, 2}, concat(node_ts(), node_ts())));
        set_field(T::Clear, 1, F::ListHead, col, list_ts(), "head", f_list_head);
        set_branch(T::Clear, 3, 11);
        set_call_ts(T::Clear, 7, T::NodeGetNext, col, node_ts(), "get_Next", sig_node_ret);
        set_call_ts(T::Clear, 10, T::NodeInvalidate, col, node_ts(), "Invalidate", {0x20, 0, 1});
        set_branch(T::Clear, 12, 4);
        set_field(T::Clear, 15, F::ListHead, col, list_ts(), "head", f_list_head);
        set_field(T::Clear, 18, F::ListCount, col, list_ts(), "count", f_list_i32);
        set_field(T::Clear, 21, F::ListVersion, col, list_ts(), "version", f_list_i32);
        set_field(T::Clear, 24, F::ListVersion, col, list_ts(), "version", f_list_i32);

        // 9. Contains
        bind_body(T::Contains, col, find_method(col, td_list, "Contains", {0x20, 1, 2, 0x13, 0}, 0x1e6),
                  {0x02, 0x03, 0x28, 0x14, 0xfe03, 0x2a});
        set_call_ts(T::Contains, 2, T::Find, col, list_ts(), "Find", sig_val_node);

        // 10. CopyTo(T[], int)
        bind_body(T::CopyTo, col, find_method(col, td_list, "CopyTo", {0x20, 2, 1, 0x1d, 0x13, 0, 8}, 0x1e6),
                  {0x03, 0x72, 0x28, 0x04, 0x72, 0x28,
                   0x04, 0x03, 0x8e, 0x69, 0x31, 0x72, 0x04, 0x8c, 0x28, 0x73, 0x7a,
                   0x03, 0x8e, 0x69, 0x04, 0x59, 0x02, 0x28, 0x2f, 0x28, 0x73, 0x7a,
                   0x02, 0x7b, 0x0a, 0x06, 0x2c,
                   0x03, 0x04, 0x25, 0x17, 0x58, 0x10, 0x06, 0x7b, 0xa4,
                   0x06, 0x7b, 0x0a, 0x06, 0x02, 0x7b, 0x33, 0x2a},
                  concat({7, 1}, node_ts()));
        set_call_tr(T::CopyTo, 2, T::CoreArgNullThrowIfNull, col, tr_argnull, "ThrowIfNull", sig_an_tif);
        {
            const auto ms = ins_at(T::CopyTo, 5).operand;
            const auto rid = ms & mask;
            require((ms >> 24) == 43 && rid && rid <= col.tables.count(43), "invalid CopyTo ThrowIfNegative MS");
            const auto target_mr = col.tables.get(43, rid, 0);
            require((target_mr & 1u) == 1u, "invalid CopyTo ThrowIfNegative target");
            check_member_tr(col, 0x0a000000u | (target_mr >> 1), tr_argoor, "ThrowIfNegative",
                            {0x10, 1, 2, 1, 0x1e, 0, 0x0e});
            require(match_blob(col.view(), col.tables.blob(col.tables.get(43, rid, 1)), {0x0a, 1, 8}),
                    "invalid CopyTo ThrowIfNegative instantiation");
            graph.bodies[T::CopyTo].calls.at(5) = T::CoreArgOorThrowIfNegative;
        }
        set_branch(T::CopyTo, 10, 17);
        require(ins_at(T::CopyTo, 13).operand == tr_int32, "invalid CopyTo box Int32");
        set_call_def(T::CopyTo, 14, T::SrBiggerThanCollection, graph.bodies[T::SrBiggerThanCollection].fn.method->token);
        set_call_tr(T::CopyTo, 15, T::ServiceNewArgOor3, col, tr_argoor, ".ctor", {0x20, 3, 1, 0x0e, 0x1c, 0x0e});
        set_call_ts(T::CopyTo, 23, T::GetCount, col, list_ts(), "get_Count", {0x20, 0, 8});
        set_branch(T::CopyTo, 24, 28);
        set_call_def(T::CopyTo, 25, T::SrInsufficientSpace, graph.bodies[T::SrInsufficientSpace].fn.method->token);
        set_call_tr(T::CopyTo, 26, T::ServiceNewArg, col, tr_arg, ".ctor", {0x20, 1, 1, 0x0e});
        set_field(T::CopyTo, 29, F::ListHead, col, list_ts(), "head", f_list_head);
        set_branch(T::CopyTo, 32, 49);
        require(ins_at(T::CopyTo, 38).operand == 2u, "invalid CopyTo starg.s");
        set_field(T::CopyTo, 40, F::NodeItem, col, node_ts(), "item", f_item);
        require(col_var0(ins_at(T::CopyTo, 41).operand), "invalid CopyTo stelem");
        set_field(T::CopyTo, 43, F::NodeNext, col, node_ts(), "next", f_node_node);
        set_field(T::CopyTo, 47, F::ListHead, col, list_ts(), "head", f_list_head);
        set_branch(T::CopyTo, 48, 33);

        // 11. Find(T)
        bind_body(T::Find, col, find_method(col, td_list, "Find", sig_val_node, 0x86),
                  {0x02, 0x7b, 0x0a, 0x28, 0x0b, 0x06, 0x2c, 0x03, 0x8c, 0x2c,
                   0x07, 0x06, 0x7b, 0x03, 0x6f, 0x2c, 0x06, 0x2a,
                   0x06, 0x7b, 0x0a, 0x06, 0x02, 0x7b, 0x33, 0x2b,
                   0x06, 0x7b, 0x8c, 0x2d, 0x06, 0x2a,
                   0x06, 0x7b, 0x0a, 0x06, 0x02, 0x7b, 0x33, 0x14, 0x2a},
                  concat({7, 2}, concat(node_ts(), col_eq_ts())));
        set_field(T::Find, 1, F::ListHead, col, list_ts(), "head", f_list_head);
        set_call_ts(T::Find, 3, T::CoreEqDefault, col, col_eq_ts(), "get_Default", concat({0, 0}, col_eq_ts()));
        set_branch(T::Find, 6, 39);
        require(col_var0(ins_at(T::Find, 8).operand) && col_var0(ins_at(T::Find, 28).operand), "invalid Find box");
        set_branch(T::Find, 9, 26);
        set_field(T::Find, 12, F::NodeItem, col, node_ts(), "item", f_item);
        set_call_ts(T::Find, 14, T::CoreEqEquals, col, col_eq_ts(), "Equals", {0x20, 2, 2, 0x13, 0, 0x13, 0});
        set_branch(T::Find, 15, 18);
        set_field(T::Find, 19, F::NodeNext, col, node_ts(), "next", f_node_node);
        set_field(T::Find, 23, F::ListHead, col, list_ts(), "head", f_list_head);
        set_branch(T::Find, 24, 10);
        set_branch(T::Find, 25, 39);
        set_field(T::Find, 27, F::NodeItem, col, node_ts(), "item", f_item);
        set_branch(T::Find, 29, 32);
        set_field(T::Find, 33, F::NodeNext, col, node_ts(), "next", f_node_node);
        set_field(T::Find, 37, F::ListHead, col, list_ts(), "head", f_list_head);
        set_branch(T::Find, 38, 26);

        // 12. FindLast(T)
        bind_body(T::FindLast, col, find_method(col, td_list, "FindLast", sig_val_node, 0x86),
                  {0x02, 0x7b, 0x2d, 0x14, 0x2a,
                   0x02, 0x7b, 0x7b, 0x0a, 0x06, 0x0b, 0x28, 0x0c, 0x07, 0x2c, 0x03, 0x8c, 0x2c,
                   0x08, 0x07, 0x7b, 0x03, 0x6f, 0x2c, 0x07, 0x2a,
                   0x07, 0x7b, 0x0b, 0x07, 0x06, 0x33, 0x2b,
                   0x07, 0x7b, 0x8c, 0x2d, 0x07, 0x2a,
                   0x07, 0x7b, 0x0b, 0x07, 0x06, 0x33, 0x14, 0x2a},
                  concat({7, 3}, concat(node_ts(), concat(node_ts(), col_eq_ts()))));
        set_field(T::FindLast, 1, F::ListHead, col, list_ts(), "head", f_list_head);
        set_branch(T::FindLast, 2, 5);
        set_field(T::FindLast, 6, F::ListHead, col, list_ts(), "head", f_list_head);
        set_field(T::FindLast, 7, F::NodePrev, col, node_ts(), "prev", f_node_node);
        set_call_ts(T::FindLast, 11, T::CoreEqDefault, col, col_eq_ts(), "get_Default", concat({0, 0}, col_eq_ts()));
        set_branch(T::FindLast, 14, 45);
        require(col_var0(ins_at(T::FindLast, 16).operand) && col_var0(ins_at(T::FindLast, 35).operand), "invalid FindLast box");
        set_branch(T::FindLast, 17, 33);
        set_field(T::FindLast, 20, F::NodeItem, col, node_ts(), "item", f_item);
        set_call_ts(T::FindLast, 22, T::CoreEqEquals, col, col_eq_ts(), "Equals", {0x20, 2, 2, 0x13, 0, 0x13, 0});
        set_branch(T::FindLast, 23, 26);
        set_field(T::FindLast, 27, F::NodePrev, col, node_ts(), "prev", f_node_node);
        set_branch(T::FindLast, 31, 18);
        set_branch(T::FindLast, 32, 45);
        set_field(T::FindLast, 34, F::NodeItem, col, node_ts(), "item", f_item);
        set_branch(T::FindLast, 36, 39);
        set_field(T::FindLast, 40, F::NodePrev, col, node_ts(), "prev", f_node_node);
        set_branch(T::FindLast, 44, 33);

        // 13. GetEnumerator
        bind_body(T::GetEnumerator, col,
                  find_method(col, td_list, "GetEnumerator", concat({0x20, 0}, enum_ts()), 0x86),
                  {0x02, 0x73, 0x2a});
        set_call_ts(T::GetEnumerator, 1, T::EnumCtor, col, enum_ts(), ".ctor", concat({0x20, 1, 1}, list_ts()));

        // 14. Remove(T) / Remove(Node) / RemoveFirst / RemoveLast
        bind_body(T::RemoveValue, col, find_method(col, td_list, "Remove", {0x20, 1, 2, 0x13, 0}, 0x1e6),
                  {0x02, 0x03, 0x28, 0x0a, 0x06, 0x2c, 0x02, 0x06, 0x28, 0x17, 0x2a, 0x16, 0x2a},
                  concat({7, 1}, node_ts()));
        set_call_ts(T::RemoveValue, 2, T::Find, col, list_ts(), "Find", sig_val_node);
        set_branch(T::RemoveValue, 5, 11);
        set_call_ts(T::RemoveValue, 8, T::InternalRemoveNode, col, list_ts(), "InternalRemoveNode", sig_node_void);

        bind_body(T::RemoveNode, col, find_method(col, td_list, "Remove", sig_node_void, 0x86),
                  {0x02, 0x03, 0x28, 0x02, 0x03, 0x28, 0x2a});
        set_call_ts(T::RemoveNode, 2, T::ValidateNode, col, list_ts(), "ValidateNode", sig_node_void);
        set_call_ts(T::RemoveNode, 5, T::InternalRemoveNode, col, list_ts(), "InternalRemoveNode", sig_node_void);

        bind_body(T::RemoveFirst, col, find_method(col, td_list, "RemoveFirst", {0x20, 0, 1}, 0x86),
                  {0x02, 0x7b, 0x2d, 0x28, 0x73, 0x7a, 0x02, 0x02, 0x7b, 0x28, 0x2a});
        set_field(T::RemoveFirst, 1, F::ListHead, col, list_ts(), "head", f_list_head);
        set_branch(T::RemoveFirst, 2, 6);
        set_call_def(T::RemoveFirst, 3, T::SrLinkedListEmpty, graph.bodies[T::SrLinkedListEmpty].fn.method->token);
        set_call_tr(T::RemoveFirst, 4, T::ServiceNewInvalidOp, col, tr_invalidop, ".ctor", sig_invop);
        set_field(T::RemoveFirst, 8, F::ListHead, col, list_ts(), "head", f_list_head);
        set_call_ts(T::RemoveFirst, 9, T::InternalRemoveNode, col, list_ts(), "InternalRemoveNode", sig_node_void);

        bind_body(T::RemoveLast, col, find_method(col, td_list, "RemoveLast", {0x20, 0, 1}, 0x86),
                  {0x02, 0x7b, 0x2d, 0x28, 0x73, 0x7a, 0x02, 0x02, 0x7b, 0x7b, 0x28, 0x2a});
        set_field(T::RemoveLast, 1, F::ListHead, col, list_ts(), "head", f_list_head);
        set_branch(T::RemoveLast, 2, 6);
        set_call_def(T::RemoveLast, 3, T::SrLinkedListEmpty, graph.bodies[T::SrLinkedListEmpty].fn.method->token);
        set_call_tr(T::RemoveLast, 4, T::ServiceNewInvalidOp, col, tr_invalidop, ".ctor", sig_invop);
        set_field(T::RemoveLast, 8, F::ListHead, col, list_ts(), "head", f_list_head);
        set_field(T::RemoveLast, 9, F::NodePrev, col, node_ts(), "prev", f_node_node);
        set_call_ts(T::RemoveLast, 10, T::InternalRemoveNode, col, list_ts(), "InternalRemoveNode", sig_node_void);

        // 15. InternalInsertNodeBefore
        bind_body(T::InternalInsertNodeBefore, col,
                  find_method(col, td_list, "InternalInsertNodeBefore", sig_2node_void, 0x81),
                  {0x04, 0x03, 0x7d, 0x04, 0x03, 0x7b, 0x7d, 0x03, 0x7b, 0x04, 0x7d, 0x03, 0x04, 0x7d,
                   0x02, 0x02, 0x7b, 0x17, 0x58, 0x7d, 0x02, 0x02, 0x7b, 0x17, 0x58, 0x7d, 0x2a});
        set_field(T::InternalInsertNodeBefore, 2, F::NodeNext, col, node_ts(), "next", f_node_node);
        set_field(T::InternalInsertNodeBefore, 5, F::NodePrev, col, node_ts(), "prev", f_node_node);
        set_field(T::InternalInsertNodeBefore, 6, F::NodePrev, col, node_ts(), "prev", f_node_node);
        set_field(T::InternalInsertNodeBefore, 8, F::NodePrev, col, node_ts(), "prev", f_node_node);
        set_field(T::InternalInsertNodeBefore, 10, F::NodeNext, col, node_ts(), "next", f_node_node);
        set_field(T::InternalInsertNodeBefore, 13, F::NodePrev, col, node_ts(), "prev", f_node_node);
        set_field(T::InternalInsertNodeBefore, 16, F::ListVersion, col, list_ts(), "version", f_list_i32);
        set_field(T::InternalInsertNodeBefore, 19, F::ListVersion, col, list_ts(), "version", f_list_i32);
        set_field(T::InternalInsertNodeBefore, 22, F::ListCount, col, list_ts(), "count", f_list_i32);
        set_field(T::InternalInsertNodeBefore, 25, F::ListCount, col, list_ts(), "count", f_list_i32);

        // 16. InternalInsertNodeToEmptyList
        bind_body(T::InternalInsertNodeToEmptyList, col,
                  find_method(col, td_list, "InternalInsertNodeToEmptyList", sig_node_void, 0x81),
                  {0x03, 0x03, 0x7d, 0x03, 0x03, 0x7d, 0x02, 0x03, 0x7d,
                   0x02, 0x02, 0x7b, 0x17, 0x58, 0x7d, 0x02, 0x02, 0x7b, 0x17, 0x58, 0x7d, 0x2a});
        set_field(T::InternalInsertNodeToEmptyList, 2, F::NodeNext, col, node_ts(), "next", f_node_node);
        set_field(T::InternalInsertNodeToEmptyList, 5, F::NodePrev, col, node_ts(), "prev", f_node_node);
        set_field(T::InternalInsertNodeToEmptyList, 8, F::ListHead, col, list_ts(), "head", f_list_head);
        set_field(T::InternalInsertNodeToEmptyList, 11, F::ListVersion, col, list_ts(), "version", f_list_i32);
        set_field(T::InternalInsertNodeToEmptyList, 14, F::ListVersion, col, list_ts(), "version", f_list_i32);
        set_field(T::InternalInsertNodeToEmptyList, 17, F::ListCount, col, list_ts(), "count", f_list_i32);
        set_field(T::InternalInsertNodeToEmptyList, 20, F::ListCount, col, list_ts(), "count", f_list_i32);

        // 17. InternalRemoveNode
        bind_body(T::InternalRemoveNode, col,
                  find_method(col, td_list, "InternalRemoveNode", sig_node_void, 0x83),
                  {0x03, 0x7b, 0x03, 0x33, 0x02, 0x14, 0x7d, 0x2b,
                   0x03, 0x7b, 0x03, 0x7b, 0x7d, 0x03, 0x7b, 0x03, 0x7b, 0x7d,
                   0x02, 0x7b, 0x03, 0x33, 0x02, 0x03, 0x7b, 0x7d,
                   0x03, 0x6f, 0x02, 0x02, 0x7b, 0x17, 0x59, 0x7d,
                   0x02, 0x02, 0x7b, 0x17, 0x58, 0x7d, 0x2a});
        set_field(T::InternalRemoveNode, 1, F::NodeNext, col, node_ts(), "next", f_node_node);
        set_branch(T::InternalRemoveNode, 3, 8);
        set_field(T::InternalRemoveNode, 6, F::ListHead, col, list_ts(), "head", f_list_head);
        set_branch(T::InternalRemoveNode, 7, 26);
        set_field(T::InternalRemoveNode, 9, F::NodeNext, col, node_ts(), "next", f_node_node);
        set_field(T::InternalRemoveNode, 11, F::NodePrev, col, node_ts(), "prev", f_node_node);
        set_field(T::InternalRemoveNode, 12, F::NodePrev, col, node_ts(), "prev", f_node_node);
        set_field(T::InternalRemoveNode, 14, F::NodePrev, col, node_ts(), "prev", f_node_node);
        set_field(T::InternalRemoveNode, 16, F::NodeNext, col, node_ts(), "next", f_node_node);
        set_field(T::InternalRemoveNode, 17, F::NodeNext, col, node_ts(), "next", f_node_node);
        set_field(T::InternalRemoveNode, 19, F::ListHead, col, list_ts(), "head", f_list_head);
        set_branch(T::InternalRemoveNode, 21, 26);
        set_field(T::InternalRemoveNode, 24, F::NodeNext, col, node_ts(), "next", f_node_node);
        set_field(T::InternalRemoveNode, 25, F::ListHead, col, list_ts(), "head", f_list_head);
        set_call_ts(T::InternalRemoveNode, 27, T::NodeInvalidate, col, node_ts(), "Invalidate", {0x20, 0, 1});
        set_field(T::InternalRemoveNode, 30, F::ListCount, col, list_ts(), "count", f_list_i32);
        set_field(T::InternalRemoveNode, 33, F::ListCount, col, list_ts(), "count", f_list_i32);
        set_field(T::InternalRemoveNode, 36, F::ListVersion, col, list_ts(), "version", f_list_i32);
        set_field(T::InternalRemoveNode, 39, F::ListVersion, col, list_ts(), "version", f_list_i32);

        // 18. ValidateNewNode (static) & ValidateNode
        bind_body(T::ValidateNewNode, col,
                  find_method(col, td_list, "ValidateNewNode", sig_node_static_void, 0x93),
                  {0x02, 0x72, 0x28, 0x02, 0x7b, 0x2c, 0x28, 0x73, 0x7a, 0x2a});
        set_call_tr(T::ValidateNewNode, 2, T::CoreArgNullThrowIfNull, col, tr_argnull, "ThrowIfNull", sig_an_tif);
        set_field(T::ValidateNewNode, 4, F::NodeList, col, node_ts(), "list", f_node_list);
        set_branch(T::ValidateNewNode, 5, 9);
        set_call_def(T::ValidateNewNode, 6, T::SrLinkedListNodeIsAttached,
                     graph.bodies[T::SrLinkedListNodeIsAttached].fn.method->token);
        set_call_tr(T::ValidateNewNode, 7, T::ServiceNewInvalidOp, col, tr_invalidop, ".ctor", sig_invop);

        bind_body(T::ValidateNode, col,
                  find_method(col, td_list, "ValidateNode", sig_node_void, 0x83),
                  {0x03, 0x72, 0x28, 0x03, 0x7b, 0x02, 0x2e, 0x28, 0x73, 0x7a, 0x2a});
        set_call_tr(T::ValidateNode, 2, T::CoreArgNullThrowIfNull, col, tr_argnull, "ThrowIfNull", sig_an_tif);
        set_field(T::ValidateNode, 4, F::NodeList, col, node_ts(), "list", f_node_list);
        set_branch(T::ValidateNode, 6, 10);
        set_call_def(T::ValidateNode, 7, T::SrExternalLinkedListNode,
                     graph.bodies[T::SrExternalLinkedListNode].fn.method->token);
        set_call_tr(T::ValidateNode, 8, T::ServiceNewInvalidOp, col, tr_invalidop, ".ctor", sig_invop);
    }

    void build() {
        resolve_types();
        bind_core_methods();
        bind_collections_sr();
        bind_node_and_enum();
        bind_list_methods();
        for (size_t i = 0; i < T::Size; ++i) {
            if (element == 8u && (i == T::ServiceStringLength || i == T::ServiceStringEqualsHelper)) continue;
            require(graph.bodies[i].fn.method != nullptr, "incomplete linked list graph");
        }
    }
};

// Parse a caller TypeSpec for LinkedList<T>, LinkedListNode<T>, or LinkedList<T>.Enumerator.
bool parse_caller_spec(const typed::Module& source, uint32_t ts_rid,
                       typed::Kind& owner_kind, uint8_t& element, uint32_t& owner_tr) {
    const auto& t = source.tables;
    if (!ts_rid || ts_rid > t.count(27)) return false;
    typed::Shape s(source, t.blob(t.get(27, ts_rid, 0)));
    const bool is_value = s.take({0x15, 0x11});
    if (!is_value && !s.take({0x15, 0x12})) return false;
    uint32_t ref = 0;
    if (!s.type_ref(ref) || !typed::linked_list_type_ref(source, ref, owner_kind)) return false;
    if (is_value != (owner_kind == typed::Kind::LinkedListEnumerator)) return false;
    if (s.end({1, 8})) element = 8;
    else if (s.end({1, 14})) element = 14;
    else return false;
    owner_tr = ref;
    return true;
}

// Match caller's MemberRef name + raw signature to a public LinkedLinkedList::Target and projected Call signature.
bool match_caller_member(const typed::Module& source, uint32_t token, uint32_t constraint,
                         typed::Kind& owner_kind, uint8_t& element, uint32_t& owner_tr,
                         T& entry, typed::Call& call) {
    const auto& t = source.tables;
    const auto rid = token & mask;
    if ((token >> 24) != 10 || !rid || rid > t.count(10)) return false;
    const auto parent = t.get(10, rid, 0);
    const auto name = t.string(t.get(10, rid, 1));
    typed::Shape sig(source, t.blob(t.get(10, rid, 2)));

    if (constraint) {
        if ((constraint >> 24) != 27) return false;
        if (!parse_caller_spec(source, constraint & mask, owner_kind, element, owner_tr)) return false;
        if (owner_kind != typed::Kind::LinkedListEnumerator) return false;
        if ((parent & 7u) != 1u || !typed::runtime_type(source, parent >> 3, "IDisposable") ||
            name != "Dispose" || !sig.end({0x20, 0, 1})) return false;
        entry = T::EnumDispose;
        call = {{{}, {}, true}, {typed::Kind::LinkedListEnumerator, element}, token,
                typed::Builtin::LinkedLinkedList, static_cast<uint32_t>(entry)};
        return true;
    }

    if ((parent & 7u) != 4u) return false;
    if (!parse_caller_spec(source, parent >> 3, owner_kind, element, owner_tr)) return false;

    const typed::Type list_ty{typed::Kind::LinkedList, element};
    const typed::Type node_ty{typed::Kind::LinkedListNode, element};
    const typed::Type enum_ty{typed::Kind::LinkedListEnumerator, element};
    const typed::Type item_ty{element == 8u ? typed::Kind::I32 : typed::Kind::String};
    const typed::Type i32_ty{typed::Kind::I32};
    const typed::Type arr_ty{element == 8u ? typed::Kind::Array : typed::Kind::StringArray};
    const typed::Type ienum_ty = element == 8u ? typed::Type{typed::Kind::IntEnumerable}
                                               : typed::Type{typed::Kind::IoRecord, typed::network_option::header_values};

    const auto take_owner_ref = [&](typed::Shape& s, typed::Kind expected_kind) -> bool {
        const bool want_val = expected_kind == typed::Kind::LinkedListEnumerator;
        if (!s.take({0x15, static_cast<uint8_t>(want_val ? 0x11 : 0x12)})) return false;
        uint32_t tr = 0;
        typed::Kind k = typed::Kind::Void;
        return s.type_ref(tr) && typed::linked_list_type_ref(source, tr, k) &&
               k == expected_kind && s.take({1, 0x13, 0});
    };

    const auto finish = [&](T target, typed::Type result, std::initializer_list<typed::Type> params) {
        entry = target;
        call = {{result, std::vector<typed::Type>(params), true}, {owner_kind, element}, token,
                typed::Builtin::LinkedLinkedList, static_cast<uint32_t>(target)};
        return true;
    };

    if (owner_kind == typed::Kind::LinkedList) {
        if (name == ".ctor") {
            if (sig.end({0x20, 0, 1})) return finish(T::ListCtor, {}, {});
            auto s = sig;
            if (s.take({0x20, 1, 1, 0x15, 0x12}) && s.runtime("IEnumerable`1", "System.Collections.Generic") &&
                s.end({1, 0x13, 0})) {
                return finish(T::ListCtorEnumerable, {}, {ienum_ty});
            }
            return false;
        }
        if (name == "get_Count" && sig.end({0x20, 0, 8})) return finish(T::GetCount, i32_ty, {});
        if (name == "get_First" || name == "get_Last") {
            auto s = sig;
            if (s.take({0x20, 0}) && take_owner_ref(s, typed::Kind::LinkedListNode) && s.end())
                return finish(name == "get_First" ? T::GetFirst : T::GetLast, node_ty, {});
            return false;
        }
        if (name == "AddFirst" || name == "AddLast") {
            const bool first = name == "AddFirst";
            auto s1 = sig;
            if (s1.take({0x20, 1}) && take_owner_ref(s1, typed::Kind::LinkedListNode) && s1.end({0x13, 0}))
                return finish(first ? T::AddFirstValue : T::AddLastValue, node_ty, {item_ty});
            auto s2 = sig;
            if (s2.take({0x20, 1, 1}) && take_owner_ref(s2, typed::Kind::LinkedListNode) && s2.end())
                return finish(first ? T::AddFirstNode : T::AddLastNode, {}, {node_ty});
            return false;
        }
        if (name == "AddBefore" || name == "AddAfter") {
            const bool before = name == "AddBefore";
            auto s1 = sig;
            if (s1.take({0x20, 2}) && take_owner_ref(s1, typed::Kind::LinkedListNode) &&
                take_owner_ref(s1, typed::Kind::LinkedListNode) && s1.end({0x13, 0}))
                return finish(before ? T::AddBeforeValue : T::AddAfterValue, node_ty, {node_ty, item_ty});
            auto s2 = sig;
            if (s2.take({0x20, 2, 1}) && take_owner_ref(s2, typed::Kind::LinkedListNode) &&
                take_owner_ref(s2, typed::Kind::LinkedListNode) && s2.end())
                return finish(before ? T::AddBeforeNode : T::AddAfterNode, {}, {node_ty, node_ty});
            return false;
        }
        if (name == "Clear" && sig.end({0x20, 0, 1})) return finish(T::Clear, {}, {});
        if (name == "Contains" && sig.end({0x20, 1, 2, 0x13, 0})) return finish(T::Contains, i32_ty, {item_ty});
        if (name == "CopyTo" && sig.end({0x20, 2, 1, 0x1d, 0x13, 0, 8})) return finish(T::CopyTo, {}, {arr_ty, i32_ty});
        if (name == "Find" || name == "FindLast") {
            auto s = sig;
            if (s.take({0x20, 1}) && take_owner_ref(s, typed::Kind::LinkedListNode) && s.end({0x13, 0}))
                return finish(name == "Find" ? T::Find : T::FindLast, node_ty, {item_ty});
            return false;
        }
        if (name == "GetEnumerator") {
            auto s = sig;
            if (s.take({0x20, 0}) && take_owner_ref(s, typed::Kind::LinkedListEnumerator) && s.end())
                return finish(T::GetEnumerator, enum_ty, {});
            return false;
        }
        if (name == "Remove") {
            if (sig.end({0x20, 1, 2, 0x13, 0})) return finish(T::RemoveValue, i32_ty, {item_ty});
            auto s = sig;
            if (s.take({0x20, 1, 1}) && take_owner_ref(s, typed::Kind::LinkedListNode) && s.end())
                return finish(T::RemoveNode, {}, {node_ty});
            return false;
        }
        if (name == "RemoveFirst" && sig.end({0x20, 0, 1})) return finish(T::RemoveFirst, {}, {});
        if (name == "RemoveLast" && sig.end({0x20, 0, 1})) return finish(T::RemoveLast, {}, {});
        return false;
    }

    if (owner_kind == typed::Kind::LinkedListNode) {
        if (name == ".ctor" && sig.end({0x20, 1, 1, 0x13, 0})) return finish(T::NodeCtorValue, {}, {item_ty});
        if (name == "get_List") {
            auto s = sig;
            if (s.take({0x20, 0}) && take_owner_ref(s, typed::Kind::LinkedList) && s.end())
                return finish(T::NodeGetList, list_ty, {});
            return false;
        }
        if (name == "get_Next" || name == "get_Previous") {
            auto s = sig;
            if (s.take({0x20, 0}) && take_owner_ref(s, typed::Kind::LinkedListNode) && s.end())
                return finish(name == "get_Next" ? T::NodeGetNext : T::NodeGetPrevious, node_ty, {});
            return false;
        }
        if (name == "get_Value" && sig.end({0x20, 0, 0x13, 0})) return finish(T::NodeGetValue, item_ty, {});
        if (name == "set_Value" && sig.end({0x20, 1, 1, 0x13, 0})) return finish(T::NodeSetValue, {}, {item_ty});
        return false;
    }

    if (owner_kind == typed::Kind::LinkedListEnumerator) {
        if (name == "get_Current" && sig.end({0x20, 0, 0x13, 0})) return finish(T::EnumGetCurrent, item_ty, {});
        if (name == "MoveNext" && sig.end({0x20, 0, 2})) return finish(T::EnumMoveNext, i32_ty, {});
        if (name == "Dispose" && sig.end({0x20, 0, 1})) return finish(T::EnumDispose, {}, {});
        return false;
    }

    return false;
}

}  // namespace linked_list_binding
}  // namespace

const typed::LinkedLinkedList::Site* ManagedCalls::bind_linked_list(
    const typed::Module& source, uint32_t token, uint32_t constraint) {
    using namespace linked_list_binding;
    if (const auto* existing = linked_list(source.image, token, constraint)) return existing;

    typed::Kind owner_kind = typed::Kind::Void;
    uint8_t element = 0;
    uint32_t owner_tr = 0;
    T entry = T::Size;
    typed::Call call;
    if (!match_caller_member(source, token, constraint, owner_kind, element, owner_tr, entry, call))
        return nullptr;

    // Require BOTH pinned System.Collections.dll and System.Private.CoreLib.dll.
    if (std::none_of(images_.begin(), images_.end(), [](const Image* img) {
            return img->assembly_name == "System.Collections";
        }) ||
        std::none_of(images_.begin(), images_.end(), [](const Image* img) {
            return img->assembly_name == "System.Private.CoreLib";
        })) {
        throw ParseError{5, 0, "LinkedList<T> requires System.Collections and System.Private.CoreLib"};
    }
    if (constraint && std::none_of(images_.begin(), images_.end(), [](const Image* img) {
            return img->assembly_name == "System.Runtime";
        })) {
        throw ParseError{5, 0, "constrained LinkedList<T>.Enumerator.Dispose requires System.Runtime"};
    }

    if (!index_) index_ = std::make_unique<Index>(images_);
    auto& index = *index_;
    const auto& from = *index.by_image.at(&source.image);

    // Resolve caller's TypeRef through the exact AssemblyCatalog (checking assembly identity & PKT).
    const auto path = metadata::read_reference_path(from.tables, owner_tr);
    const auto col_target = index.catalog.resolve(from.index, path.assembly_ref, path.type);
    const auto& col = *index.modules.at(col_target.module);
    if (col.identity != typed::linked_list_collections_identity || col.module_init ||
        &col.image == &source.image) {
        throw ParseError{5, 0, "invalid System.Collections identity for LinkedList<T>"};
    }

    const auto core_target = index.catalog.resolve(core_identity, "System.Object");
    const auto& core = *index.modules.at(core_target.module);
    if (core.identity != core_identity || core.module_init || &core.image == &source.image) {
        throw ParseError{5, 0, "invalid System.Private.CoreLib identity for LinkedList<T>"};
    }

    if (constraint) {
        const auto rt_target = index.catalog.resolve(runtime_identity, "System.IDisposable");
        if (rt_target.module != core.index) throw ParseError{5, 0, "invalid IDisposable facade for LinkedList<T>"};
    }

    const size_t slot = element == 8u ? 0u : 1u;
    if (!index.linked_lists[slot]) {
        auto graph = std::make_unique<Graph>();
        graph->element = element;
        graph->collections_image = &col.image;
        graph->collections_module = &col.view();
        graph->core_image = &core.image;
        graph->core_module = &core.view();
        GraphBinder binder{col, core, index.catalog, *graph, element};
        binder.build();
        index.linked_lists[slot] = std::move(graph);
    }

    const auto& graph = *index.linked_lists[slot];
    if (graph.collections_image != &col.image || graph.core_image != &core.image)
        throw ParseError{5, 0, "inconsistent LinkedList<T> dependency images"};

    const auto& method = *graph.bodies[entry].fn.method;
    const auto expected_owner = col.view().owners.at(method.token);
    if (expected_owner != (0x02000000u | col_target.type_rid) || col.needs_init(method))
        throw ParseError{5, 0, "invalid LinkedList<T> target owner"};

    Graph::Site site;
    site.graph = &graph;
    site.entry = entry;
    site.call = std::move(call);
    site.construct = Graph::is_constructor(entry);
    site.constrained = constraint != 0;
    site.constraint = constraint;
    return &index.linked_list_sites.emplace(std::make_tuple(&source.image, token, constraint),
                                            std::move(site)).first->second;
}

const typed::LinkedLinkedList::Site* ManagedCalls::linked_list(
    const Image& source, uint32_t token, uint32_t constraint) const {
    if (!index_) return nullptr;
    const auto found = index_->linked_list_sites.find({&source, token, constraint});
    return found == index_->linked_list_sites.end() ? nullptr : &found->second;
}
