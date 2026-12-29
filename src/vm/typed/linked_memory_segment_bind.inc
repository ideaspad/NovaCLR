// Included in LinkedSpanTransfer::Builder. The MethodSpec argument is Byte.
// A nested MemberRef in TryGetArray uses !!0. Its target's fields use !0.
    bool segment_signature(Shape& sig, uint8_t variable) const {
        uint32_t owner = 0;
        return sig.take({0x15, 0x11}) && sig.type_def(owner) &&
               named(owner, "ArraySegment`1") && sig.take({1, variable, 0});
    }

    bool segment_spec(uint32_t token) const {
        const auto& t = core.tables;
        const auto row = token & 0xffffffu;
        if (token >> 24 != 27 || !row || row > t.count(27)) return false;
        Shape sig(core, t.blob(t.get(27, row, 0)));
        return segment_signature(sig, 0x1e) && sig.end();
    }

    const Method& segment_method(uint32_t owner, std::string_view name) const {
        const auto& t = core.tables;
        check(owner && owner <= t.count(2));
        const auto end = owner < t.count(2) ? t.get(2, owner + 1, 5) : t.count(6) + 1;
        const Method* found = nullptr;
        for (auto row = t.get(2, owner, 5); row < end; ++row) {
            const auto& m = core.image.methods.at(row - 1);
            if (m.name != name) continue;
            Shape sig(core, {m.signature_offset, m.signature_size});
            const auto token = core.owners.at(m.token);
            check(token == (0x02000000u | owner));
            if (name == "TryGetArray") {
                uint32_t memory = 0;
                check(named(token, "MemoryMarshal", "System.Runtime.InteropServices") &&
                      core.classes.at(token).attributes == 0x100181 && !m.impl_flags && m.flags == 0x96 &&
                      sig.take({0x10, 1, 2, 2, 0x15, 0x11}) && sig.type_def(memory) &&
                      named(memory, "ReadOnlyMemory`1") && sig.take({1, 0x1e, 0, 0x10}) &&
                      segment_signature(sig, 0x1e) && sig.end());
            } else if (name == "GetObjectStartLength") {
                check(named(token, "ReadOnlyMemory`1") && core.classes.at(token).attributes == 0x100109 &&
                      m.flags == 0x83 && m.impl_flags == 0x100 && sig.end({0x20, 2, 0x1c, 0x10, 8, 0x10, 8}));
            } else {
                check(named(token, "ArraySegment`1") && core.classes.at(token).attributes == 0x102109 &&
                      !m.impl_flags);
                if (name == ".ctor") {
                    if (!sig.end({0x20, 1, 1, 0x1d, 0x13, 0})) continue;
                    check(m.flags == 0x1886);
                } else if (name == "get_Empty") {
                    check(m.flags == 0x896 && sig.take({0, 0}) && segment_signature(sig, 0x13) && sig.end());
                } else if (name == ".cctor") {
                    check(m.flags == 0x1891 && sig.end({0, 0, 1}) && core.classes.at(token).initializer == m.token);
                } else if (name == "get_Array") {
                    check(m.flags == 0x886 && sig.end({0x20, 0, 0x1d, 0x13, 0}));
                } else {
                    check((name == "get_Offset" || name == "get_Count") && sig.end({0x20, 0, 8}) &&
                          m.flags == (name == "get_Count" ? 0x9e6 : 0x886));
                }
            }
            check(!found);
            found = &m;
        }
        check(found != nullptr);
        return *found;
    }

    Edge segment_member(const Method& caller, const Instruction& ins, uint32_t parent,
                        std::string_view name, Shape sig) {
        const auto& t = core.tables;
        const auto row = parent >> 3;
        check((parent & 7u) == 4 && row && row <= t.count(27), ins.il);
        Shape spec(core, t.blob(t.get(27, row, 0)));
        uint32_t owner = 0;
        if (ins.op == 0x6f) {
            // A byte window admitted here can own an array or be default.
            // No MemoryManager instance may take the array extraction route.
            check(caller.name == "TryGetArray" && name == "TryGetArray" &&
                  spec.take({0x15, 0x12}) && spec.type_def(owner) &&
                  named(owner, "MemoryManager`1", "System.Buffers") && spec.end({1, 0x1e, 0}) &&
                  sig.take({0x20, 1, 2, 0x10}) && segment_signature(sig, 0x13) && sig.end(), ins.il);
            const auto rid = owner & 0xffffffu;
            const auto end = rid < t.count(2) ? t.get(2, rid + 1, 5) : t.count(6) + 1;
            const Method* slot = nullptr;
            for (auto i = t.get(2, rid, 5); i < end; ++i) {
                const auto& m = core.image.methods.at(i - 1);
                if (m.name != name) continue;
                Shape actual(core, {m.signature_offset, m.signature_size});
                check(!slot && m.flags == 0x1c5 && !m.impl_flags && m.il_size &&
                      actual.take({0x20, 1, 2, 0x10}) && segment_signature(actual, 0x13) && actual.end(), ins.il);
                slot = &m;
            }
            check(slot != nullptr, ins.il);
            return {Action::Unreachable, 0, slot};
        }
        const bool marshal = caller.name == "TryGetArray";
        check(spec.take({0x15, 0x11}) && spec.type_def(owner) &&
              spec.end({1, static_cast<uint8_t>(marshal ? 0x1e : 0x13), 0}), ins.il);
        const auto rid = owner & 0xffffffu;
        if (ins.op == 0x7e || ins.op == 0x80) {
            const bool store = ins.op == 0x80;
            check(caller.name == (store ? ".cctor" : "get_Empty") && core.owners.at(caller.token) == owner &&
                  named(owner, "ArraySegment`1") && name == "<Empty>k__BackingField" && sig.take({6}) &&
                  segment_signature(sig, 0x13) && sig.end(), ins.il);
            const auto end = rid < t.count(2) ? t.get(2, rid + 1, 4) : t.count(4) + 1;
            bool found = false;
            for (auto f = t.get(2, rid, 4); f < end; ++f) {
                if (t.string(t.get(4, f, 1)) != name) continue;
                Shape actual(core, t.blob(t.get(4, f, 2)));
                check(!found && t.get(4, f, 0) == 0x31 && actual.take({6}) &&
                      segment_signature(actual, 0x13) && actual.end(), ins.il);
                found = true;
            }
            check(found, ins.il);
            if (store) return {Action::EmptySegmentWrite};
            const auto& init = segment_method(rid, ".cctor");
            return {Action::EmptySegmentRead, bind(init), &init};
        }
        if (ins.op == 0x73) {
            check(name == ".ctor" && named(owner, "ArraySegment`1"), ins.il);
            if (marshal) {
                check(sig.end({0x20, 3, 1, 0x1d, 0x13, 0, 8, 8}), ins.il);
                return nested(find(rid, Op::SegmentCtor, false, 3), true);
            }
            check(caller.name == ".cctor" && sig.end({0x20, 1, 1, 0x1d, 0x13, 0}), ins.il);
            return nested(segment_method(rid, name), true);
        }
        check(marshal && ins.op == 0x28, ins.il);
        if (name == "GetObjectStartLength") check(sig.end({0x20, 2, 0x1c, 0x10, 8, 0x10, 8}), ins.il);
        else if (name == "get_Empty") check(sig.take({0, 0}) && segment_signature(sig, 0x13) && sig.end(), ins.il);
        else if (name == "get_Array") check(sig.end({0x20, 0, 0x1d, 0x13, 0}), ins.il);
        else check(name == "get_Offset" && sig.end({0x20, 0, 8}), ins.il);
        return nested(segment_method(rid, name));
    }
