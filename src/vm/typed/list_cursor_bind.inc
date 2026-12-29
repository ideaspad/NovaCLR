bool ManagedCalls::list_cursor_images(uint32_t constraint) const {
    const auto registered = [&](std::string_view name) {
        return std::any_of(images_.begin(), images_.end(), [&](const Image* image) {
            return image->assembly_name == name;
        });
    };
    return registered("System.Private.CoreLib") && registered("System.Collections") &&
           (!constraint || registered("System.Runtime"));
}

// Bind only after the caller has identified the complete raw List<T> or
// nested Enumerator signature. The IDisposable MemberRef can also be used
// with unrelated constraints, so its key includes the actual TypeSpec.
size_t ManagedCalls::bind_list_cursor(const typed::Module& source, const typed::Function& caller,
                                      const typed::Call& call, uint32_t constraint) {
    if (!typed::LinkedListCursor::accepts(call)) return 0;
    if (!list_cursor_images(constraint)) return 0;
    typed::Call original;
    if (!caller.method || !typed::bind_imported_list_cursor(source, caller, call.method, constraint, original) ||
        original.id != call.id || original.owner != call.owner || !typed::LinkedListCursor::accepts(original)) {
        throw ParseError{5, 0, "invalid list cursor call"};
    }
    if (!index_) index_ = std::make_unique<Index>(images_);
    auto& index = *index_;
    const auto& from = *index.by_image.at(&source.image);
    const auto scope = from.signatures().method_scope(caller.method->token);
    const auto type = constraint ? constraint :
        0x1b000000u | (from.tables.get(10, call.method & 0xffffffu, 0) >> 3);
    const auto owner = metadata::read_type_spec(from.pe, from.tables, type, scope);
    const auto& parts = owner.type.children;
    if (owner.type.kind != metadata::ElementType::GenericInst || parts.size() != 2 ||
        parts.front().type_token >> 24 != 1) throw ParseError{5, 0, "invalid list cursor TypeSpec"};
    const auto path = metadata::read_reference_path(from.tables, parts.front().type_token);
    const auto target = index.catalog.resolve(from.index, path.assembly_ref, path.type);
    const auto& core = *index.modules.at(target.module);
    const auto list = index.catalog.resolve(from.index, path.assembly_ref, "System.Collections.Generic.List`1");
    if (core.identity != core_identity || core.module_init || target.module != list.module) {
        throw ParseError{4, 0, "wrong list cursor definition"};
    }
    const auto resolved = metadata::resolve_method_identity(from.signatures(), call.method,
                                                            core.signatures(), index.catalog, scope);
    if (resolved.member_token != call.method || resolved.target_mvid != core.image.mvid ||
        resolved.referenced_module != core.index || resolved.declaring_module != core.index ||
        resolved.referenced_type != resolved.declaring_type) {
        throw ParseError{4, 0, "wrong list cursor declaration"};
    }
    if (!index.list_cursor) {
        index.list_cursor.reset(new typed::LinkedListCursor(core.view(), 0x02000000u | list.type_rid,
                                                            index.catalog));
    }
    const auto& graph = *index.list_cursor;
    const auto& method = graph.entry(call.id);
    const auto& module = core.view();
    const auto definition = module.owners.at(method.token);
    if (&graph.image() != &core.image || definition != (0x02000000u | target.type_rid) ||
        core.needs_init(method)) throw ParseError{4, 0, "wrong concrete list cursor"};
    if (constraint) {
        const auto& interfaces = module.classes.at(definition).interfaces;
        const auto& slot = core.image.methods.at((resolved.method_token & 0xffffffu) - 1);
        if (slot.type != "System.IDisposable" || slot.name != "Dispose" || slot.flags != 0x5c6 ||
            slot.parameter_count || slot.calling_convention != 0x20 ||
            std::find(interfaces.begin(), interfaces.end(), resolved.declaring_type) == interfaces.end()) {
            throw ParseError{5, 0, "wrong constrained list cursor interface"};
        }
        // The selected public final slot is implicit. Do not bypass an
        // explicit MethodImpl when the implementation package changes.
        for (uint32_t row = 1; row <= core.tables.count(25); ++row) {
            if (core.tables.get(25, row, 0) == target.type_rid &&
                core.tables.get(25, row, 2) == ((slot.token & 0xffffffu) << 1)) {
                throw ParseError{5, 0, "explicit list cursor disposal"};
            }
        }
    } else if (resolved.declaring_type != definition || resolved.method_token != method.token) {
        throw ParseError{4, 0, "wrong list cursor method"};
    }
    const auto inserted = index.cursor_sites.emplace(std::make_tuple(&source.image, call.method, constraint), &method);
    if (inserted.first->second != &method) throw ParseError{4, 0, "ambiguous list cursor site"};
    return graph.bytes();
}

const typed::LinkedListCursor* ManagedCalls::list_cursor(const Image& source, const typed::Call& call,
                                                        uint32_t constraint) const {
    if (!typed::LinkedListCursor::accepts(call)) return nullptr;
    if (index_ && index_->list_cursor) {
        const auto site = index_->cursor_sites.find({&source, call.method, constraint});
        if (site != index_->cursor_sites.end()) {
            if (site->second != &index_->list_cursor->entry(call.id))
                throw ir::Error{3, call.method, 0, "inconsistent list cursor site", &source};
            return index_->list_cursor.get();
        }
    }
    if (list_cursor_images(constraint))
        throw ir::Error{3, call.method, 0, "unbound list cursor site", &source};
    return nullptr;
}
