    // The verified stack shapes are (arg, read)*, call, ret for the
    // extension, ldarg*, newobj, ret for Create, and independent stores in
    // the constructor. Keep each new instance private until its last ret.
    void tuple_factory_call(const LinkedTupleRead& graph, Frame& frame, const Instruction& ins,
                            const std::vector<Value>& args, Location site) {
        const auto& build = *graph.factory;
        const auto& root = graph.entry();
        const auto& create = build.create;
        const auto& ctor = build.ctor;
        const auto& extension = build.extension;
        const auto n = create.method_arguments.size();
        const auto enter = [&](const Function& fn, size_t level) {
            if (frames_.size() + level > depth_ || remaining_ < fn.code.size())
                site.error(7, "tuple construction budget");
            remaining_ -= fn.code.size();
        };
        std::array<Value, 7> arguments{};
        const auto level = extension.method ? 2u : 1u;
#ifdef NOVACLR_BCL_AUDIT
        // Only publish entered calls after completion. The only managed
        // fault is the first callvirt on a null reference tuple.
        const auto leave = [&](bool fault) {
            const auto* digest = root.origin->sha256.data();
            const auto edge = [&](const Function& parent, size_t pc, const Function& child, const char* state) {
                const auto& op = parent.code.at(pc);
                const auto& method = *child.method;
                priority_linked(digest, parent.method->token, op.il, op.operand, digest, method.token,
                                method.type.c_str(), method.name.c_str(), state);
            };
            const auto& method = *root.method;
            linked_event(frame, ins, *root.origin, method, "enter");
            if (fault) {
                priority_linked(digest, method.token, root.code.at(1).il, 0, digest, method.token,
                                method.type.c_str(), method.name.c_str(), "throw");
            } else {
                if (extension.method) {
                    for (size_t i = 0; i < n; ++i) {
                        if (extension.code[2 * i + 1].op != 0x6f) continue;
                        const auto& child = graph.getters.at(graph.targets.at(i)).body;
                        edge(extension, 2 * i + 1, child, "enter");
                        edge(extension, 2 * i + 1, child, "return");
                    }
                    edge(extension, 2 * n, create, "enter");
                }
                edge(create, n, ctor, "enter");
                if (build.object_ctor.method) {
                    edge(ctor, 1, build.object_ctor, "enter");
                    edge(ctor, 1, build.object_ctor, "return");
                }
                edge(create, n, ctor, "return");
                if (extension.method) edge(extension, 2 * n, create, "return");
            }
            linked_event(frame, ins, *root.origin, method, fault ? "unwind" : "return");
            priority_trace(method.type.c_str(), method.name.c_str(), frame.function->method->token,
                           ins.il, fault ? 0x20001u : 0x20000u, method.token);
        };
#else
        (void)ins;
        (void)root;
#endif
        if (extension.method) {
            // Charge the load and callvirt before checking the receiver.
            if (args.front().bits == 0 && extension.code[1].op == 0x6f) {
                if (remaining_ < 2) site.error(7, "tuple conversion budget");
                remaining_ -= 2;
#ifdef NOVACLR_BCL_AUDIT
                leave(true);
#endif
                site.nonnull(args.front());
            }
            enter(extension, 1);
            for (size_t i = 0; i < n; ++i) {
                const auto input = args.at(extension.code[2 * i].operand);
                const auto target = graph.targets.at(i);
                if (extension.code[2 * i + 1].op == 0x6f) {
                    if (frames_.size() + 2 > depth_) site.error(7, "tuple conversion getter depth");
                    arguments[i] = tuple_property(graph.getters.at(target), input, site);
                } else {
                    arguments[i] = Value::number(tuple_data(input, site).at(target));
                }
            }
        }
        enter(create, level);
        std::array<Value, 7> stack{};
        for (size_t i = 0; i < n; ++i) {
            const auto index = create.code[i].operand;
            stack[i] = extension.method ? arguments.at(index) : args.at(index);
            if (stack[i].kind != Kind::I32) site.error(3, "invalid tuple construction argument");
        }
        enter(ctor, level + 1);
        if (build.object_ctor.method) enter(build.object_ctor, level + 2);
        TupleData value{};
        std::vector<Value> fields;
        if (build.object_ctor.method) fields.resize(n);
        size_t pc = build.object_ctor.method ? 2 : 0;
        for (const auto field : build.fields) {
            const auto item = stack.at(ctor.code[pc + 1].operand - 1);
            if (build.object_ctor.method) fields.at(field) = item;
            else value.at(field) = item.integer();
            pc += 3;
        }
        frame.stack.push_back(build.object_ctor.method ? make_tuple(std::move(fields), site)
                                                       : make_value_tuple(value, site));
#ifdef NOVACLR_BCL_AUDIT
        leave(false);
#endif
    }
