    // Only ldarg.0, ldfld and ret survive getter verification. The bound
    // field came from the actual ldfld MemberRef, including its owner.
    Value tuple_property(const LinkedTupleRead::Getter& getter, Value value, Location site) {
        const auto cost = value.bits ? getter.body.code.size() : 2u;
        if (remaining_ < cost) site.error(7, "tuple getter instruction budget");
        remaining_ -= cost;
        site.nonnull(value);
        if (value.kind != Kind::Tuple || value.bits > tuples_.size())
            site.error(3, "invalid reference tuple receiver");
        const auto& fields = tuples_.at(value.bits - 1);
        if (fields.size() != physical_arity(static_cast<uint8_t>(getter.length)) || getter.field >= fields.size())
            site.error(3, "invalid tuple field count");
        const auto result = fields[getter.field];
        if (result.kind != getter.body.signature.result.kind ||
            (result.kind == Kind::Tuple && (!result.bits || result.bits > tuples_.size())))
            site.error(3, "invalid tuple field value");
        return result;
    }

#include "vm/typed/linked_tuple_factory_execute.inc"

    void tuple_read_call(const LinkedTupleRead& graph, Frame& frame, const Instruction& ins,
                         const Call& bound, Value receiver, const std::vector<Value>& args, Location site) {
        if (frames_.size() >= depth_) site.error(7, "tuple read depth");
        if (!graph.matches(bound) || ins.constraint ||
            (ins.op != 0x28 && (ins.op != 0x6f || graph.unpack.method || graph.factory)) ||
            args.size() != bound.signature.parameters.size())
            site.error(3, "invalid tuple read invocation");
        if (graph.factory) return tuple_factory_call(graph, frame, ins, args, site);
        const auto& fn = graph.entry();
        size_t pc = 0;
#ifdef NOVACLR_BCL_AUDIT
        // Record only completed calls. A null callvirt throws at its own
        // site before entering the getter. VM refusals are not IL throws.
        std::array<size_t, 3 * tuple_limit> observed{};
        size_t count = 0;
        const auto leave = [&](bool failure) {
            const auto& method = *fn.method;
            const auto* digest = fn.origin->sha256.data();
            linked_event(frame, ins, *fn.origin, method, "enter");
            for (size_t n = 0; n < count; ++n) {
                const auto i = observed[n];
                const auto& op = fn.code.at(i);
                const auto& child = *graph.getters.at(graph.targets.at(i)).body.method;
                for (const auto* state : {"enter", "return"})
                    priority_linked(digest, method.token, op.il, op.operand, digest, child.token,
                                    child.type.c_str(), child.name.c_str(), state);
            }
            if (failure)
                priority_linked(digest, method.token, fn.code.at(graph.unpack.method ? pc : 1).il, 0,
                                digest, method.token, method.type.c_str(), method.name.c_str(), "throw");
            linked_event(frame, ins, *fn.origin, method, failure ? "unwind" : "return");
            priority_trace(method.type.c_str(), method.name.c_str(), frame.function->method->token,
                           ins.il, failure ? 0x20001u : 0x20000u, method.token);
        };
        try {
#endif
            if (!graph.unpack.method) {
                frame.stack.push_back(tuple_property(graph.getters.front(), receiver, site));
            } else {
                // Each verified assignment has just two live slots. Never
                // materialize a raw address or delay stores past another out.
                Value destination;
                Value current;
                for (; pc < fn.code.size(); ++pc) {
                    if (!remaining_) site.error(7, "tuple deconstruction instruction budget");
                    --remaining_;
                    const auto& op = fn.code[pc];
                    switch (op.op) {
                    case 2: current = args.front(); break;
                    case 3: case 4: case 5: case 0x0e: destination = args.at(op.operand); break;
                    case 0x81: write(destination, current, site); break;
                    case 0x6f: {
                        site.nonnull(current);
                        if (frames_.size() + 1 >= depth_) site.error(7, "nested tuple getter depth");
                        const auto& getter = graph.getters.at(graph.targets.at(pc));
                        current = tuple_property(getter, current, site);
#ifdef NOVACLR_BCL_AUDIT
                        observed.at(count++) = pc;
#endif
                        break;
                    }
                    case 0x2a: break;
                    default: site.error(3, "invalid tuple deconstruction instruction");
                    }
                }
            }
#ifdef NOVACLR_BCL_AUDIT
        } catch (const ir::Error& error) {
            if (error.status == 6) leave(true);
            throw;
        }
        leave(false);
#endif
    }
