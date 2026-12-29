// Included inside Engine (execute.cpp) to dispatch LinkedStreamText calls.

Value invoke_linked_stream_text(const LinkedStreamText& program, [[maybe_unused]] const Call& bound,
                                const Value& receiver, const std::vector<Value>& args,
                                [[maybe_unused]] uint32_t opcode, Location site) {
    const bool construct = program.constructs();
    if (!construct) site.nonnull(receiver);

    LinkedStreamText::Host host{};
    host.memory = &memory_streams_;
    host.text_streams = &text_streams_;
    host.bytes = &bytes_;
    host.chars = &chars_;
    host.strings = &strings_;
    host.encoding_serial = &encoding_serial_;
    host.empty_byte_array = empty_stream_buffer();
    if (!empty_chars_) empty_chars_ = chars_.create(0);
    host.empty_char_array = empty_chars_;

    uint32_t target_handle = 0;
    if (construct) {
        target_handle = text_streams_.allocate_linked(program.is_writer());
    } else {
        target_handle = receiver.bits;
    }

    std::vector<LinkedStreamText::Arg> packed;
    packed.reserve(args.size());
    for (size_t i = 0; i < args.size(); ++i) {
        const auto& v = args[i];
        LinkedStreamText::Arg a{};
        a.kind = v.kind;
        a.index = v.index;
        a.count = v.count;
        a.bits = v.numeric().bits;
        packed.push_back(a);
    }

    LinkedStreamText::Observer obs;
    const LinkedStreamText::Observer* obs_ptr = nullptr;
#ifdef NOVACLR_BCL_AUDIT
    if (plan_.image != nullptr) {
        const auto caller_tok = site.token;
        const auto caller_il = site.il;
        const auto caller_op = bound.method;
        const auto* caller_sha = plan_.image->sha256.data();
        obs.event = [caller_tok, caller_il, caller_op, caller_sha](
            const metadata::Image& caller_img, uint32_t from_tok, const std::string&,
            uint32_t from_il, uint32_t from_op, const metadata::Image& tgt_img,
            uint32_t tgt_tok, const std::string& tgt_full, const char* ev) {
            const auto sep = tgt_full.rfind("::");
            const std::string ttype = sep == std::string::npos ? std::string{} : tgt_full.substr(0, sep);
            const std::string tname = sep == std::string::npos ? tgt_full : tgt_full.substr(sep + 2);
            if (!from_tok) {
                priority_linked(caller_sha, caller_tok, caller_il, caller_op,
                                tgt_img.sha256.data(), tgt_tok, ttype.c_str(), tname.c_str(), ev);
            } else {
                priority_linked(caller_img.sha256.data(), from_tok, from_il, from_op,
                                tgt_img.sha256.data(), tgt_tok, ttype.c_str(), tname.c_str(), ev);
            }
        };
        obs_ptr = &obs;
    }
#else
    (void)obs;
#endif

    const auto emit_dispatch = [&](uint32_t code) {
#ifdef NOVACLR_PRIORITY_TRACE
        priority_trace(program.target().type.c_str(), program.target().name.c_str(),
                       site.token, site.il, code, program.target().token);
#else
        (void)code;
#endif
    };

    LinkedStreamText::Failure failure{};
    LinkedStreamText::Arg out{};
    try {
        out = program.invoke(host, target_handle, packed, obs_ptr, failure);
    } catch (const CodecFault& fault) {
        if (construct) text_streams_.rollback_linked(target_handle);
        emit_dispatch(0x20001u);
        if (fault.encode) codec_fault(true, fault.index, fault.invalid[0], fault.invalid[1], site);
        const auto invalid = bytes_.create(static_cast<int32_t>(fault.count));
        for (uint32_t i = 0; i < fault.count; ++i)
            bytes_.write(invalid, i, static_cast<uint8_t>(fault.invalid[i]));
        codec_fault(false, fault.index, invalid, 0, site);
    } catch (const io_record::BadArgument& error) {
        if (construct) text_streams_.rollback_linked(target_handle);
        emit_dispatch(0x20001u);
        const auto id = exception_id(error.type, site);
        auto& record = exception_types_.at(id - 1);
        if (!error.name.empty()) record.parameter = strings_.create(error.name);
        record.message = exception_text(strings_, error.type, 0, record.parameter, 0);
        throw Raised{{6, site.token, site.il, error.type}, id};
    } catch (const StorageError& err) {
        if (construct) text_streams_.rollback_linked(target_handle);
        site.error(err.status, err.reason);
    }

    if (!failure.type.empty()) {
        if (construct) text_streams_.rollback_linked(target_handle);
        emit_dispatch(0x20001u);
        if (failure.status != 6) site.error(static_cast<int32_t>(failure.status), "text stream runtime error");
        const auto intern_type = [](const std::string& t) -> const char* {
            if (t == "System.ArgumentNullException") return "System.ArgumentNullException";
            if (t == "System.ArgumentOutOfRangeException") return "System.ArgumentOutOfRangeException";
            if (t == "System.ArgumentException") return "System.ArgumentException";
            if (t == "System.ObjectDisposedException") return "System.ObjectDisposedException";
            if (t == "System.InvalidOperationException") return "System.InvalidOperationException";
            if (t == "System.NotSupportedException") return "System.NotSupportedException";
            if (t == "System.IO.IOException") return "System.IO.IOException";
            if (t == "System.IO.EndOfStreamException") return "System.IO.EndOfStreamException";
            if (t == "System.IndexOutOfRangeException") return "System.IndexOutOfRangeException";
            if (t == "System.NullReferenceException") return "System.NullReferenceException";
            if (t == "System.OverflowException") return "System.OverflowException";
            return "System.Exception";
        };
        const char* reason = intern_type(failure.type);
        const auto id = exception_id(reason, site);
        auto& record = exception_types_.at(id - 1);
        if (!failure.param.empty()) record.parameter = strings_.create(failure.param);
        record.message = !failure.message.empty()
            ? strings_.create(failure.message)
            : exception_text(strings_, reason, 0, record.parameter, 0);
        throw Raised{{6, site.token, site.il, reason}, id};
    }

    emit_dispatch(0x20000u);
    if (construct) return {target_handle, Kind::IoRecord};
    const auto rk = program.signature().result.kind;
    if (rk == Kind::Void) return {};
    return Value::from({rk, out.bits});
}
