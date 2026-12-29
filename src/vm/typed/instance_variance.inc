// Included by instance_imports.cpp after the checked class import helpers.
// All references here die with the plan builder. A TypeSpec is always in
// the caller's module. Its argument tokens retain their original owner.
struct InstanceImports::Contracts {
    using Node = metadata::TypeNode;
    using Element = metadata::ElementType;
    using Match = metadata::generic_detail::InterfaceMatch;

    struct View {
        const Module* source = nullptr;
        uint32_t definition = 0;
        const Module* scope = nullptr;
        Node type;
    };
    struct Definition {
        const Module* source;
        uint32_t token;
    };
    struct Choice {
        const View* actual = nullptr;
        uint32_t owner = 0;
    };

    std::map<const Module*, std::map<uint32_t, View>> views;
    std::map<const Module*, std::map<uint32_t, View>> plain_views;
    size_t plain_count = 0;
    bool has_named = false;
    const Module* caller_module = nullptr;
    std::map<uint32_t, const View*> requested;
    std::map<uint32_t, metadata::ParseError> faults;
    std::map<uint32_t, Definition> types;
    std::map<uint32_t, std::vector<const View*>> declared_faces;
    std::set<uint32_t> unresolved;
    std::map<const Module*, std::map<uint32_t, std::vector<uint32_t>>> raw_interface_impls;
    std::map<const Module*, std::map<uint32_t, std::vector<uint32_t>>> raw_method_impls;
    std::map<const View*, std::vector<const View*>> plain_edges;
    std::set<const View*> plain_unresolved;
    std::map<uint32_t, std::map<uint32_t, Foreign>> defaults;
    std::map<uint32_t, std::map<std::pair<const Module*, uint32_t>, Foreign>> plain_defaults;
    std::map<uint32_t, std::map<std::pair<const Module*, uint32_t>, uint32_t>> plain_default_ids;
    std::map<uint32_t, std::map<uint32_t, Choice>> receivers;
    std::map<const View*, std::map<uint32_t, Choice>> plain_receivers;
    // Keep the open slot expression for lookup, and the actual closed
    // InterfaceImpl for verifying its body independently of the caller.
    struct Projection {
        const View* actual = nullptr;
        std::vector<uint8_t> formals;
        Match rank = Match::None;
    };
    std::map<uint32_t, std::map<uint32_t, Projection>> projected;
    std::map<uint32_t, std::map<uint32_t, View>> constructed;
    std::map<const Foreign*, metadata::generic_detail::LinkedModules> linked_owners;
    std::map<const Foreign*, ImportedNested> nested_owners;
    std::map<const Module*, std::set<uint32_t>> interface_owners;
    const ImportedClosure::Elements no_elements{};
    std::map<uint32_t, uint32_t> roots;
    std::map<uint32_t, std::vector<uint32_t>> mappings;
    std::map<const View*, std::map<const View*, Match>> comparisons;
    std::map<const metadata::Tables*, const Module*> scopes;
    ManagedCalls& resolver;
    size_t& budget;

    Contracts(ManagedCalls& dependencies, size_t& remaining) : resolver(dependencies), budget(remaining) {}

    const ImportedNested* nested_owner(const Foreign& foreign) const {
        const auto found = nested_owners.find(&foreign);
        return found == nested_owners.end() ? nullptr : &found->second;
    }

    // A foreign field is resolved once during planning and once by the
    // frame verifier. Neither reader may borrow the caller's TypeRef map.
    struct OwnerScope {
        std::optional<ImportedClosure> closure;
        ImportedNested::Scope nested;
        OwnerScope(const Contracts* contracts, const Foreign& foreign)
            : nested(contracts ? contracts->nested_owner(foreign) : nullptr) {
            if (!contracts) return;
            const auto found = contracts->linked_owners.find(&foreign);
            if (found != contracts->linked_owners.end()) {
                // Both the array and delegate TypeRefs belong to this foreign image.
                // A caller-provided map cannot supply either identity here.
                closure.emplace(*foreign.module, found->second, contracts->no_elements, contracts->no_elements);
            }
        }
    };

    bool implements_interfaces(const Module& source, uint32_t definition) {
        const auto [owners, added] = interface_owners.try_emplace(&source);
        if (added) {
            charge_members(budget, 0, source.tables.count(9));
            for (uint32_t row = 1; row <= source.tables.count(9); ++row) {
                const auto owner = 0x02000000u | source.tables.get(9, row, 0);
                if (source.classes.at(owner).generic) owners->second.insert(owner);
            }
        }
        return owners->second.count(definition) != 0;
    }

    Definition resolve(const Module& module, uint32_t token) {
        if (token >> 24 == 2) return {&module, token};
        uint32_t definition = 0;
        const auto* source = resolver.instance_class(module, token, definition);
        return {source, definition};
    }

    static bool unsigned_app_ref(const Module& origin, uint32_t token) {
        if (token >> 24 != 1) return false;
        const auto rid = token & rid_mask;
        if (!rid || rid > origin.tables.count(1)) return false;
        const auto scope = origin.tables.get(1, rid, 0);
        if ((scope & 3u) != 2 || !(scope >> 2)) return false;
        const auto assembly = scope >> 2;
        return !origin.tables.get(35, assembly, 4) &&
               !origin.tables.blob(origin.tables.get(35, assembly, 5)).size;
    }

    static bool unsigned_app_spec(const Module& origin, uint32_t spec) {
        try {
            const auto parsed = metadata::read_type_spec(origin.pe, origin.tables, spec).type;
            if (parsed.kind != Element::GenericInst || parsed.children.empty()) return true;
            const auto& head = parsed.children.front();
            if (head.kind != Element::Class) return true;
            if (head.type_token >> 24 == 2) return true;
            return unsigned_app_ref(origin, head.type_token);
        } catch (const metadata::ParseError& error) {
            if (error.status == 7) throw;
            return true;
        }
    }

    void register_scope(const Module& module) {
        scopes.emplace(&module.tables, &module);
    }

    metadata::generic_detail::LinkedModules links(const Module& source) {
        register_scope(source);
        const auto lookup = [this](const metadata::PeView& pe, const metadata::Tables& tables,
                                   uint32_t token, size_t offset) {
            const auto origin = scopes.find(&tables);
            if (origin == scopes.end() || !tables.belongs_to(pe)) invalid("unknown interface origin", 3);
            const auto target = resolve(*origin->second, token);
            if (!target.source) throw metadata::ParseError{5, offset, "missing application interface dependency"};
            const auto& module = *target.source;
            register_scope(module);
            return metadata::generic_detail::GenericDefinition{module.pe, module.tables, target.token & rid_mask};
        };
        return {source.pe, source.tables, lookup, {}};
    }

    // Intern every ordinary non-generic interface by its exact defining
    // module and TypeDef RID, including derived branches unnamed by caller.
    const View* intern_plain(const Module& source, uint32_t definition) {
        const auto found_mod = plain_views.find(&source);
        if (found_mod != plain_views.end()) {
            const auto existing = found_mod->second.find(definition);
            if (existing != found_mod->second.end()) return &existing->second;
        }
        const auto cls = source.classes.find(definition);
        if (cls == source.classes.end()) return nullptr;
        const auto& info = cls->second;
        if (!info.is_interface || info.generic || info.initializer || info.enclosing || !info.abstract ||
            source.classes.at(0x02000001u).initializer)
            return nullptr;
        if (plain_count >= 1024) invalid("imported interface limit", 7);
        ++plain_count;
        auto& view = plain_views[&source][definition];
        view = {&source, definition, &source, {}};
        view.type.kind = Element::Class;
        view.type.type_token = definition;
        return &view;
    }

    // An ordinary contract uses the caller's exact TypeRef as its plan
    // identity. Receiver and MethodImpl rows name it in their own scopes.
    void request_named(const Module& caller, uint32_t key, const Module& source, uint32_t definition) {
        (void)caller;
        const auto* view = intern_plain(source, definition);
        if (!view) return;
        if (requested.size() >= 256) invalid("imported interface limit", 7);
        requested.emplace(key, view);
        has_named = true;
    }

    const View* named(const Module& origin, uint32_t token) {
        if (!has_named) return nullptr;
        const auto target = resolve(origin, token);
        if (!target.source) return nullptr;
        return intern_plain(*target.source, target.token);
    }

    const std::vector<uint32_t>& raw_interfaces(const Module& origin, uint32_t owner_def) {
        static const std::vector<uint32_t> empty;
        const auto [table_map, added] = raw_interface_impls.try_emplace(&origin);
        if (added) {
            const auto& table = origin.tables;
            charge_members(budget, 0, table.count(9));
            for (uint32_t row = 1; row <= table.count(9); ++row) {
                const auto owner = 0x02000000u | table.get(9, row, 0);
                const auto coded = table.get(9, row, 1);
                const auto tag = (coded & 3u) == 0 ? 0x02000000u
                               : (coded & 3u) == 1 ? 0x01000000u
                                                   : 0x1b000000u;
                table_map->second[owner].push_back(tag | (coded >> 2));
            }
        }
        const auto found = table_map->second.find(owner_def);
        return found == table_map->second.end() ? empty : found->second;
    }

    const std::vector<uint32_t>& raw_methods(const Module& origin, uint32_t owner_def) {
        static const std::vector<uint32_t> empty;
        const auto [table_map, added] = raw_method_impls.try_emplace(&origin);
        if (added) {
            const auto& table = origin.tables;
            charge_members(budget, 0, table.count(25));
            for (uint32_t row = 1; row <= table.count(25); ++row) {
                table_map->second[0x02000000u | table.get(25, row, 0)].push_back(row);
            }
        }
        const auto found = table_map->second.find(owner_def);
        return found == table_map->second.end() ? empty : found->second;
    }

    const std::vector<const View*>& plain_parents(const View& view) {
        const auto [entry, added] = plain_edges.try_emplace(&view);
        if (!added) return entry->second;
        const auto& origin = *view.source;
        for (const auto spec : raw_interfaces(origin, view.definition)) {
            if (spec >> 24 == 27) {
                if (unsigned_app_spec(origin, spec)) plain_unresolved.insert(&view);
                continue;
            }
            if (const auto* parent = named(origin, spec)) {
                if (std::find(entry->second.begin(), entry->second.end(), parent) != entry->second.end())
                    invalid("duplicate imported interface edge", 3);
                entry->second.push_back(parent);
            } else if (spec >> 24 == 1 && unsigned_app_ref(origin, spec)) {
                plain_unresolved.insert(&view);
            }
        }
        return entry->second;
    }

    bool plain_inherits(const View& child, const View& ancestor) {
        if (&child == &ancestor) return true;
        std::set<const View*> visited{&child};
        std::vector<const View*> queue{&child};
        for (size_t i = 0; i < queue.size(); ++i) {
            if (visited.size() > 256) invalid("imported interface hierarchy limit", 7);
            for (const auto* parent : plain_parents(*queue[i])) {
                if (parent == &ancestor) return true;
                if (visited.insert(parent).second) queue.push_back(parent);
            }
        }
        return false;
    }

    bool declares_plain(uint32_t owner_key, const View& need) {
        const auto found = declared_faces.find(owner_key);
        if (found == declared_faces.end()) return false;
        for (const auto* face : found->second) {
            if (face->type.kind == Element::Class && plain_inherits(*face, need)) return true;
        }
        return false;
    }

    bool implements_plain(uint32_t owner_key, const View& need) {
        uint32_t current = owner_key;
        for (size_t depth = 0; current && types.count(current); ++depth) {
            if (depth == 64) invalid("imported interface hierarchy limit", 7);
            if (declares_plain(current, need)) return true;
            current = caller_module->classes.at(current).base;
        }
        return false;
    }

    Match match(const View& actual, const View& expected) {
        if (actual.source != expected.source || actual.definition != expected.definition)
            return Match::None;
        if (actual.type.kind == Element::Class) return Match::Exact;
        return conversion(actual, expected);
    }

    Match conversion(const View& actual, const View& expected) {
        if (actual.type.kind == Element::Class || expected.type.kind == Element::Class)
            return Match::None;
        auto& cache = comparisons[&actual];
        const auto known = cache.find(&expected);
        if (known != cache.end()) return known->second;
        const auto& source = *actual.source;
        charge_members(budget, 0, source.tables.count(42));
        charge_members(budget, 0, source.tables.count(44));
        charge_members(budget, 0, source.tables.count(9));
        charge_members(budget, 0, source.tables.count(6));
        register_scope(*actual.scope);
        const auto linked = links(*expected.scope);
        const auto result = metadata::generic_detail::match_interface(actual.scope->pe, actual.scope->tables,
                                                                      actual.type, linked, expected.type);
        cache.emplace(&expected, result);
        return result;
    }

    static bool scalar_argument(Element kind) {
        // U4 and I4 share stack storage. Keep the tag distinct in every
        // InterfaceImpl expression and in the unsubstituted method key.
        return kind == Element::U4 || plain_slot(static_cast<uint8_t>(kind));
    }

    const View* read(const Module& module, uint32_t spec, bool request = false) {
        auto& entries = views[&module];
        const auto old = entries.find(spec);
        if (old != entries.end()) return old->second.source ? &old->second : nullptr;
        charge_members(budget, 0, 1);
        const auto blob = module.tables.blob(module.tables.get(27, spec & rid_mask, 0));
        const auto* bytes = module.image.bytes.data() + blob.offset;
        if (blob.size < 5 || blob.size > 67 || bytes[0] != 0x15 || bytes[1] != 0x12) return nullptr;
        auto& result = entries[spec];
        try {
            auto type = metadata::read_type_spec(module.pe, module.tables, spec).type;
            if (type.kind != Element::GenericInst || type.children.size() < 2 || type.children.size() > 9)
                return nullptr;
            const auto& head = type.children.front();
            if (request && head.type_token >> 24 != 1) return nullptr;
            const auto target = resolve(module, head.type_token);
            if (!target.source) return nullptr;
            const auto& declaration = target.source->classes.at(target.token);
            if (!declaration.generic || !declaration.is_interface || !declaration.abstract ||
                declaration.initializer || declaration.enclosing || !declaration.interfaces.empty()) return nullptr;
            for (size_t i = 1; i < type.children.size(); ++i) {
                const auto& arg = type.children[i];
                if (arg.kind == Element::Class) {
                    const auto resolved = resolve(module, arg.type_token);
                    if (!resolved.source) return nullptr;
                    const auto& info = resolved.source->classes.at(resolved.token);
                    if (info.generic || info.value_type || info.delegate || !info.instance_supported) return nullptr;
                } else if (!scalar_argument(arg.kind)) {
                    return nullptr;
                }
            }
            result = {target.source, target.token, &module, std::move(type)};
            if (match(result, result) != Match::Exact) invalid("invalid interface closure", 3);
            return &result;
        } catch (const metadata::ParseError& error) {
            if (error.status == 7) throw;
            // Defer an invalid declaration until that interface is called.
            if (request && result.source && error.status == 3) faults.emplace(spec, error);
            // Open, unbound or unsupported TypeSpecs in unrelated methods
            // do not authorize a signature or an InterfaceImpl in this plan.
            result.source = nullptr;
            return nullptr;
        }
    }

    void index_closed(InstanceImports& imports);
    const Method& closed_slot(InstanceImports& imports, const View& view, const Method& declaration,
                              Foreign& foreign, const std::vector<uint8_t>& formals);

    bool inherits(uint32_t receiver, uint32_t root) const {
        const auto entry = roots.find(receiver);
        return entry != roots.end() && entry->second == root;
    }

    void index(InstanceImports& imports) {
        auto& caller = imports.module_;
        caller_module = &caller;
        if (caller.tables.count(27) > 65536) {
            if (has_named) invalid("imported interface table limit", 7);
            return;
        }
        for (uint32_t row = 1; row <= caller.tables.count(27); ++row) {
            const auto token = 0x1b000000u | row;
            const auto* view = read(caller, token, true);
            if (!view) continue;
            if (requested.size() >= 256) invalid("imported interface limit", 7);
            requested.emplace(token, view);
        }
        if (requested.empty()) return;
        if (!imports.instances_.empty()) index_closed(imports);

        // The declaring type on an InterfaceImpl may be in the caller, in
        // the interface library or in an independently loaded third image.
        std::map<uint32_t, uint32_t> local;
        std::vector<uint32_t> local_interfaces;
        for (const auto& entry : caller.classes) {
            if (entry.first >> 24 != 2) continue;
            if (entry.second.instance_supported && ordinary(entry.second, true)) {
                local.emplace(entry.first, entry.first);
            } else if (has_named && entry.second.is_interface && !entry.second.generic) {
                local_interfaces.push_back(entry.first);
            }
        }
        const auto collect = [&](const Module& origin, const std::map<uint32_t, uint32_t>& projected_map,
                                 Foreign* image) {
            std::vector<uint32_t> pending;
            for (const auto& item : projected_map) pending.push_back(item.first);
            for (size_t i = 0; i < pending.size(); ++i) {
                const auto owner = pending[i];
                const auto key = projected_map.at(owner);
                types.emplace(key, Definition{&origin, owner});
                for (const auto spec : raw_interfaces(origin, owner)) {
                    if (spec >> 24 != 27) {
                        if (!has_named) continue;
                        if (const auto* face = named(origin, spec)) {
                            declared_faces[key].push_back(face);
                        } else if (spec >> 24 == 1 && unsigned_app_ref(origin, spec)) {
                            unresolved.insert(key);
                        }
                        continue;
                    }
                    const auto* actual = read(origin, spec);
                    if (!actual) {
                        if (unsigned_app_spec(origin, spec)) unresolved.insert(key);
                        continue;
                    }
                    declared_faces[key].push_back(actual);
                    if (!image) continue;
                    // A variant body can return a public class absent from
                    // every TypeRef in the caller. Give the class and its
                    // ancestors the same scoped keys as unreferenced bases.
                    for (size_t j = 1; j < actual->type.children.size(); ++j) {
                        const auto& arg = actual->type.children[j];
                        if (arg.kind == Element::Class && arg.type_token >> 24 == 2 &&
                            !projected_map.count(arg.type_token) && importable(origin, arg.type_token, budget))
                            imports.project_class(*image, arg.type_token, &pending);
                    }
                }
            }
            for (const auto& item : projected_map) {
                const auto& rows = raw_methods(origin, item.first);
                if (!rows.empty()) mappings[item.second] = rows;
            }
        };
        collect(caller, local, nullptr);
        for (auto& image : imports.images_) collect(*image.first, image.second.types, &image.second);

        const auto normalize_interfaces = [](std::vector<uint32_t>& list) {
            std::sort(list.begin(), list.end());
            list.erase(std::unique(list.begin(), list.end()), list.end());
        };

        // Cross-definition conversions are only useful for interfaces
        // with parents. Index those owners once per image so unrelated
        // leaf declarations do not require pairwise constraint walks.
        for (const auto& need : requested) {
            const auto& source = *need.second->source;
            const bool plain = need.second->type.kind == Element::Class;
            const bool inherited = !plain && implements_interfaces(source, need.second->definition);
            auto& descriptor = caller.classes[need.first];
            descriptor.is_interface = true;
            descriptor.abstract = true;
            descriptor.attributes = source.classes.at(need.second->definition).attributes;
            for (const auto& other : requested) {
                charge_members(budget, 0, 1);
                if (other.first == need.first) continue;
                // Widen the static reference view only. Receiver selection
                // below still needs the actual InterfaceImpl of this slot.
                if (plain) {
                    if (other.second->type.kind == Element::Class &&
                        plain_inherits(*need.second, *other.second))
                        descriptor.interfaces.push_back(other.first);
                    continue;
                }
                const auto relation = inherited ? conversion(*need.second, *other.second)
                                                : match(*need.second, *other.second);
                if (relation != Match::None) descriptor.interfaces.push_back(other.first);
            }
            normalize_interfaces(descriptor.interfaces);
            const auto closed = projected.find(need.first);
            if (closed != projected.end()) {
                for (const auto& entry : roots) {
                    charge_members(budget, 0, 1);
                    if (closed->second.count(entry.second)) {
                        caller.classes.at(entry.first).interfaces.push_back(need.first);
                    }
                }
            }
            for (const auto& type : types) {
                auto& receiver = caller.classes.at(type.first);
                if (!receiver.instance_supported) continue;
                Choice choice;
                auto rank = Match::None;
                uint32_t owner = type.first;
                for (size_t depth = 0; owner && types.count(owner); ++depth) {
                    if (depth == 64) invalid("imported interface hierarchy limit", 7);
                    charge_members(budget, 0, 1);
                    const auto found = declared_faces.find(owner);
                    if (found != declared_faces.end()) {
                        for (const auto* actual : found->second) {
                            charge_members(budget, 0, 1);
                            if (plain) {
                                if (actual->type.kind == Element::Class &&
                                    plain_inherits(*actual, *need.second)) {
                                    choice = {need.second, owner};
                                    rank = Match::Exact;
                                    break;
                                }
                                continue;
                            }
                            const auto candidate = match(*actual, *need.second);
                            // An exact closed InterfaceImpl outranks a variant
                            // one even if its base occurs later in this walk.
                            if (candidate == Match::None) continue;
                            if (candidate == Match::Exact && rank == Match::Exact)
                                invalid("duplicate imported interface implementation", 3);
                            if (rank == Match::None || candidate == Match::Exact) {
                                choice = {actual, owner};
                                rank = candidate;
                            }
                        }
                    }
                    if (rank == Match::Exact) break;
                    owner = caller.classes.at(owner).base;
                }
                if (!choice.actual) continue;
                receiver.interfaces.push_back(need.first);
                if (!receiver.abstract) receivers[need.first].emplace(type.first, choice);
            }
        }
        for (const auto local_iface : local_interfaces) {
            const auto* iface_view = intern_plain(caller, local_iface);
            if (!iface_view) continue;
            auto& info = caller.classes.at(local_iface);
            for (const auto& need : requested) {
                if (need.second->type.kind == Element::Class &&
                    plain_inherits(*iface_view, *need.second))
                    info.interfaces.push_back(need.first);
            }
            normalize_interfaces(info.interfaces);
        }
        for (const auto& type : types) normalize_interfaces(caller.classes.at(type.first).interfaces);
        for (const auto& entry : roots) normalize_interfaces(caller.classes.at(entry.first).interfaces);
    }

    // Verify the body in its own module first. Only its checked result and
    // parameters are rewritten here. Delegate projection remains independent.
    static void project_signature(const Foreign& image, Signature& signature) {
        const auto project = [&](Type& type) {
            if (type.kind != Kind::Object || !type.token) return;
            // The argument of a constructed class has its own binding.
            // It need not be a named TypeDef in the receiver's image.
            if (image.closed_type && type == image.single_argument() && image.projected_argument.token) {
                type = image.projected_argument;
                return;
            }
            const auto found = image.types.find(type.token);
            if (found == image.types.end()) invalid("unsupported imported interface class scope");
            type.token = found->second;
        };
        project(signature.result);
        for (auto& parameter : signature.parameters) project(parameter);
    }

    static Type slot(Element kind) {
        switch (kind) {
        case Element::Void: return {};
        case Element::I4:
        case Element::U4: return {Kind::I32};
        case Element::I8: return {Kind::I64};
        case Element::R4: return {Kind::F32};
        case Element::R8: return {Kind::F64};
        case Element::Object: return {Kind::Object};
        case Element::String: return {Kind::String};
        default: invalid("unsupported imported interface slot");
        }
    }

    // Substitute against the actual InterfaceImpl before matching a body.
    // The caller verifier separately receives the requested signature.
    static Signature substitute(const Method& declaration, const View& view,
                                std::vector<uint8_t>& raw, Type argument = {}) {
        return substitute_arguments(declaration, view, raw,
            argument == Type{} ? std::vector<Type>{} : std::vector<Type>{argument});
    }

    static Signature substitute_arguments(const Method& declaration, const View& view,
                                          std::vector<uint8_t>& raw, const std::vector<Type>& arguments) {
        const auto* signature = view.source->image.bytes.data() + declaration.signature_offset;
        const bool generic = !arguments.empty();
        const size_t count = generic ? 2 : 1;
        if (declaration.signature_size <= count + 1 || signature[0] != (generic ? 0x30 : 0x20) ||
            (generic && signature[1] != arguments.size()) || signature[count] > 32 ||
            signature[count] != declaration.parameter_count)
            invalid("unsupported imported instance signature");
        Signature result;
        result.instance = true;
        size_t offset = count + 1;
        raw.assign(signature, signature + offset);
        for (size_t i = 0; i <= declaration.parameter_count; ++i) {
            if (offset >= declaration.signature_size) invalid("truncated interface method", 3);
            auto kind = static_cast<Element>(signature[offset++]);
            const Node* named_arg = nullptr;
            if (kind == Element::Var) {
                if (offset >= declaration.signature_size) invalid("missing interface variable", 3);
                const size_t index = signature[offset++];
                if (index + 1 >= view.type.children.size()) invalid("invalid interface variable", 3);
                const auto& value = view.type.children[index + 1];
                kind = value.kind;
                if (kind == Element::Class) named_arg = &value;
            }
            raw.push_back(static_cast<uint8_t>(kind));
            Type type;
            if (kind == Element::MethodVar) {
                // Preserve !!n in the implementation lookup key. Substitution
                // of both scopes before lookup could select an ordinary overload.
                if (!generic || offset >= declaration.signature_size || signature[offset] >= arguments.size())
                    invalid("invalid imported method parameter", 3);
                const auto index = signature[offset++];
                raw.push_back(index);
                type = arguments[index];
            } else if (named_arg) {
                const auto offset_in_spec = named_arg->file_offset;
                const auto& bytes = view.scope->image.bytes;
                if (offset_in_spec >= bytes.size() || bytes.size() - offset_in_spec < 2 ||
                    bytes[offset_in_spec] != 0x12) invalid("invalid interface class argument", 3);
                const auto* coded = bytes.data() + offset_in_spec + 1;
                const size_t width = coded[0] < 0x80 ? 1 : coded[0] < 0xc0 ? 2 : 4;
                if (width > bytes.size() - offset_in_spec - 1) invalid("truncated interface class argument", 3);
                raw.insert(raw.end(), coded, coded + width);
                type = view.scope->type(named_arg->type_token);
                if (type.kind != Kind::Object || !type.token) invalid("invalid named interface argument", 3);
            } else {
                type = slot(kind);
            }
            if (!i) result.result = type;
            else if (kind == Element::Void) invalid("void interface parameter", 3);
            else result.parameters.push_back(type);
        }
        if (offset != declaration.signature_size) invalid("unsupported imported interface signature");
        return result;
    }

    static void check_declaration(const Method& candidate, bool generic) {
        const bool abstract = (candidate.flags & 0x400u) != 0;
        if ((candidate.flags & 0x2177u) != 0x146u || candidate.impl_flags ||
            candidate.calling_convention != (generic ? 0x30 : 0x20) ||
            (abstract ? (candidate.il_size || candidate.rva) : (!candidate.il_size || !candidate.rva)))
            invalid("unsupported imported interface declaration");
    }

    const Method& method(const Module& caller, uint32_t member, const View& view, bool generic = false) {
        const auto& source = *view.source;
        const auto type = view.definition;
        const auto name = caller.tables.string(caller.tables.get(10, member & rid_mask, 1));
        const auto first = source.tables.get(2, type & rid_mask, 5);
        const auto end = end_row(source, type, 6);
        charge_members(budget, first, end);
        const Method* result = nullptr;
        for (auto row = first; row < end; ++row) {
            const auto& candidate = source.image.methods.at(row - 1);
            if (candidate.name != name || !same_signature(caller, member, source, row, 6)) continue;
            if (result) invalid("ambiguous imported interface method", 4);
            check_declaration(candidate, generic);
            result = &candidate;
        }
        if (!result) invalid("missing imported interface method", 4);
        return *result;
    }

    // A MethodImpl declaration is a MethodDef when the interface and the
    // class share an image, and a MemberRef for a separate contract library.
    const View* named_declaration(const Module& source, uint32_t reference) {
        if (!(reference & 1u)) {
            const auto rid = reference >> 1;
            if (!rid || rid > source.image.methods.size()) return nullptr;
            const auto token = 0x06000000u | rid;
            const auto found = source.owners.find(token);
            return found == source.owners.end() ? nullptr : named(source, found->second);
        }
        const auto rid = reference >> 1;
        if (!rid || rid > source.tables.count(10)) return nullptr;
        const auto parent = source.tables.get(10, rid, 0);
        if ((parent & 7u) != 1) return nullptr;
        return named(source, 0x01000000u | (parent >> 3));
    }

    bool only_named_mappings(uint32_t owner) {
        const auto rows = mappings.find(owner);
        if (rows == mappings.end() || !has_named) return false;
        const auto& source = *types.at(owner).source;
        for (const auto row : rows->second) {
            charge_members(budget, 0, 1);
            const auto* view = named_declaration(source, source.tables.get(25, row, 2));
            if (!view) return false;
            const auto body = source.tables.get(25, row, 1);
            const auto rid = body >> 1;
            if ((body & 1u) || !rid || rid > source.image.methods.size() ||
                !explicit_body(owner, *view, nullptr, &source.image.methods.at(rid - 1)))
                return false;
        }
        return true;
    }

    const Method* explicit_body(uint32_t owner, const View& actual, const Method* declaration,
                                const Method* retained = nullptr) {
        const auto rows = mappings.find(owner);
        if (rows == mappings.end()) return nullptr;
        const auto type = types.at(owner);
        const auto& source = *type.source;
        const auto& tables = source.tables;
        const Method* result = nullptr;
        for (const auto row : rows->second) {
            charge_members(budget, 0, 1);
            const auto body = tables.get(25, row, 1);
            const auto reference = tables.get(25, row, 2);
            if (body & 1u) invalid("unsupported imported MethodImpl form");
            const auto body_rid = body >> 1;
            if (!body_rid || body_rid > source.image.methods.size())
                invalid("invalid imported MethodImpl body", 3);
            const auto token = 0x06000000u | body_rid;
            if (source.owners.at(token) != type.token) invalid("wrong imported MethodImpl owner", 3);
            const auto& candidate = source.image.methods.at(body_rid - 1);
            if (retained && retained != &candidate) continue;
            const View* view;
            if (actual.type.kind == Element::Class) {
                view = named_declaration(source, reference);
                if (!view) continue;
            } else {
                if (named_declaration(source, reference)) continue;
                if (!(reference & 1u)) invalid("unsupported imported MethodImpl form");
                const auto parent = tables.get(10, reference >> 1, 0);
                if ((parent & 7u) != 4) invalid("unsupported imported MethodImpl parent");
                view = read(source, 0x1b000000u | (parent >> 3));
                if (!view) invalid("unsupported imported MethodImpl view");
            }
            if (match(*view, actual) != Match::Exact) continue;
            const Method* declared;
            if (reference & 1u) {
                if (declaration && tables.string(tables.get(10, reference >> 1, 1)) != declaration->name) continue;
                declared = &method(source, 0x0a000000u | (reference >> 1), *view);
            } else {
                const auto decl_rid = reference >> 1;
                if (!decl_rid || decl_rid > source.image.methods.size())
                    invalid("invalid imported MethodImpl declaration", 3);
                declared = &source.image.methods.at(decl_rid - 1);
                check_declaration(*declared, false);
            }
            if (declaration && declaration != declared) continue;
            if (actual.type.kind == Element::Class) {
                if (!implements_plain(owner, actual))
                    invalid("undeclared imported MethodImpl contract", 3);
            } else {
                const auto faces = declared_faces.find(owner);
                if (faces == declared_faces.end() ||
                    std::none_of(faces->second.begin(), faces->second.end(),
                                 [&](const View* face) { return match(*face, actual) == Match::Exact; }))
                    invalid("undeclared imported MethodImpl contract", 3);
            }
            if (result) invalid("duplicate imported MethodImpl", 3);
            std::vector<uint8_t> raw;
            substitute(*declared, *view, raw);
            // Restrict this path to a private final instance MethodDef on
            // the exact implementing class. It remains inaccessible by name.
            if ((candidate.flags & 0x577u) != 0x161u || !candidate.il_size ||
                candidate.calling_convention != 0x20 || candidate.signature_size != raw.size() ||
                !std::equal(raw.begin(), raw.end(), source.image.bytes.data() + candidate.signature_offset))
                invalid("invalid imported MethodImpl signature", 3);
            result = &candidate;
        }
        return result;
    }

    bool retained_body(const Foreign& foreign, const Method& target) {
        const auto type = foreign.module->owners.at(target.token);
        const auto key = foreign.types.find(type);
        if (key == foreign.types.end()) return false;
        for (const auto& table : receivers) {
            if (table.first >> 24 != 27) continue;
            const auto found = table.second.find(key->second);
            if (found == table.second.end() || found->second.owner != key->second) continue;
            if (explicit_body(key->second, *found->second.actual, nullptr, &target)) return true;
        }
        return false;
    }

    // Resolve the most-specific default override or reabstraction across
    // ordinary (non-generic) cross-assembly interface DAGs.
    ImportedDefaultBody plain_default_target(InstanceImports& imports, const Method& declaration,
                                             uint32_t receiver, const View& actual) {
        std::vector<const View*> queue;
        std::set<const View*> visited;
        const auto add_node = [&](const View* view) {
            if (visited.insert(view).second) {
                if (visited.size() > 256) invalid("imported default interface limit", 7);
                queue.push_back(view);
            }
        };
        add_node(&actual);
        for (auto owner = receiver; owner && types.count(owner); owner = imports.module_.classes.at(owner).base) {
            if (unresolved.count(owner)) invalid("unsupported imported default branch");
            const auto rows = declared_faces.find(owner);
            if (rows == declared_faces.end()) continue;
            for (const auto* branch : rows->second) {
                if (branch->type.kind == Element::Class) {
                    add_node(branch);
                } else if (implements_interfaces(*branch->source, branch->definition)) {
                    invalid("unsupported generic branch on ordinary interface default");
                }
            }
        }
        std::map<const View*, std::vector<const View*>> edges;
        for (size_t i = 0; i < queue.size(); ++i) {
            const auto* node = queue[i];
            const auto& parents = plain_parents(*node);
            if (plain_unresolved.count(node)) invalid("unsupported imported default branch");
            for (const auto* parent : parents) {
                add_node(parent);
                edges[node].push_back(parent);
            }
        }
        const auto same_blob = [](const Module& left_mod, const Method& left,
                                  const Module& right_mod, const Method& right) {
            return left.signature_size == right.signature_size &&
                   std::equal(left_mod.image.bytes.data() + left.signature_offset,
                              left_mod.image.bytes.data() + left.signature_offset + left.signature_size,
                              right_mod.image.bytes.data() + right.signature_offset);
        };
        std::map<const View*, const Method*> candidates;
        for (const auto* node : queue) {
            const auto& source = *node->source;
            const auto& tables = source.tables;
            for (const auto row : raw_methods(source, node->definition)) {
                charge_members(budget, 0, 1);
                const auto body_id = tables.get(25, row, 1);
                const auto decl_id = tables.get(25, row, 2);
                if (body_id & 1u) invalid("unsupported imported interface MethodImpl form");
                const auto body_rid = body_id >> 1;
                if (!body_rid || body_rid > source.image.methods.size())
                    invalid("invalid imported interface MethodImpl body", 3);
                const auto& body = source.image.methods.at(body_rid - 1);
                if (!(decl_id & 1u)) {
                    const auto decl_rid = decl_id >> 1;
                    if (&source != actual.source || (0x06000000u | decl_rid) != declaration.token) continue;
                } else {
                    const auto member_rid = decl_id >> 1;
                    if (!member_rid || member_rid > tables.count(10))
                        invalid("invalid imported interface MethodImpl declaration", 3);
                    const auto parent = tables.get(10, member_rid, 0);
                    if ((parent & 7u) != 1) continue;
                    const auto* target_view = named(source, 0x01000000u | (parent >> 3));
                    if (target_view != &actual) continue;
                    if (tables.string(tables.get(10, member_rid, 1)) != declaration.name ||
                        !same_signature(source, 0x0a000000u | member_rid, *actual.source,
                                        declaration.token & rid_mask, 6))
                        continue;
                }
                if (node == &actual || !plain_inherits(*node, actual))
                    invalid("undeclared imported interface MethodImpl", 3);
                if (source.owners.at(body.token) != node->definition)
                    invalid("wrong imported interface MethodImpl owner", 3);
                const bool is_abstract = (body.flags & 0x400u) != 0;
                if ((body.flags & 0x2177u) != 0x61u || (body.impl_flags & 0x27u) ||
                    body.calling_convention != 0x20 ||
                    (is_abstract ? (body.rva || body.il_size) : (!body.rva || !body.il_size)) ||
                    !same_blob(source, body, *actual.source, declaration))
                    invalid("invalid imported interface MethodImpl body", 3);
                if (!candidates.emplace(node, &body).second)
                    invalid("duplicate imported interface MethodImpl", 3);
            }
        }
        struct TopoNode {
            size_t children = 0;
            bool hidden = false;
        };
        std::map<const View*, TopoNode> topo;
        for (const auto* node : queue) topo.try_emplace(node);
        for (const auto& [child, parents] : edges) {
            for (const auto* parent : parents) ++topo[parent].children;
        }
        std::vector<const View*> ready;
        for (const auto& [node, state] : topo) {
            if (!state.children) ready.push_back(node);
        }
        const View* selected_owner = nullptr;
        const Method* selected_body = nullptr;
        bool ambiguous = false;
        for (size_t i = 0; i < ready.size(); ++i) {
            const auto* child = ready[i];
            const auto found = candidates.find(child);
            const bool hidden = topo.at(child).hidden;
            if (!hidden && found != candidates.end()) {
                if (selected_body) ambiguous = true;
                selected_owner = child;
                selected_body = found->second;
            }
            const auto out = edges.find(child);
            if (out != edges.end()) {
                for (const auto* parent : out->second) {
                    auto& state = topo.at(parent);
                    state.hidden |= hidden || found != candidates.end();
                    if (!--state.children) ready.push_back(parent);
                }
            }
        }
        if (ready.size() != topo.size()) invalid("cyclic imported interface inheritance", 3);
        if (ambiguous) return {nullptr, ambiguous_target};
        if (selected_body) {
            if (selected_body->flags & 0x400u) return {nullptr, missing_target};
            return {selected_owner->source, selected_body->token};
        }
        if (declaration.flags & 0x400u) invalid("missing imported interface implementation", 3);
        return {actual.source, declaration.token};
    }

    uint32_t plain_default_body(InstanceImports& imports, uint32_t face, const Method& declaration,
                                uint32_t receiver, const View& actual, const Signature& signature) {
        const auto target = plain_default_target(imports, declaration, receiver, actual);
        const auto token = target.method;
        if (dispatch_fault(token)) return token;
        const auto& source = *target.source;
        if (&source == &imports.module_) {
            imports.local_targets_.push_back(token);
            return token;
        }
        const auto key_pair = std::make_pair(&source, token);
        auto& ids = plain_default_ids[face];
        const auto existing = ids.find(key_pair);
        if (existing != ids.end()) return existing->second;
        if (imports.bindings_.methods_.size() >= 1024) invalid("imported default method limit", 7);
        const auto id = ++imports.next_call_;
        if (id >> 24 != 0xe4) invalid("imported default method limit", 7);
        const auto& method_def = source.image.methods.at((token & rid_mask) - 1);
        const auto owner = source.owners.at(token);
        const auto* owner_view = intern_plain(source, owner);
        if (!owner_view) invalid("unsupported imported default owner");
        auto& foreign = plain_defaults[face][key_pair];
        foreign.module = &source;
        foreign.scope.image = &source.image;
        foreign.closed_owner = 0;
        foreign.types.emplace(owner, face);
        foreign.methods.emplace(token, id);
        auto& body = foreign.scope.methods[token];
        body.method = &method_def;
        body.owner = owner;
        body.owner_instance = 0;
        std::vector<uint8_t> raw;
        body.signature = substitute(method_def, *owner_view, raw);
        if (body.signature.result != signature.result || body.signature.parameters != signature.parameters)
            invalid("imported default body signature mismatch", 3);
        if (!imports.bindings_.methods_.emplace(id, InstanceBindings::Definition{&method_def, &source.image}).second)
            invalid("duplicate imported default body", 3);
        ids.emplace(key_pair, id);
        imports.queue_.emplace_back(&foreign, token);
        return id;
    }

    // Class mappings and overrides win. For receivers without one, retain
    // every closed interface on the path, including branches added by a child.
    uint32_t default_body(InstanceImports& imports, uint32_t operand, uint32_t face, const Method& declaration,
                          uint32_t receiver, const View& actual, const Signature& signature,
                          const std::vector<Type>& arguments) {
        if (actual.type.kind == Element::Class)
            return plain_default_body(imports, face, declaration, receiver, actual, signature);
        std::vector<ImportedDefaultFace> faces;
        std::set<const Module*> sources;
        const auto append = [&](const View& view) {
            if (faces.size() >= 256) invalid("imported default interface limit", 7);
            for (size_t i = 1; i < view.type.children.size(); ++i) {
                if (view.type.children[i].kind == Element::Class)
                    invalid("unsupported named default interface argument");
            }
            if (sources.insert(view.source).second) {
                register_scope(*view.source);
                charge_members(budget, 0, view.source->tables.count(9));
                charge_members(budget, 0, view.source->tables.count(25));
            }
            faces.push_back({*view.source, view.definition, view.type});
        };
        append(actual);
        for (auto owner = receiver; owner && types.count(owner); owner = imports.module_.classes.at(owner).base) {
            if (unresolved.count(owner)) invalid("unsupported imported default branch");
            const auto rows = declared_faces.find(owner);
            if (rows == declared_faces.end()) continue;
            for (const auto* branch : rows->second) {
                if (branch != &actual && branch->type.kind != Element::Class) append(*branch);
            }
        }
        std::vector<Type> declaring;
        const auto target = imported_default_target(links(*actual.source), *actual.source, declaration.token,
                                                     faces, arguments, declaring);
        const auto token = target.method;
        if (dispatch_fault(token)) return token;
        const auto& source = *target.source;
        const auto& method_def = source.image.methods.at((token & rid_mask) - 1);
        const auto owner = source.owners.at(token);
        if (!arguments.empty() && imports.profile(source, token) != imports.profile(*actual.source, declaration.token))
            invalid("generic default constraint mismatch", 3);

        // Keep private explicit implementations in their defining image.
        // Distinct declaring arguments sharing a body require distinct frames.
        auto& bucket = defaults[operand];
        for (const auto& item : bucket) {
            const auto& existing = item.second;
            if (existing.module == &source && existing.declaring == declaring && existing.methods.count(token))
                return item.first;
        }
        if ((operand & rid_mask) > imported_member_mask || bucket.size() >= default_body_mask ||
            imports.bindings_.methods_.size() >= 1024)
            invalid("imported default method limit", 7);
        const auto id = default_method_tag | ((operand & rid_mask) << 12) |
                        (arguments.empty() ? 0u : default_generic_bit) |
                        (static_cast<uint32_t>(bucket.size()) + 1);
        auto& foreign = bucket[id];
        foreign.module = &source;
        foreign.scope.image = &source.image;
        foreign.closed_owner = owner;
        foreign.types.emplace(owner, face);
        foreign.methods.emplace(token, id);
        foreign.declaring = std::move(declaring);
        foreign.projected_argument = foreign.single_argument();
        auto& body = foreign.scope.methods[token];
        body.method = &method_def;
        body.owner = owner;
        body.owner_instance = 1;
        body.declaring_arguments = foreign.declaring;
        body.method_arguments = arguments;
        auto& identity = foreign.scope.closed_owners[1].identity;
        identity.push_back(owner);
        View closed{&source, owner, &source, {}};
        closed.type.children.emplace_back();
        for (const auto type : foreign.declaring) {
            identity.push_back((static_cast<uint64_t>(type.kind) << 32) | type.token);
            closed.type.children.push_back(generic_argument_node(source, type));
        }
        std::vector<uint8_t> raw;
        body.signature = substitute_arguments(method_def, closed, raw, arguments);
        if (body.signature.result != signature.result || body.signature.parameters != signature.parameters)
            invalid("imported default body signature mismatch", 3);
        if (!imports.bindings_.methods_.emplace(id, InstanceBindings::Definition{&method_def, &source.image}).second)
            invalid("duplicate imported default body", 3);
        imports.queue_.emplace_back(&foreign, token);
        return id;
    }

    // Top-down ECMA-335 class slot walk for ordinary cross-assembly contracts.
    // Preserves inherited explicit mappings when a descendant repeats the
    // interface without supplying its own matching virtual method.
    Definition select_plain(InstanceImports& imports, const Method& declaration, uint32_t receiver,
                            const View& actual, Signature& concrete) {
        const auto& caller = imports.module_;
        std::vector<uint8_t> raw;
        concrete = substitute(declaration, actual, raw);
        std::vector<std::pair<uint32_t, Definition>> path;
        for (auto owner = receiver; owner && types.count(owner); owner = caller.classes.at(owner).base) {
            if (path.size() == 64) invalid("imported interface hierarchy limit", 7);
            path.emplace_back(owner, types.at(owner));
        }
        const Method* nearest = nullptr;
        const Method* target = nullptr;
        const Method* implicit_m = nullptr;
        Definition target_def{};
        Definition implicit_def{};
        for (auto item = path.rbegin(); item != path.rend(); ++item) {
            const auto owner_key = item->first;
            const auto& type = item->second;
            const auto& source = *type.source;
            const auto first = source.tables.get(2, type.token & rid_mask, 5);
            const auto end = end_row(source, type.token, 6);
            charge_members(budget, first, end);
            const Method* candidate = nullptr;
            for (auto row = first; row < end; ++row) {
                const auto& m = source.image.methods.at(row - 1);
                if (m.name != declaration.name || m.signature_size != raw.size() ||
                    !std::equal(raw.begin(), raw.end(), source.image.bytes.data() + m.signature_offset))
                    continue;
                if (candidate) invalid("ambiguous imported interface body", 3);
                candidate = &m;
            }
            if (candidate) {
                const auto flags = candidate->flags;
                if (!(flags & 0x40u)) {
                    if (flags & 0x520u) invalid("invalid nonvirtual interface candidate", 3);
                } else {
                    if ((flags & 0x10u) || candidate->calling_convention != 0x20 ||
                        (candidate->impl_flags & 0x27u) || (flags & 0x2000u))
                        invalid("unsupported virtual interface candidate");
                    if (flags & 0x400u) {
                        if ((flags & 0x20u) || candidate->rva || candidate->il_size ||
                            !source.classes.at(type.token).abstract)
                            invalid("invalid abstract interface candidate", 3);
                    } else if (!candidate->il_size) {
                        invalid("missing virtual interface body");
                    }
                    const auto access = flags & 7u;
                    const bool separate = access >= 2 && access < 6;
                    if (!(flags & 0x100u)) {
                        if (!nearest) invalid("no local virtual slot for interface override");
                        if (nearest->flags & 0x20u) invalid("override of final method", 3);
                        if (access != 6 && (!separate || (nearest->flags & 7u) != access))
                            invalid("reduced override visibility", 3);
                        if (target == nearest) {
                            target = candidate;
                            target_def = {&source, candidate->token};
                        }
                    } else if (access != 6 && !separate) {
                        invalid("non-public virtual slot");
                    }
                    nearest = candidate;
                    if (access == 6) {
                        implicit_m = candidate;
                        implicit_def = {&source, candidate->token};
                    }
                }
            }
            if (mappings.count(owner_key)) {
                if (const auto* body = explicit_body(owner_key, actual, &declaration)) {
                    target = body;
                    target_def = {&source, body->token};
                    continue;
                }
            }
            if (declares_plain(owner_key, actual) && implicit_m &&
                (!target || (implicit_def.source == &source && source.owners.at(implicit_m->token) == type.token))) {
                target = implicit_m;
                target_def = implicit_def;
            }
        }
        if (!target) return {};
        if (target->flags & 0x400u) invalid("abstract interface implementation", 3);
        return target_def;
    }

    Definition select(InstanceImports& imports, const Method& declaration, uint32_t receiver, const Choice& choice,
                      Signature& concrete, Type argument) {
        if (choice.actual->type.kind == Element::Class)
            return select_plain(imports, declaration, receiver, *choice.actual, concrete);
        const auto& caller = imports.module_;
        std::vector<uint8_t> raw;
        concrete = substitute(declaration, *choice.actual, raw, argument);
        const bool generic = argument != Type{};
        const bool named_arg = concrete.result.token || std::any_of(concrete.parameters.begin(), concrete.parameters.end(),
            [](Type arg) { return arg.token != 0; });
        std::vector<Definition> path;
        const Method* initial = nullptr;
        const Module* declaration_scope = nullptr;
        bool search = false;
        for (auto owner = receiver; owner && types.count(owner); owner = caller.classes.at(owner).base) {
            if (path.size() == 64) invalid("imported interface hierarchy limit", 7);
            if (generic && mappings.count(owner)) {
                // A class may explicitly implement another slot while this
                // generic slot still inherits an interface implementation.
                const auto& table = types.at(owner).source->tables;
                for (const auto row : mappings.at(owner)) {
                    charge_members(budget, 0, 1);
                    const auto reference = table.get(25, row, 2);
                    if (!(reference & 1u) || table.string(table.get(10, reference >> 1, 1)) == declaration.name)
                        invalid("unsupported generic interface MethodImpl");
                }
            }
            // A child can introduce another interface branch without
            // replacing the class mapping. A closer implicit reimplementation
            // wins over an older private MethodImpl for the same contract.
            if (!generic && mappings.count(owner)) {
                if (const auto* body = explicit_body(owner, *choice.actual, &declaration)) {
                    if (!initial) return {types.at(owner).source, body->token};
                }
            }
            const auto type = types.at(owner);
            path.push_back(type);
            if (owner == choice.owner) search = true;
            if (!search || initial) continue;
            const auto& source = *type.source;
            const auto first = source.tables.get(2, type.token & rid_mask, 5);
            const auto end = end_row(source, type.token, 6);
            charge_members(budget, first, end);
            for (auto row = first; row < end; ++row) {
                const auto& candidate = source.image.methods.at(row - 1);
                if (candidate.name != declaration.name || candidate.signature_size != raw.size() ||
                    !std::equal(raw.begin(), raw.end(), source.image.bytes.data() + candidate.signature_offset))
                    continue;
                if ((candidate.flags & 7u) != 6) continue;
                if (initial) invalid("ambiguous imported interface body", 3);
                if ((candidate.flags & 0x50u) != 0x40u) invalid("expected virtual interface implementation", 3);
                if (named_arg && &source != choice.actual->scope)
                    invalid("unsupported inherited interface class signature");
                initial = &candidate;
                declaration_scope = &source;
            }
        }
        if (!initial) return {};

        // The interface map names a class slot. A derived override can
        // replace its body, while an unrelated newslot must leave it alone.
        InstanceSlot current;
        Definition chosen{};
        for (auto item = path.rbegin(); item != path.rend(); ++item) {
            const auto& source = *item->source;
            charge_members(budget, source.tables.get(2, item->token & rid_mask, 5), end_row(source, item->token, 6));
            const auto* prior = current.target;
            // Cross-image comparison of named parameters requires a
            // projection of each override. Do not compare raw RIDs there.
            if (named_arg && &source != declaration_scope)
                invalid("unsupported cross-image class signature override");
            advance_instance_slot(source, item->token, declaration_scope->image, *initial, current);
            if (current.target != prior) {
                if (generic && imports.profile(source, current.target->token) !=
                                   imports.profile(*choice.actual->source, declaration.token))
                    invalid("generic interface constraint mismatch", 3);
                chosen = {&source, current.target->token};
            }
        }
        if (!current.target || (current.target->flags & 0x400u)) invalid("abstract interface implementation", 3);
        return chosen;
    }

    const std::map<uint32_t, Choice>& receivers_for_plain(const Module& caller, const View& target) {
        const auto [entry, added] = plain_receivers.try_emplace(&target);
        if (!added) return entry->second;
        for (const auto& type : types) {
            const auto& cls = caller.classes.at(type.first);
            if (!cls.instance_supported || cls.abstract) continue;
            uint32_t owner = type.first;
            for (size_t depth = 0; owner && types.count(owner); ++depth) {
                if (depth == 64) invalid("imported interface hierarchy limit", 7);
                if (declares_plain(owner, target)) {
                    entry->second.emplace(type.first, Choice{&target, owner});
                    break;
                }
                owner = caller.classes.at(owner).base;
            }
        }
        return entry->second;
    }

    void bind_plain_targets(InstanceImports& imports, Plan& plan, uint32_t site_operand, uint32_t face,
                            const View& view, const Method& declaration) {
        auto& targets = plan.overrides[site_operand];
        const auto& concrete_receivers = receivers_for_plain(imports.module_, view);
        for (const auto& receiver : concrete_receivers) {
            Signature concrete;
            auto chosen = select_plain(imports, declaration, receiver.first, view, concrete);
            uint32_t implementation;
            if (!chosen.source) {
                implementation = plain_default_body(imports, face, declaration, receiver.first, view, concrete);
            } else if (chosen.source == &imports.module_) {
                imports.local_targets_.push_back(chosen.token);
                implementation = chosen.token;
            } else {
                auto& image_scope = imports.images_.at(chosen.source);
                implementation = imports.bind_method(image_scope, chosen.token, false, false, &concrete);
            }
            targets.emplace(receiver.first, implementation);
        }
        if (targets.empty()) invalid("no compatible imported interface receiver", 3);
    }

    // Bind a callvirt inside a foreign ordinary default body targeting a
    // method on this interface or one of its ordinary base interfaces.
    void default_interface_call(InstanceImports& imports, Foreign& foreign, Function& fn, Plan& plan,
                                const Instruction& ins) {
        if (foreign.scope.calls.count(ins.operand)) return;
        const auto& source = *foreign.module;
        const auto* current_view = intern_plain(source, fn.owner);
        if (!current_view) invalid("unsupported imported default owner");
        const View* target_view = nullptr;
        const Method* target_decl = nullptr;
        if (ins.operand >> 24 == 6) {
            const auto rid = ins.operand & rid_mask;
            if (!rid || rid > source.image.methods.size()) invalid("invalid imported default target", 3);
            const auto iface = source.owners.at(ins.operand);
            target_view = intern_plain(source, iface);
            if (!target_view) invalid("unsupported imported interface default call");
            target_decl = &source.image.methods.at(rid - 1);
            check_declaration(*target_decl, false);
        } else if (ins.operand >> 24 == 10) {
            const auto rid = ins.operand & rid_mask;
            if (!rid || rid > source.tables.count(10)) invalid("invalid imported default target", 3);
            const auto parent = source.tables.get(10, rid, 0);
            if ((parent & 7u) != 1) invalid("unsupported imported interface default call");
            target_view = named(source, 0x01000000u | (parent >> 3));
            if (!target_view) invalid("unsupported imported interface default call");
            target_decl = &method(source, ins.operand, *target_view, false);
        } else {
            invalid("unsupported imported interface default call");
        }
        if (!plain_inherits(*current_view, *target_view))
            invalid("unrelated imported interface default call", 3);
        std::vector<uint8_t> raw;
        auto target_sig = substitute(*target_decl, *target_view, raw);
        if (imports.bindings_.methods_.size() >= 1024) invalid("imported method limit", 7);
        const auto decl_key = ++imports.next_call_;
        const auto site_key = ++imports.next_call_;
        if (decl_key >> 24 != 0xe4 || site_key >> 24 != 0xe4) invalid("imported method key limit", 7);
        const auto source_owner_tok = target_view->source == &source ? target_view->definition : fn.owner;
        Call site{std::move(target_sig), {Kind::Object, source_owner_tok}, decl_key};
        if (!imports.bindings_.methods_.emplace(decl_key,
                InstanceBindings::Definition{target_decl, &target_view->source->image}).second)
            invalid("conflicting imported interface declaration", 3);
        imports.bindings_.abstract_.emplace(decl_key, site);
        foreign.scope.calls.emplace(ins.operand, std::move(site));
        foreign.scope.overrides.try_emplace(ins.operand);
        foreign.calls.emplace(ins.operand, site_key);
        const auto projected_face = foreign.types.at(fn.owner);
        bind_plain_targets(imports, plan, site_key, projected_face, *target_view, *target_decl);
    }
};

void InstanceImports::index_contracts(ManagedCalls& dependencies) {
    if (!contracts_) contracts_ = std::make_shared<Contracts>(dependencies, member_budget_);
    contracts_->index(*this);
    const auto linked = contracts_->links(module_);
    dynamic_variance::index(module_, &linked);
    if (contracts_->requested.empty() && contracts_->faults.empty() &&
        contracts_->linked_owners.empty() && contracts_->nested_owners.empty())
        contracts_.reset();
}

void InstanceImports::check_contract_fault(uint32_t spec) const {
    if (!contracts_) return;
    const auto fault = contracts_->faults.find(spec);
    if (fault != contracts_->faults.end()) throw fault->second;
}

bool InstanceImports::interface_call(Plan& plan, const Instruction& ins, uint32_t member,
                                     const std::vector<Type>& arguments, uint32_t original_spec) {
    if (member >> 24 != 10) return false;
    const auto parent = module_.tables.get(10, member & rid_mask, 0);
    const bool is_named = (parent & 7u) == 1;
    if (is_named ? !arguments.empty() : (parent & 7u) != 4) return false;
    const auto face = (is_named ? 0x01000000u : 0x1b000000u) | (parent >> 3);
    const auto fault = contracts_->faults.find(face);
    if (fault != contracts_->faults.end()) throw fault->second;
    const auto view = contracts_->requested.find(face);
    if (view == contracts_->requested.end()) return false;
    if (ins.op != 0x6f && ins.op != 0xfe07) invalid("direct imported interface call", 3);
    if (is_named && ins.op == 0xfe07) invalid("unsupported imported interface delegate");
    if (ins.tail || ins.constraint) invalid("unsupported imported interface prefix");
    if (plan.calls.count(ins.operand)) return true;
    const bool generic = !arguments.empty();
    const auto projected = contracts_->projected.find(face);
    const auto& ordinary_receivers = contracts_->receivers[face];
    if (arguments.size() > 1 && (!ordinary_receivers.empty() || projected == contracts_->projected.end()))
        invalid("unsupported imported method argument");
    const auto& declaration = contracts_->method(module_, member, *view->second, generic);
    if (generic) {
        const auto& source = *view->second->source;
        const auto& type = view->second->type;
        // The declaring interface can itself inherit a closed interface
        // from another dependency. Check its complete closure even when
        // no concrete receiver will contribute a default body.
        metadata::generic_detail::PendingCall pending{};
        pending.call.method_token = declaration.token;
        pending.call.declaring_arguments.assign(type.children.begin() + 1, type.children.end());
        for (const auto& node : pending.call.declaring_arguments) {
            if (!Contracts::scalar_argument(node.kind))
                invalid("unsupported imported generic interface argument");
        }
        profile(source, declaration.token);
        for (const auto value : arguments) pending.call.arguments.push_back(generic_argument_node(source, value));
        const auto linked = contracts_->links(source);
        metadata::generic_detail::validate_target(source.pe, source.tables, pending, &linked);
    }
    std::vector<uint8_t> raw;
    auto signature = Contracts::substitute_arguments(declaration, *view->second, raw, arguments);
    // The original MemberRef or MethodSpec identifies the requested
    // closure even when two sites name the same open MethodDef.
    if (bindings_.methods_.size() >= 1024) invalid("imported method limit", 7);
    // Keep virtual interface declarations outside the remote static
    // default-method range and the closed-owner method/field ranges.
    const auto key = (ins.operand >> 24) == 0xe4
        ? (0xee800000u | (ins.operand & 0x7fffffu))
        : ((generic ? 0xee000000u : 0xeb000000u) | (ins.operand & rid_mask));
    const auto& image = view->second->source->image;
    if (plan.methods.count(key) ||
        !bindings_.methods_.emplace(key, InstanceBindings::Definition{&declaration, &image}).second)
        invalid("conflicting imported interface declaration", 3);
    Call site{std::move(signature), {Kind::Object, face}, key};
    if (generic) {
        site.id = original_spec ? original_spec : ins.operand;
        bindings_.specifications_.emplace(ins.operand, site);
    }
    bindings_.abstract_.emplace(key, site);
    plan.calls.emplace(ins.operand, std::move(site));
    auto& targets = plan.overrides[ins.operand];
    bool any_receiver = false;
    if (projected != contracts_->projected.end()) {
        if (!generic) invalid("unsupported non-generic constructed interface slot");
        for (const auto& entry : projected->second) {
            auto& foreign = instances_.at(entry.first);
            const auto& projection = entry.second;
            const auto& body = contracts_->closed_slot(*this, *projection.actual, declaration, foreign,
                                                       projection.formals);
            const auto implementation = bind_closed_generic(foreign, body, arguments);
            const auto& concrete = foreign.scope.methods.at(implementation).signature;
            const auto expected = Contracts::substitute_arguments(declaration, *projection.actual, raw, arguments);
            if (concrete.result != expected.result || concrete.parameters != expected.parameters)
                invalid("unexpected constructed interface signature", 3);
            const auto before = generic_overrides_.size();
            const auto before_targets = targets.size();
            closed_overrides(plan, ins.operand, foreign, implementation, body, arguments);
            if (generic_overrides_.size() != before || targets.size() != before_targets) any_receiver = true;
        }
    }
    const auto argument = generic ? arguments.front() : Type{};
    for (const auto& receiver : ordinary_receivers) {
        Signature concrete;
        auto chosen = contracts_->select(*this, declaration, receiver.first, receiver.second, concrete, argument);
        uint32_t implementation;
        if (!chosen.source) {
            implementation = contracts_->default_body(*this, original_spec ? original_spec : ins.operand, face,
                                                       declaration, receiver.first,
                                                       *receiver.second.actual, concrete, arguments);
        } else if (chosen.source == &module_) {
            if (generic) {
                const auto& body = module_.image.methods.at((chosen.token & rid_mask) - 1);
                if (!valid_constructed_override(body)) invalid("unsupported caller generic interface body");
                metadata::validate_generic_constraints(module_.pe, module_.tables, chosen.token,
                                                       {generic_argument_node(module_, argument)});
                generic_overrides_.push_back({ins.operand, receiver.first, chosen.token, {argument},
                                              std::move(concrete)});
                any_receiver = true;
                continue;
            }
            local_targets_.push_back(chosen.token);
            implementation = chosen.token;
        } else {
            auto& image_scope = images_.at(chosen.source);
            if (generic) {
                implementation = bind_generic(image_scope, chosen.token, argument);
                const auto& body = image_scope.scope.methods.at(implementation).signature;
                if (body.result != concrete.result || body.parameters != concrete.parameters)
                    invalid("unexpected imported generic interface body", 3);
            } else {
                implementation = bind_method(image_scope, chosen.token, false, false, &concrete);
            }
        }
        targets.emplace(receiver.first, implementation);
        any_receiver = true;
    }
    if (!any_receiver) invalid("no compatible imported interface receiver", 3);
    return true;
}
