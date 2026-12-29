    // Views live only for the synchronous call. Keep the original array/block
    // identity through growth and overlapping copies. Neither registry nor
    // graph can retain a callback or an address into the caller.
    void stream_view_bounds(const Value& value, Location site) {
        const auto size = value.stack_backed ? blocks_.size(value.bits) :
            value.bits ? bytes_.size(value.bits) : 0u;
        if (value.index > size || value.count > size - value.index)
            site.error(3, "invalid stream byte span bounds");
    }

    LinkedSpanTransfer::Region stream_region(Value value, bool destination, Location site) {
        if (value.frame || value.field || value.list_span || value.high || value.sql_present ||
            (value.kind != Kind::ByteSpan && value.kind != Kind::ReadOnlyByteSpan) ||
            (destination && (value.read_only || value.kind != Kind::ByteSpan)))
            site.error(3, "invalid stream byte span access");
        stream_view_bounds(value, site);
        const auto view = borrowed_view(value, site);
        LinkedSpanTransfer::Region region;
        region.storage = value.bits ? view.storage : 0;
        region.offset = view.byte_offset;
        region.length = value.count;
        if (destination) {
            region.write = [set = view.set](uint32_t i, uint64_t unit) {
                set(i, static_cast<uint8_t>(unit));
            };
        } else {
            region.read = [get = view.get](uint32_t i) { return static_cast<uint8_t>(get(i)); };
        }
        return region;
    }

    void run_stream_array(Frame& frame, const Instruction& ins, Location site) {
        const auto& body = *frame.linked;
        const auto* graph = body.bindings->stream_array(*body.module, ins.operand);
        if (!graph || !body.stream_snapshot() || ins.op != 0x28)
            site.error(3, "invalid snapshot array factory");
        if (frames_.size() >= depth_) site.error(7, "stream array call depth limit");
        const auto fields = memory_streams_.memory_fields(frame.variables.front().bits);
        const auto count = fields.length - fields.origin;
        if (graph->empty()) {
            if (count) site.error(3, "nonempty stream requested empty array");
        } else {
            const auto pinned = frame.pop();
            const auto length = frame.pop();
            if (length.kind != Kind::I32 || pinned.kind != Kind::I32 || pinned.bits ||
                !count || count != length.bits || count > INT32_MAX)
                site.error(3, "invalid stream allocation arguments");
        }
        LinkedStreamArray::Trace* events = nullptr;
#ifdef NOVACLR_BCL_AUDIT
        LinkedStreamArray::Trace captured;
        events = &captured;
        const auto& image = *frame.function->origin;
        linked_event(frame, ins, image, graph->target(), "enter");
        const auto finish = [&](const char* outcome) {
            const auto* digest = image.sha256.data();
            for (size_t i = 0; i < captured.used; ++i) {
                const auto& event = captured.at(i);
                priority_linked(digest, event.caller->token, event.site->il, event.site->operand,
                                digest, event.callee->token, event.callee->type.c_str(),
                                event.callee->name.c_str(), event.event);
            }
            linked_event(frame, ins, image, graph->target(), outcome);
        };
        try {
#endif
            const auto allocate = [&](uint32_t length) { return bytes_.create(static_cast<int32_t>(length)); };
            const auto array = graph->empty() ? run_array_factory(*graph->empty(), site) :
                Value{graph->run(count, allocate, remaining_, depth_ - static_cast<uint32_t>(frames_.size()), events),
                      Kind::ByteArray};
            if (!array.bits || array.kind != Kind::ByteArray || bytes_.size(array.bits) != count ||
                (count && array.bits == fields.buffer)) site.error(3, "invalid snapshot array");
            frame.stack.push_back({array.bits, Kind::ByteArray, 0, frame.id});
#ifdef NOVACLR_BCL_AUDIT
        } catch (...) {
            finish("unwind");
            throw;
        }
        finish("return");
#endif
    }

    // Validate both the original writable slot and its one allowed borrow.
    // Neither validation touches its previous value before stobj / initobj.
    Value& stream_segment_output(Frame& frame, Value address, Location site) {
        if (address.kind != Kind::ByteSegmentAddress || address.bits != 1 || !address.frame ||
            address.read_only || address.field || address.high || address.count || address.stack_backed ||
            address.list_span || address.sql_present)
            site.error(3, "invalid stream segment address");
        if (frame.linked) {
            const auto& output = frame.variables.at(1);
            if (!frame.linked->stream_segment() || frame.linked->slots.out_parameters != 1 ||
                address.frame == frame.id || address.frame != output.frame || address.index != output.index)
                site.error(3, "invalid borrowed segment output");
        } else if (address.frame != frame.id) site.error(3, "invalid stream segment caller");
        auto& value = slot(address, site);
        if (value.kind != Kind::ByteSegment || value.frame || value.field || value.index || value.high ||
            value.count || value.list_span || value.stack_backed || value.read_only || value.sql_present)
            site.error(3, "invalid stream segment slot");
        return value;
    }

    void run_stream_span(Frame& frame, const Instruction& ins, Location site) {
        const auto& body = *frame.linked;
        const auto* graph = body.bindings->stream_span(*body.module, ins.operand);
        const bool snapshot = body.stream_snapshot();
        const bool segment = body.stream_segment();
        if (!graph || &graph->image() != frame.function->origin ||
            (!body.stream_span_argument() && !body.exact_array() && !snapshot && !segment))
            site.error(3, "missing stream byte span graph");
        if (frames_.size() >= depth_) site.error(7, "stream span call depth limit");
        const auto& request = graph->request();
        const auto& argument = frame.variables.at(1);
        const auto fields = memory_streams_.memory_fields(frame.variables.front().bits);
        const bool writing = body.stream_writer();
        const bool construct = request.operation == SpanTransferRequest::Operation::ArrayCtor;
        const bool slice = request.operation == SpanTransferRequest::Operation::Slice;
        LinkedSpanTransfer::Region source, destination;
        uint32_t start = 0, count = 0;
        if (segment) {
            const auto size = frame.pop();
            const auto offset = frame.pop();
            const auto array = frame.pop();
            if (request.operation != SpanTransferRequest::Operation::SegmentCtor || ins.op != 0x73 ||
                !memory_streams_.exposable(frame.variables.front().bits) || !fields.buffer ||
                fields.origin > fields.length || fields.length > bytes_.size(fields.buffer) ||
                array.kind != Kind::ByteArray || array.bits != fields.buffer || array.frame != frame.id ||
                !array.read_only || offset.kind != Kind::I32 || offset.bits != fields.origin ||
                size.kind != Kind::I32 || size.bits != fields.length - fields.origin)
                site.error(3, "invalid stream segment source");
            source.storage = array.bits;
            source.length = bytes_.size(array.bits);
            start = offset.bits;
            count = size.bits;
        } else if (snapshot && request.array()) {
            const bool input = request.operation == SpanTransferRequest::Operation::Array;
            const auto length = fields.length - fields.origin;
            const auto size = input ? frame.pop() : Value{length};
            const auto offset = input ? frame.pop() : Value{0};
            const auto array = frame.pop();
            const auto& output = frame.variables.at(2);
            if (ins.op != 0x28 || !length || size.kind != Kind::I32 || size.bits != length ||
                offset.kind != Kind::I32 || offset.bits != (input ? fields.origin : 0) ||
                output.kind != Kind::ByteArray || output.frame != frame.id || output.read_only ||
                !output.bits || output.bits == fields.buffer || bytes_.size(output.bits) != length ||
                array.kind != Kind::ByteArray || array.frame != frame.id || array.read_only != input ||
                array.bits != (input ? fields.buffer : output.bits))
                site.error(3, "invalid snapshot span source");
            source.storage = array.bits;
            source.length = bytes_.size(array.bits);
            start = offset.bits;
            count = size.bits;
        } else if (request.array()) {
            const auto size = frame.pop();
            const auto offset = frame.pop();
            const auto array = frame.pop();
            if (!body.exact_array() || ins.op != 0x28 || array.kind != Kind::ByteArray ||
                array.frame || array.field || array.read_only || array.stack_backed || !array.bits ||
                array.bits != argument.bits || offset.kind != Kind::I32 || size.kind != Kind::I32 ||
                offset.bits != frame.variables.at(2).bits || size.bits != frame.variables.at(3).bits)
                site.error(3, "invalid exact read buffer");
            source.storage = array.bits;
            source.length = bytes_.size(array.bits);
            start = offset.bits;
            count = size.bits;
            if (start > source.length || count > source.length - start)
                site.error(3, "unvalidated exact read buffer");
        } else if (construct) {
            const auto size = frame.pop();
            const auto offset = frame.pop();
            const auto array = frame.pop();
            if (ins.op != 0x73 || array.kind != Kind::ByteArray || array.frame != frame.id ||
                array.bits != fields.buffer || array.read_only == writing || !fields.open ||
                (writing && !fields.writable) || size.kind != Kind::I32 || offset.kind != Kind::I32 ||
                offset.bits != fields.position || offset.bits < fields.origin || offset.bits > fields.length ||
                size.bits > fields.length - offset.bits || size.bits > argument.count ||
                (writing && size.bits != argument.count))
                site.error(3, "invalid stream buffer slice");
            source.storage = array.bits;
            source.length = bytes_.size(array.bits);
            start = offset.bits;
            count = size.bits;
        } else {
            if (slice) {
                const auto offset = frame.pop();
                if (!body.stream_read_loop() || argument.read_only || offset.kind != Kind::I32 ||
                    offset.bits > argument.count) site.error(3, "invalid stream read slice");
                start = offset.bits;
            }
            const auto dest = request.copy() ? frame.pop() : Value{};
            const auto address = frame.pop();
            const auto first_local = 1u + frame.function->signature.parameters.size();
            if (ins.op != 0x28 || address.kind != Kind::ByteSpanAddress || address.frame != frame.id ||
                !address.read_only || address.bits != 1 || address.index >= frame.variables.size() ||
                (request.copy() && !writing ? address.index < first_local : address.index != 1))
                site.error(3, "invalid stream span address");
            const auto& view = frame.variables.at(address.index);
            if (view.kind != (writing ? Kind::ReadOnlyByteSpan : Kind::ByteSpan))
                site.error(3, "invalid stream span receiver");
            source = stream_region(view, false, site);
            if (request.copy()) {
                const auto& buffer = writing ? dest : view;
                if (snapshot) {
                    if (dest.bits != frame.variables.at(2).bits || dest.index || dest.stack_backed ||
                        dest.count != fields.length - fields.origin || dest.bits == fields.buffer ||
                        buffer.count != dest.count)
                        site.error(3, "invalid snapshot span destination");
                }
                if ((!snapshot && !fields.open) || (writing && !fields.writable) || buffer.stack_backed ||
                    buffer.bits != fields.buffer || buffer.index != (snapshot ? fields.origin : fields.position) ||
                    buffer.index > fields.length || buffer.count > fields.length - buffer.index ||
                    buffer.read_only == writing || !view.read_only)
                    site.error(3, "invalid stream span copy");
                destination = stream_region(dest, true, site);
            }
        }
        LinkedSpanTransfer::Observer trace = nullptr;
#ifdef NOVACLR_BCL_AUDIT
        trace = [](const Image& image, const Method& caller, const Instruction& call,
                   const Method& callee, const char* event) {
            const auto* hash = image.sha256.data();
            priority_linked(hash, caller.token, call.il, call.operand, hash, callee.token,
                            callee.type.c_str(), callee.name.c_str(), event);
        };
        linked_event(frame, ins, graph->image(), graph->target(), "enter");
        try {
#endif
            const auto result = graph->run(source, destination, start, count, remaining_,
                depth_ - static_cast<uint32_t>(frames_.size()), trace);
            if (segment) {
                if (result.scalar != fields.buffer || result.start != start || result.length != count)
                    site.error(3, "invalid segment constructor result");
                const Segments::View view{result.scalar, static_cast<int32_t>(result.start),
                                          static_cast<int32_t>(result.length)};
                frame.stack.push_back(Value::from(byte_segments_.create(view, Kind::ByteSegment)));
            } else if (snapshot && request.array()) {
                if (result.start != start || result.length != count) site.error(3, "invalid snapshot span result");
                const bool input = request.operation == SpanTransferRequest::Operation::Array;
                frame.stack.push_back({input ? fields.buffer : frame.variables.at(2).bits,
                                       Kind::ByteSpan, result.start, 0, input, result.length});
            } else if (request.array()) {
                if (result.start != start || result.length != count)
                    site.error(3, "invalid exact read span result");
                frame.stack.push_back({argument.bits, Kind::ByteSpan, result.start, 0, false, result.length});
            } else if (slice) {
                auto suffix = argument;
                suffix.index += result.start;
                suffix.count = result.length;
                stream_view_bounds(suffix, site);
                frame.stack.push_back(suffix);
            } else if (construct) {
                frame.stack.push_back({fields.buffer, Kind::ByteSpan, result.start, 0, !writing, result.length});
            } else if (!request.copy()) {
                frame.stack.push_back({result.scalar});
            }
#ifdef NOVACLR_BCL_AUDIT
        } catch (...) {
            linked_event(frame, ins, graph->image(), graph->target(), "unwind");
            throw;
        }
        linked_event(frame, ins, graph->image(), graph->target(), "return");
#endif
    }
