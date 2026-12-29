// Included in comparer_init::Run. Re-enter the normal linked type-query
// interpreter for the Nullable<U> descriptor used by ComparerHelpers.
    const LinkedTimeDefault::Initialize* initialize_ = nullptr;
    std::unique_ptr<LinkedTypeQuery::Runtime> queries_;

    Item query(const Body& body, Item input, uint32_t depth) {
        check(graph_.nullable && input.tag == Tag::Type && input.bits == graph_.element_handle());
        const auto& target = *graph_.nullable->queries.at(body.fn.method->token);
        const auto payload = nullable_order_argument(graph_.receiver);
        const auto underlying = payload.kind == Kind::NullableInt ? Kind::I32 : numeric_query::nullable_box(payload).kind;
        check(underlying != Kind::Void);
        const auto kind = static_cast<uint32_t>(underlying);
        if (!queries_) {
            queries_ = std::make_unique<LinkedTypeQuery::Runtime>();
            queries_->projections.emplace(input.word(), ManagedCalls::ReflectedGeneric{
                input.word(), nullable_definition_id, true, true, {kind}, graph_.target.element, 1});
        }
        interp::Options options;
        options.budget = budget_;
        options.max_depth = depth_ - depth + 1;
        LinkedTimeDefault::Trace events;
        // Binding validation has no caller plan. The closed descriptor and all
        // query MethodDefs belong to CoreLib and need no application metadata.
        const Plan empty;
        const auto result = target.execute(plan_ ? *plan_ : empty, *queries_, input.word(), options,
                                           trace_ ? &events : nullptr);
        const auto& execution = result.execution;
        check(execution.steps <= budget_);
        budget_ -= execution.steps;
        if (trace_) {
            if (events.size() > 4096 - trace_->size())
                throw metadata::ParseError{7, 0, "nullable comparer query trace limit"};
            trace_->insert(trace_->end(), events.begin(), events.end());
        }
        if (execution.status) throw metadata::ParseError{execution.status, execution.il_offset, execution.reason};
        switch (target.entry()) {
        case LinkedTypeQuery::Entry::IsGeneric:
            return Item::number(result.value);
        case LinkedTypeQuery::Entry::Definition:
            check(result.value == nullable_definition_id);
            return {Tag::Type, graph_.target.element};
        case LinkedTypeQuery::Entry::Arguments:
            check(result.arguments.size() == 1 && result.arguments[0] == kind);
            return array({Tag::Type, graph_.nullable->payload});
        default: throw metadata::ParseError{3, 0, "wrong nullable comparer query"};
        }
    }

    Item payload_call(const Body& caller, const Instruction& site, const Body& callee,
                      const std::vector<Item>& args, uint32_t depth) {
        check(graph_.nullable && graph_.operation == &caller && plan_ && initialize_);
        const auto& getter = *graph_.nullable->getter;
        const Item receiver{Tag::Instance, getter.type().token + 1u};
        const auto available = depth_ - depth + 1;
        if (callee.action == Action::InnerDefault) {
            check(site.op == 0x28 && args.empty() && callee.fn.method == &getter.getter());
            (*initialize_)(getter, available);
            return receiver;
        }
        const auto& compare = *graph_.nullable->compare;
        check(site.op == 0x6f && args.size() == 3 && args[0].equal(receiver) &&
              args[1].tag == Tag::Number && args[2].tag == Tag::Number && callee.fn.method == &compare.getter());
        return Item::number(compare.apply_scalar(*plan_, {args[1].bits, args[2].bits}, budget_, available, trace_));
    }
