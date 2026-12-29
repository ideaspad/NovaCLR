const typed::LinkedStringReader* ManagedCalls::string_reader(const Image& source, uint32_t token) const {
    if (!index_) return nullptr;
    const auto found = index_->string_reader_sites.find({&source, token});
    return found == index_->string_reader_sites.end() ? nullptr : found->second.get();
}

const typed::LinkedStringReader* ManagedCalls::string_reader_dispose() const {
    if (!index_) return nullptr;
    return index_->string_reader_dispose_site.get();
}

const typed::LinkedStringReader* ManagedCalls::bind_string_reader(const typed::Module& source, uint32_t token) {
    if (const auto* cached = string_reader(source.image, token)) return cached;
    const auto& t = source.tables;
    const auto row = token & 0xffffffu;
    if (token >> 24 != 10 || !row || row > t.count(10)) return nullptr;
    const auto parent = t.get(10, row, 0);
    if ((parent & 7u) != 1) return nullptr;
    const uint32_t type_row = parent >> 3;
    constexpr std::string_view facade =
        "System.Runtime, Version=10.0.0.0, Culture=neutral, PublicKeyToken=b03f5f7f11d50a3a, Flags=0";
    const bool sr_facade = typed::assembly_type_ref(source, type_row, "StringReader", "System.IO", facade);
    const bool sr_core = !sr_facade && typed::assembly_type_ref(source, type_row, "StringReader", "System.IO", core_identity);
    const bool tr_facade = !sr_facade && !sr_core &&
                           typed::assembly_type_ref(source, type_row, "TextReader", "System.IO", facade);
    const bool tr_core = !sr_facade && !sr_core && !tr_facade &&
                         typed::assembly_type_ref(source, type_row, "TextReader", "System.IO", core_identity);
    if (!sr_facade && !sr_core && !tr_facade && !tr_core) return nullptr;

    const bool is_string_reader = sr_facade || sr_core;
    const bool is_facade = sr_facade || tr_facade;
    const auto name = t.string(t.get(10, row, 1));
    // Leave static Synchronized, async overloads, and Null field on their existing paths.
    if (name == "Synchronized" || name == "Null" ||
        (name.size() >= 5 && name.substr(name.size() - 5) == "Async"))
        return nullptr;

    // Bare-load standalone mode (neither CoreLib nor System.Runtime loaded) keeps legacy fallback.
    const bool has_core = std::any_of(images_.begin(), images_.end(), [](const Image* image) {
        return image->assembly_name == "System.Private.CoreLib";
    });
    const bool has_runtime = std::any_of(images_.begin(), images_.end(), [](const Image* image) {
        return image->assembly_name == "System.Runtime";
    });
    if (!has_core && !has_runtime) return nullptr;

    const auto sig_blob = t.blob(t.get(10, row, 2));
    typed::Shape shape(source, sig_blob);
    using Entry = typed::LinkedStringReader::EntryKind;
    using namespace typed::io_record;
    constexpr typed::Type number{typed::Kind::I32};
    constexpr typed::Type text{typed::Kind::String};

    Entry kind{};
    typed::Signature sig{};
    uint32_t legacy_op = 0;
    bool matched = false;
    if (name == ".ctor") {
        if (!is_string_reader) return nullptr;
        if (!shape.end({0x20, 1, 1, 14})) throw ParseError{5, 0, "invalid StringReader constructor signature"};
        kind = Entry::Ctor;
        sig = {{}, {text}, true};
        legacy_op = 0;
        matched = true;
    } else if (name == "Close") {
        if (!shape.end({0x20, 0, 1})) throw ParseError{5, 0, "invalid StringReader Close signature"};
        kind = Entry::SrClose;
        sig = {{}, {}, true};
        legacy_op = Close;
        matched = true;
    } else if (name == "Dispose") {
        if (is_string_reader) return nullptr;
        if (typed::Shape(source, sig_blob).end({0x20, 1, 1, 2})) return nullptr;
        if (!shape.end({0x20, 0, 1})) throw ParseError{5, 0, "invalid TextReader Dispose signature"};
        kind = Entry::Dispose;
        sig = {{}, {}, true};
        legacy_op = Close;
        matched = true;
    } else if (name == "Peek") {
        if (!shape.end({0x20, 0, 8})) throw ParseError{5, 0, "invalid StringReader Peek signature"};
        kind = Entry::Peek;
        sig = {number, {}, true};
        legacy_op = Peek;
        matched = true;
    } else if (name == "ReadToEnd") {
        if (!shape.end({0x20, 0, 14})) throw ParseError{5, 0, "invalid StringReader ReadToEnd signature"};
        kind = Entry::ReadToEnd;
        sig = {text, {}, true};
        legacy_op = End;
        matched = true;
    } else if (name == "ReadLine") {
        if (!shape.end({0x20, 0, 14})) throw ParseError{5, 0, "invalid StringReader ReadLine signature"};
        kind = Entry::ReadLine;
        sig = {text, {}, true};
        legacy_op = Line;
        matched = true;
    } else if (name == "Read" || name == "ReadBlock") {
        if (name == "Read" && shape.end({0x20, 0, 8})) {
            kind = Entry::ReadChar;
            sig = {number, {}, true};
            legacy_op = Read;
            matched = true;
        } else if (typed::Shape(source, sig_blob).end({0x20, 3, 8, 0x1d, 3, 8, 8})) {
            if (name == "ReadBlock" && is_string_reader) return nullptr;
            kind = name == "Read" ? Entry::ReadBuffer : Entry::ReadBlockBuffer;
            sig = {number, {{typed::Kind::CharArray}, number, number}, true};
            legacy_op = Buffer;
            matched = true;
        } else {
            typed::Shape sp(source, sig_blob);
            if (sp.take({0x20, 1, 8, 0x15, 0x11}) && sp.runtime("Span`1") && sp.end({1, 3})) {
                kind = name == "Read" ? Entry::ReadSpan : Entry::ReadBlockSpan;
                sig = {number, {{typed::Kind::CharSpan}}, true};
                legacy_op = SpanRead;
                matched = true;
            } else {
                throw ParseError{5, 0, "invalid StringReader Read signature"};
            }
        }
    }
    if (!matched) return nullptr;
    if (&source.pe.bytes() != &source.image.bytes) throw ParseError{3, 0, "foreign StringReader source"};
    if (!has_core || (is_facade && !has_runtime))
        throw ParseError{5, 0, "missing StringReader CoreLib dependency"};

    if (!index_) index_ = std::make_unique<Index>(images_);
    auto& idx = *index_;
    if (!idx.by_image.count(&source.image)) throw ParseError{3, 0, "unregistered StringReader source"};
    const auto& from = *idx.by_image.at(&source.image);
    const auto target_type = idx.catalog.resolve(is_facade ? facade : core_identity,
                                                 is_string_reader ? "System.IO.StringReader" : "System.IO.TextReader");
    const auto& core = *idx.modules.at(target_type.module);
    if (core.identity != core_identity || core.module_init ||
        (idx.private_scope && !idx.registered_framework.count(&core.image)))
        throw ParseError{4, 0, "invalid StringReader dependency"};

    const auto bound = metadata::resolve_method_hierarchy(
        from.signatures(), token, core.signatures(), idx.catalog);
    if (bound.hierarchy.size() != 1 || bound.referenced_module != target_type.module ||
        bound.declaring_module != target_type.module ||
        bound.declaring_type != (0x02000000u | target_type.type_rid) ||
        bound.target_mvid != core.image.mvid)
        throw ParseError{4, 0, "invalid StringReader method binding"};
    const auto& resolved = core.image.methods.at((bound.method_token & 0xffffffu) - 1);
    if (resolved.token != bound.method_token || resolved.name != name || core.needs_init(resolved))
        throw ParseError{5, 0, "invalid StringReader target method"};

    if (!idx.string_reader_graph) {
        idx.string_reader_graph = typed::LinkedStringReader::build_graph(core.view());
        idx.string_reader_dispose_site = std::make_unique<typed::LinkedStringReader>(
            idx.string_reader_graph, Entry::Dispose, reader, typed::Signature{{}, {}, true}, Close);
    }
    const typed::Type owner = is_string_reader ? typed::io_record::string_reader : typed::io_record::reader;
    auto plan = std::make_unique<typed::LinkedStringReader>(
        idx.string_reader_graph, kind, owner, std::move(sig), legacy_op);
    const auto inserted = idx.string_reader_sites.emplace(
        std::make_pair(&source.image, token), std::move(plan));
    return inserted.first->second.get();
}
