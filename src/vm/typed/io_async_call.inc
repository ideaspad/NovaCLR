    // Existing stream adapters own all mutation. The projected overloads run
    // to completion in this invocation and never schedule host I/O.
    Value io_completion(const Call& call, Value receiver, const std::vector<Value>& args, Location site) {
        return io_completion_with(call, receiver, args, site,
            [&](const Call& operation, const std::vector<Value>& inputs) {
                return builtin(operation, receiver, inputs, site);
            });
    }

    template<class Dispatch>
    Value io_completion_with(const Call& call, Value receiver, const std::vector<Value>& args,
                             Location site, Dispatch&& dispatch) {
        namespace projected = io_record::completion;
        Call operation = call;
        operation.id &= 0xffffu;
        if ((call.id & 0xffff0000u) == projected::format) {
            Value formatted{};
            if (args.size() == 1) {
                formatted = {args[0].bits ? join_object(args[0], site) : 0u, Kind::String};
            } else {
                const auto tail = call.signature.parameters.back().kind;
                if (tail == Kind::ObjectArray || tail == Kind::ReadOnlyObjectSpan) {
                    formatted = render_composite(CompositeOp::RawFormat, tail, {}, args, site);
                } else {
                    const auto objects = new_object_array(static_cast<int32_t>(args.size() - 1), site);
                    for (size_t i = 1; i < args.size(); ++i)
                        write_object_array(objects, static_cast<int32_t>(i - 1), args[i], site);
                    formatted = render_composite(CompositeOp::RawFormat, Kind::ObjectArray, {},
                                                 {args.front(), objects}, site);
                }
            }
            operation.signature.parameters = {{Kind::String}};
            return builtin(operation, receiver, {formatted}, site);
        }
        const auto output = call.signature.result;
        const bool reads = output == projected::value_int || output == projected::task_int;
        const bool lightweight = output.kind == Kind::ValueTaskInt;
        if (call.owner == io_record::writer && io_writers_.is_null(receiver.bits))
            return lightweight ? Value{0, Kind::ValueTaskInt, output.token} :
                                 Value{task_values_.completed(), Kind::TaskValue};
        const auto wrapped = [&](uint32_t task) {
            if (!lightweight) return Value{task, Kind::TaskValue};
            Value result{task, Kind::ValueTaskInt, output.token};
            result.high = 1;
            return result;
        };
        auto inputs = args;
        auto& params = operation.signature.parameters;
        if (!params.empty() && params.back() == projected::cancel) {
            const auto token = inputs.back().bits;
            if (cancellation_requested(token)) {
                const auto task = task_values_.pending();
                if (!task_values_.complete(task, 0, 0, true, token)) site.error(3, "invalid I/O cancellation");
                return wrapped(task);
            }
            inputs.pop_back();
            params.pop_back();
        }
        if (!params.empty()) {
            auto& kind = params.front().kind;
            if (kind == Kind::ReadOnlyByteMemory) kind = Kind::ReadOnlyByteSpan;
            else if (kind == Kind::ByteMemory) kind = Kind::ByteSpan;
            else if (kind == Kind::CharMemory) kind = Kind::CharSpan;
            else if (kind == Kind::ReadOnlyCharMemory) kind = Kind::ReadOnlyCharSpan;
            if (kind == Kind::ByteSpan || kind == Kind::ReadOnlyByteSpan ||
                kind == Kind::CharSpan || kind == Kind::ReadOnlyCharSpan)
                inputs.front().kind = kind;
        }
        operation.signature.result = reads ? Type{Kind::I32} : Type{};
        Value result{};
        try {
            result = dispatch(operation, inputs);
        } catch (const Raised& failure) {
            const auto type = std::string_view(failure.error.reason);
            if (type == "System.ObjectDisposedException" &&
                (call.owner == io_record::stream_writer || call.owner == io_record::writer ||
                 call.owner == io_record::string_writer)) throw;
            if (type == "System.ArgumentNullException" || type == "System.ArgumentException" ||
                type == "System.ArgumentOutOfRangeException") throw;
            return wrapped(task_values_.create(0, failure.id));
        }
        if (lightweight) return {reads ? result.bits : 0u, Kind::ValueTaskInt, output.token};
        return wrapped(reads ? task_values_.from_result(result.bits) : task_values_.completed());
    }
