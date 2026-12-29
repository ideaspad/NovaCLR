    // Included in comparer_init::Binder. An enum has no InterfaceImpl for
    // IEquatable<T> or IComparable<T>. MakeGenericType constructs that interface
    // before the framework tests assignability and then IsEnum.
    void enum_factory() {
        require(type("System.Enum") == program.target.enum_base, "invalid enum identity");
        bind_methods({
            {type_class, "get_IsGenericType", 0x9c6, 0, {0x20,0,2}, {}, Action::Virtual},
            {type_class, "get_IsEnum", 0x9c6, 0, {0x20,0,2}, {}, Action::Virtual},
            {runtime_type, "get_IsGenericType", 0x8c6, 0, {0x20,0,2}, {7,1,0x11,NativeType}},
            {runtime_type, "get_IsEnum", 0x8c6, 0, {0x20,0,2}, {7,2,0x11,NativeType,0x11,NativeType}},
            {table_type, "get_HasInstantiation", 0x886, 0, {0x20,0,2}},
            {native_type, "TypeHandleOf", 0x96, 0x100, {0x10,1,0,0x11,NativeType}},
            {type_handle, "ToIntPtr", 0x96, 0, {0,1,0x18,0x11,HandleType}}
        });
        bind_fields({{table_type, "ParentMethodTable", 6, {6,0xf,0x11,MethodTable}, Member::ParentTable}});
        // Each program owns exactly one type argument. This synthetic handle
        // denotes its closed constructed interface, distinct from metadata
        // tokens in the application and CoreLib.
        program.closed_face = 0xc0000000u | program.target.constraint;
        for (const auto& item : program.methods) {
            const auto& fn = item.second.fn;
            if (fn.method->type != native_type || fn.method->name != "TypeHandleOf") continue;
            for (const auto& ins : fn.code) {
                if (ins.op != 0xd0) continue;
                require(ins.operand >> 24 == 27 &&
                        matches(core.tables.blob(core.tables.get(27, ins.operand & mask, 0)), {0x1e,0}),
                        "invalid enum parent type literal");
                program.literals.emplace(ins.operand, program.target.enum_base);
            }
        }
    }

    // Enum.CompareTo and constrained integer operations use the exact CLI
    // storage type. The data address belongs to the call.
    void bind_integer_compare(uint8_t tag, bool equality = false) {
        const auto name = TimeComparerRequest::integer_name(tag);
        require(name, "invalid integral comparer tag");
        const auto token = type(name);
        const auto& t = core.tables;
        const auto row = token & mask;
        require(core.classes.at(token).base == type("System.ValueType") &&
                t.get(2, row, 0) == 0x102109 && row < t.count(2), "invalid integral comparer type");
        const auto first = t.get(2, row, 4);
        const auto end = t.get(2, row + 1, 4);
        uint32_t fields = 0;
        for (auto field = first; field < end; ++field)
            if (!(t.get(4, field, 0) & 0x10)) ++fields;
        require(fields == 1, "invalid integral comparer storage");
        bind_fields({{name, "m_value", 0x21, {6,tag}, Member::Backing}});
        const auto member = equality ? "Equals" : "CompareTo";
        const auto result = static_cast<uint8_t>(equality ? 2 : 8);
        bind_methods({{name, member, 0x1e6, 0, {0x20,1,result,tag}}});
        const auto& body = unique(token, member, [&](metadata::FileRange sig) {
            return matches(sig, {0x20,1,result,tag});
        });
        program.primitive_compare = &program.methods.at(body.token);
    }

    void integer_operation(const TimeComparerRequest& site) {
        const auto& t = core.tables;
        const auto& root = *program.target.method;
        program.primitive = site.integer_tag();
        const auto result = static_cast<uint8_t>(site.equality() ? 2 : 8);
        const auto slot = site.equality() ? "Equals" : "CompareTo";
        require(program.primitive && !site.local() && !site.getter() &&
                (!site.equality() || site.name == "Equals") &&
                !root.local_signature && !root.local_count && root.type == site.implementation() &&
                type(site.element_name()) == program.target.element, "invalid generic comparer root");
        program.operation = &program.add(root, true);
        bind_integer_compare(program.primitive, site.equality());
        require(program.primitive_compare->fn.method == program.target.value,
                "wrong integral comparer implementation");
        uint32_t boxes = 0;
        for (const auto& ins : program.operation->fn.code) {
            if (!ins.constraint && ins.op != 0x8c) continue;
            const auto variable = ins.constraint ? ins.constraint : ins.operand;
            require(variable >> 24 == 27 && matches(t.blob(t.get(27, variable & mask, 0)), {0x13,0}),
                    "invalid generic comparer argument");
            if (ins.op == 0x8c) {
                ++boxes;
                continue;
            }
            const auto row = ins.operand & mask;
            require(!program.variable && ins.op == 0x6f && ins.operand >> 24 == 10 && row &&
                    row <= t.count(10) && t.string(t.get(10, row, 1)) == slot &&
                    matches(t.blob(t.get(10, row, 2)), {0x20,1,result,0x13,0}), "invalid generic comparer call");
            const auto parent = t.get(10, row, 0);
            require((parent & 7) == 4 && (parent >> 3) && (parent >> 3) <= t.count(27),
                    "missing generic comparer constraint");
            Shape face(core, t.blob(t.get(27, parent >> 3, 0)));
            uint32_t owner = 0;
            require(face.take({0x15,0x12}) && face.type_def(owner) && owner == program.target.constraint &&
                    face.end({1,0x13,0}), "invalid generic comparer interface");
            program.variable = variable;
            program.object_slot = ins.operand;
            program.aliases.emplace(ins.operand, program.target.value->token);
        }
        require(boxes == 3 && program.variable, "missing generic comparer constrained operation");
    }

    // Each box and borrowed address is local to one invocation. Only the
    // System.Enum virtual slot can receive the constrained value argument.
    void enum_slots(bool hash) {
        const auto& t = core.tables;
        const auto& slot = *program.target.value;
        if (program.primitive_compare) {
            require(!hash && slot.type == "System.Enum" && slot.name == "CompareTo" &&
                    &definition(slot.token) == &slot, "invalid direct enum comparison");
            program.object_slot = slot.token;
        } else {
            const auto& declaration = unique(type("System.Object"), slot.name, [&](metadata::FileRange blob) {
                return hash ? matches(blob, {0x20,0,8}) : matches(blob, {0x20,1,2,0x1c});
            });
            require(declaration.flags == 0x1c6 && !declaration.impl_flags && declaration.il_size &&
                    &definition(declaration.token) == &declaration && &definition(slot.token) == &slot,
                    "invalid enum virtual declaration");
            auto& declared = program.add(declaration, true, Action::EnumVirtual);
            declared.dispatch = slot.token;
            program.object_slot = declaration.token;
        }
        const auto& host = hash ? *program.operation : *program.enum_helper;
        const auto kind = hash ? 0x13u : 0x1eu;
        size_t boxes = 0;
        for (const auto& item : program.methods) {
            for (const auto& ins : item.second.fn.code) {
                if (!ins.constraint && ins.op != 0x8c) continue;
                const auto token = ins.constraint ? ins.constraint : ins.operand;
                require(&item.second == &host && token >> 24 == 27 &&
                        matches(t.blob(t.get(27, token & mask, 0)), {kind,0}),
                        "invalid enum operand type variable");
                if (ins.op == 0x8c) {
                    require(!ins.constraint && !hash, "unexpected enum box");
                    ++boxes;
                } else {
                    require(ins.op == 0x6f && ins.operand == program.object_slot && !program.variable,
                            "wrong enum constrained slot");
                    program.variable = token;
                }
            }
        }
        require(program.variable && boxes == (hash ? 0u : 1u), "missing enum box or constrained prefix");
    }

    void enum_specs(bool hash) {
        const auto& t = core.tables;
        const auto tag = program.target.enum_tag;
        const auto as_tag = hash || program.primitive_compare ? tag : tag < 6 ? 5u : tag < 8 ? 7u : tag < 10 ? 9u : 11u;
        for (const auto& item : program.methods) {
            const auto& fn = item.second.fn;
            for (const auto& ins : fn.code) {
                if (ins.op != 0x28 || ins.operand >> 24 != 43) continue;
                const auto row = ins.operand & mask;
                const auto ref = t.get(43, row, 0);
                const auto method = 0x06000000u | (ref >> 1);
                const auto found = program.methods.find(method);
                if ((ref & 1) || found == program.methods.end()) continue;
                const auto sig = t.blob(t.get(43, row, 1));
                const auto& callee = found->second;
                if (callee.action == Action::AsBytes) {
                    // Skip other switch arms. No alias for their MethodSpec is
                    // available to the active closed instantiation.
                    if (fn.method != program.target.value || !matches(sig, {10,2,5,as_tag})) continue;
                    program.raw_as = as_tag;
                } else if (callee.action == Action::AsObject) {
                    require(fn.method->name == "GetRawData" && matches(sig, {10,1,0x12,RawData}),
                            "wrong enum raw object cast");
                } else if (callee.action == Action::Pointer) {
                    require(fn.method->name == "get_ExposedClassObject" && matches(sig, {10,1,0x18}),
                            "wrong exposed class handle");
                } else if (program.enum_helper == &callee) {
                    require(&item.second == program.operation && matches(sig, {10,1,0x13,0}),
                            "wrong enum helper argument");
                } else continue;
                program.aliases.emplace(ins.operand, method);
            }
        }
    }

    void enum_operation(const TimeComparerRequest& site) {
        const auto tag = program.target.enum_tag;
        const auto& root = *program.target.method;
        const auto& slot = *program.target.value;
        require(tag >= 4 && tag <= 11 && !site.getter() && !root.local_signature &&
                !root.local_count && root.type == site.implementation() &&
                type("System.Enum") == program.target.enum_base, "invalid enum comparer root");
        program.operation = &program.add(root, true);
        bind_methods({
            {"System.GC", "KeepAlive", 0x96, 8, {0,1,1,0x1c}},
            {runtime, "GetRawData", 0x93, 0, {0,1,0x10,5,0x1c}},
            {runtime, "GetMethodTable", 0x93, 0, {0,1,0xf,0x11,MethodTable,0x1c}, {}, Action::TableOf},
            {unsafe_type, "As", 0x96, 0x100, {0x10,1,1,0x1e,0,0x1c}, {}, Action::AsObject},
            {unsafe_type, "As", 0x96, 0x100, {0x10,2,1,0x10,0x1e,1,0x10,0x1e,0}, {}, Action::AsBytes},
            {table_type, "GetPrimitiveCorElementType", 0x86, 0x1000, {0x20,0,0x11,CorElement},
                {}, Action::Primitive},
            {"System.Enum", "InternalGetCorElementType", 0x81, 0x100, {0x20,0,0x11,CorElement}}
        });
        bind_fields({{names[RawData - MethodTable], "Data", 6, {6,5}, Member::Data}});
        const auto raw = type(names[RawData - MethodTable]);
        require(core.classes.at(raw).base == type("System.Object") &&
                core.tables.get(2, (raw & mask) + 1, 4) == core.tables.get(2, raw & mask, 4) + 1,
                "invalid raw data object");
        if (site.hash()) {
            const auto name = TimeComparerRequest::integer_name(tag);
            const auto token = type(name);
            require(core.classes.at(token).base == type("System.ValueType") &&
                    core.tables.get(2, token & mask, 0) == 0x102109, "invalid enum backing type");
            bind_fields({{name, "m_value", 0x21, {6,tag}, Member::Backing}});
            bind_methods({
                {name, "GetHashCode", 0xc6, 0, {0x20,0,8}},
                {"System.Enum", "GetHashCode", 0xc6, 0, {0x20,0,8}, {7,3,0x10,5,8,0x11,CorElement}}
            });
            const auto& primitive = unique(token, "GetHashCode", [&](metadata::FileRange sig) {
                return matches(sig, {0x20,0,8});
            });
            program.primitive_hash = &program.methods.at(primitive.token);
        } else {
            const auto order = !site.equality();
            const auto helper = order ? "EnumCompareTo" : "EnumEquals";
            const auto result = order ? 8u : 2u;
            const auto flags = static_cast<uint16_t>(order ? 0x1e6 : 0xc6);
            if (order) bind_integer_compare(tag);
            bind_methods({
                {"System.Enum", order ? "CompareTo" : "Equals", flags, 0,
                    {0x20,1,result,0x1c}, {7,3,0x10,5,0x10,5,0x11,CorElement}},
                {runtime, helper, 0x93, 0, {0x10,1,2,result,0x1e,0,0x1e,0}},
                {"System.Object", "GetType", 0x86, 0, {0x20,0,0x12,TypeClass}},
                {type_handle, "GetRuntimeType", 0x93, 0x100, {0,1,0x12,RuntimeClass,0xf,0x11,MethodTable}},
                {names[AuxiliaryData - MethodTable], "get_ExposedClassObject", 0x886, 0,
                    {0x20,0,0x12,RuntimeClass}},
                {unsafe_type, "AsPointer", 0x96, 0x100, {0x10,1,1,0xf,1,0x10,0x1e,0}, {}, Action::Pointer},
                {type_class, "op_Equality", 0x896, 0, {0,2,2,0x12,TypeClass,0x12,TypeClass}},
                {type_class, "op_Inequality", 0x896, 0, {0,2,2,0x12,TypeClass,0x12,TypeClass}}
            });
            bind_fields({
                {table_type, "AuxiliaryData", 6, {6,0xf,0x11,AuxiliaryData}, Member::Auxiliary},
                {names[AuxiliaryData - MethodTable], "ExposedClassObjectRaw", 1, {6,0x18}, Member::Exposed}
            });
            const auto& method = unique(type(runtime), helper, [&](metadata::FileRange sig) {
                return matches(sig, {0x10,1,2,result,0x1e,0,0x1e,0});
            });
            validate_comparer_enum_parameter(core, method.token, program.target.enum_base);
            program.enum_helper = &program.methods.at(method.token);
        }
        require(program.methods.at(slot.token).fn.method == &slot, "wrong virtual enum body");
        enum_slots(site.hash());
        enum_specs(site.hash());
    }
