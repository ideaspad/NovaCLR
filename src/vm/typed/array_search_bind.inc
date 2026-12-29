// Close each graph over its exact MethodSpec argument. The registered
// searches cover integral and floating slots. Reversal also covers strings.
const typed::LinkedListItem* ManagedCalls::bind_array_search(const typed::Module& source, uint32_t token) {
    const auto& t = source.tables;
    const auto row = token & 0xffffffu;
    if (token >> 24 != 43 || !row || row > t.count(43)) return nullptr;
    const auto coded = t.get(43, row, 0);
    const auto member = coded >> 1;
    if (!(coded & 1) || !member || member > t.count(10)) return nullptr;
    const auto name = t.string(t.get(10, member, 1));
    if (name != "IndexOf" && name != "LastIndexOf" && name != "Reverse") return nullptr;
    const auto parent = t.get(10, member, 0);
    constexpr auto runtime =
        "System.Runtime, Version=10.0.0.0, Culture=neutral, PublicKeyToken=b03f5f7f11d50a3a, Flags=0";
    if ((parent & 7u) != 1 || !typed::assembly_type_ref(source, parent >> 3, "Array", "System", runtime))
        return nullptr;
    const auto spec = t.blob(t.get(43, row, 1));
    if (spec.size != 3) return nullptr;
    const auto element = source.pe.bytes().at(spec.offset + 2);
    if ((name != "Reverse" && !typed::LinkedListItem::search_element(element)) ||
        typed::LinkedListItem::array_kind(element) == typed::Kind::Void ||
        !typed::Shape(source, spec).end({0x0a, 1, element})) return nullptr;
    const auto sig = t.blob(t.get(10, member, 2));
    if (name == "Reverse") {
        if (!typed::Shape(source, sig).end({0x10, 1, 1, 1, 0x1d, 0x1e, 0}) &&
            !typed::Shape(source, sig).end({0x10, 1, 3, 1, 0x1d, 0x1e, 0, 8, 8}))
            throw ParseError{5, 0, "invalid array reverse signature"};
    } else if (!typed::Shape(source, sig).end({0x10, 1, 2, 8, 0x1d, 0x1e, 0, 0x1e, 0}) &&
               !typed::Shape(source, sig).end({0x10, 1, 3, 8, 0x1d, 0x1e, 0, 0x1e, 0, 8}) &&
               !typed::Shape(source, sig).end({0x10, 1, 4, 8, 0x1d, 0x1e, 0, 0x1e, 0, 8, 8})) {
        throw ParseError{5, 0, "invalid array search signature"};
    }
    if (&source.pe.bytes() != &source.image.bytes) throw ParseError{3, 0, "foreign array search source"};
    if (const auto* cached = list_item(source.image, token)) return cached;
    if (!index_) index_ = std::make_unique<Index>(images_);
    auto& idx = *index_;
    if (!idx.catalog.has_simple_name("System.Private.CoreLib") ||
        !idx.catalog.has_simple_name("System.Runtime")) return nullptr;
    if (!idx.by_image.count(&source.image)) throw ParseError{3, 0, "unregistered array search source"};
    const auto& from = *idx.by_image.at(&source.image);
    const auto target = idx.catalog.resolve(runtime, "System.Array");
    const auto& core = *idx.modules.at(target.module);
    if (core.identity != core_identity || core.module_init)
        throw ParseError{4, 0, "invalid array search dependency"};
    const auto closed = metadata::close_method_hierarchy(from.pe, from.tables, token,
        core.pe, core.tables, {}, {}, idx.catalog);
    if (closed.origin.token != token || closed.origin.mvid != from.image.mvid ||
        closed.target_mvid != core.image.mvid || closed.target_assembly != core.image.assembly_identity ||
        closed.hierarchy.size() != 1 || closed.declaring_module != target.module ||
        closed.declaring_type != (0x02000000u | target.type_rid) ||
        !closed.declaring_arguments.empty() || closed.arguments.size() != 1 ||
        !closed.arguments[0].children.empty() || static_cast<uint8_t>(closed.arguments[0].kind) != element)
        throw ParseError{4, 0, "invalid array search closure"};
    const auto& method = core.image.methods.at((closed.method_token & 0xffffffu) - 1);
    if (method.token != closed.method_token || method.name != name || method.type != "System.Array")
        throw ParseError{5, 0, "invalid array search target"};
    auto& plan = idx.item_entries[{&method, element}];
    if (!plan) {
        const typed::LinkedTarget selected{&core.image, &method, {{}, {element}}};
        plan = std::make_unique<typed::LinkedListItem>(core.view(), selected);
    }
    const auto inserted = idx.item_sites.emplace(std::make_pair(&source.image, token), plan.get());
    if (inserted.first->second != plan.get()) throw ParseError{4, 0, "ambiguous array search target"};
    return plan.get();
}
