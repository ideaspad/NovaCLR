// This projection is local to ValidateGenericArguments. Use the failing
// MethodDef and its GenericParam rows, never a lookup result, a MethodSpec
// key or a previously constructed MethodInfo with the same definition.
generic_query::Item display_definition(const Graph& graph, generic_query::Runner& common,
                                       const Method& caller, const Instruction& site,
                                       generic_query::Item receiver, uint32_t depth) {
    using E = metadata::ElementType;
    const auto token = generic_query::Runner::concrete(receiver, generic_query::Tag::MethodInfo);
    const auto& formals = common.declaration.formals;
    require(token >> 24 == 6 && token == common.rejected.owner && token == common.declaration.owner &&
            !formals.empty() && common.rejected.arguments.size() == formals.size() &&
            common.plan.image && common.module_image(2u) == common.plan.image,
            "invalid rejected method definition");
    const auto& image = *common.plan.image;
    const auto& method = image.methods.at((token & mask) - 1);
    const metadata::PeView pe(image.bytes);
    const metadata::Tables tables(pe);
    const auto signature = metadata::read_method_signature(pe, tables, token);
    const auto& nodes = signature.signature.children;
    const bool is_static = (method.flags & 0x10u) != 0;
    require(method.token == token && method.calling_convention == (is_static ? 0x10u : 0x30u) &&
            signature.generic_arity == formals.size() && nodes.size() == method.parameter_count + 1u,
            "unsupported rejected method signature");
    LinkedTypeQuery::Search request;
    const auto* first = common.parameter(formals.front());
    require(first && first->owner == token && first->declaring_type &&
            !common.plan.classes.at(first->declaring_type).generic, "invalid method display owner");
    request.owner = first->declaring_type;
    // CoreLib literals such as System.Void remain raw TypeDefs in Engine.
    // Tag local TypeDefs only inside this display, including enclosing types,
    // so identical RIDs from the two images cannot compare equal.
    const auto local = [](uint32_t id) { return id ? id | 0x80000000u : 0u; };
    const auto unwrap = [](uint32_t id) { return id >> 24 == 0x82 ? id & 0x7fffffffu : id; };
    const auto direct = [&](const metadata::TypeNode& node) {
        if (node.kind == E::MethodVar) {
            require(node.variable < formals.size(), "invalid signature method parameter");
            return formals[node.variable];
        }
        if (node.kind == E::Class || node.kind == E::ValueType) {
            const auto owner = common.plan.classes.find(node.type_token);
            require(node.type_token >> 24 == 2 && owner != common.plan.classes.end() &&
                    !owner->second.generic && owner->second.value_type == (node.kind == E::ValueType),
                    "unsupported method display class");
            return local(node.type_token);
        }
        if (node.kind == E::SzArray && node.children.size() == 1) {
            for (const auto& item : array_identities)
                if (item.element == static_cast<uint32_t>(node.children[0].kind)) return array_vector_id(item);
        }
        return common.primitive(static_cast<uint32_t>(node.kind));
    };
    // ByRef type descriptors carry a complete component identity. Never
    // truncate MVAR or local TypeDef handles to fit a descriptor index.
    std::vector<uint32_t> references;
    const auto by_ref = [](uint32_t id) { return id >> 24 == 0x83; };
    const auto project = [&](const metadata::TypeNode& node) {
        if (node.kind != E::ByRef) return direct(node);
        require(node.children.size() == 1, "invalid method reference");
        const auto id = direct(node.children.front());
        auto found = std::find(references.begin(), references.end(), id);
        if (found == references.end()) {
            require(references.size() < mask, "method reference limit");
            references.push_back(id);
            found = references.end() - 1;
        }
        return 0x83000000u | static_cast<uint32_t>(found - references.begin());
    };
    request.parameters = [&](uint32_t id) {
        require(id == token, "invalid method parameter owner");
        std::vector<uint32_t> parameters;
        for (size_t i = 1; i < nodes.size(); ++i) parameters.push_back(project(nodes[i]));
        return parameters;
    };
    request.return_type = [&](uint32_t id) {
        require(id == token, "invalid method return owner");
        return nodes[0].kind == E::Void ? 0u : project(nodes[0]);
    };
    request.method_name = [&](uint32_t id) -> std::string_view {
        require(id == token, "invalid method name owner");
        return method.name;
    };
    request.element = [&](uint32_t id) {
        return by_ref(id) ? static_cast<uint32_t>(E::ByRef) : common.element(unwrap(id));
    };
    request.component = [&](uint32_t id) {
        require(by_ref(id) && (id & mask) < references.size(), "missing method reference");
        return references[id & mask];
    };
    request.enclosing = [&](uint32_t id) {
        if (const auto* parameter = common.parameter(id)) {
            require(parameter->owner == token, "unbound parameter owner");
            return local(parameter->declaring_type);
        }
        const auto owner = common.plan.classes.find(unwrap(id));
        require(owner != common.plan.classes.end(), "unbound method signature type");
        return local(owner->second.enclosing);
    };
    const auto type_name = [&](uint32_t id, bool full) {
        id = unwrap(id);
        if (!full && common.plan.classes.count(id)) {
            const auto raw = tables.string(tables.get(2, id & mask, 1));
            require(!raw.empty() && raw.size() <= 1024, "invalid method signature type name");
            return decode_io_text(shared_utf8_encoding(), std::vector<uint8_t>(raw.begin(), raw.end()), true);
        }
        const auto name = common.display_name(id);
        if (full || common.parameter(id)) return name;
        const auto separator = name.rfind(u'.');
        require(separator != std::u16string::npos, "missing primitive namespace");
        return name.substr(separator + 1);
    };
    request.type_name = [&](uint32_t id, bool full) {
        if (by_ref(id)) return type_name(request.component(id), full) + u"&";
        return type_name(id, full);
    };
    Engine engine{graph, common, request, false};
    const auto flags = ((method.flags & 7u) == 6 ? 16u : 32u) | (is_static ? 8u : 4u);
    engine.members.emplace(token, LinkedTypeQuery::Candidate{token, flags, method.parameter_count});
    return engine.display(caller, site, receiver, depth);
}
