// Share the SpanHelpers program with Array.Copy. The outer frame is
// entered by the caller. Child observations refer to their physical body.
struct LinkedByteMove::Graph {
    using Move = LinkedListItem::ArrayMove;
    using Tag = Move::Tag;
    Move plan;

    static void enter(Move::Execution& run) {
        // The enclosing call has already resolved and entered the Move
        // MethodDef. Pin checks this state before it can reach a QCall.
        run.moved = true;
        const Move::Args args{{{Tag::To, run.last}, {Tag::From, run.first}, {Tag::ByteCount, run.length}}};
        run.run(Move::Move, 1, args);
    }

    Graph(const Module& core, const Method& target) {
        Move::Binder binder(plan, core);
        const auto edge = binder.edge(target.token);
        require(edge.op == Move::Move && edge.method == &target, "invalid byte move target");
        const interp::Options options;
        interp::Result result;
        Move::Execution run{plan, &binder, nullptr, {}, {}, result, options, nullptr};
        enter(run);
        require(!result.status && plan.bodies[Move::Pin].method && plan.bodies[Move::Alignment].method,
                "invalid byte move dependencies");
    }
};

LinkedByteMove::LinkedByteMove(const Module& core, const Method& target)
    : graph_(std::make_shared<Graph>(core, target)) {}

size_t LinkedByteMove::bytes() const { return graph_->plan.bytes(); }

void LinkedByteMove::run(const unsigned char* source, unsigned char* destination, size_t count,
                         uint64_t& budget, uint32_t depth, const Trace& trace) const {
    require(source, "missing byte move source");
    transfer(source, {destination, count, 0, 0}, count, budget, depth, trace);
}

void LinkedByteMove::run(Region region, size_t count, uint64_t& budget, uint32_t depth,
                         const Trace& trace) const {
    transfer(nullptr, region, count, budget, depth, trace);
}

void LinkedByteMove::transfer(const unsigned char* source, Region region, size_t count, uint64_t& budget,
                              uint32_t depth, const Trace& trace) const {
    using Move = Graph::Move;
    require(region.data && depth && region.first <= region.size && region.last <= region.size &&
            count <= region.size - region.first && count <= region.size - region.last,
            "invalid byte move endpoints");
    interp::Options options;
    options.budget = budget;
    options.max_depth = depth;
    interp::Result result;
    LinkedListItem::Trace captured;
    Move::Execution run{graph_->plan, nullptr, nullptr, {}, {}, result, options, trace ? &captured : nullptr};
    run.destination.output = region.data;
    run.source.extent = run.destination.extent = region.size;
    if (source) run.source.input = source;
    else run.source = run.destination;
    run.first = region.first;
    run.last = region.last;
    run.length = count;
    Graph::enter(run);
    budget -= result.steps;
    if (trace) {
        std::vector<size_t> active;
        for (size_t i = 0; i < captured.used; ++i) {
            const auto& ev = captured.at(i);
            const std::string_view action(ev.event);
            if (action != "return") trace(*ev.caller, *ev.site, *ev.callee, nullptr);
            if (action == "service") continue;
            if (action == "enter") active.push_back(i);
            else active.pop_back();
            trace(*ev.caller, *ev.site, *ev.callee, ev.event);
        }
        for (auto it = active.rbegin(); it != active.rend(); ++it) {
            const auto& ev = captured.at(*it);
            trace(*ev.caller, *ev.site, *ev.callee, "unwind");
        }
    }
    if (result.status) throw ir::Error{result.status, result.method->token, result.il_offset,
                                       result.reason, result.image};
}
