// Included in namespace novaclr::vm after ManagedCalls::Index is complete.
const typed::LinkedListSpan* ManagedCalls::list_span(const Image& source, uint32_t token) const {
    if (!index_ || !index_->list_projection) return nullptr;
    const auto found = index_->span_sites.find(&source);
    return found != index_->span_sites.end() && found->second.count(token)
        ? index_->list_projection.get() : nullptr;
}

const typed::LinkedListSpan* ManagedCalls::bind_list_span(const typed::Module& source, uint32_t token) {
    const auto& t = source.tables;
    const auto row = token & 0xffffffu;
    if (token >> 24 != 43 || !row || row > t.count(43)) return nullptr;
    const auto parent = t.get(43, row, 0);
    const auto member = parent >> 1;
    if (!(parent & 1) || !member || member > t.count(10) ||
        t.string(t.get(10, member, 1)) != "AsSpan") return nullptr;
    const auto owner = t.get(10, member, 0);
    constexpr auto interop =
        "System.Runtime.InteropServices, Version=10.0.0.0, Culture=neutral, PublicKeyToken=b03f5f7f11d50a3a, Flags=0";
    if ((owner & 7) != 1 || !typed::assembly_type_ref(source, owner >> 3, "CollectionsMarshal",
                                                     "System.Runtime.InteropServices", interop)) return nullptr;
    uint32_t list = 0;
    typed::Shape sig(source, t.blob(t.get(10, member, 2)));
    if (!typed::Shape(source, t.blob(t.get(43, row, 1))).end({0x0a, 1, 8}) ||
        !sig.take({0x10, 1, 1, 0x15, 0x11}) || !sig.runtime("Span`1") ||
        !sig.take({1, 0x1e, 0, 0x15, 0x12}) || !sig.type_ref(list) ||
        !typed::list_type_ref(source, list, false) || !sig.end({1, 0x1e, 0}))
        throw ParseError{5, 0, "unsupported CollectionsMarshal.AsSpan signature"};
    if (&source.pe.bytes() != &source.image.bytes)
        throw ParseError{3, 0, "foreign CollectionsMarshal.AsSpan source"};
    if (const auto* cached = list_span(source.image, token)) return cached;
    if (!index_) index_ = std::make_unique<Index>(images_);
    auto& idx = *index_;
    if (!idx.by_image.count(&source.image)) throw ParseError{3, 0, "unregistered list span source"};
    const auto& from = *idx.by_image.at(&source.image);
    const auto owner_type = idx.catalog.resolve(interop, "System.Runtime.InteropServices.CollectionsMarshal");
    const auto& core = *idx.modules.at(owner_type.module);
    if (core.identity != core_identity || core.module_init)
        throw ParseError{4, 0, "invalid AsSpan dependency"};
    const auto closed = metadata::close_method_hierarchy(from.pe, from.tables, token,
        core.pe, core.tables, {}, {}, idx.catalog);
    if (closed.origin.token != token || closed.origin.mvid != from.image.mvid ||
        closed.target_mvid != core.image.mvid || closed.target_assembly != core.image.assembly_identity ||
        closed.hierarchy.size() != 1 || closed.declaring_module != owner_type.module ||
        closed.declaring_type != (0x02000000u | owner_type.type_rid) ||
        !closed.declaring_arguments.empty() || closed_tags(closed.arguments) != Tags{8})
        throw ParseError{4, 0, "invalid AsSpan closure"};
    const auto& method = core.image.methods.at((closed.method_token & 0xffffffu) - 1);
    if (method.token != closed.method_token || core.needs_init(method))
        throw ParseError{5, 0, "invalid list span entry"};
    if (!idx.list_projection) {
        const typed::LinkedTarget target{&core.image, &method, {{}, {8}}};
        idx.list_projection = std::make_unique<typed::LinkedListSpan>(core.view(), target);
    }
    if (&idx.list_projection->target() != &method) throw ParseError{4, 0, "different span target"};
    idx.span_sites[&source.image].insert(token);
    return idx.list_projection.get();
}
