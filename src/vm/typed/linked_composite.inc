// Included in ManagedCalls::Index. A signature-only argument can be used
// to close another method even when no execution slot can carry its value.
// Nodes are owned by this catalog, never by a process-wide token table.
struct Composite {
    const Image* owner;
    metadata::TypeNode tree;
    std::vector<uint32_t> key;
};
mutable std::vector<Composite> composites;

const Composite* composite(typed::LinkedEnum origin) const {
    const auto id = origin.token & 0xffffffu;
    if ((origin.token & 0xff000000u) != typed::linked_shape_scope || !id || id > composites.size()) return nullptr;
    const auto& entry = composites[id - 1];
    return entry.owner == origin.image ? &entry : nullptr;
}

template<class Origin>
typed::LinkedEnum keep_composite(const metadata::TypeNode& tree, const Image& fallback, Origin origin) const {
    using E = metadata::ElementType;
    const Image* owner = nullptr;
    size_t position = 0;
    std::vector<uint32_t> key;
    // A slot currently carries one scope. Do not reinterpret a token in
    // that scope if another part of this construction came from elsewhere.
    const auto scope = [&](const metadata::TypeNode& node, size_t index) -> const Module& {
        const auto resolved = origin(node, index);
        if (!resolved.image || resolved.token != node.type_token || (owner && resolved.image != owner))
            throw ParseError{5, node.file_offset, "mixed composite generic scope"};
        owner = resolved.image;
        return *by_image.at(owner);
    };
    const auto walk = [&](auto& self, const metadata::TypeNode& node, size_t depth) -> void {
        if (depth > 16 || position >= 128)
            throw ParseError{7, node.file_offset, "composite argument limit"};
        const auto index = position++;
        if (node.variable || node.required_parameter_count || node.calling_convention ||
            (node.kind != E::Array && (node.rank || !node.sizes.empty() || !node.lower_bounds.empty())))
            throw ParseError{3, node.file_offset, "invalid closed argument"};
        key.push_back(static_cast<uint8_t>(node.kind));
        if (node.kind == E::Array || node.kind == E::SzArray) {
            if (node.type_token || node.children.size() != 1 ||
                (node.kind == E::Array && (!node.rank || node.rank > 32 ||
                 node.sizes.size() > node.rank || node.lower_bounds.size() > node.rank)))
                throw ParseError{3, node.file_offset, "invalid composite array"};
            if (node.kind == E::Array) {
                key.push_back(node.rank);
                key.push_back(static_cast<uint32_t>(node.sizes.size()));
                key.insert(key.end(), node.sizes.begin(), node.sizes.end());
                key.push_back(static_cast<uint32_t>(node.lower_bounds.size()));
                for (const auto lower : node.lower_bounds) key.push_back(static_cast<uint32_t>(lower));
            }
            self(self, node.children.front(), depth + 1);
            return;
        }
        if (node.kind == E::GenericInst && metadata::record_shape::record_head(node)) {
            const auto& head = node.children.front();
            const auto& source = scope(head, position++);
            const auto arity = node.children.size() - 1;
            char name[] = "ValueTuple`1";
            name[sizeof(name) - 2] = static_cast<char>('0' + arity);
            if (!typed::runtime_type(source.view(), head.type_token & 0xffffffu, name))
                throw ParseError{5, head.file_offset, "unsupported composite type definition"};
            key.push_back(head.type_token);
            key.push_back(static_cast<uint32_t>(arity));
            for (size_t i = 1; i <= arity; ++i) self(self, node.children[i], depth + 1);
            return;
        }
        if (node.kind == E::Class && node.children.empty()) {
            const auto& source = scope(node, index);
            auto rid = node.type_token & 0xffffffu;
            const Module* target = &source;
            if (node.type_token >> 24 == 1) {
                const auto path = metadata::read_reference_path(source.tables, node.type_token);
                const auto found = catalog.resolve_scope(source.index, path.assembly_ref, path.type);
                target = modules.at(found.module).get();
                rid = found.type_rid;
            } else if (node.type_token >> 24 != 2) {
                throw ParseError{3, node.file_offset, "invalid composite reference"};
            }
            if (!rid || rid > target->tables.count(2) || !target->access.public_class(rid) ||
                target->identity.find(", PublicKeyToken=null, ") == std::string::npos ||
                target->view().classes.at(0x02000000u | rid).value_type ||
                target->signatures().type_arity(0x02000000u | rid))
                throw ParseError{5, node.file_offset, "unsupported composite class"};
            key.push_back(node.type_token);
            return;
        }
        if (node.type_token || !node.children.empty() ||
            (!scalar_node(node) && node.kind != E::String && node.kind != E::Object))
            throw ParseError{5, node.file_offset, "unsupported composite argument"};
    };
    walk(walk, tree, 0);
    if (!owner) owner = &fallback;
    for (size_t i = 0; i < composites.size(); ++i) {
        const auto& entry = composites[i];
        if (entry.owner == owner && entry.key == key)
            return {owner, typed::linked_shape_scope | static_cast<uint32_t>(i + 1)};
    }
    if (composites.size() >= 1024) throw ParseError{7, tree.file_offset, "closed composite count limit"};
    composites.push_back({owner, tree, std::move(key)});
    return {owner, typed::linked_shape_scope | static_cast<uint32_t>(composites.size())};
}
