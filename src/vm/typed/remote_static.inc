// Included in dispatch.cpp to share strict slot, signature and body checks.
metadata::ClosedMethodSpec scoped_method_spec(const Module& module, uint32_t token,
                                              const std::vector<metadata::TypeNode>& types,
                                              const std::vector<metadata::TypeNode>& methods,
                                              ManagedCalls& images) {
    try {
        return metadata::close_method_spec(module.pe, module.tables, token, types, methods);
    } catch (const metadata::ParseError& error) {
        // Keep the established projection for local and framework-only calls.
        // A local static call can use a MethodDef or a MemberRef on a
        // constructed local owner. Only resolve imports for its constraints.
        const auto refs = module.tables.count(1);
        if (error.status != 5 || ((token >> 24) != 43 && (token >> 24) != 10) || !refs ||
            error.offset < module.tables.offset(1, 1, 0) || error.offset > module.tables.offset(1, refs, 0)) throw;
        auto pending = metadata::generic_detail::prepare(module.pe, module.tables, token, types, methods);
        if ((pending.call.declaring_type >> 24) != 2 ||
            ((pending.call.method_token >> 24) != 6 &&
             ((pending.call.method_token >> 24) != 10 || pending.call.declaring_arguments.empty() ||
              pending.head.type_token != pending.call.declaring_type))) throw;
        std::map<const metadata::Tables*, const Module*> scopes{{&module.tables, &module}};
        const metadata::generic_detail::LinkedModules linked{module.pe, module.tables,
            [&](const metadata::PeView& pe, const metadata::Tables& tables, uint32_t ref, size_t at) {
                const auto scope = scopes.find(&tables);
                if (scope == scopes.end() || &scope->second->pe != &pe)
                    throw metadata::ParseError{3, at, "dispatch: invalid constraint scope"};
                uint32_t type = 0;
                const auto* target = images.instance_class(*scope->second, ref, type);
                if (!target) throw metadata::ParseError{5, at, "dispatch: unresolved constraint assembly"};
                scopes.emplace(&target->tables, target);
                return metadata::generic_detail::GenericDefinition{target->pe, target->tables, type & rid_mask};
            }, {}};
        auto closed = metadata::generic_detail::close_local_with_imports(
            module.pe, module.tables, std::move(pending), linked);
        if (scopes.size() == 1) throw;
        return closed;
    }
}

Type static_receiver_type(const Module& module, uint32_t token, const Function& caller) {
    const auto& types = caller.declaring_arguments;
    const auto& methods = caller.method_arguments;
    // Keep a closed value type as the identity of the constrained receiver.
    // Ordinary slots still require a concrete, supported instance layout.
    if ((token >> 24) == 27 && (std::any_of(types.begin(), types.end(), closed_static_receiver) ||
                               std::any_of(methods.begin(), methods.end(), closed_static_receiver))) {
        const metadata::GenericScope scope{static_cast<uint32_t>(types.size()), static_cast<uint32_t>(methods.size())};
        const auto spec = metadata::read_type_spec(module.pe, module.tables, token, scope);
        const auto& node = spec.type;
        if (node.kind == metadata::ElementType::Var || node.kind == metadata::ElementType::MethodVar) {
            const auto value = (node.kind == metadata::ElementType::Var ? types : methods).at(node.variable);
            if (closed_static_receiver(value)) {
                generic_argument_node(module, value);
                return value;
            }
        }
    }
    return closed_type(module, token, methods, types);
}

namespace {

struct StaticReceiver {
    uint32_t owner;
    std::vector<metadata::TypeNode> arguments;

    metadata::GenericScope scope() const { return {static_cast<uint32_t>(arguments.size()), 0}; }

    void close(metadata::TypeNode& type) const {
        if (!arguments.empty())
            type = metadata::generic_detail::substitute_declaring(arguments, {type}, nullptr).front();
    }
};

StaticReceiver static_owner(const Module& module, Type type) {
    if (!closed_static_receiver(type)) return {type.token, {}};
    const auto node = generic_argument_node(module, type);
    return {node.children.at(0).type_token, {node.children.at(1)}};
}

std::vector<metadata::TypeNode> remote_arguments(const Module& module, const std::vector<Type>& types) {
    std::vector<metadata::TypeNode> result;
    for (const auto type : types) result.push_back(generic_argument_node(module, type));
    return result;
}

bool remote_value(const Module& module, Type type) {
    return type == Type{Kind::I32} || type == Type{Kind::I32, static_cast<uint32_t>(metadata::ElementType::U4)} ||
           type == Type{Kind::I64} || type == Type{Kind::I64, static_cast<uint32_t>(metadata::ElementType::U8)} ||
           type == Type{Kind::F32} || type == Type{Kind::F64} || closed_static_receiver(type) ||
           (type.kind == Kind::Struct && (type.token >> 24) == 2 && module.type(type.token) == type &&
            !module.classes.at(type.token).generic);
}

// A value receiver can implement a local TypeDef or a resolved TypeRef.
// Keep its exact InterfaceImpl, including the scope and declaring arguments.
uint32_t remote_contract(const Module& module, const StaticReceiver& receiver, uint32_t ref,
                         const metadata::ClosedMethodSpec& slot, size_t at) {
    const auto& tables = module.tables;
    uint32_t parent = 0;
    for (uint32_t row = 1; row <= tables.count(9); ++row) {
        if (tables.get(9, row, 0) != (receiver.owner & rid_mask)) continue;
        const auto coded = tables.get(9, row, 1);
        if (slot.declaring_arguments.empty()) {
            if ((coded & 3u) != 1 || (coded >> 2) != (ref & rid_mask)) continue;
        } else {
            if ((coded & 3u) != 2) continue;
            auto face = metadata::read_type_spec(module.pe, tables, 0x1b000000u | (coded >> 2), receiver.scope());
            receiver.close(face.type);
            if (face.type.kind != metadata::ElementType::GenericInst ||
                face.type.children.front().kind != metadata::ElementType::Class ||
                face.type.children.front().type_token != ref || !same_arguments(face.type, slot)) continue;
        }
        if (parent) {
            throw metadata::ParseError{3, at, (ref >> 24) == 2 ? "dispatch: duplicate value interface"
                                                               : "dispatch: duplicate imported interface"};
        }
        parent = ((coded >> 2) << 3) | (slot.declaring_arguments.empty() ? 1u : 4u);
    }
    if (!parent) {
        throw metadata::ParseError{3, at, (ref >> 24) == 2 ? "dispatch: missing value interface"
                                                           : "dispatch: missing imported interface"};
    }
    return parent;
}

uint32_t remote_body(const Module& module, const StaticReceiver& receiver, uint32_t parent, const Module& source,
                     const Method& declaration, const metadata::AssemblyCatalog* catalog) {
    const auto& tables = module.tables;
    const auto owner = source.owners.at(declaration.token);
    const auto constructed = source.classes.at(owner).generic;
    metadata::TypeNode projection{};
    if (constructed)
        projection = metadata::read_type_spec(module.pe, tables, 0x1b000000u | (parent >> 3), receiver.scope()).type;
    const auto arity = constructed ? static_cast<uint32_t>(projection.children.size() - 1) : 0u;
    metadata::MethodSignatureReader reader(module.pe, tables);
    uint32_t result = 0;
    for (uint32_t row = 1; row <= tables.count(25); ++row) {
        if (tables.get(25, row, 0) != (receiver.owner & rid_mask)) continue;
        const auto mapping = tables.get(25, row, 2);
        if (!(mapping & 1u)) continue;
        const auto member = mapping >> 1;
        if (tables.get(10, member, 0) != parent || tables.string(tables.get(10, member, 1)) != declaration.name)
            continue;
        const auto at = tables.offset(25, row, 1);
        const auto binding = metadata::resolve_method_identity(module.pe, tables, 0x0a000000u | member,
                                                               source.pe, source.tables, catalog, receiver.scope());
        if (binding.referenced_type != owner || binding.declaring_type != owner)
            throw metadata::ParseError{3, at, "dispatch: wrong imported static slot owner"};
        if (binding.method_token != declaration.token) continue;
        const auto coded = tables.get(25, row, 1);
        if (coded & 1u) throw metadata::ParseError{5, at, "dispatch: unsupported imported static body"};
        const auto& body = definition(module, method_def | (coded >> 1));
        const auto slot = reader.read(0x0a000000u | member, {arity, 0});
        const auto impl = reader.read(body.token);
        if (module.owners.at(body.token) != receiver.owner || !static_body(body) || body.calling_convention ||
            impl.generic_arity || slot.generic_arity || !matches_closed(impl.signature, slot.signature, projection))
            throw metadata::ParseError{3, at, "dispatch: invalid imported static MethodImpl"};
        if (result) throw metadata::ParseError{3, at, "dispatch: duplicate imported static MethodImpl"};
        result = body.token;
    }
    return result;
}

}  // namespace

uint32_t remote_static_target(const Module& module, uint32_t token, uint32_t constraint,
                              const Function& caller, ManagedCalls* images, RemoteDefault& fallback) {
    fallback = {};
    if (!images || (token >> 24) != 10) return 0;
    const auto& tables = module.tables;
    const auto parent = tables.get(10, token & rid_mask, 0);
    const metadata::GenericScope scope{static_cast<uint32_t>(caller.declaring_arguments.size()),
                                       static_cast<uint32_t>(caller.method_arguments.size())};
    uint32_t ref = 0;
    const bool constructed = (parent & 7u) == 4;
    if (constructed) {
        const auto face = metadata::read_type_spec(module.pe, tables, 0x1b000000u | (parent >> 3), scope);
        if (face.type.kind != metadata::ElementType::GenericInst ||
            face.type.children.front().kind != metadata::ElementType::Class) return 0;
        ref = face.type.children.front().type_token;
    } else if ((parent & 7u) == 1) {
        ref = 0x01000000u | (parent >> 3);
    }
    if ((ref >> 24) != 1) return 0;
    uint32_t owner = 0;
    const metadata::AssemblyCatalog* catalog = nullptr;
    const auto* source = images->static_interface(module, ref, owner, catalog, false);
    if (!source && (!constructed || tables.string(tables.get(1, ref & rid_mask, 2)) != "System.Numerics"))
        return 0;
    const auto at = tables.offset(10, token & rid_mask, 0);
    const auto type = static_receiver_type(module, constraint, caller);
    const auto receiver = static_owner(module, type);
    if (!source) {
        // Scalar receivers keep the existing numeric binder. A user value
        // type needs the actual forwarded interface and its MethodDefs.
        if (type.kind != Kind::Struct || (receiver.owner >> 24) != 2) return 0;
        source = images->static_interface(module, ref, owner, catalog);
        if (!source) return 0;
    }
    if (type.kind != Kind::Struct || (receiver.owner >> 24) != 2 ||
        module.classes.at(receiver.owner).generic != !receiver.arguments.empty())
        throw metadata::ParseError{5, at, "dispatch: unsupported imported static receiver"};

    const auto types = remote_arguments(module, caller.declaring_arguments);
    const auto methods = remote_arguments(module, caller.method_arguments);
    auto call = metadata::generic_detail::prepare(module.pe, tables, token, types, methods, true).call;
    if (constructed) {
        const auto slot = metadata::close_linked_method_spec(module.pe, tables, token, source->pe,
                                                              source->tables, types, methods, catalog);
        if (slot.declaring_type != owner || slot.referenced_type != owner)
            throw metadata::ParseError{3, at, "dispatch: wrong imported static owner"};
        call.method_token = slot.method_token;
    } else {
        const auto slot = metadata::resolve_method_identity(module.pe, tables, token, source->pe, source->tables,
                                                            catalog);
        if (slot.declaring_type != owner || slot.referenced_type != owner)
            throw metadata::ParseError{3, at, "dispatch: wrong imported static owner"};
        call.method_token = slot.method_token;
    }
    const auto& declaration = definition(*source, call.method_token);
    static_slot_flags(*source, declaration, constructed);
    if ((declaration.flags & access_mask) != public_access || declaration.calling_convention)
        throw metadata::ParseError{5, at, "dispatch: inaccessible imported static slot"};
    const auto contract = remote_contract(module, receiver, ref, call, at);
    if (const auto body = remote_body(module, receiver, contract, *source, declaration, catalog)) return body;
    // A derived interface can supply an implementation of an abstract
    // constructed slot. Validate the full hierarchy before reporting it missing.
    if ((declaration.flags & abstract_method) && call.declaring_arguments.empty())
        throw metadata::ParseError{3, at, "dispatch: missing imported static MethodImpl"};
    if (call.declaring_arguments.empty() ||
        !matches_projection(call.declaring_arguments.front(), generic_argument_node(module, type), nullptr))
        throw metadata::ParseError{5, at, "dispatch: unsupported imported default owner"};
    fallback = {source, &declaration, ref, contract, {}};
    for (const auto& node : call.declaring_arguments) {
        const auto argument = generic_argument_type(module, node);
        if (!remote_value(module, argument) ||
            !matches_projection(node, generic_argument_node(module, argument), nullptr))
            throw metadata::ParseError{5, at, "dispatch: unsupported imported default argument"};
        fallback.arguments.push_back(argument);
    }
    return 0;
}
