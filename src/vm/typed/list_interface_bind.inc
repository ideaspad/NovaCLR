// Included by managed_calls.cpp in novaclr::vm. The verifier and executor
// check each concrete collection receiver at every projected callvirt.
namespace {
uint32_t collection_contract_spec(const typed::Module& core, uint32_t interface_rid, uint32_t list_rid) {
    using E = metadata::ElementType;
    const auto& t = core.tables;
    const auto iface = 0x02000000u | interface_rid;
    uint32_t spec = 0;
    for (uint32_t i = 1; i <= t.count(9); ++i) {
        if (t.get(9, i, 0) != list_rid) continue;
        const auto target = t.get(9, i, 1);
        if ((target & 3u) != 2) continue;
        const auto path = metadata::read_type_spec(core.pe, t, 0x1b000000u | (target >> 2), {1, 0});
        const auto& type = path.type;
        if (type.kind != E::GenericInst || type.children.size() != 2 ||
            type.children[0].kind != E::Class || type.children[0].type_token != iface) continue;
        if (spec || type.children[1].kind != E::Var || type.children[1].variable)
            throw ParseError{4, 0, "ambiguous collection interface implementation"};
        spec = target >> 2;
    }
    if (!spec) throw ParseError{4, 0, "missing collection interface implementation"};
    return spec;
}

uint32_t collection_contract_spec(const Module& core, uint32_t interface_rid, uint32_t list_rid) {
    return collection_contract_spec(core.view(), interface_rid, list_rid);
}

uint32_t list_interface_slot(const typed::Module& source, uint32_t member, const Module& core,
                             uint32_t interface_rid, uint32_t list_rid, bool set_collection = false) {
    if (core.module_init) throw ParseError{5, 0, "unsupported collection initializer"};
    return typed::list_interface::resolve_slot(source, member, core.view(), interface_rid, list_rid, set_collection);
}
}  // namespace

uint32_t typed::list_interface::resolve_slot(const typed::Module& source, uint32_t member,
                                            const typed::Module& core, uint32_t interface_rid,
                                            uint32_t list_rid, bool set_collection) {
    using E = metadata::ElementType;
    const auto& t = core.tables;
    const auto& view = core;
    const auto iface = 0x02000000u | interface_rid;
    const auto list = 0x02000000u | list_rid;
    const auto& contract = view.classes.at(iface);
    const auto& receiver = view.classes.at(list);
    if (!typed::linked_core_module(view) || !contract.is_interface ||
        contract.enclosing || !contract.generic || contract.initializer ||
        receiver.is_interface || receiver.enclosing || !receiver.generic || receiver.attributes != 0x102001u)
        throw ParseError{5, 0, "invalid CoreLib list interface or implementation"};

    const auto spec = collection_contract_spec(core, interface_rid, list_rid);
    metadata::TypeNode integer;
    integer.kind = E::I4;
    metadata::validate_generic_constraints(core.pe, t, iface, {integer});
    metadata::validate_generic_constraints(core.pe, t, list, {integer});
    // These signatures contain only VOID, BOOLEAN, I4 and VAR 0. Here a
    // byte comparison also preserves the difference between !0 and Int32.
    const auto row = member & 0xffffffu;
    const auto name = source.tables.string(source.tables.get(10, row, 1));
    const auto ref = source.tables.blob(source.tables.get(10, row, 2));
    const auto* bytes = source.image.bytes.data() + ref.offset;
    const auto find = [&](uint32_t rid, uint32_t flags) {
        uint32_t result = 0;
        const auto end = rid == t.count(2) ? t.count(6) + 1 : t.get(2, rid + 1, 5);
        for (auto i = t.get(2, rid, 5); i < end; ++i) {
            const auto& method = core.image.methods.at(i - 1);
            if (method.name != name) continue;
            const auto sig = t.blob(t.get(6, i, 4));
            if (ref.size != sig.size || !std::equal(bytes, bytes + ref.size, core.image.bytes.data() + sig.offset))
                continue;
            if (result || method.flags != flags || method.token != (0x06000000u | i) ||
                view.owners.at(method.token) != (0x02000000u | rid))
                throw ParseError{4, 0, "invalid list interface slot"};
            result = method.token;
        }
        if (!result) throw ParseError{5, 0, "unmatched list interface declaration"};
        return result;
    };
    const auto property = name == "get_Item" || name == "set_Item" || name == "get_Count" || name == "get_IsReadOnly";
    const auto slot = find(interface_rid, property ? 0x0dc6u : 0x05c6u);
    // Match the closed interface first, then its exact private implementation.
    // Other explicit ICollection<T> methods do not override this slot.
    const bool explicit_slot = set_collection && (name == "Add" || name == "get_IsReadOnly");
    uint32_t explicit_body = 0;
    for (uint32_t i = 1; i <= t.count(25); ++i) {
        if (t.get(25, i, 0) != list_rid) continue;
        const auto decl = t.get(25, i, 2);
        const auto member_rid = decl >> 1;
        if (decl & 1u) {
            if (t.get(10, member_rid, 0) != ((spec << 3) | 4u)) continue;
            if (t.string(t.get(10, member_rid, 1)) != name) continue;
            const auto sig = t.blob(t.get(10, member_rid, 2));
            if (sig.size != ref.size || !std::equal(bytes, bytes + ref.size, core.image.bytes.data() + sig.offset))
                throw ParseError{4, 0, "wrong explicit interface signature"};
        } else {
            if (view.owners.at(0x06000000u | member_rid) != iface) continue;
            if (slot != (0x06000000u | member_rid)) continue;
        }
        const auto body = t.get(25, i, 1);
        if (!explicit_slot || explicit_body || (body & 1u) || !(body >> 1) ||
            (body >> 1) > t.count(6)) throw ParseError{5, 0, "unexpected explicit collection slot"};
        const auto& impl = core.image.methods.at((body >> 1) - 1);
        const auto sig = t.blob(t.get(6, body >> 1, 4));
        const auto expected = property ? "System.Collections.Generic.ICollection<T>.get_IsReadOnly"
                                       : "System.Collections.Generic.ICollection<T>.Add";
        if (impl.token != (0x06000000u | (body >> 1)) || view.owners.at(impl.token) != list ||
            impl.name != expected || impl.flags != (property ? 0x09e1u : 0x01e1u) ||
            sig.size != ref.size || !std::equal(bytes, bytes + ref.size, core.image.bytes.data() + sig.offset))
            throw ParseError{4, 0, "wrong explicit collection body"};
        explicit_body = impl.token;
    }
    if (explicit_slot) {
        if (!explicit_body) throw ParseError{4, 0, "missing explicit collection body"};
        return explicit_body;
    }
    return find(list_rid, property ? 0x09e6u : 0x01e6u);
}
