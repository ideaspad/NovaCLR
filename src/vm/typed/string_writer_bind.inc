const typed::LinkedStringWriter* ManagedCalls::string_writer(const Image& source, uint32_t token) const {
    if (!index_) return nullptr;
    const auto found = index_->string_writer_sites.find({&source, token});
    return found == index_->string_writer_sites.end() ? nullptr : found->second.get();
}

const typed::LinkedStringWriter* ManagedCalls::string_writer_dispose() const {
    if (!index_) return nullptr;
    return index_->string_writer_dispose_site.get();
}

const typed::LinkedStringWriter* ManagedCalls::string_writer_to_string() const {
    if (!index_) return nullptr;
    return index_->string_writer_to_string_site.get();
}

const typed::LinkedStringWriter* ManagedCalls::bind_string_writer(const typed::Module& source, uint32_t token) {
    if (const auto* cached = string_writer(source.image, token)) return cached;
    const auto& t = source.tables;
    const auto row = token & 0xffffffu;
    if (token >> 24 != 10 || !row || row > t.count(10)) return nullptr;
    const auto parent = t.get(10, row, 0);
    if ((parent & 7u) != 1) return nullptr;
    const uint32_t type_row = parent >> 3;
    constexpr std::string_view facade =
        "System.Runtime, Version=10.0.0.0, Culture=neutral, PublicKeyToken=b03f5f7f11d50a3a, Flags=0";
    const bool sw_facade = typed::assembly_type_ref(source, type_row, "StringWriter", "System.IO", facade);
    const bool sw_core = !sw_facade && typed::assembly_type_ref(source, type_row, "StringWriter", "System.IO", core_identity);
    const bool tw_facade = !sw_facade && !sw_core &&
                           typed::assembly_type_ref(source, type_row, "TextWriter", "System.IO", facade);
    const bool tw_core = !sw_facade && !sw_core && !tw_facade &&
                         typed::assembly_type_ref(source, type_row, "TextWriter", "System.IO", core_identity);
    if (!sw_facade && !sw_core && !tw_facade && !tw_core) return nullptr;

    const bool is_string_writer = sw_facade || sw_core;
    const bool is_facade = sw_facade || tw_facade;
    const auto name = t.string(t.get(10, row, 1));
    // Leave Synchronized, Null, get_Encoding, and async overloads on their existing paths.
    if (name == "Synchronized" || name == "Null" || name == "get_Encoding" ||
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
    using Entry = typed::LinkedStringWriter::EntryKind;
    using namespace typed::io_record;
    constexpr typed::Type number{typed::Kind::I32}, text{typed::Kind::String}, builder{typed::Kind::Builder};
    constexpr typed::Type provider{typed::Kind::InvariantCulture};

    Entry kind{};
    typed::Signature sig{};
    uint32_t legacy_op = 0;
    bool matched = false;

    if (name == ".ctor") {
        if (!is_string_writer) return nullptr;
        if (typed::Shape(source, sig_blob).end({0x20, 0, 1})) {
            kind = Entry::CtorDefault;
            sig = {{}, {}, true};
            matched = true;
        } else {
            typed::Shape s1(source, sig_blob);
            if (s1.take({0x20, 1, 1, 0x12}) && s1.runtime("IFormatProvider") && s1.end()) {
                kind = Entry::CtorProvider;
                sig = {{}, {provider}, true};
                matched = true;
            } else {
                typed::Shape s2(source, sig_blob);
                if (s2.take({0x20, 1, 1, 0x12}) && s2.runtime("StringBuilder", "System.Text") && s2.end()) {
                    kind = Entry::CtorBuilder;
                    sig = {{}, {builder}, true};
                    matched = true;
                } else {
                    typed::Shape s3(source, sig_blob);
                    if (s3.take({0x20, 2, 1, 0x12}) && s3.runtime("StringBuilder", "System.Text") &&
                        s3.take({0x12}) && s3.runtime("IFormatProvider") && s3.end()) {
                        kind = Entry::CtorBuilderProvider;
                        sig = {{}, {builder, provider}, true};
                        matched = true;
                    } else {
                        throw ParseError{5, 0, "invalid StringWriter constructor signature"};
                    }
                }
            }
        }
        legacy_op = 0;
    } else if (name == "Close") {
        if (!typed::Shape(source, sig_blob).end({0x20, 0, 1}))
            throw ParseError{5, 0, "invalid StringWriter Close signature"};
        kind = Entry::Close;
        sig = {{}, {}, true};
        legacy_op = WriterClose;
        matched = true;
    } else if (name == "Dispose") {
        if (is_string_writer) return nullptr;
        if (typed::Shape(source, sig_blob).end({0x20, 1, 1, 2})) return nullptr;
        if (!typed::Shape(source, sig_blob).end({0x20, 0, 1}))
            throw ParseError{5, 0, "invalid TextWriter Dispose signature"};
        kind = Entry::Dispose;
        sig = {{}, {}, true};
        legacy_op = WriterClose;
        matched = true;
    } else if (name == "Flush") {
        if (is_string_writer) return nullptr;
        if (!typed::Shape(source, sig_blob).end({0x20, 0, 1}))
            throw ParseError{5, 0, "invalid TextWriter Flush signature"};
        kind = Entry::Flush;
        sig = {{}, {}, true};
        legacy_op = WriterFlush;
        matched = true;
    } else if (name == "GetStringBuilder") {
        if (!is_string_writer) return nullptr;
        typed::Shape s(source, sig_blob);
        if (!s.take({0x20, 0, 0x12}) || !s.runtime("StringBuilder", "System.Text") || !s.end())
            throw ParseError{5, 0, "invalid StringWriter GetStringBuilder signature"};
        kind = Entry::GetStringBuilder;
        sig = {builder, {}, true};
        legacy_op = WriterBuilder;
        matched = true;
    } else if (name == "ToString") {
        if (!is_string_writer) return nullptr;
        if (!typed::Shape(source, sig_blob).end({0x20, 0, 14}))
            throw ParseError{5, 0, "invalid StringWriter ToString signature"};
        kind = Entry::ToString;
        sig = {text, {}, true};
        legacy_op = WriterText;
        matched = true;
    } else if (name == "get_NewLine") {
        if (is_string_writer) return nullptr;
        if (!typed::Shape(source, sig_blob).end({0x20, 0, 14}))
            throw ParseError{5, 0, "invalid TextWriter get_NewLine signature"};
        kind = Entry::GetNewLine;
        sig = {text, {}, true};
        legacy_op = GetNewLine;
        matched = true;
    } else if (name == "set_NewLine") {
        if (is_string_writer) return nullptr;
        if (!typed::Shape(source, sig_blob).end({0x20, 1, 1, 14}))
            throw ParseError{5, 0, "invalid TextWriter set_NewLine signature"};
        kind = Entry::SetNewLine;
        sig = {{}, {text}, true};
        legacy_op = SetNewLine;
        matched = true;
    } else if (name == "get_FormatProvider") {
        if (is_string_writer) return nullptr;
        typed::Shape s(source, sig_blob);
        if (!s.take({0x20, 0, 0x12}) || !s.runtime("IFormatProvider") || !s.end())
            throw ParseError{5, 0, "invalid TextWriter get_FormatProvider signature"};
        kind = Entry::GetFormatProvider;
        sig = {provider, {}, true};
        legacy_op = WriterProvider;
        matched = true;
    } else if (name == "Write" || name == "WriteLine") {
        const bool line = name == "WriteLine";
        const uint32_t flag = line ? uint32_t{LineFlag} : 0u;
        if (line && !is_string_writer && typed::Shape(source, sig_blob).end({0x20, 0, 1})) {
            kind = Entry::WriteLineEmpty;
            sig = {{}, {}, true};
            legacy_op = flag | WriteBase;
            matched = true;
        } else if ((!line || !is_string_writer) && typed::Shape(source, sig_blob).end({0x20, 1, 1, 3})) {
            kind = line ? Entry::WriteLineChar : Entry::WriteChar;
            sig = {{}, {number}, true};
            legacy_op = flag | (WriteBase + 3);
            matched = true;
        } else if (!is_string_writer && typed::Shape(source, sig_blob).end({0x20, 1, 1, 0x1d, 3})) {
            kind = line ? Entry::WriteLineCharArray : Entry::WriteCharArray;
            sig = {{}, {{typed::Kind::CharArray}}, true};
            legacy_op = flag | WriteArray;
            matched = true;
        } else if ((!line || !is_string_writer) && typed::Shape(source, sig_blob).end({0x20, 3, 1, 0x1d, 3, 8, 8})) {
            kind = line ? Entry::WriteLineCharRange : Entry::WriteCharRange;
            sig = {{}, {{typed::Kind::CharArray}, number, number}, true};
            legacy_op = flag | WriteRange;
            matched = true;
        } else if ((!line || !is_string_writer) && typed::Shape(source, sig_blob).end({0x20, 1, 1, 14})) {
            kind = line ? Entry::WriteLineString : Entry::WriteString;
            sig = {{}, {text}, true};
            legacy_op = flag | WriteString;
            matched = true;
        } else {
            typed::Shape sp(source, sig_blob);
            if (sp.take({0x20, 1, 1, 0x15, 0x11}) && sp.runtime("ReadOnlySpan`1") && sp.end({1, 3})) {
                kind = line ? Entry::WriteLineSpan : Entry::WriteSpan;
                sig = {{}, {{typed::Kind::ReadOnlyCharSpan}}, true};
                legacy_op = flag | WriteSpan;
                matched = true;
            } else {
                typed::Shape sb(source, sig_blob);
                if (sb.take({0x20, 1, 1, 0x12}) && sb.runtime("StringBuilder", "System.Text") && sb.end()) {
                    kind = line ? Entry::WriteLineBuilder : Entry::WriteBuilder;
                    sig = {{}, {builder}, true};
                    legacy_op = flag | WriteBuilder;
                    matched = true;
                } else {
                    // Leave unmigrated numeric/object/format TextWriter.Write* overloads to existing binder.
                    if (!is_string_writer) {
                        typed::Shape num(source, sig_blob);
                        if (num.take({0x20, 1, 1})) {
                            for (const uint8_t tag : {uint8_t{2}, uint8_t{8}, uint8_t{9}, uint8_t{10},
                                                      uint8_t{11}, uint8_t{12}, uint8_t{13}, uint8_t{0x1c}}) {
                                if (typed::Shape(num).end({tag})) return nullptr;
                            }
                            if (num.take({0x11}) && num.runtime("Decimal") && num.end()) return nullptr;
                        }
                        // Also allow multi-arg composite Write(string, object...) if ever bound elsewhere.
                        if (typed::Shape(source, sig_blob).take({0x20, 2, 1, 14}) ||
                            typed::Shape(source, sig_blob).take({0x20, 3, 1, 14}) ||
                            typed::Shape(source, sig_blob).take({0x20, 4, 1, 14}))
                            return nullptr;
                    }
                    throw ParseError{5, 0, "invalid StringWriter Write signature"};
                }
            }
        }
    }
    if (!matched) return nullptr;
    if (&source.pe.bytes() != &source.image.bytes) throw ParseError{3, 0, "foreign StringWriter source"};
    if (!has_core || (is_facade && !has_runtime))
        throw ParseError{5, 0, "missing StringWriter CoreLib dependency"};

    if (!index_) index_ = std::make_unique<Index>(images_);
    auto& idx = *index_;
    if (!idx.by_image.count(&source.image)) throw ParseError{3, 0, "unregistered StringWriter source"};
    const auto& from = *idx.by_image.at(&source.image);
    const auto target_type = idx.catalog.resolve(is_facade ? facade : core_identity,
                                                 is_string_writer ? "System.IO.StringWriter" : "System.IO.TextWriter");
    const auto& core = *idx.modules.at(target_type.module);
    if (core.identity != core_identity || core.module_init ||
        (idx.private_scope && !idx.registered_framework.count(&core.image)))
        throw ParseError{4, 0, "invalid StringWriter dependency"};

    const auto bound = metadata::resolve_method_hierarchy(
        from.signatures(), token, core.signatures(), idx.catalog);
    if (bound.hierarchy.size() != 1 || bound.referenced_module != target_type.module ||
        bound.declaring_module != target_type.module ||
        bound.declaring_type != (0x02000000u | target_type.type_rid) ||
        bound.target_mvid != core.image.mvid)
        throw ParseError{4, 0, "invalid StringWriter method binding"};
    const auto& resolved = core.image.methods.at((bound.method_token & 0xffffffu) - 1);
    if (resolved.token != bound.method_token || resolved.name != name ||
        (is_string_writer && core.needs_init(resolved)))
        throw ParseError{5, 0, "invalid StringWriter target method"};

    if (!idx.string_writer_graph) {
        idx.string_writer_graph = typed::LinkedStringWriter::build_graph(core.view());
        idx.string_writer_dispose_site = std::make_unique<typed::LinkedStringWriter>(
            idx.string_writer_graph, Entry::Dispose, typed::io_record::writer,
            typed::Signature{{}, {}, true}, WriterClose);
        idx.string_writer_to_string_site = std::make_unique<typed::LinkedStringWriter>(
            idx.string_writer_graph, Entry::ToString, typed::io_record::string_writer,
            typed::Signature{text, {}, true}, WriterText);
    }
    const typed::Type owner = is_string_writer ? typed::io_record::string_writer : typed::io_record::writer;
    auto plan = std::make_unique<typed::LinkedStringWriter>(
        idx.string_writer_graph, kind, owner, std::move(sig), legacy_op);
    const auto inserted = idx.string_writer_sites.emplace(
        std::make_pair(&source.image, token), std::move(plan));
    return inserted.first->second.get();
}
