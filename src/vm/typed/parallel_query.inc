// This interpreter executes a single partition. Ordered operators preserve
// source order, while unordered operators may use that same order. Requests
// for multiple workers are not implemented.
struct ParallelOptions {
    bool at_source = false;
    bool has_degree = false;
    bool has_token = false;
    uint32_t token = 0;
};
std::vector<ParallelOptions> parallel_options_;

Value parallel_sequence(Value value, ParallelOptions options, Location site) {
    if (parallel_options_.size() >= 65536) site.error(7, "parallel query limit");
    parallel_options_.push_back(options);
    // Array/list/query references retain their regular storage kind and GC
    // identity. The extra index is local to the verified ParallelQuery view.
    value.index = static_cast<uint32_t>(parallel_options_.size());
    return value;
}

void check_parallel_cancellation(uint32_t token, Location site) {
    if (!token || !cancellation_requested(token)) return;
    constexpr auto reason = "System.OperationCanceledException";
    const auto id = exception_id(reason, site);
    exception_types_.at(id - 1).cancellation = token;
    throw Raised{{6, site.token, site.il, reason}, id};
}

Value parallel_query(const Call& call, std::vector<Value> args, Location site) {
    const auto op = static_cast<LinqOp>(call.id);
    ParallelOptions options{};
    for (size_t i = 0; i < args.size(); ++i) {
        const auto type = call.signature.parameters[i];
        if (type.kind != Kind::IntEnumerable && type.kind != Kind::QueryNumbers) continue;
        auto& source = args[i];
        if (!source.bits) {
            if (op == LinqOp::Join) null_serialization_argument(i ? "inner" : "outer", site);
            const bool pair = args.size() > 1 && call.signature.parameters[1].kind == Kind::IntEnumerable;
            null_serialization_argument(pair ? (i ? "second" : "first") : "source", site);
        }
        if (!type.token) continue;
        if (!source.index || source.index > parallel_options_.size()) site.error(3, "invalid parallel source");
        const auto part = parallel_options_[source.index - 1];
        source.index = 0;
        if ((options.has_degree && part.has_degree) || (options.has_token && part.has_token))
            site.error(6, "System.InvalidOperationException");
        options.at_source = part.at_source;
        options.has_degree |= part.has_degree;
        if (part.has_token) {
            options.has_token = true;
            options.token = part.token;
        }
    }
    if (op == LinqOp::ParallelAs || op == LinqOp::Range || op == LinqOp::Repeat || op == LinqOp::Empty) {
        const auto input = op == LinqOp::ParallelAs ? sequence_source(args[0], site) : query_array(call, args, site);
        options.at_source = true;
        return parallel_sequence(input, options, site);
    }
    if (op == LinqOp::AsEnumerable) {
        // Retain deferred source access. Cannot drop PLINQ's cancellation
        // or callback exception boundary on an arbitrary composed query.
        if (!options.at_source || options.has_token) site.error(5, "composed parallel sequence bridge");
        return args.at(0);
    }
    if (op == LinqOp::ParallelOrdered && !options.at_source) site.error(6, "System.InvalidOperationException");
    options.at_source = false;
    if (op == LinqOp::ParallelOrdered || op == LinqOp::ParallelUnordered)
        return parallel_sequence(args[0], options, site);
    if (op == LinqOp::ParallelDegree) {
        const auto degree = args.at(1).integer();
        if (degree < 1 || degree > 512) site.error(6, "System.ArgumentOutOfRangeException");
        if (options.has_degree) site.error(6, "System.InvalidOperationException");
        if (degree != 1) site.error(5, "multiple parallel workers");
        options.has_degree = true;
        return parallel_sequence(args[0], options, site);
    }
    if (op == LinqOp::ParallelCancel) {
        if (args.at(1).bits) {
            if (options.has_token) site.error(6, "System.InvalidOperationException");
            options.has_token = true;
            options.token = args.at(1).bits;
        }
        return parallel_sequence(args[0], options, site);
    }
    if (call.signature.result.kind == Kind::IntEnumerable || call.signature.result.kind == Kind::QueryNumbers)
        return parallel_sequence(query_array(call, args, site), options, site);

    check_parallel_cancellation(options.token, site);
    uint32_t failure = 0;
    Value output{};
    {
        // A user callback's exception is observed through AggregateException.
        // Never let the caller's filters see an unwrapped callback fault.
        struct Restore {
            size_t& floor;
            size_t& visible;
            size_t prior;
            size_t prior_visible;
            ~Restore() { floor = prior; visible = prior_visible; }
        } restore{search_floor_, comparison_floor_, search_floor_, comparison_floor_};
        if (search_floor_ == comparison_floor_) comparison_floor_ = frames_.size();
        search_floor_ = frames_.size();
        try {
            output = query_array(call, args, site, true);
        } catch (const Raised& error) {
            failure = error.id;
        } catch (const ir::Error& error) {
            if (error.status != 6 || std::string_view(error.reason) != "System.OverflowException") throw;
            failure = exception_id(error.reason, site);
        }
    }
    if (failure) {
        if (options.has_token && is_cancellation_error(failure) && cancellation_token(failure) == options.token)
            check_parallel_cancellation(options.token, site);
        const auto wrapper = aggregate(0, {failure}, site);
        throw Raised{{6, site.token, site.il, "System.AggregateException"}, wrapper.bits};
    }
    check_parallel_cancellation(options.token, site);
    return output;
}
