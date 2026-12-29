    // Resolve each MemberRef in the method's !!0 scope. The backing field
    // belongs to Nullable<!!0>, distinct from the comparer of !!0.
    Edge equality_member(const Instruction& ins, uint32_t comparer) const {
        const auto& t = core.tables;
        const auto row = ins.operand & nullable_detail::mask;
        check((ins.operand >> 24) == 10 && row && row <= t.count(10));
        const auto parent = t.get(10, row, 0);
        check((parent & 7u) == 4 && parent >> 3 && (parent >> 3) <= t.count(27));
        Shape shape(core, t.blob(t.get(27, parent >> 3, 0)));
        uint32_t type = 0;
        const auto name = t.string(t.get(10, row, 1));
        Shape sig(core, t.blob(t.get(10, row, 2)));
        if (shape.take({0x15, 0x11})) {
            check(shape.type_def(type) && type == owner && shape.end({1, 0x1e, 0}));
            if (name == "value" && ins.op == 0x7b && sig.end({6, 0x13, 0})) return Edge::Payload;
            check(name == "get_HasValue" && ins.op == 0x28 && sig.end({0x20, 0, 2}));
            return Edge::Present;
        }
        check(shape.take({0x15, 0x12}) && shape.type_def(type) && type == comparer && shape.end({1, 0x1e, 0}));
        if (name == "get_Default") {
            check(ins.op == 0x28 && sig.take({0, 0, 0x15, 0x12}) && sig.type_def(type) &&
                  type == comparer && sig.end({1, 0x13, 0}));
            return Edge::DefaultComparer;
        }
        check(name == "Equals" && ins.op == 0x6f && sig.end({0x20, 2, 2, 0x13, 0, 0x13, 0}));
        return Edge::Compare;
    }

    void equality(const Method& method, uint32_t comparer) {
        layout();
        const auto& t = core.tables;
        const auto holder = core.owners.at(method.token);
        const auto holder_row = holder & nullable_detail::mask;
        check((holder >> 24) == 2 && holder_row && holder_row <= t.count(2) &&
              t.get(2, holder_row, 0) == 0x100181u &&
              t.string(t.get(2, holder_row, 1)) == "Nullable" &&
              t.string(t.get(2, holder_row, 2)) == "System");
        check(method.flags == 0x96 && method.type == "System.Nullable" && method.name == "Equals" &&
              method.parameter_count == 2 && method.calling_convention == 0x10);
        const auto base = t.get(2, owner & nullable_detail::mask, 3);
        uint32_t gp = 0;
        for (uint32_t i = 1; i <= t.count(42); ++i) {
            if (t.get(42, i, 2) != (((method.token & nullable_detail::mask) << 1) | 1u)) continue;
            check(!gp && !t.get(42, i, 0) && t.get(42, i, 1) == 0x18u);
            gp = i;
        }
        check(gp != 0);
        bool constrained = false;
        for (uint32_t i = 1; i <= t.count(44); ++i) {
            if (t.get(44, i, 0) != gp) continue;
            check(!constrained && t.get(44, i, 1) == base);
            constrained = true;
        }
        check(constrained);
        Shape signature(core, {method.signature_offset, method.signature_size});
        check(signature.take({0x10, 1, 2, 2}));
        for (size_t i = 0; i < 2; ++i) {
            uint32_t def = 0;
            check(signature.take({0x15, 0x11}) && signature.type_def(def) && def == owner &&
                  signature.take({1, 0x1e, 0}));
        }
        check(signature.end());
        const Method* present = nullptr;
        for (const auto& item : core.image.methods) {
            if (item.name != "get_HasValue" || core.owners.at(item.token) != owner) continue;
            check(!present && item.flags == 0x886 &&
                  Shape(core, {item.signature_offset, item.signature_size}).end({0x20, 0, 2}));
            present = &nullable_detail::method(core, item.token);
        }
        check(present);
        for (size_t i = 0; i < 2; ++i) {
            auto& body = graph.bodies_[i];
            auto& fn = body.fn;
            const auto& m = i ? *present : method;
            check(m.il_size && m.il_size <= 256 && m.max_stack && m.max_stack <= 8 &&
                  !m.has_sections && !m.local_signature && !m.local_count);
            fn.method = &m;
            fn.owner = core.owners.at(m.token);
            fn.origin = &core.image;
            decode(core, fn);
            check(!fn.code.empty());
            body.edges.resize(fn.code.size());
            graph.bytes_ += fn.code.size() * (sizeof(Instruction) + sizeof(Edge));
            std::vector<State> flow(fn.code.size());
            flow.front().reached = true;
            bool saw_present = false, saw_default = false, saw_compare = false;
            for (size_t pc = 0; pc < fn.code.size(); ++pc) {
                const auto& ins = fn.code[pc];
                auto& edge = body.edges[pc];
                auto state = flow[pc];
                check(state.reached && !ins.constraint && !ins.read_only && !ins.is_volatile &&
                      !ins.tail && !ins.alignment);
                switch (ins.op) {
                case 0: break;
                case 0x02: case 0x03:
                    check(ins.operand < (i ? 1u : 2u));
                    state.stack.push_back(i ? Slot::Address : Slot::Receiver);
                    break;
                case 0x0f: case 0xfe0a:
                    check(!i && ins.operand < 2);
                    state.stack.push_back(Slot::Address);
                    break;
                case 0x16: case 0x17:
                    check(!i);
                    state.stack.push_back(Slot::Integer);
                    break;
                case 0x7b: case 0x28: case 0x6f:
                    if (i) {
                        check(ins.op == 0x7b && field(ins.operand) == Edge::Present);
                        edge = Edge::Present;
                    } else edge = equality_member(ins, comparer);
                    if (edge == Edge::Payload) {
                        state.take(Slot::Receiver);
                        state.stack.push_back(Slot::Payload);
                    } else if (edge == Edge::Present) {
                        state.take(Slot::Address);
                        state.stack.push_back(Slot::Integer);
                        saw_present = true;
                    } else if (edge == Edge::DefaultComparer) {
                        state.stack.push_back(Slot::Object);
                        saw_default = true;
                    } else {
                        check(edge == Edge::Compare);
                        state.take(Slot::Payload);
                        state.take(Slot::Payload);
                        state.take(Slot::Object);
                        state.stack.push_back(Slot::Integer);
                        saw_compare = true;
                    }
                    break;
                case 0x2c: case 0x2d: case 0x39: case 0x3a:
                    state.take(Slot::Integer);
                    check(ins.target > pc && ins.target < flow.size());
                    flow[ins.target].merge(state);
                    break;
                case 0x2a:
                    state.take(Slot::Integer);
                    check(state.stack.empty());
                    continue;
                default: check(false);
                }
                check(pc + 1 < flow.size() && state.stack.size() <= 3 && state.stack.size() <= m.max_stack);
                flow[pc + 1].merge(state);
            }
            check(saw_present && (i || (saw_default && saw_compare)));
        }
    }
