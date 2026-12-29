const typed::LinkedArrayFill* ManagedCalls::array_fill(const Image& source, uint32_t token) const {
    if (!index_) return nullptr;
    const auto found = index_->array_fill_sites.find({&source, token});
    return found == index_->array_fill_sites.end() ? nullptr : found->second.get();
}

const typed::LinkedArrayFill* ManagedCalls::bind_array_fill(const typed::Module& source, uint32_t token) {
    if (const auto* cached = array_fill(source.image, token)) return cached;
    const auto& t = source.tables;
    const auto row = token & 0xffffffu;
    if (token >> 24 != 43 || !row || row > t.count(43)) return nullptr;
    const auto coded = t.get(43, row, 0);
    const auto member = coded >> 1;
    if (!(coded & 1u) || !member || member > t.count(10)) return nullptr;
    if (t.string(t.get(10, member, 1)) != "Fill") return nullptr;
    const auto parent = t.get(10, member, 0);
    if ((parent & 7u) != 1) return nullptr;
    constexpr std::string_view facade =
        "System.Runtime, Version=10.0.0.0, Culture=neutral, PublicKeyToken=b03f5f7f11d50a3a, Flags=0";
    const bool is_facade = typed::assembly_type_ref(source, parent >> 3, "Array", "System", facade);
    const bool is_core = !is_facade && typed::assembly_type_ref(source, parent >> 3, "Array", "System", core_identity);
    if (!is_facade && !is_core) return nullptr;

    const auto sig = t.blob(t.get(10, member, 2));
    // Leave the two-argument overload on its existing binding path.
    if (typed::Shape(source, sig).end({0x10, 1, 2, 1, 0x1d, 0x1e, 0, 0x1e, 0})) return nullptr;
    if (!typed::Shape(source, sig).end({0x10, 1, 4, 1, 0x1d, 0x1e, 0, 0x1e, 0, 8, 8}))
        throw ParseError{5, 0, "invalid array fill signature"};
    if (&source.pe.bytes() != &source.image.bytes) throw ParseError{3, 0, "foreign array fill source"};
    if (std::none_of(images_.begin(), images_.end(), [](const Image* image) {
            return image->assembly_name == "System.Private.CoreLib";
        })) return nullptr;
    if (!index_) index_ = std::make_unique<Index>(images_);
    auto& idx = *index_;
    if (!idx.catalog.has_simple_name("System.Private.CoreLib") ||
        (is_facade && !idx.catalog.has_simple_name("System.Runtime"))) return nullptr;
    if (!idx.by_image.count(&source.image)) throw ParseError{3, 0, "unregistered array fill source"};
    const auto& from = *idx.by_image.at(&source.image);
    const auto target = idx.catalog.resolve(is_facade ? facade : core_identity, "System.Array");
    const auto& core = *idx.modules.at(target.module);
    if (core.identity != core_identity || core.module_init ||
        (idx.private_scope && !idx.registered_framework.count(&core.image)))
        throw ParseError{4, 0, "invalid array fill dependency"};
    const auto closed = metadata::close_method_hierarchy(
        from.pe, from.tables, token, core.pe, core.tables, {}, {}, idx.catalog);
    if (closed.origin.token != token || closed.origin.mvid != from.image.mvid ||
        closed.target_mvid != core.image.mvid || closed.target_assembly != core.image.assembly_identity ||
        closed.referenced_module != target.module || closed.declaring_module != target.module ||
        closed.hierarchy.size() != 1 || closed.declaring_type != (0x02000000u | target.type_rid) ||
        !closed.declaring_arguments.empty() || closed.arguments.size() != 1)
        throw ParseError{4, 0, "invalid array fill closure"};
    const auto& method = core.image.methods.at((closed.method_token & 0xffffffu) - 1);
    if (method.token != closed.method_token || method.name != "Fill" || method.type != "System.Array" ||
        method.parameter_count != 4 || core.needs_init(method))
        throw ParseError{5, 0, "invalid array fill target"};

    const auto& argument = closed.arguments.front();
    typed::LinkedArrayFill::Closure closure{};
    using E = metadata::ElementType;
    if (!closed.arguments_from_source) {
        if (argument.type_token || !argument.children.empty())
            throw ParseError{5, 0, "unsupported array fill element"};
        switch (argument.kind) {
        case E::Boolean: closure = {{typed::Kind::BooleanArray}, {typed::Kind::I32}, true, false}; break;
        case E::Char:    closure = {{typed::Kind::CharArray},    {typed::Kind::I32}, true, false}; break;
        case E::I1:      closure = {{typed::Kind::I8Array},      {typed::Kind::I32}, true, false}; break;
        case E::U1:      closure = {{typed::Kind::ByteArray},    {typed::Kind::I32}, true, false}; break;
        case E::I2:      closure = {{typed::Kind::I16Array},     {typed::Kind::I32}, true, false}; break;
        case E::U2:      closure = {{typed::Kind::U16Array},     {typed::Kind::I32}, true, false}; break;
        case E::I4:      closure = {{typed::Kind::Array},        {typed::Kind::I32}, true, false}; break;
        case E::U4:      closure = {{typed::Kind::U32Array},     {typed::Kind::I32}, true, false}; break;
        case E::I8:      closure = {{typed::Kind::LongArray},    {typed::Kind::I64}, true, false}; break;
        case E::U8:      closure = {{typed::Kind::ULongArray},   {typed::Kind::I64}, true, false}; break;
        case E::R4:      closure = {{typed::Kind::SingleArray},  {typed::Kind::F32}, true, false}; break;
        case E::R8:      closure = {{typed::Kind::DoubleArray},  {typed::Kind::F64}, true, false}; break;
        case E::String:  closure = {{typed::Kind::StringArray},  {typed::Kind::String}, false, true}; break;
        case E::Object:  closure = {{typed::Kind::ObjectArray},  {typed::Kind::Object}, false, true}; break;
        default: throw ParseError{5, 0, "unsupported array fill element"};
        }
    } else if (argument.kind == E::ValueType && (argument.type_token >> 24) == 2 && argument.children.empty()) {
        const auto found = source.classes.find(argument.type_token);
        if (found == source.classes.end() || !found->second.value_type || found->second.generic)
            throw ParseError{5, 0, "unsupported array fill value type"};
        const auto layout = typed::ValueLayout::load(source.image, argument.type_token);
        if (!layout.array_storage() || !layout.descriptor().size_bytes)
            throw ParseError{5, 0, "unsupported array fill value layout"};
        closure = {{typed::Kind::StructArray, argument.type_token},
                   {typed::Kind::Struct, argument.type_token},
                   true, !layout.descriptor().reference_offsets.empty()};
    } else {
        const auto element = typed::generic_argument_type(source, argument);
        if (element.kind != typed::Kind::Object || !element.token)
            throw ParseError{5, 0, "unsupported array fill reference type"};
        typed::Type vector{};
        if (typed::closed_identity(element.token)) {
            vector = typed::closed_reference_vector(source, {typed::Kind::TypeHandle, element.token});
        } else if ((element.token >> 24) == 2) {
            vector = typed::local_reference_vector(source.classes, element.token);
        }
        if (!typed::typed_reference_vector(vector))
            throw ParseError{5, 0, "unsupported array fill vector type"};
        closure = {vector, element, false, true};
    }

    auto& shared = idx.array_fill_graphs[&method];
    if (!shared) shared = typed::LinkedArrayFill::build_graph(core.view(), method);
    auto plan = std::make_unique<typed::LinkedArrayFill>(shared, closure);
    const auto inserted = idx.array_fill_sites.emplace(std::make_pair(&source.image, token), std::move(plan));
    return inserted.first->second.get();
}
