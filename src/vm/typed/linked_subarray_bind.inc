// Only exact primitive vectors enter this graph. The ordinary array and
// runtime-type methods still run their CoreLib bodies. Table slots below
// refer to the type that ldtoken T[] has already made visible to the VM.
    Edge subarray_call(const Method& caller, const Method& m, const Instruction& ins) {
        if (m.type == "System.Range" || m.type == "System.Index" || m.type == "System.ThrowHelper" ||
            m.type == "System.ArgumentNullException" || m.type == "System.ArgumentOutOfRangeException")
            return text_method(m, ins);
        if (m.type == "System.Type" && (m.name == "op_Equality" || m.name == "Equals"))
            return memory_call(caller, m, ins);

        constexpr auto ns = "System.Runtime.CompilerServices";
        Shape sig(core, {m.signature_offset, m.signature_size});
        uint32_t type = 0;
        if (caller.name == "GetSubArray" && ins.op == 0x6f && m.type == "System.Object" &&
            m.name == "GetType" && m.flags == 0x86 && !m.impl_flags && sig.take({0x20, 0, 0x12}) &&
            sig.type_def(type) && named(type, "Type") && sig.end()) return nested(m);
        if (ins.op != 0x28) return {};
        if (caller.name == "GetSubArray" && m.type == "System.Array" &&
            m.name == "CreateInstanceFromArrayType" && m.flags == 0x96 && !m.impl_flags &&
            sig.take({0, 2, 0x12}) && sig.type_def(type) && named(type, "Array") &&
            sig.take({0x12}) && sig.type_def(type) && named(type, "Type") && sig.end({8}))
            return {Action::Unreachable, 0, &m}; // Requires covariance.
        if (caller.type == "System.Object" && caller.name == "GetType") {
            if (m.type == "System.Runtime.CompilerServices.RuntimeHelpers" && m.name == "GetMethodTable" &&
                m.flags == 0x93 && !m.impl_flags && sig.take({0, 1, 0x0f, 0x11}) &&
                sig.type_def(type) && named(type, "MethodTable", ns) && sig.end({0x1c}))
                return {Action::ArrayTable, 0, &m};
            if (m.type == "System.RuntimeTypeHandle" && m.name == "GetRuntimeType" &&
                m.flags == 0x93 && m.impl_flags == 0x100 && sig.take({0, 1, 0x12}) &&
                sig.type_def(type) && named(type, "RuntimeType") && sig.take({0x0f, 0x11}) &&
                sig.type_def(type) && named(type, "MethodTable", ns) && sig.end()) return nested(m);
        }
        if (caller.type == "System.RuntimeTypeHandle" && caller.name == "GetRuntimeType") {
            if (m.type == "System.Runtime.CompilerServices.MethodTableAuxiliaryData" &&
                m.name == "get_ExposedClassObject" && m.flags == 0x886 && !m.impl_flags &&
                sig.take({0x20, 0, 0x12}) && sig.type_def(type) && named(type, "RuntimeType") &&
                sig.end()) return nested(m);
            if (m.type == "System.RuntimeTypeHandle" && m.name == "GetRuntimeTypeFromHandleSlow" &&
                m.flags == 0x91 && m.impl_flags == 8 && sig.take({0, 1, 0x12}) &&
                sig.type_def(type) && named(type, "RuntimeType") && sig.end({0x18}))
                return {Action::Unreachable, 0, &m};
        }
        return {};
    }

    Edge subarray_generic(const Method& caller, const Method& m, Shape& args, Shape& sig,
                          const Instruction& ins) const {
        check(m.type == "System.Runtime.CompilerServices.Unsafe" && m.flags == 0x96 &&
              m.impl_flags == 0x100, ins.il);
        if (caller.name == "get_ExposedClassObject") {
            check(m.name == "AsPointer" && args.end({10, 1, 0x18}) &&
                  sig.end({0x10, 1, 1, 0x0f, 1, 0x10, 0x1e, 0}), ins.il);
            return {Action::ClassPointer, 0, &m};
        }
        if (m.name == "As") {
            check(args.end({10, 1, 0x1d, 0x1e, 0}) && sig.end({0x10, 1, 1, 0x1e, 0, 0x1c}), ins.il);
            return {Action::Unreachable, 0, &m};
        }
        check(m.name == "Add" && args.end({10, 1, 0x1e, 0}) &&
              sig.end({0x10, 1, 2, 0x10, 0x1e, 0, 0x10, 0x1e, 0, 8}), ins.il);
        return {Action::Add, 0, &m};
    }
