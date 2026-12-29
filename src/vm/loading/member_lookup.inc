namespace novaclr::vm::loading {
namespace {

MethodLocation copy_declaration(const LoadedState::Module& declaration, uint32_t owner, uint32_t token) {
    const auto& image = declaration.image;
    const auto& method = *declared_method(declaration, owner, token);
    const auto* signature = image.bytes.data() + method.signature_offset;
    return {{image.assembly_identity, image.mvid, owner & 0x00ffffffu}, method.token, method.flags,
            method.impl_flags, {signature, signature + method.signature_size}};
}

// A projected declaring type may mix caller types with constants introduced
// by distinct generic bases. Never interpret those tokens in the final image.
template<class Publish>
void argument_definitions(LinkSession& session, size_t origin, const metadata::ClosedMethodSpec& closed,
                          Publish publish) {
    size_t index = 0;
    size_t named = 0;
    const auto visit = [&](const auto& self, const metadata::TypeNode& node, bool declaring) -> void {
        const auto position = index++;
        if (node.type_token) {
            size_t module = origin;
            if (declaring && !closed.declaring_origins.empty()) {
                if (named >= closed.declaring_origins.size())
                    throw ParseError{4, node.file_offset, "loading: missing generic argument origin"};
                const auto& ref = closed.declaring_origins[named++];
                if (ref.node_index != position || ref.type_token != node.type_token)
                    throw ParseError{4, node.file_offset, "loading: mismatched generic argument origin"};
                if (ref.module == metadata::ArgumentModule::Hierarchy && ref.step < closed.hierarchy.size())
                    module = closed.hierarchy[ref.step].module;
                else if (ref.module != metadata::ArgumentModule::Source)
                    throw ParseError{4, node.file_offset, "loading: unknown generic argument scope"};
            }
            const auto& tables = session.reader(module).tables;
            if ((node.type_token >> 24) == 1) {
                const auto path = metadata::read_reference_path(tables, node.type_token);
                publish(method_parent(session.state, module, path));
            } else {
                const auto rid = node.type_token & 0xffffffu;
                if ((node.type_token >> 24) != 2 || rid <= 1 || rid > tables.count(2))
                    throw ParseError{3, node.file_offset, "loading: invalid generic argument definition"};
                publish(metadata::ResolvedType{module, rid});
            }
        }
        for (const auto& child : node.children) self(self, child, declaring);
    };
    for (const auto& node : closed.declaring_arguments) visit(visit, node, true);
    if (named != closed.declaring_origins.size())
        throw ParseError{4, 0, "loading: unused generic argument origins"};
    for (const auto& node : closed.arguments) visit(visit, node, false);
}

}  // namespace

MethodLocation LoadContext::describe_member(const AssemblyHandle& source, uint32_t token) const {
    return lookup_member(source, token, false);
}

MethodLocation LoadContext::describe_instance(const AssemblyHandle& source, uint32_t token) const {
    return lookup_member(source, token, true);
}

MethodLocation LoadContext::lookup_member(const AssemblyHandle& source, uint32_t token, bool instance_call) const {
    const size_t origin = check(source);
    LinkSession session{*state_, events_};
    const auto& view = session.reader(origin);
    const auto& from = view.tables;
    const uint32_t rid = token & 0x00ffffffu;
    const uint32_t table = token >> 24;
    if ((table != 10 && table != 43) || !rid || rid > from.count(table)) {
        throw ParseError{2, 0, "loading: invalid member token"};
    }
    if (table == 43 || instance_call) {
        const auto request = metadata::read_linked_generic_ref(view.pe, from, token);
        const auto start = method_parent(*state_, origin, request);
        session.begin_projection(origin, start.module);
        const auto resolver = hierarchy(session, origin, start.module);
        auto closed = instance_call ? metadata::close_instance_hierarchy(token, {}, {}, resolver) :
                                      metadata::close_method_hierarchy(token, {}, {}, resolver);
        if (closed.origin.token != token || closed.origin.mvid != state_->modules[origin]->image.mvid ||
            closed.referenced_module != start.module || closed.referenced_type != (0x02000000u | start.type_rid) ||
            closed.declaring_module >= state_->modules.size()) {
            throw ParseError{4, 0, "loading: mismatched generic member scope"};
        }
        const auto& target = *state_->modules[closed.declaring_module];
        if (closed.target_mvid != target.image.mvid || closed.target_assembly != target.image.assembly_identity)
            throw ParseError{4, 0, "loading: mismatched generic member image"};
        auto result = copy_declaration(target, closed.declaring_type, closed.method_token);
        auto& instance = result.instantiation.emplace();
        instance.declaring_type = TypeHandle({state_, closed.declaring_module}, result.type.type_rid);
        argument_definitions(session, origin, closed, [&](metadata::ResolvedType type) {
            instance.named_types.push_back(TypeHandle({state_, type.module}, type.type_rid));
        });
        instance.declaring_arguments = std::move(closed.declaring_arguments);
        instance.arguments = std::move(closed.arguments);
        return result;
    }

    // Only a TypeRef can move the search to a different module. A TypeSpec
    // can name a local definition, even with a foreign type argument.
    size_t target = origin;
    const auto parent = from.get(10, rid, 0);
    uint32_t owner = 0;
    if ((parent & 7u) == 0) {
        owner = 0x02000000u | (parent >> 3);
    } else if ((parent & 7u) == 1) {
        owner = 0x01000000u | (parent >> 3);
    } else if ((parent & 7u) == 4) {
        const auto spec = metadata::read_type_spec(view.pe, from, 0x1b000000u | (parent >> 3));
        if (spec.type.kind != metadata::ElementType::GenericInst) {
            throw ParseError{5, spec.type.file_offset, "loading: unsupported method parent"};
        }
        owner = spec.type.children.front().type_token;
    }
    uint32_t referenced = owner;
    if ((owner >> 24) == 1) {
        const auto request = metadata::read_reference_path(from, owner);
        const auto bound = method_parent(*state_, origin, request);
        target = bound.module;
        referenced = 0x02000000u | bound.type_rid;
    }

    const auto binding = metadata::resolve_method_hierarchy(token, hierarchy(session, origin, target));
    if (binding.referenced_module != target || binding.declaring_module >= state_->modules.size()) {
        throw ParseError{4, 0, "loading: mismatched MemberRef scope"};
    }
    const auto& declaration = *state_->modules[binding.declaring_module];
    const auto& image = declaration.image;

    // An open declaration can be described even for an InternalCall. This
    // returns no invocation capability and never runs a type initializer.
    if (binding.target_mvid != image.mvid || (referenced && referenced != binding.referenced_type)) {
        throw ParseError{4, 0, "loading: mismatched MemberRef owner"};
    }
    return copy_declaration(declaration, binding.declaring_type, binding.method_token);
}

}  // namespace novaclr::vm::loading
