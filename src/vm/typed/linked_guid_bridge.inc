    // Included by execute.cpp. Bridges System.Guid calls between the main typed
    // interpreter and the verified .NET 10.0.14 CoreLib LinkedGuid IL runner.
    GuidBuffer guid_byte_buffer(Value value, bool is_array, bool writable, Location site) {
        GuidBuffer buf;
        buf.writable = writable;
        if (is_array) {
            if ((value.kind != Kind::ByteArray && !(value.kind == Kind::Null && !value.bits)) ||
                value.frame || value.field || value.stack_backed || value.list_span)
                site.error(3, "invalid Guid byte array argument");
            buf.id = value.bits;
            buf.length = value.bits ? bytes_.size(value.bits) : 0u;
            if (value.bits) {
                const auto id = value.bits;
                buf.read = [this, id](uint32_t i) -> uint8_t { return bytes_.read(id, i); };
                if (writable) {
                    buf.write = [this, id](uint32_t i, uint8_t b) { bytes_.write(id, i, b); };
                }
            }
            return buf;
        }
        const bool expected_ro = !writable;
        if ((expected_ro ? value.kind != Kind::ReadOnlyByteSpan : value.kind != Kind::ByteSpan) ||
            value.frame || value.field || value.list_span || value.high || value.sql_present ||
            value.count > INT32_MAX || (writable && value.read_only))
            site.error(3, "invalid Guid byte span argument");
        const auto limit = !value.bits ? 0u : value.stack_backed ? blocks_.size(value.bits) : bytes_.size(value.bits);
        if (value.index > limit || value.count > limit - value.index)
            site.error(3, "invalid Guid byte span extent");
        buf.id = value.bits;
        buf.length = value.count;
        buf.read = [this, value, site](uint32_t i) -> uint8_t {
            if (i >= value.count) site.error(3, "Guid byte span read outside view");
            if (value.stack_backed) return static_cast<uint8_t>(blocks_.read(value.bits, value.index + i, 1));
            return bytes_.read(value.bits, value.index + i);
        };
        if (writable) {
            buf.write = [this, value, site](uint32_t i, uint8_t b) {
                if (i >= value.count) site.error(3, "Guid byte span write outside view");
                if (value.stack_backed) blocks_.write(value.bits, value.index + i, 1, b);
                else bytes_.write(value.bits, value.index + i, b);
            };
        }
        return buf;
    }

    GuidBytes guid_from_canonical_be(const bcl::net10::Guid::Bytes& be) const {
        bcl::net10::Guid value;
        if (bcl::net10::Guid::from_bytes(be.data(), be.size(), true, value) != bcl::net10::GuidStatus::Success)
            throw StorageError{3, "invalid boxed Guid bytes"};
        return value.to_byte_array(false);
    }

    uint32_t guid_from_le_bytes(const GuidBytes& le) {
        bcl::net10::Guid value;
        if (bcl::net10::Guid::from_bytes(le.data(), le.size(), false, value) != bcl::net10::GuidStatus::Success)
            throw StorageError{3, "invalid Guid bytes"};
        return guids_.add(value);
    }

    void guid_linked_call(Frame& parent, const Instruction& ins, Location site, const LinkedGuid& graph) {
        if (frames_.size() >= depth_) site.error(7, "Guid call depth");
        const auto& req = graph.request();
        const auto& sig = req.signature;
        const bool new_obj = req.is_ctor && ins.op == 0x73;
        const bool expected_op = new_obj ? ins.op == 0x73 :
            req.constrained ? (ins.op == 0x6f && ins.constraint != 0) : (ins.op == 0x28 && !ins.constraint);
        if (!expected_op) site.error(3, "invalid Guid call opcode");
        const size_t param_count = sig.parameters.size();
        const bool has_receiver = sig.instance && !new_obj;
        const auto popped = parent.take(param_count + (has_receiver ? 1u : 0u));
        Value receiver{};
        if (has_receiver) receiver = popped.front();
        const size_t arg_base = has_receiver ? 1u : 0u;

        GuidBytes self{};
        const bool constant_receiver = has_receiver && receiver.kind == Kind::GuidAddress &&
                                       receiver.index == UINT32_MAX;
        if (has_receiver) {
            if (receiver.kind != Kind::GuidAddress) site.error(3, "invalid Guid receiver");
            if (req.is_ctor) {
                if (constant_receiver || receiver.read_only) site.error(3, "invalid Guid field write");
            } else {
                const auto id = constant_receiver ? guids_.field(plan_.calls.at(receiver.bits).id)
                                                  : slot(receiver, site).bits;
                self = guids_.get(id).to_byte_array(false);
            }
        }

        std::vector<uint32_t> scalars;
        std::vector<GuidBytes> guids;
        std::vector<GuidBuffer> buffers;
        GuidObject obj{};
        Value out_int_slot{};
        for (size_t i = 0; i < param_count; ++i) {
            const auto& param = sig.parameters[i];
            const auto& item = popped[arg_base + i];
            switch (param.kind) {
            case Kind::I32:
                if (item.kind != Kind::I32) site.error(3, "invalid Guid integer argument");
                scalars.push_back(item.bits);
                break;
            case Kind::GuidValue:
                if (item.kind != Kind::GuidValue) site.error(3, "invalid Guid value argument");
                guids.push_back(guids_.get(item.bits).to_byte_array(false));
                break;
            case Kind::ByteArray:
                buffers.push_back(guid_byte_buffer(item, true, false, site));
                break;
            case Kind::ReadOnlyByteSpan:
                buffers.push_back(guid_byte_buffer(item, false, false, site));
                break;
            case Kind::ByteSpan:
                buffers.push_back(guid_byte_buffer(item, false, true, site));
                break;
            case Kind::ByRef:
                if (item.kind != Kind::ByRef || item.read_only) site.error(3, "invalid Guid out argument");
                out_int_slot = item;
                break;
            case Kind::Object:
                if (!item.bits) {
                    obj = {true, false, {}};
                } else if (item.kind == Kind::Object && storage_.boxed(item.bits, Kind::GuidValue)) {
                    obj = {false, true, guid_from_canonical_be(storage_.unbox_guid(item.bits))};
                } else {
                    obj = {false, false, {}};
                }
                break;
            default:
                site.error(3, "unsupported Guid parameter kind");
            }
        }

        const auto* image = graph.root().origin;
        GuidHost host;
        host.alloc_bytes = [this](int32_t count) -> GuidBuffer {
            const auto id = bytes_.create(count);
            GuidBuffer buf;
            buf.id = id;
            buf.length = static_cast<uint32_t>(count);
            buf.writable = true;
            buf.read = [this, id](uint32_t i) -> uint8_t { return bytes_.read(id, i); };
            buf.write = [this, id](uint32_t i, uint8_t b) { bytes_.write(id, i, b); };
            return buf;
        };
        host.resource = [this, image](const Module& core, const Method& caller, uint32_t il,
                                      const std::u16string& key) {
            return linked_resource_id(core, *image, strings_.symbol(key), {caller.token, il, image});
        };
        host.intern = [this](const std::u16string& text) {
            return strings_.symbol(text);
        };
        host.format = [this](uint32_t fmt_id, uint32_t arg_id) {
            return strings_.create(linked_format(strings_.text(fmt_id), strings_.text(arg_id)));
        };
        host.make_exception = [this, image](const Method& caller, uint32_t il, const char* reason,
                                            uint32_t first, uint32_t second, bool message_and_name) {
            Call ctor{};
            ctor.builtin = Builtin::ExceptionCtor;
            ctor.id = static_cast<uint32_t>(message_and_name ? ExceptionOp::MessageName : ExceptionOp::Name);
            std::vector<Value> values{{first, Kind::String}};
            if (message_and_name) values.push_back({second, Kind::String});
            return exception_extra(ctor, {}, values, {caller.token, il, image}, reason).bits;
        };
        host.raise = [this, image](const Method& caller, uint32_t il, uint32_t id) {
            throw Raised{{6, caller.token, il, exception_types_.at(id - 1).reason, image}, id};
        };
        if (out_int_slot.kind == Kind::ByRef) {
            host.write_out_int = [this, out_int_slot, site](int32_t v) {
                write(out_int_slot, Value::number(v), site);
            };
        }

        LinkedGuid::Audit audit = nullptr;
#ifdef NOVACLR_BCL_AUDIT
        const auto& fn = graph.root();
        linked_event(parent, ins, *fn.origin, *fn.method, "enter");
        audit = [](const Image& img, const Method& caller, const Instruction& instruction,
                   const Method& target, const char* event) {
            priority_linked(img.sha256.data(), caller.token, instruction.il, instruction.operand,
                            img.sha256.data(), target.token, target.type.c_str(), target.name.c_str(), event);
        };
#endif
        GuidValueResult result;
        try {
            result = graph.invoke(self, scalars, guids, buffers, obj, remaining_,
                                  depth_ - static_cast<uint32_t>(frames_.size()), audit, host);
        } catch (...) {
#ifdef NOVACLR_BCL_AUDIT
            linked_event(parent, ins, *fn.origin, *fn.method, "unwind");
            priority_trace(fn.method->type.c_str(), fn.method->name.c_str(), parent.function->method->token,
                           ins.il, 0x20001u, fn.method->token);
#endif
            throw;
        }
#ifdef NOVACLR_BCL_AUDIT
        linked_event(parent, ins, *fn.origin, *fn.method, "return");
        priority_trace(fn.method->type.c_str(), fn.method->name.c_str(), parent.function->method->token,
                       ins.il, 0x20000u, fn.method->token);
#endif
        if (req.is_ctor) {
            const Value constructed{guid_from_le_bytes(self), Kind::GuidValue};
            if (new_obj) parent.stack.push_back(constructed);
            else slot(receiver, site) = constructed;
            return;
        }
        switch (result.kind) {
        case Kind::Void: break;
        case Kind::I32: parent.stack.push_back(Value::number(interp::signed_bits(result.scalar))); break;
        case Kind::GuidValue: parent.stack.push_back({guid_from_le_bytes(result.guid), Kind::GuidValue}); break;
        case Kind::ByteArray: parent.stack.push_back({result.scalar, Kind::ByteArray}); break;
        default: site.error(3, "unsupported Guid result kind");
        }
    }
