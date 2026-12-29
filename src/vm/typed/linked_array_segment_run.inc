// Included by execute.cpp. Bridge LinkedArraySegment CoreLib IL execution
// to VM-owned array pools, segment handles, GC roots, and exception records.
void array_segment_call(Frame& frame, const Instruction& entry, Location site, const Call& bound,
                        Value receiver, const std::vector<Value>& args) {
    using Op = LinkedArraySegment::Op;
    using Element = LinkedArraySegment::Element;
    const auto* graph = plan_.dependencies
        ? plan_.dependencies->array_segment(*plan_.image, bound.method, *frame.function, entry.constraint) : nullptr;
    const bool create = entry.op == 0x73;
    const auto seg_kind = bound.owner.kind;
    const auto address = address_kind(seg_kind);
    if (!graph || !graph->matches(bound) || (create && !graph->constructor()) ||
        (entry.constraint != 0) != graph->dispatch() ||
        (!create && (entry.op != (entry.constraint ? 0x6fu : 0x28u))) ||
        args.size() != bound.signature.parameters.size())
        site.error(3, "invalid linked array segment site");

    const auto elem = graph->element();
    auto& pool = elem == Element::Int32 ? segments_
               : elem == Element::Byte ? byte_segments_ : string_segments_;
    const auto arr_kind = elem == Element::Int32 ? Kind::Array
                        : elem == Element::Byte ? Kind::ByteArray : Kind::StringArray;

    const auto to_view = [&](uint32_t handle) -> LinkedArraySegment::View {
        const auto v = pool.get(handle);
        return {v.array, v.offset, v.count};
    };

    const auto op = graph->operation();
    LinkedArraySegment::View recv_view{};
    LinkedArraySegment::View other_view{};
    std::array<uint32_t, 3> scalars{};
    size_t scalar_count = 0;
    uint32_t object_arg = 0;

    if (bound.signature.instance) {
        if (!create) {
            if (receiver.kind != address) site.error(3, "invalid array segment receiver");
            if (!graph->constructor()) {
                const auto current = slot(receiver, site);
                if (current.kind != seg_kind) site.error(3, "invalid array segment receiver slot");
                recv_view = to_view(current.bits);
            }
        }
    }

    switch (op) {
    case Op::Ctor1:
        scalars[0] = args.at(0).bits;
        scalar_count = 1;
        break;
    case Op::Ctor3:
        scalars[0] = args.at(0).bits;
        scalars[1] = args.at(1).bits;
        scalars[2] = args.at(2).bits;
        scalar_count = 3;
        break;
    case Op::Empty: case Op::Array: case Op::Offset: case Op::Count: case Op::ToArray: case Op::GetHashCode:
        break;
    case Op::GetItem: case Op::Slice1: case Op::CopyArray: case Op::OpImplicit:
        scalars[0] = args.at(0).bits;
        scalar_count = 1;
        break;
    case Op::SetItem: case Op::Slice2: case Op::CopyArrayAt:
        scalars[0] = args.at(0).bits;
        scalars[1] = args.at(1).bits;
        scalar_count = 2;
        break;
    case Op::CopySegment: case Op::EqualsSegment:
        if (args.at(0).kind != seg_kind) site.error(3, "invalid array segment argument");
        other_view = to_view(args.at(0).bits);
        break;
    case Op::EqualsObject:
        object_arg = args.at(0).kind == Kind::Object ? args.at(0).bits : 0u;
        break;
    case Op::OpEquality: case Op::OpInequality:
        if (args.at(0).kind != seg_kind || args.at(1).kind != seg_kind)
            site.error(3, "invalid array segment equality argument");
        recv_view = to_view(args.at(0).bits);
        other_view = to_view(args.at(1).bits);
        break;
    case Op::None:
        site.error(3, "invalid array segment operation");
    }

    CallbackFrame roots(callbacks_, receiver, args);

    LinkedArraySegment::Runtime rt;
    rt.empty_array = elem == Element::Int32 ? &heap_.segment_empty
                   : elem == Element::Byte ? &empty_byte_segment_ : &heap_.string_segment_empty;
    rt.hash_seed = &heap_.hash_code_seed;
    rt.hash_initialized = &heap_.hash_code_initialized;

    rt.array_length = [this, elem](uint32_t id) -> uint32_t {
        if (elem == Element::Int32) return static_cast<uint32_t>(storage_.length(id));
        if (elem == Element::Byte) return bytes_.size(id);
        return static_cast<uint32_t>(strings_.array_length(id));
    };
    rt.array_get = [this, elem](uint32_t id, uint32_t index) -> uint32_t {
        if (elem == Element::Int32) return static_cast<uint32_t>(storage_.element(id, static_cast<int32_t>(index)));
        if (elem == Element::Byte) return bytes_.read(id, index);
        return strings_.element(id, static_cast<int32_t>(index));
    };
    rt.array_set = [this, elem](uint32_t id, uint32_t index, uint32_t value) {
        if (elem == Element::Int32) storage_.set_element(id, static_cast<int32_t>(index), interp::signed_bits(value));
        else if (elem == Element::Byte) bytes_.write(id, index, static_cast<uint8_t>(value));
        else strings_.set_element(id, static_cast<int32_t>(index), value);
    };
    rt.array_new = [this, elem](uint32_t length) -> uint32_t {
        const auto count = static_cast<int32_t>(length);
        if (elem == Element::Int32) return storage_.array(count);
        if (elem == Element::Byte) return bytes_.create(count);
        return strings_.new_array(count);
    };
    rt.array_hash = [arr_kind](uint32_t id) -> uint32_t {
        if (!id) return 0u;
        uint32_t hash = id ^ (static_cast<uint32_t>(arr_kind) * 0x9e3779b9u);
        hash = (hash ^ (hash >> 16)) * 0x85ebca6bu;
        return (hash ^ (hash >> 13)) & 0x03ffffffu;
    };
    rt.scalar_move = [this, elem](const LinkedByteMove& move, uint32_t src_arr, uint32_t src_idx,
                                  uint32_t dst_arr, uint32_t dst_idx, uint32_t count,
                                  uint64_t& budget, uint32_t depth, const LinkedByteMove::Trace& events) {
        const uint32_t width = elem == Element::Byte ? 1u : 4u;
        const size_t byte_count = size_t{count} * width;
        const uint64_t src_byte = uint64_t{src_idx} * width;
        const uint64_t dst_byte = uint64_t{dst_idx} * width;
        const uint64_t diff = src_byte > dst_byte ? src_byte - dst_byte : dst_byte - src_byte;
        const bool shared = src_arr == dst_arr && diff < byte_count;
        const size_t extra = shared ? static_cast<size_t>(diff) : 0u;
        const size_t first = shared && src_byte > dst_byte ? extra : 0u;
        const size_t last = shared && src_byte < dst_byte ? extra : 0u;
        std::vector<unsigned char> buf(byte_count ? byte_count + extra : 1u);
        std::vector<unsigned char> out;
        for (uint32_t i = 0; i < count; ++i) {
            const uint32_t v = elem == Element::Byte
                ? bytes_.read(src_arr, src_idx + i)
                : static_cast<uint32_t>(storage_.element(src_arr, static_cast<int32_t>(src_idx + i)));
            for (uint32_t k = 0; k < width; ++k)
                buf[first + size_t{i} * width + k] = static_cast<unsigned char>(v >> (8 * k));
        }
        if (shared) {
            move.run({buf.data(), buf.size(), first, last}, byte_count, budget, depth, events);
        } else {
            out.resize(byte_count ? byte_count : 1u);
            move.run(buf.data(), out.data(), byte_count, budget, depth, events);
        }
        const auto& result_bytes = shared ? buf : out;
        for (uint32_t i = 0; i < count; ++i) {
            uint32_t v = 0;
            for (uint32_t k = 0; k < width; ++k)
                v |= uint32_t{result_bytes[last + size_t{i} * width + k]} << (8 * k);
            if (elem == Element::Byte) bytes_.write(dst_arr, dst_idx + i, static_cast<uint8_t>(v));
            else storage_.set_element(dst_arr, static_cast<int32_t>(dst_idx + i), interp::signed_bits(v));
        }
    };
    rt.ref_move = [this](uint32_t src_arr, uint32_t src_idx, uint32_t dst_arr, uint32_t dst_idx, uint32_t count) {
        if (!count) return;
        std::vector<uint32_t> snapshot(count);
        for (uint32_t i = 0; i < count; ++i)
            snapshot[i] = strings_.element(src_arr, static_cast<int32_t>(src_idx + i));
        for (uint32_t i = 0; i < count; ++i)
            strings_.set_element(dst_arr, static_cast<int32_t>(dst_idx + i), snapshot[i]);
    };
    rt.unbox_segment = [this, seg_kind, &pool](uint32_t obj_id, LinkedArraySegment::View& out) -> bool {
        const auto found = boxed_segments_.find(obj_id);
        if (found == boxed_segments_.end() || found->second.kind != seg_kind) return false;
        const auto v = pool.get(found->second.bits);
        out = {v.array, v.offset, v.count};
        return true;
    };

    if (frames_.size() >= depth_) site.error(7, "array segment call depth");
    LinkedArraySegment::Observer observer = nullptr;
#ifdef NOVACLR_BCL_AUDIT
    observer = [](const Image& image, const Method& caller, const Instruction& call,
                  const Method& callee, const char* event) {
        const auto* hash = image.sha256.data();
        priority_linked(hash, caller.token, call.il, call.op == 0x7a ? 0u : call.operand,
                        hash, callee.token, callee.type.c_str(), callee.name.c_str(), event);
    };
    auto original = entry;
    original.operand = bound.method;
    linked_event(frame, original, graph->image(), graph->target(), "enter");
    const auto leave = [&](bool failed) {
        const auto& method = graph->target();
        linked_event(frame, original, graph->image(), method, failed ? "unwind" : "return");
        priority_trace(method.type.c_str(), method.name.c_str(), frame.function->method->token,
                       entry.il, failed ? 0x20001u : 0x20000u, method.token);
    };
#endif
    try {
        const auto outcome = graph->run(recv_view, other_view, scalars.data(), scalar_count, object_arg, rt,
                                        remaining_, depth_ - static_cast<uint32_t>(frames_.size()), observer);
        if (graph->constructor()) {
            const Segments::View v{outcome.view.array, outcome.view.offset, outcome.view.count};
            const auto value = Value::from(pool.create(v, seg_kind));
            if (create) frame.stack.push_back(value);
            else slot(receiver, site) = value;
        } else if (outcome.has_view) {
            const Segments::View v{outcome.view.array, outcome.view.offset, outcome.view.count};
            const auto value = v.array ? Value::from(pool.create(v, seg_kind)) : Value{0, seg_kind};
            frame.stack.push_back(value);
        } else if (outcome.has_scalar) {
            frame.stack.push_back({outcome.scalar, bound.signature.result.kind});
        }
    } catch (const LinkedArraySegment::Failure& failure) {
#ifdef NOVACLR_BCL_AUDIT
        leave(true);
#endif
        auto fault = static_cast<const ir::Error&>(failure);
        fault.caller_image = plan_.image;
        fault.caller_token = frame.function->method->token;
        fault.caller_il = entry.il;
        const auto id = exception_id(fault.reason, site);
        if (failure.arity || !failure.parameter.empty() || !failure.message.empty()) {
            auto& record = exception_types_.at(id - 1);
            record.arity = failure.arity;
            if (!failure.parameter.empty()) record.parameter = strings_.create(failure.parameter);
            if (!failure.message.empty()) record.original = strings_.create(failure.message);
            uint32_t suffix = 0;
            if (failure.has_actual) {
                record.actual = {storage_.box(failure.actual), Kind::Object};
                const auto text = std::to_string(failure.actual);
                suffix = strings_.create(std::u16string(text.begin(), text.end()));
            }
            record.message = exception_text(strings_, fault.reason, record.original, record.parameter, suffix);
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
