// Included in LinkedSpanTransfer::Builder. Method and field identities are
// resolved against the declaring CoreLib. No caller RID names a target member.
    static bool memory_owner(const Method& method) {
        return method.type == "System.Memory`1" || method.type == "System.ReadOnlyMemory`1";
    }

    const Method& memory_find(uint32_t owner, Op op, bool readonly, uint8_t arity, bool internal = false) const {
        const auto& t = core.tables;
        const auto token = 0x02000000u | owner;
        const auto& cls = core.classes.at(token);
        check(owner && owner <= t.count(2) && cls.attributes == 0x100109 && cls.generic && !cls.enclosing &&
              named(cls.base, "ValueType") && named(token, readonly ? "ReadOnlyMemory`1" : "Memory`1"));
        const auto end = owner < t.count(2) ? t.get(2, owner + 1, 5) : t.count(6) + 1;
        const Method* found = nullptr;
        for (auto rid = t.get(2, owner, 5); rid < end; ++rid) {
            const auto& m = core.image.methods.at(rid - 1);
            Shape sig(core, {m.signature_offset, m.signature_size});
            if (internal ? m.name != ".ctor" || !sig.end({0x20, 3, 1, 0x1c, 8, 8}) :
                !span_transfer_detail::memory_signature(sig, m.name, true, readonly, op, arity)) continue;
            const auto flags = internal ? 0x1883 : op == Op::MemoryCtor ? 0x1886 :
                               op == Op::MemorySlice || op == Op::MemoryToArray ? 0x86 :
                               op == Op::MemoryEmpty || op == Op::MemoryArray || op == Op::MemoryReadOnly ?
                               0x896 : 0x886;
            const bool hint = op == Op::MemoryCtor || op == Op::MemorySlice || op == Op::MemorySpan;
            check(!found && m.flags == flags && m.impl_flags == (hint ? 0x100 : 0) &&
                  m.parameter_count == arity && core.owners.at(m.token) == token);
            found = &m;
        }
        check(found != nullptr);
        return *found;
    }

    bool memory_spec(uint32_t token, uint32_t owner) const {
        const auto& t = core.tables;
        const auto row = token & 0xffffffu;
        if (token >> 24 != 27 || !row || row > t.count(27)) return false;
        Shape sig(core, t.blob(t.get(27, row, 0)));
        uint32_t type = 0;
        return sig.take({0x15, 0x11}) && sig.type_def(type) && type == owner && sig.end({1, 0x13, 0});
    }

    Edge memory_member(const Method& caller, const Instruction& ins, uint32_t parent,
                       std::string_view name, Shape sig) {
        const auto& t = core.tables;
        const auto spec = parent >> 3;
        check((parent & 7u) == 4 && spec && spec <= t.count(27), ins.il);
        Shape shape(core, t.blob(t.get(27, spec, 0)));
        uint32_t type = 0;
        if (ins.op == 0x6f) {
            check(caller.name == "get_Span" && name == "GetSpan" && shape.take({0x15, 0x12}) &&
                  shape.type_def(type) && named(type, "MemoryManager`1", "System.Buffers") &&
                  shape.end({1, 0x13, 0}) && sig.take({0x20, 0}) &&
                  span_transfer_detail::span(sig, true, false, 0x13) && sig.end(), ins.il);
            const auto rid = type & 0xffffffu;
            const auto end = rid < t.count(2) ? t.get(2, rid + 1, 5) : t.count(6) + 1;
            const Method* slot = nullptr;
            for (auto row = t.get(2, rid, 5); row < end; ++row) {
                const auto& method = core.image.methods.at(row - 1);
                if (method.name != name || method.parameter_count) continue;
                Shape body(core, {method.signature_offset, method.signature_size});
                check(!slot && method.flags == 0x5c6 && !method.impl_flags && !method.il_size &&
                      body.take({0x20, 0}) && span_transfer_detail::span(body, true, false, 0x13) &&
                      body.end(), ins.il);
                slot = &method;
            }
            check(slot != nullptr, ins.il);
            return {Action::ManagerView, 0, slot};
        }
        check(shape.take({0x15, 0x11}) && shape.type_def(type) && shape.end({1, 0x13, 0}), ins.il);
        const bool readonly = named(type, "ReadOnlyMemory`1");
        check(readonly || named(type, "Memory`1"), ins.il);
        const auto rid = type & 0xffffffu;
        if (ins.op == 0x28) {
            check(caller.name == "ToArray" && name == "get_Span" && core.owners.at(caller.token) == type &&
                  span_transfer_detail::memory_signature(sig, name, true, readonly, Op::MemorySpan, 0), ins.il);
            return nested(memory_find(rid, Op::MemorySpan, readonly, 0));
        }
        if (ins.op == 0x73) {
            check(name == ".ctor" && (caller.name == "Slice" || caller.name == "op_Implicit"), ins.il);
            const bool array = sig.end({0x20, 1, 1, 0x1d, 0x13, 0});
            check((array || sig.end({0x20, 3, 1, 0x1c, 8, 8})) &&
                  (caller.name == "Slice" ? !array && core.owners.at(caller.token) == type :
                   array ? graph.request_.operation == Op::MemoryArray && graph.request_.readonly == readonly :
                           graph.request_.operation == Op::MemoryReadOnly && readonly), ins.il);
            return nested(memory_find(rid, Op::MemoryCtor, readonly, array ? 1 : 3, !array), true);
        }
        check(core.owners.at(caller.token) == type &&
              (ins.op == 0x7b || (ins.op == 0x7d && caller.name == ".ctor")), ins.il);
        const auto end = rid < t.count(2) ? t.get(2, rid + 1, 4) : t.count(4) + 1;
        Action action = Action::None;
        for (auto row = t.get(2, rid, 4); row < end; ++row) {
            if (t.string(t.get(4, row, 1)) != name) continue;
            const auto tag = static_cast<uint8_t>(name == "_object" ? 0x1c : 8);
            check(action == Action::None && t.get(4, row, 0) == (readonly ? 0x23u : 0x21u) &&
                  sig.end({6, tag}) && Shape(core, t.blob(t.get(4, row, 2))).end({6, tag}), ins.il);
            check(name == "_object" || name == "_index" || name == "_length", ins.il);
            action = name == "_object" ? Action::MemoryObject :
                     name == "_index" ? Action::MemoryIndex : Action::MemoryCount;
        }
        check(action != Action::None, ins.il);
        return {action};
    }

    Edge memory_generic(const Method& m, Shape args, Shape sig, const Instruction& ins) {
        check(m.flags == 0x96, ins.il);
        if (m.type == "System.Runtime.CompilerServices.Unsafe" && m.impl_flags == 0x100) {
            if (m.name == "NullRef" && args.end({10, 1, 0x13, 0}) && sig.end({0x10, 1, 0, 0x10, 0x1e, 0}))
                return {Action::NullRef, 0, &m};
            if (m.name == "Add" && args.end({10, 1, 0x13, 0}) &&
                sig.end({0x10, 1, 2, 0x10, 0x1e, 0, 0x10, 0x1e, 0, 0x19}))
                return {Action::Add, 0, &m};
            check(m.name == "As", ins.il);
            if (args.end({10, 2, 3, 0x13, 0}) && sig.end({0x10, 2, 1, 0x10, 0x1e, 1, 0x10, 0x1e, 0}))
                return {Action::As, 0, &m};
            check(sig.end({0x10, 1, 1, 0x1e, 0, 0x1c}), ins.il);
            if (args.end({10, 1, 0x0e})) return {Action::StringAs, 0, &m};
            if (args.end({10, 1, 0x1d, 0x13, 0})) return {Action::ArrayCast, 0, &m};
            uint32_t type = 0;
            check(args.take({10, 1, 0x15, 0x12}) && args.type_def(type) &&
                  named(type, "MemoryManager`1", "System.Buffers") && args.end({1, 0x13, 0}), ins.il);
            return {Action::ManagerCast, 0, &m};
        }
        check(m.type == "System.Runtime.InteropServices.MemoryMarshal" && !m.impl_flags &&
              args.end({10, 1, 0x13, 0}), ins.il);
        if (m.name == "GetArrayDataReference" && sig.end({0x10, 1, 1, 0x10, 0x1e, 0, 0x1d, 0x1e, 0}))
            return {Action::ArrayReference, 0, &m};
        check(m.name == "GetReference" && sig.take({0x10, 1, 1, 0x10, 0x1e, 0}) &&
              span_transfer_detail::span(sig, true, false, 0x1e) && sig.end(), ins.il);
        return nested(m);
    }

    Edge memory_call(const Method& caller, const Method& m, const Instruction& ins) {
        Shape sig(core, {m.signature_offset, m.signature_size});
        const auto service = [&](Action action) -> Edge { return {action, 0, &m}; };
        uint32_t type = 0;
        if (m.type == "System.Type" && m.name == "op_Equality" && m.flags == 0x896 && !m.impl_flags &&
            ins.op == 0x28 && sig.take({0, 2, 2, 0x12}) && sig.type_def(type) && named(type, "Type") &&
            sig.take({0x12}) && sig.type_def(type) && named(type, "Type") && sig.end()) return nested(m);
        if (m.type == "System.Type" && m.name == "Equals" && caller.name == "op_Equality" &&
            ins.op == 0x6f && m.flags == 0x1c6 && sig.take({0x20, 1, 2, 0x12}) && sig.type_def(type) &&
            named(type, "Type") && sig.end()) return service(Action::Unreachable);
        if (m.type == "System.Object" && m.name == "GetType" &&
            (caller.name == "get_Span" || (graph.request_.extract() && caller.name == "TryGetArray")) &&
            ins.op == 0x6f && m.flags == 0x86 && !m.impl_flags && sig.take({0x20, 0, 0x12}) &&
            sig.type_def(type) && named(type, "Type") && sig.end())
            return {Action::ObjectType, (system_type("String") & 0xffffffu) << 2, &m};
        constexpr auto ns = "System.Runtime.CompilerServices";
        if (m.type == "System.Runtime.CompilerServices.RuntimeHelpers" && ins.op == 0x28 && m.flags == 0x93) {
            if (m.name == "ObjectHasComponentSize" && m.impl_flags == 0x100 && sig.end({0, 1, 2, 0x1c}))
                return nested(m);
            if (m.name == "GetMethodTable" && !m.impl_flags && sig.take({0, 1, 0x0f, 0x11}) &&
                sig.type_def(type) && named(type, "MethodTable", ns) && sig.end({0x1c}))
                return service(Action::ComponentTable);
        }
        if (m.type == "System.Runtime.CompilerServices.MethodTable" && m.name == "get_HasComponentSize" &&
            m.flags == 0x886 && !m.impl_flags && sig.end({0x20, 0, 2})) return nested(m);
        if (m.type == "System.String" ||
            (m.type == "System.ThrowHelper" && m.parameter_count == 1) ||
            (m.type == "System.ArgumentOutOfRangeException" && m.parameter_count == 1))
            return text_method(m, ins);
        return {};
    }

    void memory_locals(const Method& m, Shape sig) const {
        if (m.name == "ToArray") {
            check(m.local_count == 1 && sig.take({7, 1}) &&
                  span_transfer_detail::span(sig, true, m.type == "System.ReadOnlyMemory`1", 0x13) && sig.end());
            return;
        }
        if (m.name == "get_Empty") {
            check(m.local_count == 1 && sig.take({7, 1}) &&
                  span_transfer_detail::memory_type(sig, true, m.type == "System.ReadOnlyMemory`1") && sig.end());
            return;
        }
        check(m.name == "get_Span" && m.local_count == 6 &&
              sig.take({7, 6, 0x10, 0x13, 0, 8, 0x1c, 0x19, 8}) &&
              span_transfer_detail::span(sig, true, false, 0x13) && sig.end());
    }
