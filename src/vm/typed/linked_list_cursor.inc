        // Validate both sides of every virtual edge. A MemberRef on
        // IEnumerable<!0> or IEnumerator<!0> must match its MethodDef on
        // the generic interface, including the physical cursor result type.
        const Method& cursor_target(const Instruction& ins, Slot& slot) const {
            const auto token = ins.operand;
            const auto row = token & mask;
            if (token >> 24 == 6) {
                const auto& method = definition(core, token);
                const auto type = core.owners.at(token);
                const auto& cls = core.classes.at(type);
                const bool advance = method.name == "MoveNext";
                const auto* ns = advance ? "System.Collections" : "System";
                require(!cls.enclosing && !cls.initializer && !cls.generic && cls.is_interface &&
                        t.string(t.get(2, type & mask, 1)) == (advance ? "IEnumerator" : "IDisposable") &&
                        t.string(t.get(2, type & mask, 2)) == ns &&
                        &method == &(advance ? find(type, "MoveNext", 0x5c6, {0x20, 0, 2}) :
                                           find(type, "Dispose", 0x5c6, {0x20, 0, 1})),
                        "invalid list cursor service");
                slot = advance ? Move : Close;
                return method;
            }
            require(token >> 24 == 10 && row && row <= t.count(10), "invalid list cursor reference");
            const auto parent = t.get(10, row, 0);
            const auto name = t.string(t.get(10, row, 1));
            const auto blob = t.blob(t.get(10, row, 2));
            if (ins.op == 0x28) {
                const auto& method = list.append() ? plan.add->target() : plan.insert->target();
                require(parent == t.get(10, list.size_field_ & mask, 0) && name == method.name &&
                        blob.size == method.signature_size &&
                        !std::memcmp(core.image.bytes.data() + blob.offset,
                                     core.image.bytes.data() + method.signature_offset, blob.size),
                        "invalid range element call");
                slot = Put;
                return method;
            }
            require((parent & 7u) == 4u, "invalid list cursor owner");
            const auto face = metadata::read_type_spec(core.pe, t, 0x1b000000u | (parent >> 3), {1, 0});
            const bool open = name == "GetEnumerator";
            require(sequence(core, face.type, open ? "IEnumerable`1" : "IEnumerator`1") &&
                    face.type.children[0].type_token == (open ? plan.enumerable : plan.enumerator),
                    "invalid list cursor interface");
            if (!open) {
                require(name == "get_Current" && matches(blob, {0x20, 0, 0x13, 0}), "invalid cursor current");
                slot = Current;
                return find(plan.enumerator, name, 0xdc6, {0x20, 0, 0x13, 0});
            }
            const auto rid = plan.enumerable & mask;
            const auto end = rid == t.count(2) ? t.count(6) + 1 : t.get(2, rid + 1, 5);
            const Method* method = nullptr;
            for (auto i = t.get(2, rid, 5); i < end; ++i) {
                if (t.string(t.get(6, i, 3)) != name) continue;
                const auto& candidate = definition(core, 0x06000000u | i);
                const auto sig = metadata::MethodSignatureReader(core.pe, t).read(candidate.token);
                require(!method && candidate.flags == 0x5c6 && !candidate.impl_flags &&
                        core.owners.at(candidate.token) == plan.enumerable &&
                        !sig.generic_arity && sig.signature.calling_convention == 0x20 &&
                        sig.signature.children.size() == 1 && !candidate.parameter_count &&
                        sequence(core, sig.signature.children[0], "IEnumerator`1") &&
                        sig.signature.children[0].children[0].type_token == plan.enumerator &&
                        candidate.signature_size == blob.size &&
                        !std::memcmp(core.image.bytes.data() + blob.offset,
                                     core.image.bytes.data() + candidate.signature_offset, blob.size),
                        "invalid list enumerator factory");
                method = &candidate;
            }
            require(method, "missing list enumerator factory");
            slot = Open;
            return *method;
        }

        void cursor_methods() {
            const auto& fn = list.body_;
            const auto sig = metadata::MethodSignatureReader(core.pe, t).read(fn.method->token);
            plan.enumerable = sig.signature.children.back().children[0].type_token;
            metadata::TypeNode integer;
            integer.kind = E::I4;
            for (auto type : {plan.enumerable, plan.enumerator})
                metadata::validate_generic_constraints(core.pe, t, type, {integer});
            if (list.append()) {
                const auto& append_method = find(owner, "Add", 0x1e6, {0x20, 1, 1, 0x13, 0});
                plan.add = std::make_shared<LinkedListAdd>(core, LinkedTarget{&core.image, &append_method, {{8}, {}}});
            } else {
                const auto& insert_method = find(owner, "Insert", 0x1e6, {0x20, 2, 1, 8, 0x13, 0});
                plan.insert = std::make_shared<LinkedListItem>(core, LinkedTarget{&core.image, &insert_method, {{8}, {}}});
            }
            for (size_t pc = plan.fallback; pc < fn.handlers[0].handler_end; ++pc) {
                const auto& ins = fn.code[pc];
                if (ins.op != 0x28 && ins.op != 0x6f) continue;
                Slot slot = Slots;
                const auto& method = cursor_target(ins, slot);
                require(slot < Slots && !plan.slots[slot].method && (slot == Put) == (ins.op == 0x28),
                        "invalid list enumerator dispatch");
                plan.slots[slot] = {&ins, &method};
            }
            for (const auto& edge : plan.slots)
                require(edge.method, "incomplete list enumerator graph");
        }
