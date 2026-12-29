    bool predicate_type(const Tree& node) const {
        const auto& args = node.children;
        return node.kind == E::GenericInst && args.size() == 2 && args[0].kind == E::Class &&
               named(args[0].type_token, "Predicate`1", "System") && variable(args[1]);
    }

    void predicate_signature(Part id, const Method& method) {
        const auto sig = reader.read(method.token);
        const auto& tree = sig.signature;
        const auto& slots = tree.children;
        const auto count = id == FindStart ? 2u : id == FindSlice ? 3u : 1u;
        const auto name = id == Exists ? "Exists" : id == TrueForAll ? "TrueForAll" :
                          id == Find ? "Find" : id == FindLast ? "FindLast" :
                          id == RemoveAll ? "RemoveAll" : plan.find_index_name();
        require(method.name == name && method.type == list_name && method.flags == 0x86 &&
                !sig.generic_arity && tree.calling_convention == 0x20 && slots.size() == count + 1 &&
                predicate_type(slots.back()), "wrong closed list predicate signature");
        require(id == Find || id == FindLast ? variable(slots.front()) :
                slots.front().kind == (id == Exists || id == TrueForAll ? E::Boolean : E::I4),
                "wrong list predicate result");
        for (unsigned i = 1; i < count; ++i) require(slots[i].kind == E::I4, "invalid list predicate range");
        const auto type = slots.back().children.front().type_token;
        require(!predicate_owner || predicate_owner == type, "conflicting predicate parent");
        predicate_owner = type;
    }

    void check_invoke(const Method& method) const {
        const auto owner = core.owners.at(method.token);
        const auto& cls = core.classes.at(owner);
        require(predicate_owner && owner == predicate_owner && named(owner, "Predicate`1", "System") &&
                !cls.enclosing && cls.generic && reader.type_arity(owner) == 1 &&
                named(cls.base, "MulticastDelegate", "System") && method.type == "System.Predicate`1" &&
                method.name == "Invoke" && method.flags == 0x1c6 && method.impl_flags == 3 &&
                !method.il_size && !method.rva && method.parameter_count == 1 &&
                matches(t.blob(t.get(6, method.token & mask, 4)), {0x20, 1, 2, 0x13, 0}),
                "invalid Predicate.Invoke runtime service");
        require(!plan.invoke || plan.invoke == &method, "ambiguous predicate invocation");
        plan.invoke = &method;
    }

    Edge predicate_member(Part id, const Instruction& ins, const Tree& type) const {
        const auto row = ins.operand & mask;
        const auto name = t.string(t.get(10, row, 1));
        const auto blob = t.blob(t.get(10, row, 2));
        if (ins.op == 0x6f) {
            require(predicate_type(type) && type.children[0].type_token == predicate_owner && name == "Invoke" &&
                    matches(blob, {0x20, 1, 2, 0x13, 0}), "invalid predicate callvirt");
            return {Invoke, &find(predicate_owner, name, {0x20, 1, 2, 0x13, 0})};
        }
        const auto owner = plan.nodes[id].body.owner;
        require(ins.op == 0x28 && type.children.size() == 2 && type.children[0].type_token == owner &&
                variable(type.children[1]) && (id == Exists || id == FindIndex || id == FindStart) &&
                name == plan.find_index_name(), "invalid predicate forwarding call");
        const auto end = (owner & mask) == t.count(2) ? t.count(6) + 1 : t.get(2, (owner & mask) + 1, 5);
        const Method* found = nullptr;
        for (auto r = t.get(2, owner & mask, 5); r < end; ++r) {
            if (t.string(t.get(6, r, 3)) != name) continue;
            const auto sig = t.blob(t.get(6, r, 4));
            if (sig.size != blob.size || std::memcmp(core.image.bytes.data() + sig.offset,
                                                     core.image.bytes.data() + blob.offset, sig.size)) continue;
            require(!found, "ambiguous predicate method");
            found = &definition(core, 0x06000000u | r);
        }
        require(found && core.owners.at(found->token) == owner, "missing predicate body");
        return {id == Exists ? FindIndex : FindSlice, found};
    }

    uint32_t predicate_owner = 0;
