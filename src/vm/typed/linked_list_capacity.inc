// Included after the checked exception and array-copy interpreters.
void ListCapacityBoundary::bind_range(const Module& core, const Method& caller, const Instruction& site,
                                      const Method& helper, uint32_t argument, uint32_t resource) {
    require(!failure_ && helper.token == site.operand, "invalid list capacity failure edge");
    auto plan = std::shared_ptr<LinkedListItem>(new LinkedListItem());
    plan->body_.origin = &core.image;
    plan->body_.method = &caller;
    plan->helper_ = &helper;
    argument_ = argument;
    resource_ = resource;
    const interp::Options options;
    interp::Result result;
    using Run = LinkedListItem::Run;
    Run{*plan, &core, plan.get(), result, options, nullptr}.call(caller, site, LinkedListItem::Throw, 1,
        {Run::Tag::Number, argument}, {Run::Tag::Number, resource});
    require(result.status == 6 && result.method == &helper && result.image == &core.image &&
            plan->services_[0] && plan->services_[1] && !plan->parameter_.empty() && !plan->message_.empty(),
            "incomplete list capacity exception graph");
    failure_ = std::move(plan);
}

void ListCapacityBoundary::bind_copy(const Module& core, const Method& caller, const Instruction& site,
                                     const Method& method, bool references) {
    require(!move_ && method.token == site.operand, "invalid list capacity copy edge");
    auto move = std::make_shared<LinkedListItem::ArrayMove>();
    move->bind(core, caller, site, method, LinkedListItem::ArrayMove::Prefix, references);
    move_ = std::move(move);
}

void ListCapacityBoundary::bind_segment(const Module& core, const Method& caller, const Instruction& site,
                                        const Method& method) {
    require(!move_ && site.op == 0x28 && method.token == site.operand && method.type == "System.Array" &&
            method.name == "Copy" && method.parameter_count == 5, "invalid array segment copy edge");
    move_ = std::make_shared<LinkedListItem::ArrayMove>(core, caller, site, method);
}

void ListCapacityBoundary::copy_segment(const Method& caller, const Instruction& site,
                                        std::vector<int32_t>& source, uint32_t from,
                                        std::vector<int32_t>& destination, uint32_t to, uint32_t count,
                                        interp::Result& result, const interp::Options& options, Trace* trace) const {
    using Move = LinkedListItem::ArrayMove;
    require(move_ && &source != &destination && move_->bodies[Move::Copy].method &&
            move_->bodies[Move::Copy].method->token == site.operand, "missing array segment copy plan");
    Move::Execution{*move_, nullptr, nullptr, {0, &source}, {0, &destination}, result, options, trace}
        .start(caller, site, from, to, count);
}

size_t ListCapacityBoundary::bytes() const {
    size_t total = move_ ? move_->bytes() : 0;
    if (failure_) {
        for (const auto& fn : failure_->functions_) {
            if (fn.method) total += fn.method->il_size;
        }
    }
    return total;
}

void ListCapacityBoundary::raise(const Method& caller, const Instruction& site, uint32_t argument,
                                 uint32_t resource, uint32_t depth, interp::Result& result,
                                 const interp::Options& options, Trace* trace) const {
    require(failure_ && &failure_->target() == &caller && argument == argument_ && resource == resource_,
            "unexpected list capacity exception selectors");
    using Run = LinkedListItem::Run;
    Run{*failure_, nullptr, nullptr, result, options, trace}.call(caller, site, LinkedListItem::Throw, depth,
        {Run::Tag::Number, argument}, {Run::Tag::Number, resource});
}

void ListCapacityBoundary::copy(const Method& caller, const Instruction& site, std::vector<int32_t>& source,
                                std::vector<int32_t>& destination, uint32_t count, uint32_t depth,
                                interp::Result& result, const interp::Options& options, Trace* trace, uint32_t words,
                                bool references) const {
    require(move_ && &source != &destination && (words == 1 || words == 2), "invalid list capacity copy plan");
    using Move = LinkedListItem::ArrayMove;
    Move::Execution run{*move_, nullptr, nullptr, {0, &source}, {0, &destination}, result, options, trace};
    run.source.stride = run.destination.stride = sizeof(int32_t) * words;
    run.references = references;
    run.start(caller, site, 0, 0, count, depth, Move::Prefix);
}
