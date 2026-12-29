            if (call.owner.kind == Kind::IntListEnumerator &&
                call.owner.token >= static_cast<uint32_t>(IteratorFamily::PersistentQueue)) {
                auto& current = slot(receiver, site);
                const auto action = call.id == static_cast<uint32_t>(ListOp::Dispose)
                    ? persistent::Action::Dispose : static_cast<persistent::Action>(call.id);
                if (receiver.read_only && action != persistent::Action::Current)
                    site.error(5, "readonly immutable enumerator");
                const auto answer = int_lists_.snapshots.step(action, current.bits, current.high, current.index);
                return call.signature.result.kind == Kind::Void ? Value{} : Value{answer};
            }
            if (persistent::operation(call.id)) {
                CallbackFrame operation(callbacks_, receiver, args);
                auto& store = int_lists_.snapshots;
                const auto action = static_cast<persistent::Action>(call.id);
                if (call.signature.instance) site.nonnull(receiver);
                if (action == persistent::Action::Enumerator) {
                    Value it{receiver.bits, Kind::IntListEnumerator};
                    it.high = store.version(receiver.bits);
                    return it;
                }
                int32_t item = 0;
                uint32_t source = 0;
                persistent::Collections::Values values;
                for (size_t i = 0; i < args.size(); ++i) {
                    const auto type = call.signature.parameters[i].kind;
                    const auto& arg = args[i];
                    if (type == Kind::I32) item = arg.integer();
                    if (type == Kind::ReadOnlySpan) {
                        const auto span = borrowed_view(arg, site);
                        if (span.length > (1u << 20)) site.error(7, "immutable span limit");
                        values.reserve(span.length);
                        for (uint32_t j = 0; j < span.length; ++j) values.push_back(span.get(j));
                    }
                    if (persistent::container(type)) {
                        if (!arg.bits) site.error(6, "System.ArgumentNullException");
                        source = arg.bits;
                    }
                    if (type == Kind::IntEnumerable || type == Kind::Array) {
                        if (persistent::container(arg.kind)) {
                            if (!arg.bits) site.error(6, "System.ArgumentNullException");
                            source = arg.bits;
                            values = store.values(source);
                        } else {
                            try {
                                values = sequence_query(sequence_source(arg, site), site).to_array();
                            } catch (const linq::QueryError& error) {
                                site.error(6, error.type);
                            }
                        }
                    }
                }
                int32_t output = 0;
                const auto answer = store.invoke(call, receiver.bits, item, std::move(values), output, source);
                if (!args.empty() && call.signature.parameters.back().kind == Kind::ByRef)
                    write(args.back(), Value::number(output), site);
                const auto result = call.signature.result.kind;
                if (result == Kind::Void) return {};
                return Value{answer, persistent::container(result) ? store.kind(answer) : result};
            }
