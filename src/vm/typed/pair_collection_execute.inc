    // The only interior references in these closed bodies are addresses of
    // by-value arguments and a checked slot returned by FindValue. No pointer
    // to a growing entries vector, or to a frame, leaves this call.
    struct PairWord {
        enum Role { Empty, Receiver, PairAddress, Number, NumberAddress, EntryAddress, Comparer, Box };
        Role role = Empty;
        uint32_t bits = 0;
    };
    using PairInputs = std::array<PairWord, 4>;

    PairWord pair_storage(const PairCollection& graph, PairCollection::Target target, MapState& state,
                          const PairInputs& args, Location site) {
        using G = PairCollection;
        using W = PairWord;
        if (args[0].role != W::Receiver || args[0].bits != state.root || args[1].role != W::Number)
            site.error(3, "invalid dictionary storage operands");
        const auto key = interp::signed_bits(args[1].bits);
        // Keep the existing dictionary store's duplicate-key exception,
        // mutation/version checks and free-slot reuse. No helper is retried.
        Call op{};
        op.owner = {Kind::IntMap, map_hash};
        op.signature.instance = true;
        const Value receiver{state.root, Kind::IntMap};
        if (target == G::TryInsert) {
            if (args[2].role != W::Number || args[3].role != W::Number || args[3].bits != graph.throw_behavior)
                site.error(3, "invalid dictionary insertion policy");
            op.id = static_cast<uint32_t>(MapOp::Add);
            return {W::Number, int_map_call(op, receiver, {Value::number(key), {args[2].bits}}, site).bits};
        }
        if (target != G::Remove) site.error(3, "unsupported pair collection storage call");
        op.id = static_cast<uint32_t>(MapOp::Remove);
        return {W::Number, int_map_call(op, receiver, {Value::number(key)}, site).bits};
    }

    PairWord pair_body(const PairCollection& graph, PairCollection::Target target, MapState& state,
                       Value item, const PairInputs& inputs, uint32_t depth, Location site) {
        using G = PairCollection;
        using W = PairWord;
        if (!depth) site.error(7, "pair collection call depth");
        const auto& body = graph.methods[target];
        W stack[4]{};
        W local;
        size_t size = 0;
        const auto push = [&](W word) {
            if (size == 4 || word.role == W::Empty) site.error(3, "invalid pair collection push");
            stack[size++] = word;
        };
        const auto pop = [&]() {
            if (!size) site.error(3, "invalid pair collection pop");
            return stack[--size];
        };
        const auto take = [&](W::Role role) {
            const auto word = pop();
            if (word.role != role) site.error(3, "invalid pair collection operand");
            return word.bits;
        };
        for (size_t pc = 0; pc < body.fn.code.size();) {
            if (!remaining_) site.error(7, "pair collection instruction budget");
            --remaining_;
            const auto& ins = body.fn.code[pc++];
            switch (ins.op) {
            case 2: case 3: case 4:
                push(inputs.at(ins.operand));
                break;
            case 0x0f:
                if (target == G::Entry) push({W::PairAddress, ins.operand});
                else {
                    const auto& arg = inputs.at(ins.operand);
                    if (arg.role != W::Number) site.error(3, "invalid comparer argument");
                    push({W::NumberAddress, arg.bits});
                }
                break;
            case 6: push(local); break;
            case 0x0a: local = {W::EntryAddress, take(W::EntryAddress)}; break;
            case 0x16: case 0x17: case 0x18: push({W::Number, ins.operand}); break;
            case 0x26: take(W::Number); break;
            case 0x28: case 0x6f: {
                const auto child = body.targets.at(pc - 1);
                if (child >= G::Size || !graph.methods[child].fn.method)
                    site.error(3, "unbound pair collection call");
                const auto& method = *graph.methods[child].fn.method;
                const auto count = method.parameter_count + ((method.flags & 0x10u) == 0);
                PairInputs args{};
                if (count > size || count > args.size()) site.error(3, "invalid pair call arguments");
                for (size_t i = count; i > 0; --i) args[i - 1] = pop();
                if (child == G::Equals && (args[0].role != W::Comparer || !args[0].bits))
                    site.error(3, "invalid default equality receiver");
                const bool query = child == G::Find || child == G::IsNull;
                const bool mutate = (child == G::TryInsert || child == G::Remove) &&
                                    plan_.dependencies && plan_.dependencies->dictionary_mutation();
                const bool service = (child == G::TryInsert || child == G::Remove) && !mutate;
                if (!service && depth <= 1) site.error(7, "pair collection nested call depth");
#ifdef NOVACLR_BCL_AUDIT
                const auto& parent = *body.fn.method;
                const auto* digest = graph.image->sha256.data();
                const auto event = [&](const char* action) {
                    priority_linked(digest, parent.token, ins.il, ins.operand, digest, method.token,
                                    method.type.c_str(), method.name.c_str(), action);
                };
                priority_trace(parent.type.c_str(), parent.name.c_str(), parent.token, ins.il, ins.op, ins.operand);
                event(service ? "service" : "enter");
#endif
                W result;
                if (service) {
                    result = pair_storage(graph, child, state, args, site);
                } else {
#ifdef NOVACLR_BCL_AUDIT
                    try {
#endif
                        result = query ? pair_query(child, state, args, depth - 1, site) :
                                 mutate ? pair_mutate(child, state, args, depth - 1, site) :
                                          pair_body(graph, child, state, item, args, depth - 1, site);
#ifdef NOVACLR_BCL_AUDIT
                    } catch (...) {
                        event("unwind");
                        throw;
                    }
                    event("return");
#endif
                }
                if (result.role != W::Empty) push(result);
                break;
            }
            case 0x2a:
                if (target == G::Add || (target == G::Entry && graph.signature.result.kind == Kind::Void)) {
                    if (size) site.error(3, "unexpected pair collection return value");
                    return {};
                }
                if (size != 1 || stack[0].role != (target == G::DefaultComparer ? W::Comparer : W::Number))
                    site.error(3, "invalid pair collection result");
                return pop();
            case 0x2c: case 0x2d: {
                const auto condition = pop();
                if (condition.role != W::Box && condition.role != W::Number)
                    site.error(3, "invalid dictionary branch");
                if ((condition.role == W::Box || condition.bits != 0) == (ins.op == 0x2d)) pc = ins.target;
                break;
            }
            case 0x4a: push({W::Number, take(W::NumberAddress)}); break;
            case 0x59: case 0xfe01: {
                const auto right = take(W::Number);
                const auto left = take(W::Number);
                push({W::Number, ins.op == 0x59 ? left - right : static_cast<uint32_t>(left == right)});
                break;
            }
            case 0x71: {
                const auto address = take(W::EntryAddress);
                if (!address || address > state.entries.size() || !state.entries[address - 1].live)
                    site.error(3, "invalid dictionary value borrow");
                push({W::Number, static_cast<uint32_t>(state.entries[address - 1].value)});
                break;
            }
            case 0x7b:
                if (target == G::Entry) {
                    if (take(W::Receiver) != state.root || (ins.operand != graph.used_field &&
                        ins.operand != graph.free_field)) site.error(3, "invalid dictionary count field");
                    push({W::Number, static_cast<uint32_t>(ins.operand == graph.used_field
                                                               ? state.entries.size() : state.free.size())});
                } else {
                    if (take(W::PairAddress) != 1 || item.kind != Kind::IntPair)
                        site.error(3, "invalid dictionary pair field");
                    push({W::Number, target == G::Key ? item.bits : item.high});
                }
                break;
            case 0x7e: {
                // This closed generic backing field shares the runtime's
                // existing default Int32 equality comparer identity.
                Call projection{};
                projection.id = static_cast<uint32_t>(ListOp::DefaultEquality);
                const auto value = int_lists_.invoke(storage_, projection, 0, {});
                if (value.kind != Kind::IntComparer || !value.bits) site.error(3, "missing Int32 comparer");
                push({W::Comparer, static_cast<uint32_t>(value.bits)});
                break;
            }
            case 0x8c:
                // The validated comparison body consumes the temporary box
                // only in a null test. A boxed Int32, including zero, is live.
                push({W::Box, take(W::Number)});
                break;
            default: site.error(3, "unexpected pair collection instruction");
            }
        }
        site.error(3, "missing pair collection return");
    }

    void pair_collection_call(Frame& frame, const Instruction& ins, const Call& bound, Location site) {
        using G = PairCollection;
        const auto* graph = plan_.dependencies ? plan_.dependencies->pair_collection(*plan_.image, ins.operand) : nullptr;
        const auto count = bound.signature.parameters.size();
        if (!graph || ins.op != 0x6f || bound.method != ins.operand || bound.owner != G::contract ||
            count > 1 || count != graph->signature.parameters.size() || frame.stack.size() <= count)
            site.error(3, "invalid pair collection call");
        const auto receiver = frame.stack[frame.stack.size() - count - 1];
        const auto item = count ? frame.stack.back() : Value{};
        site.nonnull(receiver);
        if (receiver.kind != Kind::IntMap || receiver.bits > maps_.size() || (count && item.kind != Kind::IntPair))
            site.error(3, "invalid dictionary pair operands");
        auto& state = maps_[receiver.bits - 1];
        if (state.family != map_hash || state.root != receiver.bits) site.error(5, "unsupported pair collection view");
        if (state.entries.size() != state.positions.size() + state.free.size() ||
            state.entries.size() > state.capacity) site.error(3, "invalid dictionary slot storage");
        if (frames_.size() >= depth_) site.error(7, "dictionary call depth");
        PairInputs inputs{};
        inputs[0] = {PairWord::Receiver, receiver.bits};
#ifdef NOVACLR_BCL_AUDIT
        const auto& method = *graph->methods[G::Entry].fn.method;
        linked_event(frame, ins, *graph->image, method, "enter");
        const auto leave = [&](bool failure) {
            linked_event(frame, ins, *graph->image, method, failure ? "unwind" : "return");
            priority_trace(method.type.c_str(), method.name.c_str(), frame.function->method->token,
                           ins.il, failure ? 0x20001u : 0x20000u, method.token);
        };
        try {
#endif
            const auto result = pair_body(*graph, G::Entry, state, item, inputs,
                                          depth_ - static_cast<uint32_t>(frames_.size()), site);
            frame.stack.resize(frame.stack.size() - count - 1);
            if (graph->signature.result.kind != Kind::Void) frame.stack.push_back({result.bits});
#ifdef NOVACLR_BCL_AUDIT
        } catch (...) {
            leave(true);
            throw;
        }
        leave(false);
#endif
    }
