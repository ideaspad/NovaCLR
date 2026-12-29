    // A closed, nonescaping Queue<int> contains only value slots. Array
    // references are invocation-local slot numbers. Growth alternates the
    // two slots so the old array stays readable through both Array.Copy calls.
    struct QueueFields {
        std::array<uint32_t, 5> fields{};
        std::array<std::vector<int32_t>, 2> arrays;
        SequenceStatics statics{};
    };
    std::unique_ptr<QueueFields> queue;

    void queue_child(SequenceFrame& f, const Edge& edge, uint32_t depth) {
        const auto& method = *edge.method;
        const bool create = edge.op == Op::QueueNew;
        std::array<Slot, 4> args{};
        if (create) {
            f.require(!queue && method.parameter_count == 0);
            queue = std::make_unique<QueueFields>();
            args[0] = {Tag::Queue, 1};
        } else {
            f.require(queue != nullptr);
            const auto instance = (method.flags & 0x10u) == 0;
            if (method.parameter_count)
                args[1] = f.pop(method.name == "MoveNext" ? Tag::QueueAddress : Tag::Integer);
            if (instance) {
                args[0] = f.pop(Tag::Queue);
                f.require(args[0].bits == 1);
            }
        }
        const auto result = run(*edge.local, args, depth - 1);
        if (create) {
            f.require(result.kind == Tag::Empty);
            f.push(args[0]);
        } else if (result.kind != Tag::Empty) f.push(result);
    }

    void queue_memory(SequenceFrame& f, uint32_t op, uint32_t field) {
        f.require(queue != nullptr && field < queue->fields.size());
        auto& fields = queue->fields;
        const auto address = [&] {
            const auto id = f.pop(Tag::QueueAddress).bits;
            f.require(id == 1 || id == 2);
            return static_cast<size_t>(id);
        };
        const auto array = [&]() -> std::vector<int32_t>& {
            const auto slot = f.pop(Tag::QueueArray).bits;
            f.require(slot < queue->arrays.size());
            return queue->arrays[static_cast<size_t>(slot)];
        };
        switch (op) {
        case 0x7b: case 0x7c:
            f.require(f.pop(Tag::Queue).bits == 1);
            if (op == 0x7c) f.push({Tag::QueueAddress, field});
            else f.push({field ? Tag::Integer : Tag::QueueArray, fields[field]});
            break;
        case 0x7d: {
            const auto value = f.take();
            f.require(f.pop(Tag::Queue).bits == 1);
            if (field) {
                f.require(value.kind == Tag::Integer);
                fields[field] = static_cast<uint32_t>(value.bits);
            } else if (value.kind == Tag::EmptyArray) {
                f.require(f.method.name == ".ctor" && queue->arrays[0].empty());
                fields[0] = 0;
            } else {
                f.require(value.kind == Tag::QueueArray && value.bits < queue->arrays.size());
                fields[0] = static_cast<uint32_t>(value.bits);
            }
            break;
        }
        case 0x4a: f.push({Tag::Integer, fields[address()]}); break;
        case 0x54: {
            const auto value = f.pop(Tag::Integer);
            fields[address()] = static_cast<uint32_t>(value.bits);
            break;
        }
        case 0x8d: {
            const auto length = f.pop(Tag::Integer).bits;
            if (length > (1u << 20)) f.fail(7, "sequence queue capacity limit");
            const auto slot = fields[0] ^ 1u;
            f.require(slot < queue->arrays.size());
            queue->arrays[slot].assign(static_cast<size_t>(length), 0);
            f.push({Tag::QueueArray, slot});
            break;
        }
        case 0x8e: f.push({Tag::Native, array().size()}); break;
        case 0x69: f.number(static_cast<int32_t>(f.pop(Tag::Native).bits)); break;
        case 0xa3: case 0xa4: {
            const auto value = op == 0xa4 ? f.i4() : 0;
            const auto index = f.pop(Tag::Integer).bits;
            auto& buffer = array();
            f.require(index < buffer.size());
            auto& item = buffer[static_cast<size_t>(index)];
            if (op == 0xa3) f.number(item);
            else item = value;
            break;
        }
        case 0xfe15: f.destination() = {Tag::Integer}; break;
        default: f.fail(5, "unsupported queue memory access");
        }
    }

    void queue_copy(SequenceFrame& f, const Instruction& ins, uint32_t depth) {
        f.require(queue && graph.tail && graph.tail->copy && graph.tail->copy->token == ins.operand);
        const auto count = static_cast<uint32_t>(f.i4());
        const auto to = static_cast<uint32_t>(f.i4());
        const auto destination = f.pop(Tag::QueueArray).bits;
        const auto from = static_cast<uint32_t>(f.i4());
        const auto source = f.pop(Tag::QueueArray).bits;
        f.require(destination < queue->arrays.size() && source < queue->arrays.size() && source != destination);
        interp::Options options;
        options.budget = fuel;
        options.max_depth = depth;
        interp::Result result;
        LinkedListItem::Trace trace;
        graph.tail->move.copy_segment(f.method, ins, queue->arrays[static_cast<size_t>(source)], from,
                                      queue->arrays[static_cast<size_t>(destination)], to, count, result, options,
                                      audit ? &trace : nullptr);
        f.require(result.steps <= fuel);
        fuel -= result.steps;
        if (audit) {
            for (size_t i = 0; i < trace.used; ++i) {
                const auto& event = trace.at(i);
                audit(f.image, *event.caller, event.site->il, event.site->operand, f.image, *event.callee, event.event);
            }
        }
        if (result.status) throw ir::Error{result.status, result.method->token, result.il_offset, result.reason,
                                           result.image, &f.image, f.method.token, ins.il};
    }
