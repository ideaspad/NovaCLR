// Included from xml_settings.inc. Name atomization and namespace declaration
// visibility are per object. Retaining an atom does not extend a scope.
uint32_t XmlSettingsValues::atom(uint32_t table, uint32_t value, bool create, StringPool& strings) {
    get(table, xml_settings::NameTable);
    if (!value) throw StorageError{6, "System.ArgumentNullException"};
    if (strings.text(value).empty()) return strings.create(u"");
    for (const auto& item : atoms_)
        if (item.table == table && strings.equal(item.word, value)) return item.word;
    if (!create) return 0;
    auto& metadata = get(table, xml_settings::NameTable).fields;
    if (metadata[22]) {
        const auto units = strings.text(value).size();
        if (metadata[23] + units > metadata[22]) throw StorageError{6, "System.Xml.XmlException"};
        metadata[23] += units;
    }
    if (atoms_.size() >= 4096) throw StorageError{7, "XML name table limit"};
    atoms_.push_back({table, value});
    return value;
}

uint32_t XmlSettingsValues::namespace_operation(const Call& call, uint32_t id, uint32_t a, uint32_t b,
                                                StringPool& strings) {
    using namespace xml_settings;
    constexpr Text xml_uri = u"http://www.w3.org/XML/1998/namespace";
    constexpr Text xmlns_uri = u"http://www.w3.org/2000/xmlns/";
    const auto op = call.id;
    if (op == AddAtom || op == FindAtom) return atom(id, a, op == AddAtom, strings);
    if (op == Create) {
        if (call.owner.token == NameTable) return add({NameTable});
        get(a, NameTable);
        const auto manager = add({XmlNamespaceManager, {a, 1}});
        for (const auto& item : std::array<std::pair<Text, Text>, 3>{{
                 {u"", u""}, {u"xml", xml_uri}, {u"xmlns", xmlns_uri}}}) {
            if (declarations_.size() >= 4096) throw StorageError{7, "namespace table limit"};
            declarations_.push_back({manager, 0,
                atom(a, strings.create(item.first), true, strings),
                atom(a, strings.create(item.second), true, strings)});
        }
        return manager;
    }
    auto& fields = get(id, XmlNamespaceManager).fields;
    const auto table = static_cast<uint32_t>(fields[0]);
    const auto depth = static_cast<uint32_t>(fields[1]);
    const auto lookup = [&](uint32_t key) -> const Declaration* {
        for (auto it = declarations_.rbegin(); it != declarations_.rend(); ++it)
            if (it->manager == id && it->uri && strings.equal(key, it->prefix)) return &*it;
        return nullptr;
    };
    switch (op) {
    case ManagerTable: return table;
    case PushNamespace:
        if (depth >= 4096) throw StorageError{7, "namespace scope limit"};
        ++fields[1];
        return 0;
    case PopNamespace:
        if (depth == 1) return 0;
        declarations_.erase(std::remove_if(declarations_.begin(), declarations_.end(),
            [=](const Declaration& item) { return item.manager == id && item.depth == depth; }),
            declarations_.end());
        --fields[1];
        return 1;
    case ManagerDefault: case ManagerLookup: case ManagerHas: {
        const auto* item = lookup(op == ManagerDefault ? strings.create(u"") : a);
        if (!item) return 0;
        if (op != ManagerHas) return item->uri;
        return item->depth == depth && (!strings.text(a).empty() || !strings.text(item->uri).empty());
    }
    case ManagerPrefix:
        if (!a) return 0;
        for (auto it = declarations_.rbegin(); it != declarations_.rend(); ++it)
            if (it->manager == id && strings.equal(a, it->uri) && lookup(it->prefix) == &*it)
                return it->prefix;
        return 0;
    case ManagerAdd: case ManagerRemove:
        if (!a || !b) throw StorageError{6, "System.ArgumentNullException"};
        if (op == ManagerAdd) {
            a = atom(table, a, true, strings);
            b = atom(table, b, true, strings);
            const auto& prefix = strings.text(a);
            if (prefix == u"xmlns" || (prefix == u"xml" && strings.text(b) != xml_uri))
                throw StorageError{6, "System.ArgumentException"};
        }
        for (auto it = declarations_.rbegin(); it != declarations_.rend(); ++it) {
            if (it->manager != id || it->depth != depth || !it->uri || !strings.equal(a, it->prefix)) continue;
            if (op == ManagerAdd) it->uri = b;
            else if (strings.equal(it->uri, b)) it->uri = 0;
            return 0;
        }
        if (op == ManagerAdd) {
            if (declarations_.size() >= 4096) throw StorageError{7, "namespace table limit"};
            declarations_.push_back({id, depth, a, b});
        }
        return 0;
    default: throw StorageError{3, "invalid namespace operation"};
    }
}
