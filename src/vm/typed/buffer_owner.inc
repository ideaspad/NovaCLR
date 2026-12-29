    // Included in the interpreter class. All writer and pool handles are scoped
    // to one invocation. Retired arrays remain usable through existing spans.
    Value buffer_owner_call(const Call& call, Value receiver, const std::vector<Value>& args, Location site) {
        using Op = buffer_owner::Op;
        const auto op = static_cast<Op>(call.id);
        const auto owner = call.signature.instance ? call.owner :
                           op == Op::Write ? call.signature.parameters.at(0) : call.signature.result;
        const bool ints = (owner.token & 1u) != 0;
        const bool pooled = owner.token >= buffer_owner::pool;
        constexpr uint32_t max_elements = 1u << 20;
        const auto argument_error = [&](const char* reason, const char16_t* parameter) {
            const auto key = exception_id(reason, site);
            auto& record = exception_types_.at(key - 1);
            record.parameter = strings_.create(parameter);
            record.message = exception_text(strings_, reason, 0, record.parameter);
            throw Raised{{6, site.token, site.il, reason}, key};
        };
        const auto allocate = [&](uint32_t count) {
            if (count > max_elements) site.error(7, "buffer allocation limit");
            const auto length = static_cast<int32_t>(count);
            if (ints) return count ? storage_.array(length) : storage_.empty_array();
            if (!count) {
                if (!empty_bytes_) empty_bytes_ = bytes_.create(0);
                return empty_bytes_;
            }
            return bytes_.create(length);
        };
        const auto view = [&](uint32_t id, uint32_t first, uint32_t length) {
            Value value{id, ints ? Kind::Span : Kind::ByteSpan, first};
            value.count = length;
            return borrowed_view(value, site);
        };
        const auto clear = [&](uint32_t id, uint32_t length) {
            const auto dst = view(id, 0, length);
            for (uint32_t i = 0; i < length; ++i) dst.set(i, 0);
        };
        const auto bucket_for = [](uint32_t length) {
            uint32_t bucket = 0;
            while (bucket < 26 && (16u << bucket) < length) ++bucket;
            return bucket;
        };
        auto& entries = buffer_owners_.entries;
        if (op == Op::Construct || op == Op::Create || op == Op::Shared) {
            auto& shared = buffer_owners_.shared[ints ? 1u : 0u];
            if (op == Op::Shared && shared) return {shared, Kind::BufferOwner};
            if (entries.size() >= 4096) site.error(7, "buffer owner limit");
            buffer_owner::State state;
            state.ints = ints;
            state.pooled = pooled;
            if (pooled) {
                state.shared = op == Op::Shared;
                if (!args.empty() && args.at(0).integer() <= 0)
                    argument_error("System.ArgumentOutOfRangeException", u"maxArrayLength");
                if (!args.empty() && args.at(1).integer() <= 0)
                    argument_error("System.ArgumentOutOfRangeException", u"maxArraysPerBucket");
                const auto requested = args.empty() ? max_elements : args[0].bits;
                const auto last = bucket_for(std::min(requested, max_elements));
                state.limit = 16u << last;
                state.per_bucket = args.empty() ? (state.shared ? 32u : 50u) : args.at(1).bits;
                state.buckets.resize(last + 1u);
            } else {
                if (!args.empty() && args[0].integer() <= 0)
                    argument_error("System.ArgumentException", u"initialCapacity");
                state.capacity = args.empty() ? 0u : args[0].bits;
                state.array = allocate(state.capacity);
            }
            entries.push_back(std::move(state));
            const auto id = static_cast<uint32_t>(entries.size());
            if (op == Op::Shared) shared = id;
            return {id, Kind::BufferOwner};
        }
        if (op == Op::Write) receiver = args.at(0);
        if (!receiver.bits) site.error(6, op == Op::Write ? "System.ArgumentNullException" : "System.NullReferenceException");
        if (receiver.kind != Kind::BufferOwner || receiver.bits > entries.size())
            site.error(3, "invalid buffer owner");
        auto& state = entries[receiver.bits - 1];
        if (state.ints != ints || state.pooled != pooled) site.error(3, "inconsistent buffer owner type");

        if (op == Op::Rent) {
            const auto minimum = args.at(0).bits;
            if (args[0].integer() < 0)
                argument_error("System.ArgumentOutOfRangeException", u"minimumLength");
            const auto kind = call.signature.result.kind;
            if (!minimum || minimum > state.limit) return {allocate(minimum), kind};
            const auto first = bucket_for(minimum);
            // Configurable pools may use the next larger bucket if every
            // buffer in the requested bucket is already checked out.
            const auto last = state.shared ? first : std::min(first + 1, bucket_for(state.limit));
            for (uint32_t index = first; index <= last; ++index) {
                auto& bucket = state.buckets.at(index);
                if (!state.shared && bucket.outstanding >= state.per_bucket) continue;
                uint32_t id;
                if (bucket.returned.empty()) id = allocate(16u << index);
                else {
                    id = bucket.returned.back();
                    bucket.returned.pop_back();
                }
                if (!state.shared) ++bucket.outstanding;
                return {id, kind};
            }
            return {allocate(16u << first), kind};
        }
        if (op == Op::Return) {
            const auto id = args.at(0).bits;
            if (!id) argument_error("System.ArgumentNullException", u"array");
            const auto length = ints ? static_cast<uint32_t>(storage_.length(id)) : bytes_.size(id);
            if (!length || length > state.limit) return {};
            const auto index = bucket_for(length);
            if ((16u << index) != length) site.error(6, "System.ArgumentException");
            auto& bucket = state.buckets.at(index);
            if (args.at(1).bits) clear(id, length);
            if (!state.shared && !bucket.outstanding) return {};
            if (!state.shared) --bucket.outstanding;
            if (bucket.returned.size() < state.per_bucket) bucket.returned.push_back(id);
            return {};
        }

        const auto ensure = [&](uint32_t hint) {
            if (!hint) hint = 1;
            if (hint <= state.capacity - state.written) return;
            if (hint > max_elements) site.error(7, "writer capacity limit");
            const auto next = state.capacity + std::max(hint, state.capacity ? state.capacity : 256u);
            const auto id = allocate(next);
            const auto input = view(state.array, 0, state.capacity);
            const auto output = view(id, 0, next);
            for (uint32_t i = 0; i < state.capacity; ++i) output.set(i, input.get(i));
            state.array = id;
            state.capacity = next;
        };
        switch (op) {
        case Op::Written: return {state.written};
        case Op::Capacity: return {state.capacity};
        case Op::Free: return {state.capacity - state.written};
        case Op::Advance:
            if (args.at(0).integer() < 0) argument_error("System.ArgumentException", u"count");
            if (args[0].bits > state.capacity - state.written) site.error(6, "System.InvalidOperationException");
            state.written += args[0].bits;
            return {};
        case Op::Reset:
        case Op::Clear:
            if (op == Op::Clear) clear(state.array, state.written);
            state.written = 0;
            return {};
        case Op::GetMemory:
        case Op::GetSpan: {
            if (args.at(0).integer() < 0) site.error(6, "System.ArgumentException");
            ensure(args[0].bits);
            Value result{state.array, call.signature.result.kind, state.written};
            result.count = state.capacity - state.written;
            return result;
        }
        case Op::WrittenMemory:
        case Op::WrittenSpan: {
            Value result{state.array, call.signature.result.kind};
            result.count = state.written;
            return result;
        }
        case Op::Write: {
            const auto input = borrowed_view(args.at(1), site);
            if (input.length > max_elements) site.error(7, "writer copy limit");
            std::vector<int32_t> source(input.length);
            for (uint32_t i = 0; i < input.length; ++i) source[i] = input.get(i);
            // BuffersExtensions.Write requests default-sized spans, fills
            // each available suffix and advances before asking for another.
            uint32_t consumed = 0;
            do {
                ensure(0);
                const auto count = std::min(input.length - consumed, state.capacity - state.written);
                const auto output = view(state.array, state.written, count);
                for (uint32_t i = 0; i < count; ++i) output.set(i, source[consumed + i]);
                state.written += count;
                consumed += count;
            } while (consumed < input.length);
            return {};
        }
        default: site.error(3, "invalid buffer operation");
        }
    }
