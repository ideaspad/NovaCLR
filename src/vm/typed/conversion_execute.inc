    // run_slice already charged the user's call. Lend the remaining fuel
    // and depth to the closed scalar graph, with no additional ABI entry.
    void conversion_call(Frame& frame, const Instruction& ins, Location site, const LinkedFunction& root,
                         const LinkedScalarConversion& conversion) {
        if (frames_.size() >= depth_) site.error(7, "conversion call depth limit");
        const auto count = root.slots.parameters.size();
        if (!count || count > 3 || count != root.function.signature.parameters.size())
            site.error(3, "invalid conversion parameter count");
        const auto pop_argument = [&](size_t index) {
            const auto operand = frame.pop();
            const auto kind = root.function.signature.parameters[index].kind;
            if (operand.kind != kind || (kind != Kind::HalfBits && kind != Kind::I32))
                site.error(3, "invalid conversion operand");
            const auto bits = operand.numeric().bits;
            if (bits > (kind == Kind::HalfBits ? UINT16_MAX : UINT32_MAX))
                site.error(3, "invalid conversion operand width");
            return bits;
        };
        const auto third = count == 3 ? pop_argument(2) : 0;
        const auto second = count >= 2 ? pop_argument(1) : 0;
        const auto input = frame.pop();
        const auto source = static_cast<metadata::ElementType>(root.slots.parameters.front());
        const bool half = input.kind == Kind::HalfBits && source == metadata::ElementType::ValueType &&
                          input.numeric().bits <= UINT16_MAX;
        if (input.kind != root.function.signature.parameters.front().kind ||
            (!half && input.kind != Kind::I32 && input.kind != Kind::I64 &&
             input.kind != Kind::F32 && input.kind != Kind::F64))
            site.error(3, "invalid conversion input");
        interp::Options options;
        options.budget = remaining_;
        options.max_depth = depth_ - static_cast<uint32_t>(frames_.size());
#ifdef NOVACLR_BCL_AUDIT
        const auto& entry = conversion.method();
        linked_event(frame, ins, *root.function.origin, entry, "enter");
#else
        (void)ins;
#endif
        uint64_t output = 0;
        std::optional<Raised> pending;
        const auto apply = [&](const LinkedFunction& caller, const Instruction& call, const LinkedFunction& target,
                               const OperatorArguments& args, uint32_t depth, uint64_t& steps) {
            const Location location{caller.function.method->token, call.il, caller.function.origin};
            if (steps > remaining_ || depth >= depth_ || sequence_ == UINT32_MAX)
                location.error(7, "conversion operator budget");
            // Run the callee on this Execution's stack. The caller keeps its
            // scalar values or immutable Decimal handles and pays for the
            // nested IL instructions exactly once.
            struct Restore {
                uint64_t& budget;
                uint32_t& limit;
                uint64_t& steps;
                uint64_t initial;
                uint32_t original;
                ~Restore() {
                    steps = initial - budget;
                    budget = initial;
                    limit = original;
                }
            } restore{remaining_, depth_, steps, remaining_, depth_};
            remaining_ -= steps;
            depth_ -= depth;
            const auto& signature = target.function.signature;
            if (signature.instance || signature.parameters.empty() || signature.parameters.size() > args.size())
                location.error(3, "invalid conversion operator parameters");
            Frame parent{++sequence_, {}, {}, &caller.function, UINT32_MAX, &caller};
            for (size_t i = 0; i < signature.parameters.size(); ++i)
                parent.stack.push_back(Value::from({signature.parameters[i].kind, args[i]}));
            try {
                linked_call(parent, call, location, target);
            } catch (const Raised& fault) {
                // The nested graph has already performed first-pass handler
                // selection. Keep its exception identity while our scalar
                // frames unwind and account for their instructions.
                pending.emplace(fault);
                throw fault.error;
            }
            const auto kind = signature.result.kind;
            if (parent.stack.size() != 1 || parent.stack.front().kind != kind ||
                (kind != Kind::Decimal && kind != Kind::I32 && kind != Kind::I64 && kind != Kind::F32))
                location.error(3, "invalid conversion operator result");
            return kind == Kind::I64 ? parent.stack.front().numeric().bits : parent.stack.front().bits;
        };
        const auto destination = root.function.signature.result.kind;
        const bool wide = destination == Kind::Int128Bits || destination == Kind::UInt128Bits;
        uint64_t upper = 0;
        const auto result = wide
            ? conversion.execute_wide(source, input.numeric().bits, output, upper, options)
            : (destination == Kind::Decimal || destination == Kind::HalfBits || half)
            ? conversion.execute_named(source, input.numeric().bits, output, options, apply, second, third)
            : conversion.execute_bits(source, input.numeric().bits, output, options);
        remaining_ -= result.steps;
#ifdef NOVACLR_BCL_AUDIT
        if (!result.status || result.status == 6) {
            linked_event(frame, ins, *root.function.origin, entry, result.status ? "unwind" : "return");
            priority_trace(entry.type.c_str(), entry.name.c_str(), site.token, ins.il,
                           result.status ? 0x20001u : 0x20000u, entry.token);
        }
#endif
        if (pending) {
            pending->error.caller_image = site.image ? site.image : plan_.image;
            pending->error.caller_token = site.token;
            pending->error.caller_il = site.il;
            throw *pending;
        }
        if (result.status) {
            if (!result.method || !result.image) site.error(result.status, result.reason);
            // The outer interpreter enters its normal first-pass search at
            // the user's call while retaining the failing CoreLib instruction.
            throw ir::Error{result.status, result.method->token, result.il_offset, result.reason, result.image,
                            site.image ? site.image : plan_.image, site.token, site.il};
        }
        auto value = Value::from({destination, output});
        if (wide) {
            // Preserve the same four-word layout used by wide_pack.
            value.index = static_cast<uint32_t>(upper);
            value.count = static_cast<uint32_t>(upper >> 32);
        }
        frame.stack.push_back(value);
    }
