    // A ValueTask constructor's receiver stays private until ret. The object
    // field references an already-owned Task. No native address is exposed.
    Value run_stream_value_ctor(const LinkedEdge& edge, Value input, bool allow_pending, Location site) {
        using Field = StreamValueField;
        const auto output = edge.signature.result;
        const bool read = output.token == 0;
        const bool wrapped = input.kind == Kind::TaskValue;
        if (input.kind != edge.signature.parameters.front().kind || input.frame || input.index ||
            input.field || input.count || input.high || input.read_only || input.stack_backed ||
            input.sql_present || input.list_span ||
            (wrapped && (!input.bits || (!allow_pending && task_values_.get(input.bits).pending))))
            site.error(3, "invalid ValueTask constructor input");
        if (wrapped) (void)task_values_.get(input.bits);
        enum class Tag { Self, Address, Number, Task, Null };
        struct Word { Tag tag; uint32_t bits; };
        std::array<Word, 8> stack{};
        size_t top = 0;
        const auto push = [&](Tag tag, uint32_t bits = 0) {
            if (top >= edge.service->max_stack || top >= stack.size()) site.error(3, "ValueTask stack overflow");
            stack[top++] = {tag, bits};
        };
        const auto take = [&](Tag expected) {
            if (!top || stack[top - 1].tag != expected) site.error(3, "invalid ValueTask stack");
            return stack[--top].bits;
        };
        uint32_t object = 0, result = 0;
        std::array<bool, 4> assigned{};
        const auto mark = [&](Field field) {
            auto& flag = assigned.at(static_cast<size_t>(field));
            if (flag) site.error(3, "duplicate ValueTask field write");
            flag = true;
        };
        for (size_t pc = 1; pc < edge.data.size();) {
            if (!remaining_) site.error(7, "ValueTask instruction budget");
            --remaining_;
            const auto op = edge.data.at(pc++);
            const auto operand = edge.data.at(pc++);
            switch (op) {
            case 0x02: push(Tag::Self); break;
            case 0x03: push(wrapped ? Tag::Task : Tag::Number, input.bits); break;
            case 0x14: push(Tag::Null); break;
            case 0x16: case 0x17: case 0x1f: push(Tag::Number, operand); break;
            case 0x2d:
                if (take(Tag::Task)) pc = 1 + 2 * size_t{operand};
                break;
            case 0x7c:
                take(Tag::Self);
                push(Tag::Address, operand);
                break;
            case 0xfe15:
                if (take(Tag::Address) != static_cast<uint32_t>(Field::Result))
                    site.error(3, "invalid ValueTask result address");
                mark(Field::Result);
                result = 0;
                break;
            case 0x7d: {
                const auto field = static_cast<Field>(operand);
                mark(field);
                switch (field) {
                case Field::Object: object = take(wrapped ? Tag::Task : Tag::Null); break;
                case Field::Result: result = take(Tag::Number); break;
                case Field::Token: case Field::Continue:
                    if (take(Tag::Number) != (field == Field::Continue ? 1u : 0u))
                        site.error(3, "invalid ValueTask state");
                    break;
                }
                take(Tag::Self);
                break;
            }
            case 0x2a: {
                if (top || assigned != std::array<bool, 4>{true, read, true, true} ||
                    (wrapped ? object != input.bits || result : object || result != input.bits))
                    site.error(3, "incomplete ValueTask initialization");
                Value value{object ? object : result, Kind::ValueTaskInt, output.token};
                value.high = object ? 1u : 0u;
                return value;
            }
            default: site.error(3, "unreachable ValueTask constructor edge");
            }
        }
        site.error(3, "missing ValueTask constructor return");
    }

    void run_stream_memory(Frame& frame, const Instruction& ins, const LinkedEdge& edge, Location site) {
        using Op = StreamMemoryOp;
        if (!valid_stream_memory_edge(*frame.linked, ins, edge)) site.error(3, "invalid stream memory operation");
        const auto op = static_cast<Op>(edge.data.front());
        const auto args = frame.take(edge.signature.parameters.size());
        const auto address = [&](size_t i, uint32_t index, bool readonly = false) {
            const auto& ref = args.at(i);
            if (ref.kind != edge.signature.parameters.at(i).kind || ref.bits != 1 || ref.index != index ||
                ref.frame != frame.id || ref.high || ref.field || ref.count || ref.read_only != readonly ||
                ref.stack_backed || ref.sql_present || ref.list_span)
                site.error(3, "invalid stream memory slot");
        };
        const auto first = static_cast<uint32_t>(frame.function->signature.parameters.size() + 1);
        if (op == Op::Initialize) {
            address(0, first + 1);
            frame.variables.at(first + 1) = {0, Kind::ValueTaskInt, 1};
            return;
        }
        if (frames_.size() >= depth_) site.error(7, "stream memory depth");
        LinkedSpanTransfer::Observer trace = nullptr;
#ifdef NOVACLR_BCL_AUDIT
        trace = [](const Image& image, const Method& caller, const Instruction& call,
                   const Method& callee, const char* event) {
            const auto* hash = image.sha256.data();
            priority_linked(hash, caller.token, call.il, call.operand, hash, callee.token,
                            callee.type.c_str(), callee.name.c_str(), event);
        };
        const auto& image = *frame.function->origin;
        linked_event(frame, ins, image, *edge.service, "enter");
        try {
#endif
            if (op == Op::Construct) {
                frame.stack.push_back(run_stream_value_ctor(edge, args.at(0), frame.linked->synchronized_buffer(), site));
            } else {
                const auto& body = *frame.linked;
                const auto* graph = body.bindings->stream_span(*body.module, ins.operand);
                if (!graph || &graph->target() != edge.service) site.error(3, "missing stream memory graph");
                const auto& original = frame.variables.at(1);
                const bool getter = graph->request().segment_getter();
                LinkedSpanTransfer::Region source;
                LinkedSpanTransfer::MemoryWindow window;
                window.start = original.index;
                window.length = original.count;
                if (getter) {
                    address(0, first);
                    const auto& local = frame.variables.at(first);
                    if (local.kind != Kind::ByteSegment || !local.bits) site.error(3, "unassigned byte segment");
                    const auto view = byte_segments_.get(local.bits);
                    if (view.array != (original.bits ? original.bits : empty_byte_segment_) ||
                        static_cast<uint32_t>(view.offset) != original.index ||
                        static_cast<uint32_t>(view.count) != original.count)
                        site.error(3, "invalid segment window");
                    source.storage = view.array;
                    source.length = bytes_.size(view.array);
                } else {
                    if (op == Op::Span) address(0, 1, true);
                    else {
                        const auto& input = args.front();
                        if (input.kind != edge.signature.parameters.front().kind || input.bits != original.bits ||
                            input.index != original.index || input.count != original.count || input.high ||
                            input.field || input.frame || input.stack_backed || input.list_span || input.sql_present ||
                            input.read_only != original.read_only)
                            site.error(3, "invalid memory argument provenance");
                    }
                    if (op == Op::Extract) {
                        address(1, first);
                        window.empty_segment = &empty_byte_segment_;
                        window.allocate = [&](uint32_t n) {
                            if (n) site.error(3, "nonempty segment initializer");
                            LinkedSpanTransfer::Region array;
                            array.storage = bytes_.create(0);
                            return array;
                        };
                    }
                    source.storage = original.bits;
                    source.length = original.bits ? bytes_.size(original.bits) : 0;
                }
                const auto result = graph->run(source, {}, original.index, original.count, remaining_,
                    depth_ - static_cast<uint32_t>(frames_.size()), trace, getter ? nullptr : &window);
                if (getter) {
                    const bool array = op == Op::Array;
                    if (result.scalar != (array ? source.storage : op == Op::Count ? original.count : original.index))
                        site.error(3, "invalid byte segment field");
                    frame.stack.push_back({result.scalar, edge.signature.result.kind, 0, 0,
                                           array && body.readonly_array()});
                } else {
                    if (result.start != original.index || result.length != original.count)
                        site.error(3, "stream memory bounds changed");
                    if (op == Op::Extract) {
                        const auto owner = original.bits ? original.bits : empty_byte_segment_;
                        if (!owner || result.scalar != 1)
                            site.error(3, "invalid extracted memory owner");
                        const Segments::View view{owner, static_cast<int32_t>(result.start),
                                                  static_cast<int32_t>(result.length)};
                        frame.variables.at(first) = Value::from(byte_segments_.create(view, Kind::ByteSegment));
                        frame.stack.push_back(Value::number(result.scalar));
                    } else {
                        auto value = original;
                        value.kind = edge.signature.result.kind;
                        if (op == Op::Span) value.read_only = body.readonly_array();
                        else if (result.scalar != original.bits) site.error(3, "invalid converted memory owner");
                        frame.stack.push_back(value);
                    }
                }
            }
#ifdef NOVACLR_BCL_AUDIT
        } catch (...) {
            linked_event(frame, ins, image, *edge.service, "unwind");
            throw;
        }
        linked_event(frame, ins, image, *edge.service, "return");
#endif
    }
