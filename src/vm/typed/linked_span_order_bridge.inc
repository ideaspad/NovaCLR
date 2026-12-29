    // Keep the complete backing identity in the suspended caller. A stack
    // offset is in bytes, whereas array, list and boxed offsets are in cells.
    SpanOrderRegion span_order_region(Value value, Type expected, uint8_t tag, Location site) {
        if (value.kind != expected.kind || value.frame || value.field || value.count > INT32_MAX)
            site.error(3, "invalid span extension view");
        if (tag == 3) {
            if ((value.kind != Kind::ReadOnlyCharSpan && value.kind != Kind::CharSpan) ||
                value.high || value.list_span || value.sql_present || value.stack_backed ||
                (value.kind == Kind::CharSpan && value.read_only))
                site.error(3, "invalid character comparison extent");
            // Preserve the tagged string/array identity and the offset of the
            // caller's view. The checked accessor reacquires storage on read.
            auto source = transfer_region(value, {3, {Kind::I32, 3}, Kind::CharArray}, false, site);
            return {source.storage, value.index, source.length, std::move(source.read)};
        }
        const auto stride = span_stride(value);
        const uint64_t end = value.index + uint64_t{value.count} * stride;
        const bool nonempty = value.bits || value.index || value.count;
        if (value.kind == Kind::ReadOnlyByteSpan) {
            const auto length = !value.bits ? 0u : value.stack_backed ? blocks_.size(value.bits) : bytes_.size(value.bits);
            if (tag != 5 || !value.read_only || value.high || value.list_span || value.sql_present ||
                stride != 1 || end > length) site.error(3, "invalid byte comparison extent");
        } else if (numeric_span_kind(value.kind)) {
            if (value.list_span || expected.token != tag || (value.high != tag && (value.high || nonempty)) ||
                end > (value.stack_backed ? blocks_.size(value.bits) : numeric_span_length(tag, value.bits, site)))
                site.error(3, "invalid numeric extension extent");
        } else if (value.high) {
            site.error(3, "invalid span extension element");
        } else if (value.list_span) {
            if (tag != 8 || value.stack_backed || end > list_projection(value, site).length)
                site.error(3, "invalid list extension extent");
        } else if (value.stack_backed) {
            if ((tag != 8 && tag != 9) || end > blocks_.size(value.bits))
                site.error(3, "invalid stack extension extent");
        } else if (value.index == boxed_payload || value.index == boxed_payload - 1) {
            if (tag != 8 || value.count > (value.index == boxed_payload ? 1u : 0u))
                site.error(3, "invalid boxed extension extent");
        } else if (end > (value.bits ? static_cast<uint32_t>(storage_.length(value.bits)) : 0u)) {
            site.error(3, "invalid array extension extent");
        }
        SpanOrderRegion region;
        region.storage = value.bits | (uint64_t{value.stack_backed} << 32) | (uint64_t{value.list_span} << 33);
        region.start = value.index;
        region.count = value.count;
        region.read = [this, value, stride, tag, site](uint32_t offset) -> uint64_t {
            if (offset >= value.count) site.error(3, "span extension read outside view");
            const auto at = value.index + offset * stride;
            if (value.stack_backed) return blocks_.read(value.bits, at, stride);
            if (value.kind == Kind::ReadOnlyByteSpan) return bytes_.read(value.bits, at);
            if (numeric_span_kind(value.kind)) {
                switch (numeric_span_width(tag)) {
                case 1: return bytes_.read(value.bits, at);
                case 2: return chars_.read(value.bits, at);
                case 8: return array_views_.read_long(value.bits, at);
                default: site.error(3, "invalid numeric span width");
                }
            }
            Value address{value.bits, Kind::ByRef, at, 0, true};
            address.list_span = value.list_span;
            return read(address, site).bits;
        };
        return region;
    }

    // Retain an identity, not a pointer into the managed pool. An empty
    // string can supply its data address, but cannot be dereferenced.
    SpanOrderRegion string_order_region(Value value, Location site) {
        if ((value.kind != Kind::String && (value.kind != Kind::Null || value.bits)) ||
            value.frame || value.field || value.stack_backed || value.list_span || value.count)
            site.error(3, "invalid String comparison reference");
        SpanOrderRegion region;
        if (!value.bits) return region;
        const auto size = strings_.text(value.bits).size();
        if (size > INT32_MAX) site.error(7, "String comparison extent");
        region.storage = value.bits;
        region.count = static_cast<uint32_t>(size);
        region.read = [this, value, site](uint32_t offset) -> uint64_t {
            const auto& text = strings_.text(value.bits);
            if (offset >= text.size()) site.error(3, "String comparison read outside view");
            return text[offset];
        };
        return region;
    }

    void span_order_call(Frame& parent, const Instruction& ins, Location site, const LinkedSpanOrder& graph) {
        if (frames_.size() >= depth_) site.error(7, "span extension call depth");
        const auto& req = graph.request();
        const auto& types = req.signature.parameters;
        const auto args = parent.take(types.size() + (req.signature.instance ? 1u : 0u));
        std::array<uint32_t, 2> bounds{};
        std::array<SpanOrderRegion, 2> regions;
        if (req.strings()) {
            if (ins.constraint || (ins.op != 0x28 && (ins.op != 0x6f || !req.signature.instance)) ||
                args.size() < 2 || args.size() > 4 || (args.size() > 2 && !req.ranged()) ||
                (!req.pair && args[1].kind != Kind::I32))
                site.error(3, "invalid String comparison arguments");
            for (size_t i = 2; i < args.size(); ++i) {
                if (args[i].kind != Kind::I32) site.error(3, "invalid String search bound");
                bounds[i - 2] = args[i].bits;
            }
            if (ins.op == 0x6f) site.nonnull(args[0]);
            regions[0] = string_order_region(args[0], site);
            if (req.pair) regions[1] = string_order_region(args[1], site);
        } else {
            if (ins.op != 0x28 || ins.constraint || types.size() != 2 || args[1].kind != types[1].kind)
                site.error(3, "invalid span extension arguments");
            regions[0] = span_order_region(args[0], types[0], req.tag, site);
            if (req.pair) regions[1] = span_order_region(args[1], types[1], req.tag, site);
        }
        const auto item = req.pair ? uint64_t{} : args[1].numeric().bits;
        SpanOrderExceptions exceptions;
        if (req.strings()) {
            const auto* image = graph.root().origin;
            exceptions.resource = [this, image](const Module& core, const Method& caller, uint32_t il,
                                                const std::u16string& key) {
                return linked_resource_id(core, *image, strings_.symbol(key), {caller.token, il, image});
            };
            exceptions.argument = [this, image](const Method& caller, uint32_t il, const char* reason,
                                                const std::u16string& name, uint32_t message) {
                Call ctor{};
                ctor.builtin = Builtin::ExceptionCtor;
                ctor.id = static_cast<uint32_t>(message ? ExceptionOp::NameMessage : ExceptionOp::Name);
                std::vector<Value> values{{strings_.symbol(name), Kind::String}};
                if (message) values.push_back({message, Kind::String});
                return exception_extra(ctor, {}, values, {caller.token, il, image}, reason).bits;
            };
            exceptions.raise = [this, image](const Method& caller, uint32_t il, uint32_t id) {
                throw Raised{{6, caller.token, il, exception_types_.at(id - 1).reason, image}, id};
            };
        }
        LinkedSpanOrder::Audit audit = nullptr;
#ifdef NOVACLR_BCL_AUDIT
        const auto& fn = graph.root();
        linked_event(parent, ins, *fn.origin, *fn.method, "enter");
        audit = [](const Image& image, const Method& caller, const Instruction& instruction,
                   const Method& target, const char* event) {
            priority_linked(image.sha256.data(), caller.token, instruction.il, instruction.operand,
                            image.sha256.data(), target.token, target.type.c_str(), target.name.c_str(), event);
        };
#endif
        try {
            const auto result = graph.invoke(regions, item, remaining_,
                                             depth_ - static_cast<uint32_t>(frames_.size()), audit, exceptions, bounds);
            parent.stack.push_back(Value::number(result));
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
    }
