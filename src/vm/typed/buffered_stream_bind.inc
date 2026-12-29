const typed::LinkedBufferedStream* ManagedCalls::buffered_stream(const Image& source, uint32_t token) const {
    if (!index_) return nullptr;
    const auto found = index_->buffered_stream_sites.find({&source, token});
    return found == index_->buffered_stream_sites.end() ? nullptr : found->second.get();
}

const typed::LinkedBufferedStream* ManagedCalls::buffered_stream_op(uint32_t kind) const {
    if (!index_) return nullptr;
    const auto idx = static_cast<size_t>(kind);
    return idx < index_->buffered_stream_ops.size() ? index_->buffered_stream_ops[idx].get() : nullptr;
}

const typed::LinkedBufferedStream* ManagedCalls::ensure_buffered_stream_graph(const typed::Module& source) {
    const bool has_core = std::any_of(images_.begin(), images_.end(), [](const Image* image) {
        return image->assembly_name == "System.Private.CoreLib";
    });
    const bool has_runtime = std::any_of(images_.begin(), images_.end(), [](const Image* image) {
        return image->assembly_name == "System.Runtime";
    });
    if (!has_core && !has_runtime) return nullptr;
    if (!has_core) throw ParseError{5, 0, "missing BufferedStream CoreLib dependency"};
    if (!index_) index_ = std::make_unique<Index>(images_);
    auto& idx = *index_;
    if (!idx.by_image.count(&source.image)) throw ParseError{3, 0, "unregistered BufferedStream source"};
    if (idx.buffered_stream_graph) {
        return idx.buffered_stream_ops[static_cast<size_t>(typed::LinkedBufferedStream::EntryKind::Dispose)].get();
    }
    const auto target_type = idx.catalog.resolve(core_identity, "System.IO.BufferedStream");
    const auto& core = *idx.modules.at(target_type.module);
    if (core.identity != core_identity || core.module_init ||
        (idx.private_scope && !idx.registered_framework.count(&core.image)))
        throw ParseError{4, 0, "invalid BufferedStream dependency"};
    idx.buffered_stream_graph = typed::LinkedBufferedStream::build_graph(core.view());
    using Entry = typed::LinkedBufferedStream::EntryKind;
    using namespace typed::io_record;
    constexpr typed::Type i32{typed::Kind::I32}, i64{typed::Kind::I64}, arr{typed::Kind::ByteArray};
    constexpr typed::Type bspan{typed::Kind::ByteSpan}, rospan{typed::Kind::ReadOnlyByteSpan};
    const auto make = [&](Entry k, typed::Type own, typed::Signature s, uint32_t op) {
        idx.buffered_stream_ops[static_cast<size_t>(k)] =
            std::make_unique<typed::LinkedBufferedStream>(idx.buffered_stream_graph, k, own, std::move(s), op);
    };
    const auto bs_type = typed::io_record::buffered_stream;
    make(Entry::CtorDefault, bs_type, {{}, {stream_type}, true}, 0);
    make(Entry::CtorSized, bs_type, {{}, {stream_type, i32}, true}, 0);
    make(Entry::GetUnderlyingStream, bs_type, {stream_type, {}, true}, UnderlyingStream);
    make(Entry::GetBufferSize, bs_type, {i32, {}, true}, BufferSize);
    make(Entry::GetCanRead, bs_type, {i32, {}, true}, static_cast<uint32_t>(StreamOp::CanRead));
    make(Entry::GetCanWrite, bs_type, {i32, {}, true}, static_cast<uint32_t>(StreamOp::CanWrite));
    make(Entry::GetCanSeek, bs_type, {i32, {}, true}, static_cast<uint32_t>(StreamOp::CanSeek));
    make(Entry::GetLength, bs_type, {i64, {}, true}, static_cast<uint32_t>(StreamOp::Length));
    make(Entry::GetPosition, bs_type, {i64, {}, true}, static_cast<uint32_t>(StreamOp::Position));
    make(Entry::SetPosition, bs_type, {{}, {i64}, true}, static_cast<uint32_t>(StreamOp::Move));
    make(Entry::Flush, bs_type, {{}, {}, true}, static_cast<uint32_t>(StreamOp::Flush));
    make(Entry::ReadArray, bs_type, {i32, {arr, i32, i32}, true}, static_cast<uint32_t>(StreamOp::Read));
    make(Entry::ReadSpan, bs_type, {i32, {bspan}, true}, static_cast<uint32_t>(StreamOp::ReadSpan));
    make(Entry::ReadByte, bs_type, {i32, {}, true}, static_cast<uint32_t>(StreamOp::ReadByte));
    make(Entry::WriteArray, bs_type, {{}, {arr, i32, i32}, true}, static_cast<uint32_t>(StreamOp::Write));
    make(Entry::WriteSpan, bs_type, {{}, {rospan}, true}, static_cast<uint32_t>(StreamOp::WriteSpan));
    make(Entry::WriteByte, bs_type, {{}, {i32}, true}, static_cast<uint32_t>(StreamOp::WriteByte));
    make(Entry::Seek, bs_type, {i64, {i64, i32}, true}, static_cast<uint32_t>(StreamOp::Seek));
    make(Entry::SetLength, bs_type, {{}, {i64}, true}, static_cast<uint32_t>(StreamOp::SetLength));
    make(Entry::CopyToDefault, stream_type, {{}, {stream_type}, true}, static_cast<uint32_t>(StreamOp::CopyTo));
    make(Entry::CopyToSized, bs_type, {{}, {stream_type, i32}, true}, static_cast<uint32_t>(StreamOp::BufferedCopy));
    make(Entry::Close, stream_type, {{}, {}, true}, static_cast<uint32_t>(StreamOp::Close));
    make(Entry::Dispose, stream_type, {{}, {}, true}, static_cast<uint32_t>(StreamOp::Close));
    make(Entry::ReadExactlySpan, stream_type, {{}, {bspan}, true}, static_cast<uint32_t>(StreamOp::ExactSpan));
    make(Entry::ReadExactlyArray, stream_type, {{}, {arr, i32, i32}, true}, static_cast<uint32_t>(StreamOp::Exact));
    make(Entry::ReadAtLeastSpan, stream_type, {i32, {bspan, i32, i32}, true}, static_cast<uint32_t>(StreamOp::AtLeast));
    make(Entry::StreamReadSpan, stream_type, {i32, {bspan}, true}, static_cast<uint32_t>(StreamOp::ReadSpan));
    make(Entry::StreamWriteSpan, stream_type, {{}, {rospan}, true}, static_cast<uint32_t>(StreamOp::WriteSpan));
    make(Entry::StreamReadByte, stream_type, {i32, {}, true}, static_cast<uint32_t>(StreamOp::ReadByte));
    make(Entry::StreamWriteByte, stream_type, {{}, {i32}, true}, static_cast<uint32_t>(StreamOp::WriteByte));
    make(Entry::StreamCopyToSized, stream_type, {{}, {stream_type, i32}, true}, static_cast<uint32_t>(StreamOp::BufferedCopy));
    return idx.buffered_stream_ops[static_cast<size_t>(Entry::Dispose)].get();
}

const typed::LinkedBufferedStream* ManagedCalls::bind_buffered_stream(const typed::Module& source, uint32_t token) {
    if (const auto* cached = buffered_stream(source.image, token)) return cached;
    const auto& t = source.tables;
    const auto row = token & 0xffffffu;
    if (token >> 24 != 10 || !row || row > t.count(10)) return nullptr;
    const auto parent = t.get(10, row, 0);
    if ((parent & 7u) != 1) return nullptr;
    const uint32_t type_row = parent >> 3;
    constexpr std::string_view facade =
        "System.Runtime, Version=10.0.0.0, Culture=neutral, PublicKeyToken=b03f5f7f11d50a3a, Flags=0";
    const bool bs_facade = typed::assembly_type_ref(source, type_row, "BufferedStream", "System.IO", facade);
    const bool bs_core = !bs_facade &&
                         typed::assembly_type_ref(source, type_row, "BufferedStream", "System.IO", core_identity);
    if (!bs_facade && !bs_core) return nullptr;

    const auto name = t.string(t.get(10, row, 1));
    if (name == "BeginRead" || name == "EndRead" || name == "BeginWrite" || name == "EndWrite" ||
        (name.size() >= 5 && name.substr(name.size() - 5) == "Async"))
        return nullptr;

    // Bare-load standalone mode keeps legacy io_buffered.h fallback intact.
    const bool has_core = std::any_of(images_.begin(), images_.end(), [](const Image* image) {
        return image->assembly_name == "System.Private.CoreLib";
    });
    const bool has_runtime = std::any_of(images_.begin(), images_.end(), [](const Image* image) {
        return image->assembly_name == "System.Runtime";
    });
    if (!has_core && !has_runtime) return nullptr;

    const auto sig_blob = t.blob(t.get(10, row, 2));
    using Entry = typed::LinkedBufferedStream::EntryKind;
    using namespace typed::io_record;
    constexpr typed::Type i32{typed::Kind::I32}, i64{typed::Kind::I64}, arr{typed::Kind::ByteArray};
    constexpr typed::Type bspan{typed::Kind::ByteSpan}, rospan{typed::Kind::ReadOnlyByteSpan};

    Entry kind{};
    typed::Signature sig{};
    uint32_t legacy_op = 0;
    bool matched = false;

    if (name == ".ctor") {
        typed::Shape s1(source, sig_blob);
        if (s1.take({0x20, 1, 1, 0x12}) && s1.runtime("Stream", "System.IO") && s1.end()) {
            kind = Entry::CtorDefault;
            sig = {{}, {stream_type}, true};
            matched = true;
        } else {
            typed::Shape s2(source, sig_blob);
            if (s2.take({0x20, 2, 1, 0x12}) && s2.runtime("Stream", "System.IO") && s2.end({8})) {
                kind = Entry::CtorSized;
                sig = {{}, {stream_type, i32}, true};
                matched = true;
            } else {
                throw ParseError{5, 0, "invalid BufferedStream constructor signature"};
            }
        }
        legacy_op = 0;
    } else if (name == "get_UnderlyingStream") {
        typed::Shape s(source, sig_blob);
        if (!s.take({0x20, 0, 0x12}) || !s.runtime("Stream", "System.IO") || !s.end())
            throw ParseError{5, 0, "invalid BufferedStream UnderlyingStream signature"};
        kind = Entry::GetUnderlyingStream;
        sig = {stream_type, {}, true};
        legacy_op = UnderlyingStream;
        matched = true;
    } else if (name == "get_BufferSize") {
        if (!typed::Shape(source, sig_blob).end({0x20, 0, 8}))
            throw ParseError{5, 0, "invalid BufferedStream BufferSize signature"};
        kind = Entry::GetBufferSize;
        sig = {i32, {}, true};
        legacy_op = BufferSize;
        matched = true;
    } else if (name == "get_CanRead" || name == "get_CanWrite" || name == "get_CanSeek") {
        if (!typed::Shape(source, sig_blob).end({0x20, 0, 2}))
            throw ParseError{5, 0, "invalid BufferedStream capability signature"};
        kind = name == "get_CanRead" ? Entry::GetCanRead
             : name == "get_CanWrite" ? Entry::GetCanWrite : Entry::GetCanSeek;
        sig = {i32, {}, true};
        legacy_op = static_cast<uint32_t>(name == "get_CanRead" ? StreamOp::CanRead
                   : name == "get_CanWrite" ? StreamOp::CanWrite : StreamOp::CanSeek);
        matched = true;
    } else if (name == "get_Length" || name == "get_Position") {
        if (!typed::Shape(source, sig_blob).end({0x20, 0, 10}))
            throw ParseError{5, 0, "invalid BufferedStream position/length signature"};
        kind = name == "get_Length" ? Entry::GetLength : Entry::GetPosition;
        sig = {i64, {}, true};
        legacy_op = static_cast<uint32_t>(name == "get_Length" ? StreamOp::Length : StreamOp::Position);
        matched = true;
    } else if (name == "set_Position" || name == "SetLength") {
        if (!typed::Shape(source, sig_blob).end({0x20, 1, 1, 10}))
            throw ParseError{5, 0, "invalid BufferedStream set_Position/SetLength signature"};
        kind = name == "set_Position" ? Entry::SetPosition : Entry::SetLength;
        sig = {{}, {i64}, true};
        legacy_op = static_cast<uint32_t>(name == "set_Position" ? StreamOp::Move : StreamOp::SetLength);
        matched = true;
    } else if (name == "Flush") {
        if (!typed::Shape(source, sig_blob).end({0x20, 0, 1}))
            throw ParseError{5, 0, "invalid BufferedStream Flush signature"};
        kind = Entry::Flush;
        sig = {{}, {}, true};
        legacy_op = static_cast<uint32_t>(StreamOp::Flush);
        matched = true;
    } else if (name == "Read") {
        if (typed::Shape(source, sig_blob).end({0x20, 3, 8, 0x1d, 5, 8, 8})) {
            kind = Entry::ReadArray;
            sig = {i32, {arr, i32, i32}, true};
            legacy_op = static_cast<uint32_t>(StreamOp::Read);
            matched = true;
        } else {
            typed::Shape s(source, sig_blob);
            if (s.take({0x20, 1, 8, 0x15, 0x11}) && s.runtime("Span`1") && s.end({1, 5})) {
                kind = Entry::ReadSpan;
                sig = {i32, {bspan}, true};
                legacy_op = static_cast<uint32_t>(StreamOp::ReadSpan);
                matched = true;
            } else {
                throw ParseError{5, 0, "invalid BufferedStream Read signature"};
            }
        }
    } else if (name == "ReadByte") {
        if (!typed::Shape(source, sig_blob).end({0x20, 0, 8}))
            throw ParseError{5, 0, "invalid BufferedStream ReadByte signature"};
        kind = Entry::ReadByte;
        sig = {i32, {}, true};
        legacy_op = static_cast<uint32_t>(StreamOp::ReadByte);
        matched = true;
    } else if (name == "Write") {
        if (typed::Shape(source, sig_blob).end({0x20, 3, 1, 0x1d, 5, 8, 8})) {
            kind = Entry::WriteArray;
            sig = {{}, {arr, i32, i32}, true};
            legacy_op = static_cast<uint32_t>(StreamOp::Write);
            matched = true;
        } else {
            typed::Shape s(source, sig_blob);
            if (s.take({0x20, 1, 1, 0x15, 0x11}) && s.runtime("ReadOnlySpan`1") && s.end({1, 5})) {
                kind = Entry::WriteSpan;
                sig = {{}, {rospan}, true};
                legacy_op = static_cast<uint32_t>(StreamOp::WriteSpan);
                matched = true;
            } else {
                throw ParseError{5, 0, "invalid BufferedStream Write signature"};
            }
        }
    } else if (name == "WriteByte") {
        if (!typed::Shape(source, sig_blob).end({0x20, 1, 1, 5}))
            throw ParseError{5, 0, "invalid BufferedStream WriteByte signature"};
        kind = Entry::WriteByte;
        sig = {{}, {i32}, true};
        legacy_op = static_cast<uint32_t>(StreamOp::WriteByte);
        matched = true;
    } else if (name == "Seek") {
        typed::Shape s(source, sig_blob);
        if (!s.take({0x20, 2, 10, 10, 0x11}) || !s.runtime("SeekOrigin", "System.IO") || !s.end())
            throw ParseError{5, 0, "invalid BufferedStream Seek signature"};
        kind = Entry::Seek;
        sig = {i64, {i64, i32}, true};
        legacy_op = static_cast<uint32_t>(StreamOp::Seek);
        matched = true;
    } else if (name == "CopyTo") {
        typed::Shape s(source, sig_blob);
        if (!s.take({0x20, 2, 1, 0x12}) || !s.runtime("Stream", "System.IO") || !s.end({8}))
            throw ParseError{5, 0, "invalid BufferedStream CopyTo signature"};
        kind = Entry::CopyToSized;
        sig = {{}, {stream_type, i32}, true};
        legacy_op = static_cast<uint32_t>(StreamOp::BufferedCopy);
        matched = true;
    }
    if (!matched) return nullptr;
    if (&source.pe.bytes() != &source.image.bytes) throw ParseError{3, 0, "foreign BufferedStream source"};
    if (!has_core || (bs_facade && !has_runtime))
        throw ParseError{5, 0, "missing BufferedStream CoreLib dependency"};

    if (!index_) index_ = std::make_unique<Index>(images_);
    auto& idx = *index_;
    if (!idx.by_image.count(&source.image)) throw ParseError{3, 0, "unregistered BufferedStream source"};
    const auto& from = *idx.by_image.at(&source.image);
    const auto target_type = idx.catalog.resolve(bs_facade ? facade : core_identity, "System.IO.BufferedStream");
    const auto& core = *idx.modules.at(target_type.module);
    if (core.identity != core_identity || core.module_init ||
        (idx.private_scope && !idx.registered_framework.count(&core.image)))
        throw ParseError{4, 0, "invalid BufferedStream dependency"};

    const auto bound = metadata::resolve_method_hierarchy(
        from.signatures(), token, core.signatures(), idx.catalog);
    if (bound.hierarchy.size() != 1 || bound.referenced_module != target_type.module ||
        bound.declaring_module != target_type.module ||
        bound.declaring_type != (0x02000000u | target_type.type_rid) ||
        bound.target_mvid != core.image.mvid)
        throw ParseError{4, 0, "invalid BufferedStream method binding"};
    const auto& resolved = core.image.methods.at((bound.method_token & 0xffffffu) - 1);
    if (resolved.token != bound.method_token || resolved.name != name || core.needs_init(resolved))
        throw ParseError{5, 0, "invalid BufferedStream target method"};

    (void)ensure_buffered_stream_graph(source);
    auto plan = std::make_unique<typed::LinkedBufferedStream>(
        idx.buffered_stream_graph, kind, typed::io_record::buffered_stream, std::move(sig), legacy_op);
    if (plan->target().token != resolved.token)
        throw ParseError{5, 0, "BufferedStream CoreLib method mismatch"};
    const auto inserted = idx.buffered_stream_sites.emplace(
        std::make_pair(&source.image, token), std::move(plan));
    return inserted.first->second.get();
}
