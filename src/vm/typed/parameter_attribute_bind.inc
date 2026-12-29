    // The reflected parameter belongs to this VM. Its attribute provider
    // exposes metadata, never a precomputed DefaultValue. Both constructors,
    // accessors and the raw argument conversions run in registered CoreLib IL.
    static constexpr std::string_view services_ns = "System.Runtime.CompilerServices";
    static constexpr std::string_view reflection_ns = "System.Reflection";
    static constexpr std::string_view collections_ns = "System.Collections.Generic";

    template<class Match>
    uint32_t attribute_method(std::string_view owner, std::string_view name, Match match) const {
        uint32_t token = 0;
        for (const auto& m : image().methods) {
            if (m.type != owner || m.name != name || !match(Shape(core_, {m.signature_offset, m.signature_size})))
                continue;
            require(!token && m.il_size, "ambiguous parameter attribute dependency");
            token = m.token;
        }
        require(token != 0, "missing parameter attribute dependency");
        return token;
    }

    bool data_list(Shape sig, bool records) const {
        uint32_t owner = 0, item = 0;
        return sig.take({0x20, 0, 0x15, 0x12}) && sig.type_def(owner) &&
               named(owner, collections_ns, "IList`1") && sig.take({1, uint8_t(records ? 0x12 : 0x11)}) &&
               sig.type_def(item) && named(item, reflection_ns,
                   records ? "CustomAttributeData" : "CustomAttributeTypedArgument") && sig.end();
    }

    bool attribute_service(uint32_t key, size_t level, const Method& fn, Shape sig) {
        uint32_t type = 0;
        Service service;
        if (fn.type == "System.Reflection.ParameterInfo" && fn.name == "GetCustomAttributes" &&
            (fn.flags & 0x57u) == 0x46 && sig.take({0x20, 2, 0x1d, 28, 0x12}) &&
            sig.type_def(type) && named(type, "System", "Type") && sig.end({2})) {
            service = Service::Attributes;
            for (uint8_t tag = 8; tag <= 10; ++tag) {
                const auto owner = tag == 10 ? "System.Runtime.CompilerServices.DateTimeConstantAttribute"
                                             : "System.Runtime.CompilerServices.DecimalConstantAttribute";
                const auto ctor = attribute_method(owner, ".ctor", [tag](Shape shape) {
                    return tag == 10 ? shape.end({0x20, 1, 1, 10}) : shape.end({0x20, 5, 1, 5, 5, tag, tag, tag});
                });
                require((image().methods.at(row(ctor) - 1).flags & 0x1817u) == 0x1806u);
                attribute_ctors_[tag - 8] = ctor;
                bind(ctor, level + 1);
            }
        } else if (fn.type == "System.Reflection.ParameterInfo" && fn.name == "GetCustomAttributesData" &&
                   (fn.flags & 0x57u) == 0x46 && data_list(sig, true)) {
            service = Service::AttributeData;
        } else if (fn.type == "System.RuntimeTypeHandle" && fn.name == "IsGenericVariable" &&
                   !fn.il_size && (fn.impl_flags & 0x1000u) && sig.take({0, 1, 2, 0x12}) &&
                   sig.type_def(type) && named(type, "System", "RuntimeType") && sig.end()) {
            service = Service::GenericVariable;
        } else if (fn.type == "System.Runtime.CompilerServices.Unsafe" && fn.name == "As" &&
                   fn.impl_flags == 0x100u && fn.il_size && sig.end({16, 1, 1, 30, 0, 28}) &&
                   key >> 24 == 43) {
            const auto spec = metadata::read_method_spec(core_.pe, core_.tables, key, {1, 1});
            using E = metadata::ElementType;
            const auto& array = spec.arguments.at(0);
            if (array.kind != E::SzArray || array.children.size() != 1 ||
                array.children[0].kind != E::MethodVar || array.children[0].variable) return false;
            service = Service::ArrayView;
        } else if (fn.type == "System.Runtime.CompilerServices.Unsafe" && fn.name == "AsPointer" &&
                   fn.impl_flags == 0x100u && fn.il_size && sig.end({16, 1, 1, 15, 1, 16, 30, 0}) &&
                   key >> 24 == 43) {
            const auto spec = metadata::read_method_spec(core_.pe, core_.tables, key, {1, 1});
            require(spec.arguments.size() == 1 && spec.arguments[0].kind == metadata::ElementType::NativeInt);
            service = Service::ExposedAddress;
        } else return false;
        bodies_.emplace(key, Body{&fn, service, {}, 0});
        return true;
    }

    // Resolve only the interfaces of the two vectors supplied by this
    // metadata provider. SZArrayHelper and its enumerator still run in IL.
    uint32_t attribute_member(uint32_t key, uint32_t context, uint32_t& argument) const {
        using E = metadata::ElementType;
        const auto& t = core_.tables;
        const auto owner = t.get(10, row(key), 0);
        if ((owner & 7u) != 4u) return 0;
        const auto spec = metadata::read_type_spec(core_.pe, t, 0x1b000000u | (owner >> 3), {1, 1});
        const auto& nodes = spec.type.children;
        if (spec.type.kind != E::GenericInst || nodes.size() != 2 || nodes[0].kind != E::Class ||
            nodes[0].type_token >> 24 != 2) return 0;
        const auto typed = nodes[0].type_token;
        const auto name = t.string(t.get(10, row(key), 1));
        Shape sig(core_, t.blob(t.get(10, row(key), 2)));
        if (context == 8 && named(typed, "System", "IComparable`1") &&
            nodes[1].kind == E::MethodVar && !nodes[1].variable && name == "CompareTo" &&
            sig.end({0x20, 1, 8, 0x13, 0})) {
            argument = context;
            return attribute_method("System.Int32", name, [](Shape shape) { return shape.end({0x20, 1, 8, 8}); });
        }
        if (nodes[1].kind == E::ValueType && named(nodes[1].type_token, reflection_ns, "CustomAttributeTypedArgument") &&
            named(typed, collections_ns, "IList`1") && name == "get_Item" && sig.end({0x20, 1, 19, 0, 8})) {
            argument = nodes[1].type_token;
            return attribute_method("System.SZArrayHelper", name, [](Shape shape) {
                return shape.end({0x30, 1, 1, 30, 0, 8});
            });
        }
        if (nodes[1].kind != E::Class || !named(nodes[1].type_token, reflection_ns, "CustomAttributeData")) return 0;
        argument = nodes[1].type_token;
        if (named(typed, collections_ns, "IEnumerator`1") && name == "get_Current" && sig.end({0x20, 0, 19, 0}))
            return attribute_method("System.SZGenericArrayEnumerator`1", name, [](Shape shape) {
                return shape.end({0x20, 0, 19, 0});
            });
        uint32_t iterator = 0;
        if (named(typed, collections_ns, "IEnumerable`1") && name == "GetEnumerator" &&
            sig.take({0x20, 0, 21, 18}) && sig.type_def(iterator) && named(iterator, collections_ns, "IEnumerator`1") &&
            sig.end({1, 19, 0}))
            return attribute_method("System.SZArrayHelper", name, [iterator](Shape shape) {
                uint32_t result = 0;
                return shape.take({0x30, 1, 0, 21, 18}) && shape.type_def(result) && iterator == result &&
                       shape.end({1, 30, 0});
            });
        return 0;
    }

    const Method& attribute_override(const Method& m) const {
        const auto& type = m.type;
        const auto& name = m.name;
        if (type == "System.Runtime.CompilerServices.CustomConstantAttribute" && name == "get_Value")
            return override_method(m, "System.Runtime.CompilerServices.DateTimeConstantAttribute");
        if (type == "System.Reflection.CustomAttributeData" &&
            (name == "get_Constructor" || name == "get_ConstructorArguments"))
            return override_method(m, "System.Reflection.RuntimeCustomAttributeData");
        if (type == "System.Reflection.MemberInfo" && name == "get_DeclaringType")
            return override_method(m, "System.Reflection.RuntimeConstructorInfo");
        if ((type == "System.Collections.IEnumerator" && name == "MoveNext") ||
            (type == "System.IDisposable" && name == "Dispose")) {
            const auto result = uint8_t(name == "Dispose" ? 1 : 2);
            require((m.flags & 0x457u) == 0x446u &&
                    Shape(core_, {m.signature_offset, m.signature_size}).end({0x20, 0, result}));
            const auto impl = attribute_method("System.SZGenericArrayEnumeratorBase", name,
                [result](Shape shape) { return shape.end({0x20, 0, result}); });
            return image().methods.at(row(impl) - 1);
        }
        return m;
    }

    bool attribute_body(const Method& m, Shape sig, uint32_t argument) const {
        const auto& type = m.type;
        const auto& name = m.name;
        if (type == "System.Reflection.RuntimeParameterInfo") {
            if (name == "GetDefaultValueFromCustomAttributes" || name == "GetDefaultValueFromCustomAttributeData")
                return sig.end({0x20, 0, 28});
            if (name == "GetRawDecimalConstant" || name == "GetRawDateTimeConstant") {
                uint32_t result = 0, arg = 0;
                return sig.take({0, 1, 17}) && sig.type_def(result) &&
                       named(result, "System", name == "GetRawDecimalConstant" ? "Decimal" : "DateTime") &&
                       sig.take({18}) && sig.type_def(arg) && named(arg, reflection_ns, "CustomAttributeData") && sig.end();
            }
            // The compiler-generated local function is selected by the
            // actual MethodDef operand and signature, not its generated name.
            uint32_t owner = 0, item = 0;
            return sig.take({0, 2, 8, 21, 18}) && sig.type_def(owner) && named(owner, collections_ns, "IList`1") &&
                   sig.take({1, 17}) && sig.type_def(item) && named(item, reflection_ns, "CustomAttributeTypedArgument") &&
                   sig.end({8});
        }
        if (type == "System.Reflection.CustomAttributeData")
            return name == "GetCustomAttributes" || name == "get_AttributeType";
        if (type == "System.Reflection.RuntimeCustomAttributeData")
            return name == "get_Constructor" || (name == "get_ConstructorArguments" && data_list(sig, false));
        if (type == "System.Reflection.RuntimeConstructorInfo") return name == "get_DeclaringType";
        if (type == "System.Reflection.CustomAttributeTypedArgument")
            return name == "get_Value" && sig.end({0x20, 0, 28});
        if (type == "System.Runtime.CompilerServices.DecimalConstantAttribute" ||
            type == "System.Runtime.CompilerServices.DateTimeConstantAttribute")
            return name == ".ctor" || name == "get_Value";
        if (type == "System.Runtime.CompilerServices.CustomConstantAttribute" || type == "System.Attribute" ||
            type == "System.Object") return name == ".ctor" && sig.end({0x20, 0, 1});
        if (type == "System.DateTime") return name == ".ctor" && sig.end({0x20, 1, 1, 10});
        if (type == "System.Decimal") return name == ".ctor" && sig.end({0x20, 5, 1, 8, 8, 8, 2, 5});
        if (type == "System.ArgumentOutOfRangeException")
            return name == "ThrowIfGreaterThan" && argument == 8 && sig.end({16, 1, 3, 1, 30, 0, 30, 0, 14});
        if (type == "System.Int32") return name == "CompareTo" && argument == 8 && sig.end({0x20, 1, 8, 8});
        if (type == "System.SZArrayHelper") return name == "GetEnumerator" || name == "get_Item";
        if (type == "System.SZGenericArrayEnumerator`1") return name == ".ctor" || name == "get_Current";
        if (type == "System.SZGenericArrayEnumeratorBase") return name == ".ctor" || name == "MoveNext" || name == "Dispose";
        if (type == "System.RuntimeType") return name == "IsSubclassOf" || name == "GetBaseType" ||
            name == "GetParentType" || name == "get_IsActualInterface";
        if (type == "System.RuntimeType+RuntimeTypeCache") return name == "get_IsGlobal";
        if (type == "System.Type") return name == "op_Inequality";
        if (type == "System.Runtime.CompilerServices.MethodTable") return name == "get_IsInterface";
        if (type == "System.Runtime.CompilerServices.MethodTableAuxiliaryData") return name == "get_ExposedClassObject";
        return false;
    }
