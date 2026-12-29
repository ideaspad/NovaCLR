// Included in the typed machine (execute.cpp). Bridges System.BitConverter
// byte[] / Span<byte> / ReadOnlySpan<byte> / ToString calls to original
// .NET 10.0.14 CoreLib IL.
    void bit_converter_linked_call(Frame& frame, const Instruction& ins, Location site,
                                   const LinkedBitConverter& graph) {
        const auto& req = graph.request();
        const auto& core_image = *graph.root().origin;
        const auto arity = req.signature.parameters.size();
        if (ins.op != 0x28 || ins.constraint || ins.tail || frame.stack.size() < arity)
            site.error(3, "invalid BitConverter dispatch");
        const auto first = frame.stack.size() - arity;
        if (frames_.size() >= depth_ || !remaining_) site.error(7, "BitConverter call depth or fuel limit");
        const auto available = depth_ - static_cast<uint32_t>(frames_.size());

        BitByteBuffer view{};
        const BitByteBuffer* input = nullptr;
        BitScalar scalar{};
        uint32_t start = 0;
        uint32_t length = 0;

        const auto read_scalar = [](const Value& v) -> BitScalar {
            const uint64_t upper = (v.kind == Kind::Int128Bits || v.kind == Kind::UInt128Bits)
                ? (uint64_t{v.index} | (uint64_t{v.count} << 32)) : 0u;
            return {v.numeric().bits, upper};
        };

        const auto make_heap_buffer = [&](uint32_t id, uint32_t off, uint32_t len, bool writable) -> BitByteBuffer {
            BitByteBuffer b;
            b.id = id;
            b.length = len;
            b.writable = writable;
            b.read = [this, id, off](uint32_t i) -> uint8_t { return bytes_.read(id, off + i); };
            if (writable) {
                b.write = [this, id, off](uint32_t i, uint8_t v) { bytes_.write(id, off + i, v); };
            }
            return b;
        };

        const auto make_span_buffer = [&](const Value& span, bool writable) -> BitByteBuffer {
            if (writable && (span.kind != Kind::ByteSpan || span.read_only))
                site.error(3, "readonly BitConverter destination");
            if (!writable && span.kind != Kind::ReadOnlyByteSpan && span.kind != Kind::ByteSpan)
                site.error(3, "invalid BitConverter span operand");
            if (span.stack_backed) {
                const auto total = blocks_.size(span.bits);
                if (span.index > total || span.count > total - span.index)
                    site.error(3, "invalid frame-backed BitConverter span");
                BitByteBuffer b;
                b.id = span.bits;
                b.length = span.count;
                b.writable = writable;
                const uint32_t block_id = span.bits;
                const uint32_t off = span.index;
                b.read = [this, block_id, off](uint32_t i) -> uint8_t {
                    return static_cast<uint8_t>(blocks_.read(block_id, off + i, 1));
                };
                if (writable) {
                    b.write = [this, block_id, off](uint32_t i, uint8_t v) {
                        blocks_.write(block_id, off + i, 1, v);
                    };
                }
                return b;
            }
            const auto total = span.bits ? bytes_.size(span.bits) : 0u;
            if (span.index > total || span.count > total - span.index)
                site.error(3, "invalid managed BitConverter span");
            if (!span.bits) return {0, 0, writable, {}, {}};
            return make_heap_buffer(span.bits, span.index, span.count, writable);
        };

        switch (req.mode) {
        case 0: // GetBytes(T)
            scalar = read_scalar(frame.stack[first]);
            break;
        case 1: // TryWriteBytes(Span<byte>, T)
            view = make_span_buffer(frame.stack[first], true);
            input = (frame.stack[first].stack_backed || frame.stack[first].bits) ? &view : nullptr;
            scalar = read_scalar(frame.stack[first + 1]);
            break;
        case 2: { // To*(byte[], int)
            const auto& arr = frame.stack[first];
            if (arr.kind != Kind::ByteArray && (arr.kind != Kind::Null || arr.bits))
                site.error(3, "invalid BitConverter array operand");
            if (frame.stack[first + 1].kind != Kind::I32) site.error(3, "invalid BitConverter index");
            if (arr.bits) {
                view = make_heap_buffer(arr.bits, 0, bytes_.size(arr.bits), false);
                input = &view;
            }
            start = frame.stack[first + 1].bits;
            break;
        }
        case 3: // To*(ReadOnlySpan<byte>)
            view = make_span_buffer(frame.stack[first], false);
            input = (frame.stack[first].stack_backed || frame.stack[first].bits) ? &view : nullptr;
            break;
        case 4: { // ToString(byte[] [, int [, int]])
            const auto& arr = frame.stack[first];
            if (arr.kind != Kind::ByteArray && (arr.kind != Kind::Null || arr.bits))
                site.error(3, "invalid BitConverter array operand");
            if (arr.bits) {
                view = make_heap_buffer(arr.bits, 0, bytes_.size(arr.bits), false);
                input = &view;
            }
            if (arity >= 2) {
                if (frame.stack[first + 1].kind != Kind::I32) site.error(3, "invalid BitConverter start");
                start = frame.stack[first + 1].bits;
            }
            if (arity >= 3) {
                if (frame.stack[first + 2].kind != Kind::I32) site.error(3, "invalid BitConverter length");
                length = frame.stack[first + 2].bits;
            }
            break;
        }
        default:
            site.error(3, "invalid BitConverter mode");
        }

        BitConverterHost host;
        host.alloc_bytes = [&](int32_t count) -> BitByteBuffer {
            const uint32_t id = bytes_.create(count);
            return make_heap_buffer(id, 0, static_cast<uint32_t>(count), true);
        };
        host.publish_string = [&](const std::u16string& text) -> uint32_t {
            return strings_.create(text);
        };
        host.resource = [&](const Module& core, const Method& caller, uint32_t il,
                            const std::u16string& key) -> uint32_t {
            (void)caller;
            (void)il;
            return linked_resource_id(core, core_image, strings_.symbol(key), site);
        };
        host.intern = [&](const std::u16string& text) -> uint32_t {
            return strings_.symbol(text);
        };
        host.format_two = [&](uint32_t fmt, uint32_t p1, uint32_t val) -> uint32_t {
            return strings_.create(linked_format(strings_.text(fmt), strings_.text(p1), 8, val, nullptr));
        };
        host.format_three = [&](uint32_t fmt, uint32_t p1, uint32_t val, uint32_t other) -> uint32_t {
            const auto name = strings_.text(p1);
            return strings_.create(linked_format(strings_.text(fmt), 8, val, 8, other, nullptr, &name));
        };
        host.make_exception = [&](const Method& caller, uint32_t il, const char* reason,
                                  uint32_t param_id, uint32_t msg_id,
                                  uint8_t has_actual, uint32_t actual_i32) -> uint32_t {
            (void)caller;
            (void)il;
            const auto id = exception_id(reason, site);
            auto& error = exception_types_.at(id - 1);
            error.arity = has_actual ? 3u : msg_id ? 2u : 1u;
            error.parameter = param_id;
            error.original = msg_id;
            uint32_t suffix = 0;
            if (has_actual) {
                error.actual = {storage_.box(static_cast<int32_t>(actual_i32)), Kind::Object};
                suffix = integer_text(strings_, actual_i32);
            }
            error.message = exception_text(strings_, reason, error.original, error.parameter, suffix);
            return id;
        };
        host.raise = [&](const Method& caller, uint32_t il, uint32_t exc_id) {
            const auto* reason = exception_types_.at(exc_id - 1).reason;
            throw Raised{{6, caller.token, il, reason, &core_image,
                          plan_.image, frame.function->method->token, ins.il}, exc_id};
        };

        LinkedBitConverter::Audit audit = nullptr;
#ifdef NOVACLR_BCL_AUDIT
        const auto& target = *graph.root().method;
        audit = [](const Image& image, const Method& caller, const Instruction& edge,
                   const Method& callee, const char* event) {
            const auto offset = edge.il + (edge.constraint ? 6u : 0u);
            const auto operand = std::string_view(event) == "throw" ? 0u : edge.operand;
            const auto* hash = image.sha256.data();
            priority_linked(hash, caller.token, offset, operand, hash, callee.token,
                            callee.type.c_str(), callee.name.c_str(), event);
        };
        const auto leave = [&](bool failed) {
            linked_event(frame, ins, core_image, target, failed ? "unwind" : "return");
            priority_trace(target.type.c_str(), target.name.c_str(), frame.function->method->token,
                           ins.il, failed ? 0x20001u : 0x20000u, target.token);
        };
        linked_event(frame, ins, core_image, target, "enter");
#endif
        BitConverterResult res;
        try {
            res = graph.invoke(input, scalar, start, length, remaining_, available, audit, host);
        } catch (...) {
#ifdef NOVACLR_BCL_AUDIT
            leave(true);
#endif
            throw;
        }
#ifdef NOVACLR_BCL_AUDIT
        leave(false);
#endif
        frame.stack.resize(first);
        auto out = Value::from({res.kind, res.lo});
        if (res.kind == Kind::Int128Bits || res.kind == Kind::UInt128Bits) {
            out.index = static_cast<uint32_t>(res.hi);
            out.count = static_cast<uint32_t>(res.hi >> 32);
        }
        frame.stack.push_back(out);
    }
