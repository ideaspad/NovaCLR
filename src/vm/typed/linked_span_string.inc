// Members of LinkedSpanTransfer::Builder. The caller's string, encoded
// Index/Range and the constructed UTF-16 view remain distinct at every
// edge. MemberRefs are resolved in the declaring module, including the
// different open and closed ValueTuple signatures used by Range.

    bool system_value(Shape& sig, std::string_view name) const {
        return sig.take({0x11}) && span_transfer_detail::system(sig, true, name);
    }

    bool pair_shape(Shape& sig, bool open) const {
        return sig.take({0x15}) && system_value(sig, "ValueTuple`2") &&
               (open ? sig.take({2, 0x13, 0, 0x13, 1}) : sig.take({2, 8, 8}));
    }

    bool text_locals(const Method& m, Shape locals) const {
        if (m.type == "System.Index" && m.name == "GetOffset") return locals.end({7, 1, 8});
        if (m.type == "System.Range" && m.name == "GetOffsetAndLength")
            return locals.take({7, 3, 8, 8}) && system_value(locals, "Index") && locals.end();
        if (m.name != "AsSpan" || m.type != "System.MemoryExtensions") return false;
        if (graph.request_.operation == Op::StringRange) {
            if (!locals.take({7, 5, 8, 8}) || !system_value(locals, "Index") ||
                !system_value(locals, "Index")) return false;
        } else if (graph.request_.operation == Op::StringIndex) {
            if (!locals.take({7, 2, 8})) return false;
        } else if (!locals.take({7, 1})) return false;
        return span_transfer_detail::chars(locals, true) && locals.end();
    }

    Edge text_field(const Method& m, const Instruction& ins) const {
        const auto& t = core.tables;
        const auto row = ins.operand & 0xffffffu;
        check(row && row <= t.count(4) && core.owners.at(ins.operand) == core.owners.at(m.token), ins.il);
        const auto flags = t.get(4, row, 0);
        const auto name = t.string(t.get(4, row, 1));
        Shape sig(core, t.blob(t.get(4, row, 2)));
        if (m.type == "System.String") {
            if (ins.op == 0x7c && (m.name == "GetRawStringData" ||
                (graph.request_.string_copy() && m.token == graph.target().token)) && name == "_firstChar" &&
                flags == 0x81 && sig.end({6, 3})) return {Action::StringReference};
            check(ins.op == 0x7b && m.name == "get_Length" && name == "_stringLength" &&
                  flags == 0xa1 && sig.end({6, 8}), ins.il);
            return {Action::StringLength};
        }
        check(flags == 0x21, ins.il);
        if (m.type == "System.Index") {
            check(name == "_value" && sig.end({6, 8}) && ins.op == (m.name == ".ctor" ? 0x7du : 0x7bu), ins.il);
            return {Action::IndexValue};
        }
        check(m.type == "System.Range" && ins.op == 0x7b && sig.take({6}) &&
              system_value(sig, "Index") && sig.end(), ins.il);
        if (name == "<Start>k__BackingField" && m.name == "get_Start") return {Action::RangeStart};
        check(name == "<End>k__BackingField" && m.name == "get_End", ins.il);
        return {Action::RangeEnd};
    }

    Edge pair_member(const Method& m, const Instruction& ins, uint32_t parent,
                     std::string_view name, Shape sig) {
        const auto& t = core.tables;
        const auto row = parent >> 3;
        check((parent & 7u) == 4 && row && row <= t.count(27), ins.il);
        Shape spec(core, t.blob(t.get(27, row, 0)));
        const auto open = m.type == "System.ValueTuple`2";
        check(pair_shape(spec, open) && spec.end(), ins.il);
        if (ins.op == 0x73) {
            check(!open && m.type == "System.Range" && name == ".ctor" &&
                  sig.end({0x20, 2, 1, 0x13, 0, 0x13, 1}), ins.il);
            Shape type(core, t.blob(t.get(27, row, 0)));
            uint32_t id = 0;
            check(type.take({0x15, 0x11}) && type.type_def(id), ins.il);
            const auto owner = id & 0xffffffu;
            const auto end = owner < t.count(2) ? t.get(2, owner + 1, 5) : t.count(6) + 1;
            const Method* ctor = nullptr;
            for (auto i = t.get(2, owner, 5); i < end; ++i) {
                const auto& candidate = core.image.methods.at(i - 1);
                Shape shape(core, {candidate.signature_offset, candidate.signature_size});
                if (candidate.name != ".ctor" || !shape.end({0x20, 2, 1, 0x13, 0, 0x13, 1})) continue;
                check(!ctor && candidate.flags == 0x1886 && !candidate.impl_flags, ins.il);
                ctor = &candidate;
            }
            check(ctor != nullptr, ins.il);
            return nested(*ctor, true);
        }
        check(open ? m.name == ".ctor" && ins.op == 0x7d :
                     (m.name == "AsSpan" || (graph.request_.subarray() && m.name == "GetSubArray")) &&
                     ins.op == 0x7b, ins.il);
        if (name == "Item1" && sig.end({6, 0x13, 0})) return {Action::Item1};
        check(name == "Item2" && sig.end({6, 0x13, 1}), ins.il);
        return {Action::Item2};
    }

    Edge text_method(const Method& m, const Instruction& ins) {
        Shape sig(core, {m.signature_offset, m.signature_size});
        if (m.type == "System.String" && !m.impl_flags &&
            (ins.op == 0x6f || (graph.request_.string_copy() && ins.op == 0x28 && m.name == "get_Length"))) {
            if (m.name == "get_Length" && m.flags == 0x886 && sig.end({0x20, 0, 8})) return nested(m);
            if (m.name == "GetRawStringData" && m.flags == 0x83 && sig.end({0x20, 0, 0x10, 3})) return nested(m);
        }
        if (m.type == "System.Index") {
            if (ins.op == 0x73 && m.name == ".ctor" && m.flags == 0x1881 && !m.impl_flags &&
                sig.end({0x20, 1, 1, 8})) return nested(m, true);
            check(ins.op == 0x28, ins.il);
            if (m.name == "GetOffset" && m.flags == 0x86 && m.impl_flags == 0x100 &&
                sig.end({0x20, 1, 8, 8})) return nested(m);
            check(!m.impl_flags, ins.il);
            if (m.name == "get_IsFromEnd" && m.flags == 0x886 && sig.end({0x20, 0, 2})) return nested(m);
            if (m.name == "get_Start" && m.flags == 0x896 && sig.take({0, 0}) &&
                system_value(sig, "Index") && sig.end()) return nested(m);
            if (m.name == "Equals" && m.flags == 0x1e6 && sig.take({0x20, 1, 2}) &&
                system_value(sig, "Index") && sig.end()) return nested(m);
        }
        if (m.type == "System.Range" && ins.op == 0x28) {
            if ((m.name == "get_Start" || m.name == "get_End") && m.flags == 0x886 &&
                !m.impl_flags && sig.take({0x20, 0}) && system_value(sig, "Index") && sig.end()) return nested(m);
            if (m.name == "GetOffsetAndLength" && m.flags == 0x86 && m.impl_flags == 0x100 &&
                sig.take({0x20, 1}) && pair_shape(sig, false) && sig.end({8})) return nested(m);
            if (m.name == "ThrowArgumentOutOfRangeException" && m.flags == 0x91 && !m.impl_flags &&
                sig.end({0, 0, 1})) return nested(m);
        }
        if (m.type == "System.ThrowHelper" && ins.op == 0x28 && !m.impl_flags) {
            const bool argument = m.name == "GetArgumentName";
            check(argument || m.name == "ThrowArgumentOutOfRangeException" ||
                  m.name == "ThrowArgumentNullException", ins.il);
            check(m.flags == (argument ? 0x91 : 0x93) && sig.take({0, 1, static_cast<uint8_t>(argument ? 14 : 1)}) &&
                  system_value(sig, "ExceptionArgument") && sig.end(), ins.il);
            return nested(m);
        }
        check(ins.op == 0x73 && m.name == ".ctor" && m.flags == 0x1886 && !m.impl_flags &&
              sig.end({0x20, 1, 1, 0x0e}), ins.il);
        if (m.type == "System.ArgumentNullException") return {Action::NullException, 0, &m};
        check(m.type == "System.ArgumentOutOfRangeException", ins.il);
        return {Action::NamedRangeException, 0, &m};
    }
