    // Linked System.IO.BufferedStream & derived System.IO.Stream execution helpers.
    uint32_t observe_byte_array(uint32_t id) {
        if (!id) return 0u;
        const auto it = byte_weak_id_.find(id);
        if (it != byte_weak_id_.end()) return it->second;
        const uint32_t obj = storage_.object(0);
        byte_weak_id_.emplace(id, obj);
        weak_to_byte_.emplace(obj, id);
        return obj;
    }

    uint32_t observed_byte_array(uint32_t obj) const {
        const auto it = weak_to_byte_.find(obj);
        return it == weak_to_byte_.end() ? 0u : it->second;
    }

    uint32_t observe_stream(uint32_t id) {
        if (!id) return 0u;
        const auto it = stream_weak_id_.find(id);
        if (it != stream_weak_id_.end()) return it->second;
        const uint32_t obj = storage_.object(0);
        stream_weak_id_.emplace(id, obj);
        weak_to_stream_.emplace(obj, id);
        return obj;
    }

    uint32_t observed_stream(uint32_t obj) const {
        const auto it = weak_to_stream_.find(obj);
        return it == weak_to_stream_.end() ? 0u : it->second;
    }

    static uint64_t pack_stream_value(Value value) noexcept {
        if (!value.bits || value.kind == Kind::Null) return 0u;
        return LinkedBufferedStream::pack_stream(value.bits, value.kind == Kind::Object);
    }

    static Value unpack_stream_value(uint64_t ref) noexcept {
        if (!ref) return {0u, Kind::Null};
        return {LinkedBufferedStream::unpack_stream(ref),
                LinkedBufferedStream::is_object_stream(ref) ? Kind::Object : Kind::IoRecord};
    }

    uint32_t stream_subclass_override(uint32_t type_token, LinkedBufferedStream::StreamSlot slot) const {
        using Slot = LinkedBufferedStream::StreamSlot;
        if (!type_token) return 0u;
        std::string_view expected_name;
        size_t expected_params = 0;
        bool want_span = false;
        bool want_rospan = false;
        switch (slot) {
        case Slot::GetCanRead:  expected_name = "get_CanRead";  expected_params = 0; break;
        case Slot::GetCanWrite: expected_name = "get_CanWrite"; expected_params = 0; break;
        case Slot::GetCanSeek:  expected_name = "get_CanSeek";  expected_params = 0; break;
        case Slot::GetLength:   expected_name = "get_Length";   expected_params = 0; break;
        case Slot::GetPosition: expected_name = "get_Position"; expected_params = 0; break;
        case Slot::SetPosition: expected_name = "set_Position"; expected_params = 1; break;
        case Slot::Flush:       expected_name = "Flush";        expected_params = 0; break;
        case Slot::ReadArray:   expected_name = "Read";         expected_params = 3; break;
        case Slot::ReadSpan:    expected_name = "Read";         expected_params = 1; want_span = true; break;
        case Slot::ReadByte:    expected_name = "ReadByte";     expected_params = 0; break;
        case Slot::WriteArray:  expected_name = "Write";        expected_params = 3; break;
        case Slot::WriteSpan:   expected_name = "Write";        expected_params = 1; want_rospan = true; break;
        case Slot::WriteByte:   expected_name = "WriteByte";    expected_params = 1; break;
        case Slot::Seek:        expected_name = "Seek";         expected_params = 2; break;
        case Slot::SetLength:   expected_name = "SetLength";    expected_params = 1; break;
        case Slot::CopyToSized: expected_name = "CopyTo";       expected_params = 2; break;
        case Slot::Close:       expected_name = "Close";        expected_params = 0; break;
        case Slot::DisposeBool: expected_name = "Dispose";      expected_params = 1; break;
        case Slot::Dispose:     return 0u;
        }
        for (const auto& entry : plan_.methods) {
            const auto& fn = entry.second;
            if (fn.owner != type_token || fn.owner_instance || !fn.method_arguments.empty()) continue;
            if (!fn.method || !(fn.method->flags & 0x40u)) continue;
            if (fn.method->name != expected_name || fn.signature.parameters.size() != expected_params) continue;
            if (want_span && fn.signature.parameters[0].kind != Kind::ByteSpan) continue;
            if (want_rospan && fn.signature.parameters[0].kind != Kind::ReadOnlyByteSpan) continue;
            return entry.first;
        }
        return 0u;
    }

    bool is_stream_subclass(uint32_t type_token) const {
        if (!type_token) return false;
        const auto cls = plan_.classes.find(type_token);
        if (cls == plan_.classes.end() || (cls->second.base >> 24) != 1u) return false;
        using Slot = LinkedBufferedStream::StreamSlot;
        return stream_subclass_override(type_token, Slot::GetCanRead) != 0 &&
               stream_subclass_override(type_token, Slot::ReadArray) != 0 &&
               stream_subclass_override(type_token, Slot::WriteArray) != 0;
    }

    bool is_linked_buffered_stream(Value value, uint32_t& unwrapped_out) const {
        if (value.kind != Kind::IoRecord || !value.bits || !io_record::BufferedStreams::is_buffered(value.bits))
            return false;
        const uint32_t unwrapped = buffered_streams_.unwrap_sync(value.bits);
        if (!buffered_stream_runtime_.instances.count(unwrapped)) return false;
        unwrapped_out = unwrapped;
        return true;
    }

    void invoke_builtin_stream_slot(uint32_t stream_id, LinkedBufferedStream::StreamSlot slot,
                                    const LinkedBufferedStream::CallArgs& args,
                                    LinkedBufferedStream::CallResult& out) {
        using Slot = LinkedBufferedStream::StreamSlot;
        using Op = io_record::StreamOp;
        if (!io_record::MemoryStreams::is_stream(stream_id)) {
            out.error_status = 5;
            out.error_reason = "unsupported underlying stream for BufferedStream";
            return;
        }
        try {
            switch (slot) {
            case Slot::GetCanRead:
                out.i64 = static_cast<int64_t>(memory_streams_.invoke(bytes_, stream_id, Op::CanRead, 0, 0, 0));
                break;
            case Slot::GetCanWrite:
                out.i64 = static_cast<int64_t>(memory_streams_.invoke(bytes_, stream_id, Op::CanWrite, 0, 0, 0));
                break;
            case Slot::GetCanSeek:
                out.i64 = static_cast<int64_t>(memory_streams_.invoke(bytes_, stream_id, Op::CanSeek, 0, 0, 0));
                break;
            case Slot::GetLength:
                out.i64 = static_cast<int64_t>(memory_streams_.invoke(bytes_, stream_id, Op::Length, 0, 0, 0));
                break;
            case Slot::GetPosition:
                out.i64 = static_cast<int64_t>(memory_streams_.invoke(bytes_, stream_id, Op::Position, 0, 0, 0));
                break;
            case Slot::SetPosition:
                (void)memory_streams_.invoke(bytes_, stream_id, Op::Move, static_cast<uint64_t>(args.i0), 0, 0);
                break;
            case Slot::Flush:
                (void)memory_streams_.invoke(bytes_, stream_id, Op::Flush, 0, 0, 0);
                break;
            case Slot::Seek:
                out.i64 = static_cast<int64_t>(memory_streams_.invoke(
                    bytes_, stream_id, Op::Seek, static_cast<uint64_t>(args.i0), static_cast<uint32_t>(args.i1), 0));
                break;
            case Slot::SetLength:
                (void)memory_streams_.invoke(bytes_, stream_id, Op::SetLength, static_cast<uint64_t>(args.i0), 0, 0);
                break;
            case Slot::ReadArray:
                out.i64 = static_cast<int64_t>(memory_streams_.invoke(
                    bytes_, stream_id, Op::Read, args.arr, static_cast<uint32_t>(args.i0),
                    static_cast<uint32_t>(args.i1)));
                break;
            case Slot::WriteArray:
                (void)memory_streams_.invoke(
                    bytes_, stream_id, Op::Write, args.arr, static_cast<uint32_t>(args.i0),
                    static_cast<uint32_t>(args.i1));
                break;
            case Slot::ReadSpan: {
                if (!args.span.stack_backed) {
                    out.i64 = static_cast<int64_t>(memory_streams_.span_io(
                        bytes_, stream_id, Op::ReadSpan, args.span.handle, args.span.offset, args.span.length, 0, false));
                } else {
                    const uint32_t tmp = args.span.length ? bytes_.create(static_cast<int32_t>(args.span.length)) : 0u;
                    const uint32_t n = memory_streams_.span_io(
                        bytes_, stream_id, Op::ReadSpan, tmp, 0, args.span.length, 0, false);
                    for (uint32_t i = 0; i < n; ++i)
                        blocks_.write(args.span.handle, args.span.offset + i, 1, bytes_.read(tmp, i));
                    out.i64 = static_cast<int64_t>(n);
                }
                break;
            }
            case Slot::WriteSpan: {
                if (!args.span.stack_backed) {
                    (void)memory_streams_.span_io(
                        bytes_, stream_id, Op::WriteSpan, args.span.handle, args.span.offset, args.span.length, 0, false);
                } else {
                    const uint32_t tmp = args.span.length ? bytes_.create(static_cast<int32_t>(args.span.length)) : 0u;
                    for (uint32_t i = 0; i < args.span.length; ++i)
                        bytes_.write(tmp, i, static_cast<uint8_t>(blocks_.read(args.span.handle, args.span.offset + i, 1)));
                    (void)memory_streams_.span_io(
                        bytes_, stream_id, Op::WriteSpan, tmp, 0, args.span.length, 0, false);
                }
                break;
            }
            case Slot::ReadByte:
                out.i64 = interp::signed_bits(static_cast<uint32_t>(
                    memory_streams_.invoke(bytes_, stream_id, Op::ReadByte, 0, 0, 0)));
                break;
            case Slot::WriteByte:
                (void)memory_streams_.invoke(bytes_, stream_id, Op::WriteByte, static_cast<uint32_t>(args.i0), 0, 0);
                break;
            case Slot::Close:
            case Slot::Dispose:
                (void)memory_streams_.invoke(bytes_, stream_id, Op::Close, 0, 0, 0);
                break;
            case Slot::DisposeBool:
                if (args.i0) (void)memory_streams_.invoke(bytes_, stream_id, Op::Close, 0, 0, 0);
                break;
            default:
                out.error_status = 5;
                out.error_reason = "unsupported built-in stream slot";
                break;
            }
        } catch (const io_record::BadArgument& err) {
            out.threw = true;
            out.fault.reason = err.type;
            out.fault.parameter = std::u16string(err.name);
            out.fault.arity = err.name.empty() ? 0 : 1;
            if (std::string_view(err.type) == "System.ObjectDisposedException") {
                out.fault.message = u"Cannot access a closed Stream.";
                out.fault.hresult = 0x80131622u;
                out.fault.arity = 2;
            }
        } catch (const StorageError& err) {
            if (err.status == 6) {
                out.threw = true;
                out.fault.reason = err.reason;
            } else {
                out.error_status = err.status;
                out.error_reason = err.reason;
            }
        }
    }

    Value execute_linked_buffered_stream(Frame& frame, const Instruction& ins, const LinkedBufferedStream& entry,
                                         uint64_t receiver_ref, const LinkedBufferedStream::CallArgs& call_args,
                                         const std::vector<Value>& root_args, Value root_receiver,
                                         Location site, bool remove_on_throw = false) {
        if (frames_.size() >= depth_) site.error(7, "buffered stream call depth");
        CallbackFrame roots(callbacks_, root_receiver, root_args);
        const auto* source = frame.function->origin ? frame.function->origin : plan_.image;
#ifdef NOVACLR_BCL_AUDIT
        const auto* core_digest = entry.image().sha256.data();
        const auto* app_digest = plan_.image->sha256.data();
        linked_event(frame, ins, entry.image(), entry.target(), "enter");
#endif
        LinkedBufferedStream::Host host{};
        host.read_stack = [&](uint32_t block, uint32_t offset) -> uint8_t {
            return static_cast<uint8_t>(blocks_.read(block, offset, 1));
        };
        host.write_stack = [&](uint32_t block, uint32_t offset, uint8_t value) {
            blocks_.write(block, offset, 1, value);
        };
        host.stack_size = [&](uint32_t block) -> uint32_t {
            return static_cast<uint32_t>(blocks_.size(block));
        };
        host.has_override = [&](uint32_t obj, LinkedBufferedStream::StreamSlot slot) -> bool {
            return stream_subclass_override(storage_.type(obj), slot) != 0;
        };
        host.invoke_override = [&](const Method& caller, const Instruction& call_site, const Method& slot_method,
                                   uint32_t obj, LinkedBufferedStream::StreamSlot slot,
                                   const LinkedBufferedStream::CallArgs& args,
                                   LinkedBufferedStream::CallResult& out) {
            const uint32_t target_tok = stream_subclass_override(storage_.type(obj), slot);
            if (!target_tok) {
                out.error_status = 5;
                out.error_reason = "missing derived Stream override";
                return;
            }
#ifdef NOVACLR_BCL_AUDIT
            const auto& fn = plan_.methods.at(target_tok);
#endif
            std::vector<Value> cb_args;
            cb_args.reserve(4);
            cb_args.push_back({obj, Kind::Object});
            using Slot = LinkedBufferedStream::StreamSlot;
            switch (slot) {
            case Slot::SetPosition:
            case Slot::SetLength:
                cb_args.push_back(Value::from({Kind::I64, static_cast<uint64_t>(args.i0)}));
                break;
            case Slot::Seek:
                cb_args.push_back(Value::from({Kind::I64, static_cast<uint64_t>(args.i0)}));
                cb_args.push_back(Value::number(static_cast<uint32_t>(args.i1)));
                break;
            case Slot::ReadArray:
            case Slot::WriteArray:
                cb_args.push_back({args.arr, Kind::ByteArray});
                cb_args.push_back(Value::number(static_cast<uint32_t>(args.i0)));
                cb_args.push_back(Value::number(static_cast<uint32_t>(args.i1)));
                break;
            case Slot::ReadSpan: {
                Value sp{args.span.handle, Kind::ByteSpan};
                sp.index = args.span.offset;
                sp.count = args.span.length;
                // A stack block is addressed by its handle. frame denotes a local slot.
                sp.stack_backed = args.span.stack_backed;
                cb_args.push_back(sp);
                break;
            }
            case Slot::WriteSpan: {
                Value sp{args.span.handle, Kind::ReadOnlyByteSpan};
                sp.index = args.span.offset;
                sp.count = args.span.length;
                sp.read_only = true;
                // A stack block is addressed by its handle. frame denotes a local slot.
                sp.stack_backed = args.span.stack_backed;
                cb_args.push_back(sp);
                break;
            }
            case Slot::WriteByte:
            case Slot::DisposeBool:
                cb_args.push_back(Value::number(static_cast<uint32_t>(args.i0)));
                break;
            case Slot::CopyToSized:
                cb_args.push_back(unpack_stream_value(args.stream));
                cb_args.push_back(Value::number(static_cast<uint32_t>(args.i0)));
                break;
            default:
                break;
            }
            CallbackFrame cb_roots(callbacks_, {obj, Kind::Object}, cb_args);
#ifdef NOVACLR_BCL_AUDIT
            priority_linked(core_digest, caller.token, call_site.il, slot_method.token,
                            app_digest, target_tok, fn.method->type.c_str(), fn.method->name.c_str(), "callback");
#else
            (void)caller; (void)call_site; (void)slot_method;
#endif
            try {
                const Value ret = enter(target_tok, std::move(cb_args), site);
#ifdef NOVACLR_BCL_AUDIT
                priority_linked(core_digest, caller.token, call_site.il, slot_method.token,
                                app_digest, target_tok, fn.method->type.c_str(), fn.method->name.c_str(), "callback-return");
#endif
                if (ret.kind == Kind::I64) out.i64 = static_cast<int64_t>(ret.numeric().bits);
                else if (ret.kind == Kind::I32) out.i64 = static_cast<int64_t>(ret.integer());
            } catch (const Raised& raised) {
#ifdef NOVACLR_BCL_AUDIT
                priority_linked(core_digest, caller.token, call_site.il, slot_method.token,
                                app_digest, target_tok, fn.method->type.c_str(), fn.method->name.c_str(), "callback-unwind");
#endif
                out.threw = true;
                out.fault.reason = raised.error.reason;
                out.fault.raised_id = raised.id;
            } catch (const ir::Error& err) {
                out.error_status = err.status;
                out.error_reason = err.reason;
            }
        };
        host.invoke_builtin = [&](uint32_t stream_id, LinkedBufferedStream::StreamSlot slot,
                                  const LinkedBufferedStream::CallArgs& args,
                                  LinkedBufferedStream::CallResult& out) {
            invoke_builtin_stream_slot(stream_id, slot, args, out);
        };
        host.stream_name = [&](uint64_t ref) -> std::u16string {
            if (!ref) return {};
            if (LinkedBufferedStream::is_object_stream(ref)) {
                const uint32_t t = storage_.type(LinkedBufferedStream::unpack_stream(ref));
                for (const auto& kv : plan_.methods) {
                    if (kv.second.owner == t && kv.second.method) {
                        const auto& tn = kv.second.method->type;
                        const auto dot = tn.find_last_of(".+");
                        const std::string_view short_name = dot == std::string::npos ? std::string_view(tn) : std::string_view(tn).substr(dot + 1);
                        return std::u16string(short_name.begin(), short_name.end());
                    }
                }
                return u"Stream";
            }
            const uint32_t sid = LinkedBufferedStream::unpack_stream(ref);
            if (io_record::BufferedStreams::is_buffered(sid)) return u"BufferedStream";
            if (memory_streams_.is_null_instance(sid)) return u"NullStream";
            return u"MemoryStream";
        };
#ifdef NOVACLR_BCL_AUDIT
        host.on_event = [&](const Method& caller, const Instruction& call_site,
                            const Method& callee, const char* kind) {
            const uint32_t operand = std::string_view(kind) == "throw" ? 0u : call_site.operand;
            priority_linked(core_digest, caller.token, call_site.il, operand,
                            core_digest, callee.token, callee.type.c_str(), callee.name.c_str(), kind);
        };
#endif
        interp::Options options;
        options.budget = remaining_;
        options.max_depth = depth_ - static_cast<uint32_t>(frames_.size());
        LinkedBufferedStream::Fault fault{};
        LinkedBufferedStream::CallResult call_out{};
        const auto outcome = entry.execute(bytes_, strings_, buffered_stream_runtime_, host,
                                           receiver_ref, call_args, options, &fault, &call_out);
        if (outcome.steps > remaining_) site.error(7, "buffered stream instruction budget");
        remaining_ -= outcome.steps;
        const bool thrown = outcome.status == 6;
        if (outcome.status && !thrown) {
            if (remove_on_throw) buffered_stream_runtime_.instances.erase(LinkedBufferedStream::unpack_stream(receiver_ref));
            throw ir::Error{outcome.status, outcome.method->token, outcome.il_offset, outcome.reason,
                            outcome.image, source, frame.function->method->token, ins.il};
        }
#ifdef NOVACLR_BCL_AUDIT
        linked_event(frame, ins, entry.image(), entry.target(), thrown ? "unwind" : "return");
        priority_trace(entry.target().type.c_str(), entry.target().name.c_str(),
                       frame.function->method->token, ins.il, thrown ? 0x20001u : 0x20000u, entry.target().token);
#endif
        if (thrown) {
            if (remove_on_throw) buffered_stream_runtime_.instances.erase(LinkedBufferedStream::unpack_stream(receiver_ref));
            uint32_t id = fault.raised_id;
            if (!id) {
                id = exception_id(outcome.reason, site);
                if (fault.reason) {
                    auto& record = exception_types_.at(id - 1);
                    record.arity = fault.arity;
                    if (!fault.parameter.empty()) record.parameter = strings_.create(fault.parameter);
                    if (!fault.message.empty()) record.original = strings_.create(fault.message);
                    if (fault.has_actual) record.actual = Value::number(static_cast<uint32_t>(fault.actual));
                    if (fault.hresult) record.hresult = fault.hresult;
                    if (std::string_view(fault.reason) == "System.ObjectDisposedException") {
                        record.message = record.original;
                    } else if (std::string_view(fault.reason) == "System.ArgumentNullException" &&
                               fault.message.empty()) {
                        record.message = exception_text(strings_, outcome.reason, 0, record.parameter);
                    } else if (!fault.message.empty()) {
                        record.message = exception_text(strings_, outcome.reason, record.original, record.parameter);
                    }
                }
            }
            throw Raised{{6, outcome.method->token, outcome.il_offset, outcome.reason,
                          outcome.image, source, frame.function->method->token, ins.il}, id};
        }
        const auto res_kind = entry.signature().result.kind;
        if (res_kind == Kind::Void) return {};
        if (res_kind == Kind::I32) return Value::number(static_cast<uint32_t>(call_out.i64));
        if (res_kind == Kind::I64) return Value::from({Kind::I64, static_cast<uint64_t>(call_out.i64)});
        if (res_kind == Kind::IoRecord) return unpack_stream_value(call_out.stream);
        return {};
    }

    static bool map_stream_op_to_entry(io_record::StreamOp op, bool is_buffered_receiver,
                                       LinkedBufferedStream::EntryKind& kind,
                                       LinkedBufferedStream::StreamSlot& slot, bool& has_slot) {
        using Op = io_record::StreamOp;
        using Entry = LinkedBufferedStream::EntryKind;
        using Slot = LinkedBufferedStream::StreamSlot;
        has_slot = true;
        switch (op) {
        case Op::CanRead:      kind = Entry::GetCanRead;  slot = Slot::GetCanRead;  return true;
        case Op::CanWrite:     kind = Entry::GetCanWrite; slot = Slot::GetCanWrite; return true;
        case Op::CanSeek:      kind = Entry::GetCanSeek;  slot = Slot::GetCanSeek;  return true;
        case Op::Length:       kind = Entry::GetLength;   slot = Slot::GetLength;   return true;
        case Op::Position:     kind = Entry::GetPosition; slot = Slot::GetPosition; return true;
        case Op::Move:         kind = Entry::SetPosition; slot = Slot::SetPosition; return true;
        case Op::Flush:        kind = Entry::Flush;       slot = Slot::Flush;       return true;
        case Op::Read:         kind = Entry::ReadArray;   slot = Slot::ReadArray;   return true;
        case Op::ReadSpan:     kind = is_buffered_receiver ? Entry::ReadSpan : Entry::StreamReadSpan; slot = Slot::ReadSpan; return true;
        case Op::ReadByte:     kind = is_buffered_receiver ? Entry::ReadByte : Entry::StreamReadByte; slot = Slot::ReadByte; return true;
        case Op::Write:        kind = Entry::WriteArray;  slot = Slot::WriteArray;  return true;
        case Op::WriteSpan:    kind = is_buffered_receiver ? Entry::WriteSpan : Entry::StreamWriteSpan; slot = Slot::WriteSpan; return true;
        case Op::WriteByte:    kind = is_buffered_receiver ? Entry::WriteByte : Entry::StreamWriteByte; slot = Slot::WriteByte; return true;
        case Op::Seek:         kind = Entry::Seek;        slot = Slot::Seek;        return true;
        case Op::SetLength:    kind = Entry::SetLength;   slot = Slot::SetLength;   return true;
        case Op::CopyTo:       kind = Entry::CopyToDefault; has_slot = false;       return true;
        case Op::BufferedCopy: kind = is_buffered_receiver ? Entry::CopyToSized : Entry::StreamCopyToSized; slot = Slot::CopyToSized; return true;
        case Op::Close:        kind = Entry::Close;       slot = Slot::Close;       return true;
        case Op::ExactSpan:    kind = Entry::ReadExactlySpan; has_slot = false;     return true;
        case Op::Exact:        kind = Entry::ReadExactlyArray; has_slot = false;    return true;
        case Op::AtLeast:      kind = Entry::ReadAtLeastSpan; has_slot = false;     return true;
        default:               return false;
        }
    }

    static LinkedBufferedStream::CallArgs pack_entry_args(LinkedBufferedStream::EntryKind kind,
                                                          const std::vector<Value>& args) {
        using Entry = LinkedBufferedStream::EntryKind;
        LinkedBufferedStream::CallArgs out{};
        switch (kind) {
        case Entry::CtorDefault:
        case Entry::CopyToDefault:
            out.stream = pack_stream_value(args.at(0));
            break;
        case Entry::CtorSized:
        case Entry::CopyToSized:
        case Entry::StreamCopyToSized:
            out.stream = pack_stream_value(args.at(0));
            out.i0 = args.at(1).integer();
            break;
        case Entry::SetPosition:
        case Entry::SetLength:
            out.i0 = static_cast<int64_t>(args.at(0).numeric().bits);
            break;
        case Entry::Seek:
            out.i0 = static_cast<int64_t>(args.at(0).numeric().bits);
            out.i1 = args.at(1).integer();
            break;
        case Entry::ReadArray:
        case Entry::WriteArray:
        case Entry::ReadExactlyArray:
            out.arr = args.at(0).bits;
            out.i0 = args.at(1).integer();
            out.i1 = args.at(2).integer();
            break;
        case Entry::ReadSpan:
        case Entry::StreamReadSpan:
        case Entry::WriteSpan:
        case Entry::StreamWriteSpan:
        case Entry::ReadExactlySpan:
            out.span = {args.at(0).bits, args.at(0).index, args.at(0).count, args.at(0).stack_backed};
            break;
        case Entry::ReadAtLeastSpan:
            out.span = {args.at(0).bits, args.at(0).index, args.at(0).count, args.at(0).stack_backed};
            out.i0 = args.at(1).integer();
            out.i1 = args.at(2).integer();
            break;
        case Entry::WriteByte:
        case Entry::StreamWriteByte:
            out.i0 = args.at(0).integer();
            break;
        default:
            break;
        }
        return out;
    }

    enum class StreamDispatch { Unhandled, Done, Local };

    StreamDispatch try_linked_buffered_stream(Frame& frame, const Instruction& ins, const Call& bound,
                                              bool construct, Value receiver, std::vector<Value>& args,
                                              Location site, uint32_t& local_method,
                                              std::vector<Value>& local_args, Value& local_receiver) {
        using Entry = LinkedBufferedStream::EntryKind;
        using Slot = LinkedBufferedStream::StreamSlot;
        using Op = io_record::StreamOp;

        // 1. IDisposable.Dispose on a linked BufferedStream or custom derived Stream.
        if (bound.builtin == Builtin::Observer && bound.owner == subscription) {
            uint32_t unwrapped = 0;
            if (is_linked_buffered_stream(receiver, unwrapped)) {
                if (ins.op != 0x6f || ins.constraint || !args.empty() || bound.signature.result.kind != Kind::Void)
                    site.error(3, "invalid buffered stream disposal");
                const auto* entry = plan_.dependencies
                    ? plan_.dependencies->buffered_stream_op(static_cast<uint32_t>(Entry::Dispose)) : nullptr;
                if (!entry) site.error(5, "missing BufferedStream Dispose graph");
                (void)execute_linked_buffered_stream(frame, ins, *entry,
                    LinkedBufferedStream::pack_stream(unwrapped, false), {}, args, receiver, site);
                return StreamDispatch::Done;
            }
            if (receiver.kind == Kind::Object && receiver.bits && is_stream_subclass(storage_.type(receiver.bits))) {
                if (ins.op != 0x6f || ins.constraint || !args.empty() || bound.signature.result.kind != Kind::Void)
                    site.error(3, "invalid derived stream disposal");
                const auto* entry = plan_.dependencies
                    ? plan_.dependencies->buffered_stream_op(static_cast<uint32_t>(Entry::Dispose)) : nullptr;
                if (entry) {
                    (void)execute_linked_buffered_stream(frame, ins, *entry,
                        LinkedBufferedStream::pack_stream(receiver.bits, true), {}, args, receiver, site);
                    return StreamDispatch::Done;
                }
                if (const uint32_t disp = stream_subclass_override(storage_.type(receiver.bits), Slot::DisposeBool)) {
                    local_method = disp;
                    local_args = {receiver, Value::number(1)};
                    local_receiver = receiver;
                    return StreamDispatch::Local;
                }
                return StreamDispatch::Done;
            }
            return StreamDispatch::Unhandled;
        }

        if (bound.builtin != Builtin::IoRecord) return StreamDispatch::Unhandled;

        // 2. Direct BufferedStream MemberRef calls (.ctor, get_UnderlyingStream, get_BufferSize, etc.).
        if (bound.owner == io_record::buffered_stream) {
            const auto* source = frame.function->origin ? frame.function->origin : plan_.image;
            const auto* bs = plan_.dependencies ? plan_.dependencies->buffered_stream(*source, bound.method) : nullptr;
            if (construct) {
                if (!bs) return StreamDispatch::Unhandled;  // Bare-load legacy BufferedStreams.
                const uint32_t id = buffered_streams_.allocate_linked();
                buffered_stream_runtime_.instances.emplace(id, LinkedBufferedStream::Instance{});
                const Value self{id, Kind::IoRecord};
                (void)execute_linked_buffered_stream(frame, ins, *bs,
                    LinkedBufferedStream::pack_stream(id, false), pack_entry_args(bs->kind(), args),
                    args, self, site, true);
                frame.stack.push_back(self);
                return StreamDispatch::Done;
            }
            if (!receiver.bits) {
                if (bs) site.nonnull(receiver);
                return StreamDispatch::Unhandled;
            }
            uint32_t unwrapped = 0;
            if (!is_linked_buffered_stream(receiver, unwrapped)) return StreamDispatch::Unhandled;
            const auto* entry = bs;
            if (!entry && plan_.dependencies) {
                if (bound.id == io_record::UnderlyingStream)
                    entry = plan_.dependencies->buffered_stream_op(static_cast<uint32_t>(Entry::GetUnderlyingStream));
                else if (bound.id == io_record::BufferSize)
                    entry = plan_.dependencies->buffered_stream_op(static_cast<uint32_t>(Entry::GetBufferSize));
                else {
                    Entry ek{};
                    Slot sl{};
                    bool hs = false;
                    if (map_stream_op_to_entry(static_cast<Op>(bound.id), true, ek, sl, hs))
                        entry = plan_.dependencies->buffered_stream_op(static_cast<uint32_t>(ek));
                }
            }
            if (!entry) site.error(5, "missing BufferedStream graph");
            const Value out = execute_linked_buffered_stream(frame, ins, *entry,
                LinkedBufferedStream::pack_stream(unwrapped, false), pack_entry_args(entry->kind(), args),
                args, receiver, site);
            if (bound.signature.result.kind != Kind::Void) frame.stack.push_back(out);
            return StreamDispatch::Done;
        }

        if (bound.owner != io_record::stream_type && bound.owner != io_record::memory_stream)
            return StreamDispatch::Unhandled;

        const auto op = static_cast<Op>(bound.id);
        if (op == Op::BaseCtor || op == Op::DisposeCore) {
            if (receiver.kind != Kind::Object) site.error(3, "invalid base Stream call");
            site.nonnull(receiver);
            return StreamDispatch::Done;
        }

        // 3. Stream::* calls on a linked BufferedStream receiver.
        uint32_t unwrapped = 0;
        if (is_linked_buffered_stream(receiver, unwrapped)) {
            if ((bound.id & 0xffff0000u) == io_record::completion::tag) {
                // Preserve the projected async contract. Its synchronous operation must
                // use the linked instance, including any pending reads or writes.
                const auto dispatch = [&](const Call& operation, const std::vector<Value>& inputs) {
                    Entry kind{};
                    Slot slot{};
                    bool has_slot = false;
                    if (!map_stream_op_to_entry(static_cast<Op>(operation.id), true, kind, slot, has_slot))
                        site.error(5, "unsupported projected BufferedStream operation");
                    const auto* entry = plan_.dependencies
                        ? plan_.dependencies->buffered_stream_op(static_cast<uint32_t>(kind)) : nullptr;
                    if (!entry) site.error(5, "missing BufferedStream graph");
                    return execute_linked_buffered_stream(frame, ins, *entry,
                        LinkedBufferedStream::pack_stream(unwrapped, false), pack_entry_args(kind, inputs),
                        inputs, receiver, site);
                };
                const auto task = io_completion_with(bound, receiver, args, site, dispatch);
                frame.stack.push_back(task);
                return StreamDispatch::Done;
            }
            if (op == Op::CanTimeout) {
                frame.stack.push_back(Value::number(0));
                return StreamDispatch::Done;
            }
            if (op == Op::Timeout) site.error(6, "System.InvalidOperationException");
            Entry ek{};
            Slot sl{};
            bool hs = false;
            if (!map_stream_op_to_entry(op, true, ek, sl, hs)) site.error(5, "unsupported BufferedStream operation");
            if (op == Op::Close && (bound.method >> 24) == 10) {
                const auto* dm = plan_.dependencies ? plan_.dependencies->diagnostic_module(*plan_.image) : nullptr;
                const uint32_t row = bound.method & 0xffffffu;
                if (dm && row && row <= dm->tables.count(10) &&
                    dm->tables.string(dm->tables.get(10, row, 1)) == "Dispose")
                    ek = Entry::Dispose;
            }
            const auto* entry = plan_.dependencies
                ? plan_.dependencies->buffered_stream_op(static_cast<uint32_t>(ek)) : nullptr;
            if (!entry) site.error(5, "missing BufferedStream graph");
            const Value out = execute_linked_buffered_stream(frame, ins, *entry,
                LinkedBufferedStream::pack_stream(unwrapped, false), pack_entry_args(ek, args),
                args, receiver, site);
            if (bound.signature.result.kind != Kind::Void) frame.stack.push_back(out);
            return StreamDispatch::Done;
        }

        // 4. Stream::* calls on a custom derived Stream subclass (Kind::Object).
        if (receiver.kind == Kind::Object && receiver.bits && is_stream_subclass(storage_.type(receiver.bits))) {
            if (op == Op::CanTimeout) {
                frame.stack.push_back(Value::number(0));
                return StreamDispatch::Done;
            }
            if (op == Op::Timeout) site.error(6, "System.InvalidOperationException");
            Entry ek{};
            Slot sl{};
            bool has_slot = false;
            if (!map_stream_op_to_entry(op, false, ek, sl, has_slot))
                site.error(5, "unsupported derived Stream operation");
            if (op == Op::Close && (bound.method >> 24) == 10) {
                const auto* dm = plan_.dependencies ? plan_.dependencies->diagnostic_module(*plan_.image) : nullptr;
                const uint32_t row = bound.method & 0xffffffu;
                if (dm && row && row <= dm->tables.count(10) &&
                    dm->tables.string(dm->tables.get(10, row, 1)) == "Dispose") {
                    ek = Entry::Dispose;
                    has_slot = false;
                }
            }
            if (has_slot) {
                if (const uint32_t ov = stream_subclass_override(storage_.type(receiver.bits), sl)) {
                    args.insert(args.begin(), receiver);
                    local_method = ov;
                    local_args = std::move(args);
                    local_receiver = receiver;
                    return StreamDispatch::Local;
                }
            }
            const auto* entry = plan_.dependencies
                ? plan_.dependencies->buffered_stream_op(static_cast<uint32_t>(ek)) : nullptr;
            if (!entry) site.error(5, "derived Stream requires CoreLib Stream graph");
            const Value out = execute_linked_buffered_stream(frame, ins, *entry,
                LinkedBufferedStream::pack_stream(receiver.bits, true), pack_entry_args(ek, args),
                args, receiver, site);
            if (bound.signature.result.kind != Kind::Void) frame.stack.push_back(out);
            return StreamDispatch::Done;
        }

        // 5. MemoryStream.CopyTo / WriteTo targeting a linked BufferedStream or custom derived Stream.
        if ((op == Op::CopyTo || op == Op::BufferedCopy || op == Op::WriteTo) &&
            receiver.kind == Kind::IoRecord && receiver.bits &&
            io_record::MemoryStreams::is_stream(receiver.bits) && !args.empty()) {
            uint32_t dest_unwrapped = 0;
            const bool dest_linked_bs = is_linked_buffered_stream(args[0], dest_unwrapped);
            const bool dest_derived = args[0].kind == Kind::Object && args[0].bits &&
                                      is_stream_subclass(storage_.type(args[0].bits));
            if (dest_linked_bs || dest_derived) {
                if (op == Op::WriteTo) {
                    uint32_t snap = 0;
                    try {
                        snap = static_cast<uint32_t>(
                            memory_streams_.invoke(bytes_, receiver.bits, Op::Snapshot, 0, 0, 0));
                    } catch (const io_record::BadArgument& err) {
                        site.error(6, err.type);
                    }
                    const uint32_t len = bytes_.size(snap);
                    if (dest_linked_bs) {
                        const auto* w_entry = plan_.dependencies
                            ? plan_.dependencies->buffered_stream_op(static_cast<uint32_t>(Entry::WriteArray)) : nullptr;
                        if (!w_entry) site.error(5, "missing BufferedStream Write graph");
                        LinkedBufferedStream::CallArgs wa{};
                        wa.arr = snap;
                        wa.i0 = 0;
                        wa.i1 = static_cast<int32_t>(len);
                        std::vector<Value> wroots{{snap, Kind::ByteArray}};
                        (void)execute_linked_buffered_stream(frame, ins, *w_entry,
                            LinkedBufferedStream::pack_stream(dest_unwrapped, false), wa, wroots, args[0], site);
                        return StreamDispatch::Done;
                    }
                    const uint32_t ov = stream_subclass_override(storage_.type(args[0].bits), Slot::WriteArray);
                    local_method = ov;
                    local_args = {args[0], {snap, Kind::ByteArray}, Value::number(0), Value::number(len)};
                    local_receiver = args[0];
                    return StreamDispatch::Local;
                }
                const Entry ek = op == Op::CopyTo ? Entry::CopyToDefault : Entry::StreamCopyToSized;
                const auto* entry = plan_.dependencies
                    ? plan_.dependencies->buffered_stream_op(static_cast<uint32_t>(ek)) : nullptr;
                if (!entry) site.error(5, "missing Stream CopyTo graph");
                (void)execute_linked_buffered_stream(frame, ins, *entry,
                    LinkedBufferedStream::pack_stream(receiver.bits, false), pack_entry_args(ek, args),
                    args, receiver, site);
                return StreamDispatch::Done;
            }
        }

        return StreamDispatch::Unhandled;
    }
