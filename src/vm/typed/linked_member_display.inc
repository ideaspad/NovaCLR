    // Inside Engine. The three interpreters share a step budget and call
    // trace. Only checked values cross their separate local-slot tables.
    using Item = generic_query::Item;
    using QTag = generic_query::Tag;

    template<typename Execute>
    void with_buffer(const Method& target, uint32_t depth, Execute execute_body) {
        auto& result = common.outcome.execution;
        const auto& options = common.options;
        const auto limit = std::min<uint32_t>(24, options.max_depth);
        if (depth > limit || result.steps >= options.budget)
            throw metadata::ParseError{7, 0, "member buffer budget"};
        uint64_t fuel = options.budget - result.steps;
        result.method = &target;
        result.il_offset = 0;
        if (options.on_enter) options.on_enter(options.user, target, depth);
        auto level = depth;
        try {
            require(storage != nullptr, "missing display storage");
            execute_body(fuel, limit - depth + 1,
                [this, &level, &options, limit, depth](const Image& image, const Method& method,
                        const Instruction& ins, const Method& callee, const char* event) {
                    require(&image == &graph.core.image, "invalid builder image");
                    if (std::string_view(event) == "enter") {
                        if (level >= limit) throw metadata::ParseError{7, 0, "member buffer depth"};
                        ++level;
                        if (options.on_enter) options.on_enter(options.user, callee, level);
                    } else if (std::string_view(event) == "return") {
                        require(level > depth, "unpaired display buffer return");
                        --level;
                    }
                    common.event(method, ins, callee, event);
                });
            require(level == depth, "incomplete display buffer call");
        } catch (const ir::Error& error) {
            require(error.image == &graph.core.image, "invalid buffer error owner");
            result.method = &graph.definition(error.token);
            result.il_offset = error.il_offset;
            result.steps = options.budget - fuel;
            throw metadata::ParseError{error.status, 0, error.reason};
        }
        result.steps = options.budget - fuel;
    }

    void builder_buffer(const Method& target, uint32_t capacity, uint32_t depth) {
        with_buffer(target, depth, [&](uint64_t& fuel, uint32_t limit, LinkedInterpolation::BuilderObserver observe) {
            graph.buffers->builder_buffer(target, capacity, storage->buffer, storage->texts, storage->statics,
                                          fuel, limit, std::move(observe));
        });
    }

    // Keep the closed ISpanFormattable receiver and its destination local
    // to this diagnostic. The numeric program performs all digit/sign writes.
    Item signed_count(const Method& target, const generic_query::Inputs& args, uint32_t depth) {
        require(graph.signed_format && &target == &graph.signed_format->entry() &&
                args[0].tag == QTag::BoxedScalar && args[2].tag == QTag::Address && !args[4].bits &&
                (!args[3].bits || (args[3].tag == QTag::Span && !common.slice(args[3]).length)),
                "invalid signed diagnostic call");
        const auto span_arg = common.slice(args[1]);
        require(span_arg.location.tag == QTag::Buffer && span_arg.length <= 4096,
                "invalid signed diagnostic destination");
        common.advance(span_arg.location, span_arg.length * 2);
        if (!storage) storage = std::make_unique<DisplayStorage>();
        LinkedInterpolation::Buffer buffer{};
        if (span_arg.length) buffer.owner = storage->characters.create(static_cast<int32_t>(span_arg.length));
        uint32_t written = 0;
        bool complete = false;
        with_buffer(target, depth, [&](uint64_t& fuel, uint32_t limit, LinkedInterpolation::BuilderObserver observe) {
            complete = graph.signed_format->try_format_observed(args[0].word(), 0, span_arg.length, buffer, written,
                storage->texts, storage->statics, fuel, limit, std::move(observe));
        });
        if (written) {
            const auto chars = storage->characters.array(buffer.owner);
            for (uint32_t i = 0; i < written; ++i)
                common.store_unit(common.advance(span_arg.location, i * 2), chars.at(i));
        }
        common.reference(args[2]) = {written};
        return {complete};
    }

    Item display(const Method& caller, const Instruction& ins, Item receiver, uint32_t depth) {
        const bool type = receiver.tag == QTag::Type;
        require(type ? (receiver.word() == request.owner || graph.field_mode) :
                receiver.tag == QTag::MethodInfo && members.count(receiver.word()), "invalid reflection display");
        const auto& target = type ? *graph.type_display : *graph.member_display;
        Args args{};
        args[0] = {receiver.word(), type ? Tag::Type : Tag::Method};
        const auto base = common.slots.size();
        auto outer = std::move(common.format);
        common.format = {};
        common.dispose_buffer = [this](const Method& method, uint32_t level) {
            builder_buffer(method, 0, level);
        };
        common.event(caller, ins, target, "enter");
        Value result;
        try {
            result = run(graph.functions.at(target.token), args, depth + 1);
            require(result.tag == Tag::Text && result.bits && (!storage || !storage->buffer.ticket),
                    "invalid reflection display result");
        } catch (...) {
            common.dispose_buffer = {};
            common.slots.resize(base);
            common.format = std::move(outer);
            common.event(caller, ins, target, "unwind");
            throw;
        }
        common.dispose_buffer = {};
        common.event(caller, ins, target, "return");
        common.slots.resize(base);
        common.format = std::move(outer);
        return {result.bits, QTag::Text};
    }

    Value display_call(const Method& target, const Args& args, uint32_t depth) {
        generic_query::Inputs inputs{};
        const auto first = args[0];
        if (&target == graph.utf8_ctor->fn.method || &target == graph.utf8_text->fn.method) {
            const auto base = common.slots.size();
            inputs[0] = {base, QTag::Address};
            if (&target == graph.utf8_ctor->fn.method) {
                require(args[1].tag == Tag::Utf8, "invalid private metadata slice");
                common.slots.push_back({0, QTag::Record});
                inputs[1] = {args[1].bits, QTag::Utf8};
                common.run(*graph.utf8_ctor, inputs, depth);
                const auto value = common.slots.at(base);
                common.slots.resize(base);
                return {value.word(), Tag::MdName, value.address};
            }
            const auto value = address(first);
            require(value.tag == Tag::MdName, "invalid member name receiver");
            common.slots.push_back({value.bits, QTag::Record, value.element});
            const auto name = common.run(*graph.utf8_text, inputs, depth);
            common.slots.resize(base);
            return {generic_query::Runner::concrete(name, QTag::Text), Tag::Text};
        }
        if (&target == &graph.buffers->entry()) {
            require(first.tag == Tag::Address && !address(first).bits && !common.format.chars,
                    "invalid display builder receiver");
            if (!storage) storage = std::make_unique<DisplayStorage>();
            builder_buffer(target, args[1].bits, depth);
            const auto base = static_cast<uint32_t>(common.slots.size());
            common.slots.push_back({1, QTag::Builder});
            common.format.heap = &storage->characters;
            common.format.owner = storage->buffer.owner;
            common.format.chars = base + 1;
            common.slots.push_back(common.span({1, QTag::Buffer}, storage->characters.size(storage->buffer.owner)));
            address(first) = {base, Tag::DisplayBuilder};
            return {};
        }
        if (target.type == "System.MemoryExtensions") {
            require(storage && storage->buffer.ticket && common.format.owner == storage->buffer.owner,
                    "missing method display span owner");
            if (target.name == "AsSpan") {
                require(first.tag == Tag::Text && target.parameter_count == 1, "invalid display text");
                inputs[0] = {first.bits, QTag::Text};
            } else {
                require(target.name == "TrimEnd" && first.tag == Tag::DisplaySpan &&
                        args[1].tag == Tag::Integer && args[1].bits <= 0xffffu, "invalid display trim");
                inputs[0] = {first.bits, QTag::Span};
                inputs[1] = {args[1].bits, QTag::Number};
            }
        } else if (target.type == text_builder) {
            const auto builder_slot = address(first);
            require(builder_slot.tag == Tag::DisplayBuilder && storage && storage->buffer.ticket &&
                    common.format.owner == storage->buffer.owner, "invalid display builder");
            inputs[0] = {builder_slot.bits, QTag::Address};
            if (target.name == "Append") {
                const auto value = args[1];
                require(value.tag == Tag::Text || value.tag == Tag::DisplaySpan ||
                        (value.tag == Tag::Integer && value.bits <= 0xffffu), "invalid display append");
                inputs[1] = {value.bits, value.tag == Tag::Text ? QTag::Text :
                            value.tag == Tag::DisplaySpan ? QTag::Span : QTag::Number};
            }
        } else {
            require(!first.bits && args[1].tag == Tag::Text && args[2].tag == Tag::Array &&
                    args[2].bits == inline_objects.bits && common.objects.empty(), "invalid member format arguments");
            const auto& data = items(args[2]);
            require(data.size() == 2, "invalid member format span");
            if (data[0].tag == Tag::Text && data[1].tag == Tag::BoxedInt) {
                common.objects = {{data[0].bits, QTag::Text}, {data[1].bits, QTag::BoxedScalar}};
                common.signed_formatter = [this](const Method& method, const generic_query::Inputs& values,
                                                 uint32_t level) {
                    return signed_count(method, values, level);
                };
            } else {
                require(data[0].tag == Tag::Type && data[1].tag == Tag::Method, "invalid member format objects");
                common.objects = {{data[0].bits, QTag::Type}, {data[1].bits, QTag::MethodInfo}};
            }
            common.diagnostics = graph.diagnostics.get();
            inputs[1] = {args[1].bits, QTag::Text};
            inputs[2] = common.span({1, QTag::ObjectRef}, static_cast<uint32_t>(data.size()));
            common.display_private_types = true;
            common.display_receiver = [this](const Method& method, const Instruction& ins, Item value, uint32_t level) {
                return display(method, ins, value, level);
            };
        }
        const auto& body = graph.diagnostics->methods.at(target.token);
        const auto result = common.format_il(body, inputs, depth);
        if (!body.returns) return {};
        if (target.type == "System.MemoryExtensions")
            return {generic_query::Runner::concrete(result, QTag::Span), Tag::DisplaySpan};
        return {generic_query::Runner::concrete(result, QTag::Text), Tag::Text};
    }
