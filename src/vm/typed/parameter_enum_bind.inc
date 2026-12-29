// Included in ParameterDefaultInvocation. Resolve the closed span and
    // RuntimeType cache references within this registered implementation.
    bool nested_runtime(uint32_t token, std::string_view name) const {
        if (!named(token, "", name)) return false;
        const auto& t = core_.tables;
        for (uint32_t i = 1; i <= t.count(41); ++i)
            if (t.get(41, i, 0) == row(token))
                return named(0x02000000u | t.get(41, i, 1), "System", "RuntimeType");
        return false;
    }

    uint32_t enum_argument(const metadata::TypeNode& node, uint32_t context) const {
        using E = metadata::ElementType;
        if ((node.kind == E::Var || node.kind == E::MethodVar) && !node.variable) return context;
        if (node.kind == E::I8 || node.kind == E::U1) return static_cast<uint32_t>(node.kind);
        if (node.kind == E::Class && (named(node.type_token, "System", "Enum") ||
            named(node.type_token, "System.Runtime.CompilerServices", "RawData") ||
            nested_runtime(node.type_token, "BoxCache") || nested_runtime(node.type_token, "RuntimeTypeCache")))
            return node.type_token;
        return 0;
    }

    uint32_t enum_member(uint32_t ref, uint32_t context, uint32_t& argument, bool field) const {
        const auto& t = core_.tables;
        const auto coded = t.get(10, row(ref), 0);
        if ((coded & 7u) != 4u) return 0;
        const auto type = metadata::read_type_spec(core_.pe, t, 0x1b000000u | (coded >> 3), {1, 1});
        using E = metadata::ElementType;
        const auto& slots = type.type.children;
        if (type.type.kind != E::GenericInst || slots.size() != 2) return 0;
        const auto owner = slots[0].type_token;
        argument = enum_argument(slots[1], context);
        if (slots[0].kind == E::ValueType && named(owner, "System", "ReadOnlySpan`1")) {
            if (argument != 5 && argument != 10) return 0;
        } else if (slots[0].kind == E::Class && named(owner, "System", "SZGenericArrayEnumerator`1")) {
            if (!named(argument, reflection_ns, "CustomAttributeData")) return 0;
        } else if (field || slots[0].kind != E::Class || !nested_runtime(owner, "IGenericCacheEntry`1") ||
                   !nested_runtime(argument, "BoxCache")) return 0;
        const auto name = t.string(t.get(10, row(ref), 1));
        const auto signature = t.blob(t.get(10, row(ref), 2));
        const auto table = field ? 4u : 6u;
        const auto col = field ? 4u : 5u;
        const auto first = t.get(2, row(owner), col);
        const auto end = row(owner) == t.count(2) ? t.count(table) + 1 : t.get(2, row(owner) + 1, col);
        uint32_t target = 0;
        const auto* bytes = image().bytes.data();
        for (uint32_t i = first; i < end; ++i) {
            if (t.string(t.get(table, i, field ? 1 : 3)) != name) continue;
            const auto sig = t.blob(t.get(table, i, field ? 2 : 4));
            if (sig.size == signature.size &&
                std::equal(bytes + sig.offset, bytes + sig.offset + sig.size, bytes + signature.offset)) {
                require(!target);
                target = (table << 24) | i;
            }
        }
        return target;
    }

    uint32_t enum_spec(uint32_t key, uint32_t context, uint32_t& argument) {
        const auto spec = metadata::read_method_spec(core_.pe, core_.tables, key, {1, 1});
        if (spec.method_token >> 24 != 6 || spec.arguments.empty() || spec.arguments.size() > 2) return 0;
        argument = enum_argument(spec.arguments.front(), context);
        const auto& fn = image().methods.at(row(spec.method_token) - 1);
        if (!argument && spec.arguments.size() == 1) {
            using E = metadata::ElementType;
            if (spec.arguments[0].kind == E::I4 && fn.type == "System.ArgumentOutOfRangeException" &&
                fn.name == "ThrowIfGreaterThan") argument = 8;
            if (fn.type == "System.Runtime.CompilerServices.Unsafe" &&
                ((spec.arguments[0].kind == E::SzArray && fn.name == "As") ||
                 (spec.arguments[0].kind == E::NativeInt && fn.name == "AsPointer"))) return spec.method_token;
        }
        if (!argument) return 0;
        if (spec.arguments.size() == 2) {
            if (argument != 10 || spec.arguments[1].kind != metadata::ElementType::U1 ||
                fn.type != "System.Runtime.CompilerServices.Unsafe" || fn.name != "As") return 0;
        } else if (named(argument, "System", "Enum")) {
            if (fn.type != "System.Runtime.CompilerServices.TypeHandle" || fn.name != "TypeHandleOf") return 0;
            require(!enum_base_ || enum_base_ == argument);
            enum_base_ = argument;
        }
        return spec.method_token;
    }

    bool enum_service(uint32_t key, size_t level, const Method& fn, uint32_t argument, Shape sig) {
        Service service;
        if (fn.type == "System.SpanHelpers" && fn.name == "Memmove" && sig.end({0, 3, 1, 16, 5, 16, 5, 25})) {
            require(!move_);
            move_ = std::make_unique<LinkedByteMove>(core_, fn);
            bytes_ += move_->bytes();
            depth_ = std::max(depth_, level + 2);
            service = Service::Move;
        } else if (fn.type == "System.Runtime.CompilerServices.RuntimeHelpers" &&
                   fn.name == "IsReferenceOrContainsReferences" && argument == 10 &&
                   sig.end({16, 1, 0, 2})) {
            service = Service::ContainsReferences;
        } else if (fn.type == "System.Runtime.CompilerServices.Unsafe" && fn.impl_flags == 0x100u) {
            if (fn.name == "ReadUnaligned" && argument == 5 && sig.end({16, 1, 1, 30, 0, 16, 5}))
                service = Service::ReadByte;
            else if ((fn.name == "AsRef" && argument == 10 && sig.end({16, 1, 1, 16, 30, 0, 16, 30, 0})) ||
                     (fn.name == "As" && argument == 10 && sig.end({16, 2, 1, 16, 30, 1, 16, 30, 0})) ||
                     (fn.name == "As" && (nested_runtime(argument, "RuntimeTypeCache") ||
                      named(argument, "System.Runtime.CompilerServices", "RawData")) &&
                      sig.end({16, 1, 1, 30, 0, 28}))) service = Service::Retype;
            else return false;
        } else return false;
        require((fn.flags & 16u) && fn.il_size);
        bodies_.emplace(key, Body{&fn, service, {}, argument});
        return true;
    }
