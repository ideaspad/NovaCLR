    LinkedSpanTransfer::Region transfer_region(Value span, SpanElement element, bool writable, Location site) {
        LinkedSpanTransfer::Region result;
        const auto size = element.tag == 3 ? 2u : element.width();
        if (!size || span.list_span || (writable && span.read_only) ||
            (numeric_span_kind(span.kind) && span.high != element.tag && (span.bits || span.count || span.high)))
            site.error(5, "unsupported span transfer backing");
        result.length = span.count;
        result.storage = span.bits | (uint64_t{span.stack_backed} << 32);
        result.offset = span.stack_backed ? span.index : uint64_t{span.index} * size;
        if (size == 4 || element.tag == 5) {
            auto view = borrowed_view(span, site);
            if (view.element_size != size || view.length != span.count)
                site.error(3, "invalid span transfer width");
            result.read = [view](uint32_t i) { return static_cast<uint32_t>(view.get(i)); };
            if (writable) {
                result.write = [view](uint32_t i, uint64_t raw) {
                    view.set(i, interp::signed_bits(static_cast<uint32_t>(raw)));
                };
            }
            return result;
        }
        const auto stride = span.stack_backed ? size : 1u;
        if (!span.stack_backed && element.tag == 3) {
            // A read-only view may carry a tagged String id. A destination
            // must resolve in the char array pool before any byte is moved.
            if (writable && span.bits) {
                const auto length = chars_.size(span.bits);
                if (span.index > length || span.count > length - span.index)
                    site.error(3, "invalid writable char extent");
            } else chars_.view(span.bits, span.index, span.count, strings_);
        } else {
            const auto limit = span.stack_backed ? blocks_.size(span.bits) :
                               numeric_span_length(element.tag, span.bits, site);
            if (uint64_t{span.index} + uint64_t{span.count} * stride > limit)
                site.error(3, "invalid numeric transfer extent");
        }
        result.read = [this, span, size, stride](uint32_t i) -> uint64_t {
            const auto at = span.index + i * stride;
            if (span.stack_backed) return blocks_.read(span.bits, at, size);
            if (size == 1) return bytes_.read(span.bits, at);
            if (size == 2) return chars_.read(span.bits, at, &strings_);
            return array_views_.read_long(span.bits, at);
        };
        if (writable) {
            result.write = [this, span, size, stride](uint32_t i, uint64_t raw) {
                const auto at = span.index + i * stride;
                if (span.stack_backed) blocks_.write(span.bits, at, size, raw);
                else if (size == 1) bytes_.write(span.bits, at, static_cast<uint8_t>(raw));
                else if (size == 2) chars_.write(span.bits, at, static_cast<uint16_t>(raw));
                else array_views_.write_long(span.bits, at, raw);
            };
        }
        return result;
    }

    void span_transfer_call(Frame& frame, const Instruction& ins, Location site, const Call& bound,
                            Value receiver, const std::vector<Value>& args) {
        const auto* graph = plan_.dependencies
            ? plan_.dependencies->span_transfer(*plan_.image, bound.method, bound.id) : nullptr;
        using Op = SpanTransferRequest::Operation;
        if (!graph || (ins.op != 0x28 && !(ins.op == 0x6f && graph->request().string_copy()) &&
                       !(ins.op == 0x73 && graph->request().operation == Op::MemoryCtor)) ||
            ins.operand >> 24 != 0xfc || args.size() != bound.signature.parameters.size())
            site.error(3, "invalid linked span transfer site");
        const auto& request = graph->request();
        const auto element = request.element;
        Value span, managed;
        LinkedSpanTransfer::MemoryWindow window;
        if (request.interval()) {
            if (!bound.signature.instance || args.size() != request.arity ||
                (request.arity && args.front().kind != Kind::I32))
                site.error(3, "invalid interval arguments");
            if (receiver.kind == Kind::SpanElementAddress && request.range_receiver()) {
                span = span_element(receiver, bound.owner, site);
            } else {
                if (receiver.kind != address_kind(bound.owner.kind) || !receiver.frame || receiver.bits != 1 ||
                    receiver.field || receiver.stack_backed || receiver.list_span)
                    site.error(3, "invalid interval address");
                span = slot(receiver, site);
            }
            if (span.kind != bound.owner.kind || span.frame || span.field || span.stack_backed || span.list_span)
                site.error(3, "invalid interval receiver");
        } else if (request.memory()) {
            const bool construct = request.operation == Op::MemoryCtor;
            if (ins.op == 0x28 && bound.signature.instance &&
                (receiver.kind != address_kind(bound.owner.kind) || !receiver.frame || receiver.bits != 1 ||
                 receiver.field || receiver.stack_backed || receiver.list_span || (construct && receiver.read_only)))
                site.error(3, "invalid memory receiver");
            if (request.from_array()) {
                const auto array = args.at(0);
                if ((array.kind != element.array && (array.kind != Kind::Null || array.bits)) ||
                    array.stack_backed || array.frame || array.field || array.index || array.list_span)
                    site.error(3, "invalid memory array");
                span = {array.bits, construct ? bound.owner.kind : bound.signature.result.kind};
            } else if (request.operation == Op::MemoryEmpty) {
                span = {0, bound.signature.result.kind};
            } else {
                span = bound.signature.instance ? slot(receiver, site) : args.at(0);
                const auto expected = bound.signature.instance ? bound.owner.kind :
                                      bound.signature.parameters.at(0).kind;
                if (span.kind != expected || span.stack_backed || span.frame || span.field || span.list_span ||
                    (!span.bits && (span.index || span.count || span.high)))
                    site.error(3, "invalid memory owner");
                window.start = span.index;
                window.length = span.count;
                if (managed_memory(span)) {
                    window.manager = [&] {
                        managed = manager_override(span.bits, "GetSpan", {}, site);
                        return managed.count;
                    };
                } else if (span.high) {
                    if (span.kind != Kind::ReadOnlyCharMemory || chars_.from_string(span.high) != span.bits)
                        site.error(3, "invalid immutable memory owner");
                    window.string_owner = true;
                }
            }
        } else if (request.text() || request.string_copy()) {
            const auto text = request.string_copy() ? receiver : args.at(0);
            window.string_owner = request.string_copy();
            if (text.kind != Kind::String && (text.kind != Kind::Null || text.bits))
                site.error(3, "invalid string span owner");
            span = {chars_.from_string(text.bits), Kind::ReadOnlyCharSpan};
            if (text.bits) span.count = static_cast<uint32_t>(strings_.text(text.bits).size());
        } else if (request.array() || request.subarray()) {
            const auto array = args.at(0);
            if (request.subarray() && (array.frame || array.field || array.index || array.stack_backed ||
                array.list_span || args.at(1).kind != Kind::RangeValue))
                site.error(3, "invalid subarray input");
            if (array.kind != element.array && (array.kind != Kind::Null || array.bits))
                site.error(3, "invalid span transfer array");
            if (element.tag == 3) {
                span = {array.bits, Kind::CharSpan, 0, 0, false, array.bits ? chars_.size(array.bits) : 0u};
            } else if (element.tag == 5) {
                span = {array.bits, Kind::ByteSpan, 0, 0, false, array.bits ? bytes_.size(array.bits) : 0u};
            } else {
                span = span_of(array, element.span(false), site);
            }
        } else {
            span = bound.signature.instance ? slot(receiver, site) : args.at(0);
            if (span.kind != request.span_type(request.readonly).kind)
                site.error(3, "invalid span transfer receiver");
        }
        LinkedSpanTransfer::Region source, destination;
        if (request.interval()) {
            // This argument is an I4 supplied by the caller. It need not be
            // a valid array length and carries no storage identity.
            if (request.arity) source.length = args.front().bits;
        } else {
            source.storage = span.bits;
            source.length = span.count;
        }
        if (request.memory() && !window.manager && span.bits) {
            source.length = element.tag == 5 ? bytes_.size(span.bits) :
                            window.string_owner ? static_cast<uint32_t>(strings_.text(span.high).size()) :
                            element.tag == 3 ? chars_.size(span.bits) :
                            static_cast<uint32_t>(storage_.length(span.bits));
            if (window.start > source.length || window.length > source.length - window.start)
                site.error(3, "invalid memory window");
        }
        if (request.snapshot()) {
            const auto kind = request.span_type(false).kind;
            window.borrow = [&, kind](uint32_t offset, uint32_t length) {
                // Direct span arguments already carry the base offset. Keep
                // that offset when borrowing the range for a fresh array.
                auto view = request.span_snapshot() ? slice(span, offset, length, site) :
                    window.manager ? slice(managed, offset, length, site) :
                    Value{span.bits, kind, offset, 0, request.readonly, length};
                if (request.subarray() && numeric_span_kind(kind)) view.high = element.tag;
                return transfer_region(view, element, false, site);
            };
            window.allocate = [&, kind](uint32_t length) {
                const auto count = static_cast<int32_t>(length);
                const auto width = request.width();
                const auto id = width == 1 ? bytes_.create(count) : width == 2 ? chars_.create(count) :
                                width == 8 ? array_views_.create_long(count) : storage_.array(count);
                Value view{id, kind, 0, 0, false, length};
                if (numeric_span_kind(kind)) view.high = element.tag;
                return transfer_region(view, element, true, site);
            };
            window.empty = [&](const LinkedArrayEmpty& factory) {
                const auto array = run_array_factory(factory, site);
                if (!array.bits || array.kind != element.array) site.error(3, "invalid empty array");
                return array.bits;
            };
        }
        if (request.copy()) {
            const auto target = args.at(0);
            if (target.kind != request.span_type(false).kind) site.error(3, "invalid span transfer destination");
            source = transfer_region(span, element, false, site);
            destination = transfer_region(target, element, true, site);
        }
        const auto base = request.extension() || request.from_array() || request.subarray() ||
                          request.operation == Op::MemoryReadOnly ? 1u : 0u;
        const auto start = request.interval() ? span.bits : args.size() > base ? args[base].bits : 0u;
        // Index and Range carry encoded endpoints, including the from-end
        // bit. Only their CoreLib methods turn them into offsets.
        const auto count = request.interval() ? span.high : request.subarray() || request.operation == Op::StringRange
            ? args.at(base).high : args.size() > base + 1 ? args[base + 1].bits : 0u;
        if (frames_.size() >= depth_) site.error(7, "span transfer call depth");
        LinkedSpanTransfer::Observer observer = nullptr;
#ifdef NOVACLR_BCL_AUDIT
        observer = [](const Image& image, const Method& caller, const Instruction& call,
                      const Method& callee, const char* event) {
            const auto* hash = image.sha256.data();
            priority_linked(hash, caller.token, call.il, call.operand, hash, callee.token,
                            callee.type.c_str(), callee.name.c_str(), event);
        };
        auto original = ins;
        original.operand = bound.method;
        linked_event(frame, original, graph->image(), graph->target(), "enter");
        const auto leave = [&](bool failed) {
            const auto& method = graph->target();
            linked_event(frame, original, graph->image(), method, failed ? "unwind" : "return");
            priority_trace(method.type.c_str(), method.name.c_str(), frame.function->method->token,
                           ins.il, failed ? 0x20001u : 0x20000u, method.token);
        };
#endif
        try {
            const auto result = graph->run(source, destination, start, count, remaining_,
                                           depth_ - static_cast<uint32_t>(frames_.size()), observer,
                                           request.memory() || request.snapshot() || request.string_copy() ? &window : nullptr);
            if (request.operation == Op::RangeOffsets) {
                frame.stack.push_back(make_value_tuple({interp::signed_bits(result.start),
                                                        interp::signed_bits(result.length)}, site));
            } else if (request.interval()) {
                frame.stack.push_back({result.scalar, bound.signature.result.kind});
            } else if (request.snapshot()) {
                frame.stack.push_back({result.scalar, element.array});
            } else if (request.memory() && request.operation != Op::MemoryLength &&
                       request.operation != Op::MemoryIsEmpty) {
                if (request.operation == Op::MemorySpan) {
                    // Only the validated owner and element offsets reach the
                    // caller. The interpreter never lends a native pointer.
                    auto view = window.manager ? slice(managed, result.start, result.length, site) :
                        Value{span.bits, bound.signature.result.kind, result.start, 0, request.readonly, result.length};
                    view.kind = bound.signature.result.kind;
                    view.read_only = view.read_only || request.readonly;
                    frame.stack.push_back(view);
                } else {
                    const bool construct = request.operation == Op::MemoryCtor;
                    if (result.scalar != span.bits) site.error(3, "invalid memory backing");
                    span.kind = construct ? bound.owner.kind : bound.signature.result.kind;
                    span.index = result.start;
                    span.count = result.length;
                    if (construct && ins.op == 0x28) slot(receiver, site) = span;
                    else frame.stack.push_back(span);
                }
            } else if (request.view()) {
                auto view = slice(span, result.start, result.length, site);
                view.kind = bound.signature.result.kind;
                if (view.kind == Kind::ReadOnlyNumericSpan || view.kind == Kind::ReadOnlyByteSpan ||
                    view.kind == Kind::ReadOnlyCharSpan)
                    view.read_only = true;
                frame.stack.push_back(view);
            } else if (bound.signature.result.kind != Kind::Void) {
                frame.stack.push_back({result.scalar});
            }
        } catch (const LinkedSpanTransfer::Failure& failure) {
#ifdef NOVACLR_BCL_AUDIT
            leave(true);
#endif
            auto fault = static_cast<const ir::Error&>(failure);
            fault.caller_image = plan_.image;
            fault.caller_token = frame.function->method->token;
            fault.caller_il = ins.il;
            const auto id = exception_id(fault.reason, site);
            if (!failure.parameter.empty() || !failure.message.empty()) {
                auto& record = exception_types_.at(id - 1);
                const bool named = request.interval() || request.subarray() || request.text() || request.memory();
                record.arity = named ? 1 : 2;
                record.parameter = strings_.create(failure.parameter);
                record.original = named ? 0u : strings_.create(failure.message);
                record.message = exception_text(strings_, fault.reason, record.original, record.parameter);
            }
            throw Raised{fault, id};
        }
#ifdef NOVACLR_BCL_AUDIT
        catch (...) {
            leave(true);
            throw;
        }
        leave(false);
#endif
    }
