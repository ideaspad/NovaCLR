// Included by managed_calls.cpp. Every token used below is scoped to the
// registered caller or to a resolved assembly in the same immutable catalog.
namespace {

// Nested GENERICINST operands need not have standalone TypeSpec rows. This
// tag identifies a checked entry in the caller's catalog, never an IL token.
constexpr uint32_t nested_generic_tag = 0xf7000000u;

uint32_t reflection_arity(const metadata::Tables& tables, uint32_t rid, uint32_t nullable_parent = 0) {
    // Nullable<T> is the single constrained definition projected here. Its
    // metadata must encode the exact non-nullable value type contract.
    std::set<uint32_t> parameters;
    for (uint32_t i = 1; i <= tables.count(42); ++i) {
        if (tables.get(42, i, 2) != (rid << 1)) continue;
        const auto flags = tables.get(42, i, 1);
        const bool invalid = nullable_parent ? flags != 0x18u : (flags & ~0x23u) || (flags & 3u) == 3u;
        if (tables.get(42, i, 0) != parameters.size() || invalid)
            throw ParseError{5, 0, "unsupported reflected generic parameter"};
        parameters.insert(i);
        if (parameters.size() > 64) throw ParseError{7, 0, "reflected generic arity limit"};
    }
    bool constraint = false;
    for (uint32_t i = 1; i <= tables.count(44); ++i) {
        if (!parameters.count(tables.get(44, i, 0))) continue;
        if (!nullable_parent || constraint || tables.get(44, i, 1) != nullable_parent)
            throw ParseError{5, 0, "unsupported reflected generic constraints"};
        constraint = true;
    }
    if (nullable_parent && (!constraint || parameters.size() != 1))
        throw ParseError{5, 0, "invalid Nullable constraint"};
    if (parameters.empty()) throw ParseError{3, 0, "missing reflected generic parameters"};
    return static_cast<uint32_t>(parameters.size());
}

bool external_argument(const metadata::TypeNode& type) {
    using E = metadata::ElementType;
    const auto& value = type.kind == E::Array && type.children.size() == 1 ? type.children[0] : type;
    return value.kind == E::ValueType && (value.type_token >> 24) == 1;
}

uint32_t reflected_argument(ManagedCalls& calls, const typed::Module& source, const metadata::TypeNode& type,
                            uint32_t delegate_owner = 0) {
    using E = metadata::ElementType;
    const auto rank = type.kind == E::Array ? type.rank : 0;
    const auto vector = type.kind == E::SzArray;
    if ((rank || vector) && (type.children.size() != 1 || rank > 32))
        throw ParseError{5, type.file_offset, "unsupported generic array argument"};
    const auto& item = rank || vector ? type.children[0] : type;
    for (const auto& scalar : typed::array_identities) {
        if (item.kind != static_cast<E>(scalar.element)) continue;
        if (rank) return typed::matrix_id(scalar.element, rank);
        return vector ? typed::array_vector_id(scalar) : static_cast<uint32_t>(scalar.element_kind);
    }
    if (external_argument(type)) {
        const auto result = calls.registered_struct(source, item.type_token);
        if (!result.first) throw ParseError{5, type.file_offset, "missing registered generic argument"};
        return typed::registered_tag + (rank << 24) + result.first;
    }
    if ((item.type_token >> 24) == 2 && (item.kind == E::ValueType || item.kind == E::Class)) {
        const auto& info = source.classes.at(item.type_token);
        // A declaring class can name its own private nested receiver in a
        // closed delegate. This grants no visibility to another caller or image.
        const bool own_receiver = delegate_owner && !rank && !vector && item.kind == E::Class &&
            (info.attributes & 7u) == 3 && info.enclosing == delegate_owner;
        if (((info.attributes & 7u) != 1 && !own_receiver) || info.generic ||
            info.value_type != (item.kind == E::ValueType) ||
            typed::byref_like_attribute(source.image, source.tables, item.type_token, [](uint32_t) {}))
            throw ParseError{5, type.file_offset, "invalid generic type argument"};
        if (!rank && !vector) return item.type_token;
        if (info.value_type && rank > 1)
            return typed::struct_array_handle(typed::struct_matrix_type(item.type_token, rank));
        if (info.value_type && vector)
            return typed::struct_array_handle({typed::Kind::StructArray, item.type_token});
    }
    throw ParseError{5, type.file_offset, "unsupported reflected generic argument"};
}

}  // namespace

const ManagedCalls::ReflectedGeneric* ManagedCalls::reflected_generic(const Image& source, uint32_t token) const {
    if (!index_ || ((token >> 24) != 1 && (token >> 24) != 27 && (token & 0xff000000u) != nested_generic_tag))
        return nullptr;
    const auto it = index_->reflected_types.find(&source);
    if (it == index_->reflected_types.end()) return nullptr;
    const auto found = it->second.tokens.find(token);
    return found == it->second.tokens.end() ? nullptr : &found->second;
}

const Image* ManagedCalls::reflected_image(uint32_t module) const {
    if (!index_ || module < 3 || module - 3 >= index_->modules.size()) return nullptr;
    return &index_->modules.at(module - 3)->image;
}

// Constraint rows and enclosing TypeDefs belong to their declaring image,
// not necessarily the consuming method. Cache only named metadata here.
uint32_t ManagedCalls::reflected_declaration(const Image& caller, const Image& declaring,
                                              uint32_t token, bool bind_reference) {
    if (!index_) index_ = std::make_unique<Index>(images_);
    const auto* origin = index_->by_image.at(&declaring);
    const auto* target = origin;
    auto rid = token & 0xffffffu;
    // A metadata lookup must not install an ldtoken binding behind the
    // verifier's back. Only the explicit caller-side binder publishes aliases.
    const auto alias = bind_reference && &caller == &declaring && (token >> 24) == 1 ? token : 0u;
    if ((token >> 24) == 1) {
        const auto path = metadata::read_reference_path(origin->tables, token);
        if (!path.assembly_ref) throw ParseError{5, 0, "unsupported local constraint reference"};
        const auto resolved = index_->catalog.resolve(origin->index, path.assembly_ref, path.type);
        target = index_->modules.at(resolved.module).get();
        rid = resolved.type_rid;
        if (target->identity != core_identity &&
            resolved.module != index_->catalog.bind(metadata::read_assembly_ref(origin->pe, origin->tables,
                                                                                path.assembly_ref)))
            throw ParseError{5, 0, "unsupported forwarded constraint"};
    } else if ((token >> 24) != 2) throw ParseError{3, 0, "invalid constraint declaration"};
    const auto owner = 0x02000000u | rid;
    if (rid <= 1 || rid > target->tables.count(2)) throw ParseError{3, 0, "invalid constraint TypeDef"};
    if (&target->image == &caller) return owner;
    const bool framework = target->identity == core_identity;
    if (!target->access.visible(rid) || (!framework && (target->module_init ||
        target->tables.blob(target->tables.get(32, 1, 6)).size)))
        throw ParseError{5, 0, "unsupported constraint visibility or assembly"};
    const uint32_t module = framework ? 0u : 3u + static_cast<uint32_t>(target->index);
    auto& scope = index_->reflected_types[&caller];
    const auto key = std::make_pair(module, owner);
    auto found = scope.definitions.find(key);
    if (found == scope.definitions.end()) {
        if (scope.tokens.size() >= 1024) throw ParseError{7, 0, "reflected generic type limit"};
        const auto& info = target->view().classes.at(owner);
        const auto id = alias ? alias : 0xf7400000u | static_cast<uint32_t>(scope.tokens.size() + 1);
        scope.tokens.emplace(id, ReflectedGeneric{id, info.generic ? id : 0u, framework, info.value_type,
                                                   {}, owner, module});
        found = scope.definitions.emplace(key, id).first;
    }
    const auto canonical = found->second;
    if (alias && !scope.tokens.count(alias)) {
        if (scope.tokens.size() >= 1024) throw ParseError{7, 0, "reflected generic type limit"};
        scope.tokens.emplace(alias, scope.tokens.at(canonical));
    }
    return canonical;
}

// MemberImports has validated each base substitution, including its
// constraints. Only scalar handles have the same meaning in both modules.
uint32_t ManagedCalls::reflected_member_owner(const Image& caller, const typed::Module& module,
                                              uint32_t owner, const std::vector<uint32_t>& arguments) {
    if (!contains_image(caller) || diagnostic_module(module.image) != &module || &module.image == &caller)
        throw ParseError{5, 0, "unregistered reflected member owner"};
    const auto found = module.classes.find(owner);
    if (found == module.classes.end() || !found->second.generic || found->second.enclosing ||
        found->second.value_type || found->second.is_interface || found->second.delegate)
        throw ParseError{5, 0, "unsupported reflected member owner"};
    const auto head = reflected_declaration(caller, module.image, owner);
    if (arguments.empty()) return head;
    if (arguments.size() > 64) throw ParseError{7, 0, "reflected member argument limit"};
    auto& scope = index_->reflected_types.at(&caller);
    const auto& definition = scope.tokens.at(head);
    if (!definition.module || definition.definition != head || definition.metadata_owner != owner ||
        reflected_image(definition.module) != &module.image)
        throw ParseError{3, 0, "inconsistent reflected member definition"};
    const auto key = std::make_pair(head, arguments);
    const auto previous = scope.instances.find(key);
    if (previous != scope.instances.end()) return previous->second;
    const auto& source = *index_->by_image.at(&module.image);
    if (source.signatures().type_arity(owner) != arguments.size())
        throw ParseError{3, 0, "reflected member arity mismatch"};
    for (const auto argument : arguments) {
        if (std::none_of(std::begin(typed::array_identities), std::end(typed::array_identities),
                [argument](const auto& item) { return static_cast<uint32_t>(item.element_kind) == argument; }))
            throw ParseError{5, 0, "unsupported reflected member substitution"};
    }
    if (scope.tokens.size() >= 1024) throw ParseError{7, 0, "reflected generic type limit"};
    const auto id = nested_generic_tag | static_cast<uint32_t>(scope.tokens.size() + 1);
    scope.tokens.emplace(id, ReflectedGeneric{id, head, false, false, arguments, owner, definition.module});
    scope.instances.emplace(key, id);
    return id;
}

uint32_t ManagedCalls::bind_reflected_generic(const typed::Module& source, uint32_t token, uint32_t caller_method) {
    using E = metadata::ElementType;
    if ((token >> 24) != 1 && (token >> 24) != 27) return 0;
    const auto method_owner = (caller_method >> 24) == 6 ? source.owners.find(caller_method) : source.owners.end();
    const auto caller_type = method_owner == source.owners.end() ? 0u : method_owner->second;
    if (const auto* previous = reflected_generic(source.image, token)) {
        // TypeSpec identity is shared by the image, access is checked per use.
        for (const auto arg : previous->arguments) {
            if ((arg >> 24) != 2) continue;
            const auto& info = source.classes.at(arg);
            if ((info.attributes & 7u) == 3 && (!caller_type || info.enclosing != caller_type))
                throw ParseError{5, 0, "inaccessible generic delegate argument"};
        }
        return previous->handle;
    }
    const auto& tables = source.tables;
    const auto constructed = (token >> 24) == 27;
    uint32_t owner = token;
    metadata::TypeNode root;
    if (constructed) {
        typed::Shape prefix(source, tables.blob(tables.get(27, token & 0xffffffu, 0)));
        if (!prefix.take({0x15}) && !prefix.take({0x14}) && !prefix.take({0x1d})) return 0;
        root = metadata::read_type_spec(source.pe, tables, token, {64,64}).type;
        const auto* item = &root;
        while (item->kind == E::Array || item->kind == E::SzArray) item = &item->children.at(0);
        if (item->kind != E::GenericInst) return 0;
        const auto& parts = item->children;
        if (parts.size() < 2) throw ParseError{3, 0, "empty generic type handle"};
        if (parts.size() > 65) throw ParseError{7, 0, "reflected generic arity limit"};
        owner = parts.front().type_token;
        if ((owner >> 24) == 2 && (item != &root ||
            std::none_of(parts.begin() + 1, parts.end(), external_argument))) return 0;
    }
    const bool reference = (owner >> 24) == 1;
    const auto row = owner & 0xffffffu;
    bool framework = false;
    bool nullable = false;
    if (reference) {
        const auto name = tables.string(tables.get(1, row, 1));
        const auto space = tables.string(tables.get(1, row, 2));
        framework = bcl::net10::is_runtime_ref(tables, row, source.image.bytes, space, name);
        if (name.find('`') == std::string_view::npos) {
            if (!constructed && framework && space == "System" && (name == "ValueType" || name == "Enum") &&
                std::any_of(images_.begin(), images_.end(), [](const Image* image) {
                    return image->assembly_name == "System.Private.CoreLib";
                })) return reflected_declaration(source.image, source.image, owner, true);
            return 0;
        }
        nullable = framework && space == "System" && name == "Nullable`1";
        // Leave the existing nullable storage and scalar ldtoken bindings intact.
        if (nullable && root.kind == E::GenericInst) return 0;
    } else if ((owner >> 24) != 2 || !constructed) return 0;
    if (std::none_of(images_.begin(), images_.end(), [](const Image* image) {
            return image->assembly_name == "System.Private.CoreLib";
        })) return 0;
    if (!index_) index_ = std::make_unique<Index>(images_);
    // A closed delegate already has a checked executable TypeSpec. Loading
    // CoreLib alone must not turn that handle into a request to resolve the
    // System.Runtime forwarder. Keep metadata-only types and any supplied
    // facade on the strict catalog path, including incorrect identities.
    if (framework && constructed && root.kind == E::GenericInst &&
        std::none_of(images_.begin(), images_.end(), [](const Image* image) {
            return image->assembly_name == "System.Runtime";
        })) {
        typed::Signature invoke;
        if (typed::delegate_invocation(source, token, invoke)) {
            // A same-named application image cannot stand in for CoreLib.
            index_->catalog.bind(core_identity);
            return 0;
        }
    }
    const auto& caller = *index_->by_image.at(&source.image);
    auto& scope = index_->reflected_types[&source.image];
    if (scope.tokens.size() >= 1024) throw ParseError{7, 0, "reflected generic type limit"};
    uint32_t definition = owner;
    uint32_t metadata_owner = owner;
    uint32_t arity = 0;
    uint32_t module = 0;
    bool value = false;
    if (framework) {
        const auto path = metadata::read_reference_path(tables, owner);
        const auto target = index_->catalog.resolve(caller.index, path.assembly_ref, path.type);
        const auto& core = *index_->modules.at(target.module);
        if (core.identity != core_identity) throw ParseError{4, 0, "unresolved framework generic definition"};
        const auto flags = core.tables.get(2, target.type_rid, 0);
        if ((flags & 7u) != 1u || typed::byref_like_attribute(core.image, core.tables,
                0x02000000u | target.type_rid, [](uint32_t) {}))
            throw ParseError{5, 0, "unsupported framework generic definition"};
        const auto base = index_->catalog.resolve(core_identity, "System.ValueType");
        value = base.module == target.module && core.tables.get(2, target.type_rid, 3) == (base.type_rid << 2);
        if (nullable && (!value || !(flags & 0x100u))) throw ParseError{5, 0, "invalid Nullable definition"};
        try {
            arity = reflection_arity(core.tables, target.type_rid, nullable ? base.type_rid << 2 : 0);
        } catch (const ParseError& error) {
            if (error.status == 5 && !constructed && !nullable)
                return reflected_declaration(source.image, source.image, owner, true);
            throw;
        }
        metadata_owner = 0x02000000u | target.type_rid;
        // Dynamic target delegates have an existing checked executable
        // handle. Validate both definitions before allowing that TypeSpec
        // path to run. A supplied facade or CallSite cannot be ignored.
        if (constructed && root.kind == E::GenericInst &&
            typed::dynamic_target(typed::dynamic_site_spec(source, token))) {
            if (root.children.size() != arity + 1 || root.children.size() < 2)
                throw ParseError{3, 0, "invalid dynamic target arity"};
            const auto site = metadata::read_reference_path(tables, root.children.at(1).type_token);
            const auto resolved = index_->catalog.resolve(caller.index, site.assembly_ref, site.type);
            const auto& provider = *index_->modules.at(resolved.module);
            if (provider.identity != metadata::read_assembly_ref(source.pe, tables, site.assembly_ref) ||
                provider.module_init || !provider.access.visible(resolved.type_rid) ||
                (index_->private_scope && !index_->registered_framework.count(&provider.image)) ||
                !Index::pinned(provider.image,
                    "eb9139d158b544c11b65cd32c6bfbbc2a11bfe5e9ec61ecc94999843afd5cd2c",
                    "a8b117b189c9f41640b6ca9ade7f4a4fb31bb5fda9025f6bf90e09c47ba070d4"))
                throw ParseError{4, 0, "unverified dynamic target provider"};
            MemberIdentity member;
            member.assembly = metadata::read_assembly_ref(source.pe, tables, path.assembly_ref);
            index_->require_runtime_provider(core, member);
            return 0;
        }
    } else if (reference) {
        // The catalog requires an exact unsigned application AssemblyRef and
        // public TypeDef. A same-named type in another peer is not a fallback.
        // Nested TypeRefs have an enclosing TypeRef as ResolutionScope.
        // Read the complete path and check visibility at every enclosing level.
        if (!constructed && (tables.get(1, row, 0) & 3u) == 3u)
            return reflected_declaration(source.image, source.image, owner, true);
        const auto* peer = instance_class(source, owner, metadata_owner);
        if (!peer) return 0;
        const auto& info = peer->classes.at(metadata_owner);
        if (!info.generic || info.value_type || info.is_interface || info.delegate) return 0;
        module = 3u + static_cast<uint32_t>(index_->by_image.at(&peer->image)->index);
        try {
            arity = reflection_arity(peer->tables, metadata_owner & 0xffffffu);
        } catch (const ParseError& error) {
            if (error.status == 5 && !constructed) return reflected_declaration(source.image, source.image, owner, true);
            if (error.status == 5) return 0; // Preserve the constrained scalar member binder.
            throw;
        }
    } else {
        const auto& local = source.classes.at(owner);
        if (!local.generic || !local.extends_object || (local.attributes & 7u) != 1 || local.initializer)
            throw ParseError{5, 0, "unsupported registered generic owner"};
        arity = reflection_arity(tables, row);
    }
    if (reference) {
        const auto key = std::make_pair(module, metadata_owner);
        definition = nullable ? typed::nullable_definition_id : scope.definitions.emplace(key, owner).first->second;
        scope.arities.emplace(definition, arity);
        scope.tokens.emplace(owner, ReflectedGeneric{definition, definition, framework, value, {}, metadata_owner, module});
        if (!constructed) return definition;
    }

    // Arrays are keyed by element identity plus ARRAY rank, with zero reserved
    // for SZARRAY. Their generic definition remains empty even for T?[,].
    const auto intern = [&](uint32_t spec, ReflectedGeneric info) {
        auto key = std::make_pair(info.definition, info.element ?
            std::vector<uint32_t>{info.element, info.rank} : info.arguments);
        if (!spec) {
            const auto previous = scope.instances.find(key);
            if (previous != scope.instances.end()) return previous->second;
            spec = nested_generic_tag | static_cast<uint32_t>(scope.tokens.size() + 1);
        } else info.direct = spec;
        if (scope.tokens.size() >= 1024) throw ParseError{7, 0, "reflected generic type limit"};
        info.handle = scope.instances.emplace(std::move(key), spec).first->second;
        const auto id = info.handle;
        if (info.direct && id != spec && !scope.tokens.at(id).direct) scope.tokens.at(id).direct = spec;
        scope.tokens.emplace(spec, std::move(info));
        return id;
    };

    // Walk only the bounded tree decoded by read_type_spec. Every nested
    // GenericInst is resolved through its own declaring image and arity.
    const auto project = [&](const auto& self, uint32_t spec, const metadata::TypeNode& node) -> uint32_t {
        if (node.kind == E::Array || node.kind == E::SzArray) {
            const auto& child = node.children.at(0);
            if (child.kind != E::GenericInst && child.kind != E::Array && child.kind != E::SzArray)
                return reflected_argument(*this, source, node);
            if (node.rank > 32) throw ParseError{5, node.file_offset, "unsupported generic array rank"};
            const auto item = self(self, 0, child);
            return intern(spec, ReflectedGeneric{0, 0, false, false, {}, 0, 0, 0, item, node.rank});
        }
        if (node.kind != E::GenericInst) return reflected_argument(*this, source, node);
        const auto& nodes = node.children;
        if (nodes.size() < 2) throw ParseError{3, node.file_offset, "empty generic type handle"};
        if (nodes.size() > 65) throw ParseError{7, node.file_offset, "reflected generic arity limit"};
        const auto inner = nodes.front().type_token;
        ReflectedGeneric head{0, definition, framework, value, {}, metadata_owner, module};
        auto count = arity;
        if (inner != owner) {
            if ((inner >> 24) != 1 || !bind_reflected_generic(source, inner))
                throw ParseError{5, node.file_offset, "unsupported nested generic definition"};
            head = scope.tokens.at(inner);
            // Merely reflecting an open definition is not evidence that a
            // constructed type satisfies its constraints.
            if (!scope.arities.count(head.definition))
                throw ParseError{5, node.file_offset, "unverified nested generic definition"};
            count = scope.arities.at(head.definition);
        }
        if (nodes.size() != count + 1 || nodes.front().kind != (head.value_type ? E::ValueType : E::Class))
            throw ParseError{3, node.file_offset, "incorrect reflected generic signature"};
        if (head.definition == typed::nullable_definition_id &&
            (nodes[1].kind < E::Boolean || nodes[1].kind > E::R8))
            throw ParseError{5, nodes[1].file_offset, "unsupported nullable type argument"};
        for (size_t i = 1; i < nodes.size(); ++i) {
            const auto& arg = nodes[i];
            if (spec == token && framework && caller_type && arg.kind == E::Class &&
                (arg.type_token >> 24) == 2 && source.classes.at(arg.type_token).enclosing == caller_type) {
                typed::Signature invoke;
                if (typed::delegate_invocation(source, token, invoke)) {
                    head.arguments.push_back(reflected_argument(*this, source, arg, caller_type));
                    continue;
                }
            }
            head.arguments.push_back(self(self, 0, arg));
        }
        return intern(spec, std::move(head));
    };
    return project(project, token, root);
}
