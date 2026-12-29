    // Execute migrated System.Math / System.MathF / primitive DivRem, BigMul(long, out),
    // and FusedMultiplyAdd helpers directly from verified CoreLib IL ahead of native handlers.
    void math_helpers_call(Frame& frame, const Instruction& ins, const Call& bound, Location site,
                           const LinkedMathHelpers& graph) {
        const auto& target = graph.target();
        const auto arity = bound.signature.parameters.size();
        const auto size = frame.stack.size();
        if (ins.op != 0x28u || ins.constraint || ins.tail || bound.method != ins.operand ||
            bound.signature.instance || arity != target.parameter_count || arity > 4u || size < arity)
            site.error(3, "invalid Math helper dispatch");
        if (frames_.size() >= depth_ || !remaining_) site.error(7, "Math helper depth or fuel limit");
        const auto available = depth_ - static_cast<uint32_t>(frames_.size());

        const auto first = size - arity;
        std::array<uint64_t, 4> raw_args{};
        Value out_target{};
        bool has_out = false;
        for (size_t i = 0; i < arity; ++i) {
            const auto param = bound.signature.parameters[i];
            const auto val = frame.stack[first + i];
            if (param.kind == Kind::ByRef || param.kind == Kind::NativeAddress) {
                if (val.kind != param.kind || val.read_only)
                    site.error(3, "invalid Math helper output address");
                out_target = val;
                has_out = true;
                raw_args[i] = 0u;
            } else {
                raw_args[i] = val.numeric().bits;
            }
        }

        LinkedManifest::Trace trace;
#ifdef NOVACLR_BCL_AUDIT
        const bool internal_call = graph.is_internal_call();
        trace = [&](const Method& caller, const Instruction& edge, const Method& callee, const char* event) {
            const auto offset = edge.il + (edge.constraint ? 6u : 0u);
            if (!event) {
                priority_trace(caller.type.c_str(), caller.name.c_str(), caller.token, offset, edge.op, edge.operand);
                return;
            }
            const auto* hash = graph.image().sha256.data();
            priority_linked(hash, caller.token, offset, edge.operand, hash, callee.token,
                            callee.type.c_str(), callee.name.c_str(), event);
        };
        const auto leave = [&](bool failed) {
            if (!internal_call) {
                linked_event(frame, ins, graph.image(), target, failed ? "unwind" : "return");
            } else if (!failed) {
                interp::priority_managed(plan_.image->sha256.data(), frame.function->method->token,
                                         ins.il, bound.method, graph.image().sha256.data(),
                                         target.token, target.type.c_str(), target.name.c_str());
            }
            priority_trace(target.type.c_str(), target.name.c_str(), frame.function->method->token,
                           ins.il, failed ? 0x20001u : 0x20000u, target.token);
        };
        if (!internal_call) {
            linked_event(frame, ins, graph.image(), target, "enter");
        }
#endif

        LinkedMathHelpers::Outcome outcome{};
        try {
            outcome = graph.execute(raw_args.data(), arity, remaining_, available, trace);
        } catch (const ir::Error& error) {
#ifdef NOVACLR_BCL_AUDIT
            leave(true);
#endif
            if (error.image != &graph.image() || error.caller_image) throw;
            const ir::Error fault{error.status, error.token, error.il_offset, error.reason, error.image,
                                  plan_.image, frame.function->method->token, ins.il};
            if (error.status == 6) {
                const auto id = exception_id(fault.reason, site);
                throw Raised{fault, id};
            }
            throw fault;
        } catch (...) {
#ifdef NOVACLR_BCL_AUDIT
            leave(true);
#endif
            throw;
        }

        if (outcome.wrote_out != has_out || (has_out && outcome.out_wide != (out_target.kind == Kind::NativeAddress)))
            site.error(3, "inconsistent Math helper output signature");
        if (outcome.wrote_out) {
            if (out_target.kind == Kind::ByRef) {
                write(out_target, Value::from({Kind::I32, static_cast<uint32_t>(outcome.out_value)}), site);
            } else if (out_target.kind == Kind::NativeAddress) {
                // Reuse stind.i8 for frame, field, array and borrowed wide references.
                frame.stack.push_back(out_target);
                frame.stack.push_back(Value::from({Kind::I64, outcome.out_value}));
                numeric_indirect(frame, 0x55u, site);
            } else {
                site.error(3, "invalid Math helper output target");
            }
        }

#ifdef NOVACLR_BCL_AUDIT
        leave(false);
#endif
        frame.stack.resize(first);
        switch (outcome.kind) {
        case LinkedMathHelpers::ResultKind::I32:
            frame.stack.push_back(Value::from({Kind::I32, static_cast<uint32_t>(outcome.first)}));
            break;
        case LinkedMathHelpers::ResultKind::I64:
            frame.stack.push_back(Value::from({Kind::I64, outcome.first}));
            break;
        case LinkedMathHelpers::ResultKind::F32:
            frame.stack.push_back(Value::from({Kind::F32, static_cast<uint32_t>(outcome.first)}));
            break;
        case LinkedMathHelpers::ResultKind::F64:
            frame.stack.push_back(Value::from({Kind::F64, outcome.first}));
            break;
        case LinkedMathHelpers::ResultKind::TupleI32:
            frame.stack.push_back(make_value_tuple(
                {interp::signed_bits(static_cast<uint32_t>(outcome.first)),
                 interp::signed_bits(static_cast<uint32_t>(outcome.second))}, site));
            break;
        case LinkedMathHelpers::ResultKind::PairI32:
            if (native_pairs_.size() >= 65536u) site.error(7, "native pair storage limit");
            native_pairs_.push_back({Number{Kind::I32, static_cast<uint32_t>(outcome.first)},
                                     Number{Kind::I32, static_cast<uint32_t>(outcome.second)}});
            frame.stack.push_back({static_cast<uint32_t>(native_pairs_.size()), Kind::NativePair});
            break;
        case LinkedMathHelpers::ResultKind::PairI64:
            if (native_pairs_.size() >= 65536u) site.error(7, "native pair storage limit");
            native_pairs_.push_back({Number{Kind::I64, outcome.first}, {Kind::I64, outcome.second}});
            frame.stack.push_back({static_cast<uint32_t>(native_pairs_.size()), Kind::NativePair});
            break;
        }
    }
