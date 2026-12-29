// Included inside Execution in execute.cpp.
// Bridges LinkedCtorInvoke (original .NET 10.0.14 System.Private.CoreLib IL)
// to Execution's Storage, ValuePool, MemberLookup, GC CallbackFrame rooting,
// exception propagation, and NOVACLR_BCL_AUDIT tracing.

    static const char* ctor_exception_reason(std::string_view name) noexcept {
        if (name == "System.Reflection.TargetInvocationException") return "System.Reflection.TargetInvocationException";
        if (name == "System.Reflection.TargetParameterCountException") return "System.Reflection.TargetParameterCountException";
        if (name == "System.Reflection.AmbiguousMatchException") return "System.Reflection.AmbiguousMatchException";
        if (name == "System.ArgumentNullException") return "System.ArgumentNullException";
        if (name == "System.ArgumentOutOfRangeException") return "System.ArgumentOutOfRangeException";
        if (name == "System.ArgumentException") return "System.ArgumentException";
        if (name == "System.MissingMethodException") return "System.MissingMethodException";
        if (name == "System.MemberAccessException") return "System.MemberAccessException";
        if (name == "System.MethodAccessException") return "System.MethodAccessException";
        if (name == "System.InvalidOperationException") return "System.InvalidOperationException";
        if (name == "System.NotSupportedException") return "System.NotSupportedException";
        if (name == "System.NullReferenceException") return "System.NullReferenceException";
        if (name == "System.InvalidCastException") return "System.InvalidCastException";
        if (name == "System.OverflowException") return "System.OverflowException";
        if (name == "System.FormatException") return "System.FormatException";
        if (name == "System.PlatformNotSupportedException") return "System.PlatformNotSupportedException";
        if (name == "System.TypeLoadException") return "System.TypeLoadException";
        return "System.Exception";
    }

    static uint32_t ctor_cor_element(uint32_t type_id) noexcept {
        // TypeDef tokens and imported handles can share the low word of a primitive Kind.
        if (type_id > UINT16_MAX) return 0;
        switch (static_cast<Kind>(type_id)) {
        case Kind::VoidType: return 1;
        case Kind::Boolean: return 2;
        case Kind::Character: return 3;
        case Kind::I8: return 4;
        case Kind::U8: return 5;
        case Kind::I16: return 6;
        case Kind::U16: return 7;
        case Kind::I32: return 8;
        case Kind::U32: return 9;
        case Kind::I64: return 10;
        case Kind::U64: return 11;
        case Kind::F32: return 12;
        case Kind::F64: return 13;
        case Kind::String: return 14;
        case Kind::BoxIntPtr: return 24;
        case Kind::BoxUIntPtr: return 25;
        case Kind::Object: return 28;
        default: return 0;
        }
    }

    void ctor_invoke_call(Frame& frame, const Instruction& ins, const Call& bound, Value receiver,
                          const std::vector<Value>& args, Location site) {
        const auto* ctor = plan_.dependencies ? plan_.dependencies->ctor_invoke(*plan_.image, ins.operand) : nullptr;
        if (!ctor || bound.method != ins.operand) site.error(3, "invalid linked constructor reflection site");
        if (frames_.size() >= depth_) site.error(7, "constructor reflection call depth");

        const auto entry = ctor->entry();
        using E = LinkedCtorInvoke::Entry;
        if (ctor->instance() && !receiver.bits) site.error(6, "System.NullReferenceException");

        const auto& local_tables = image_queries_.rows(*plan_.image);
        const auto& local_pe = image_queries_.source(*plan_.image);

        // Pin all inputs, temporary boxes, and newly allocated instances in a live CallbackFrame
        // so GC.Collect() inside a user constructor never reclaims active reflection arguments or objects.
        std::vector<Value> pinned_roots;
        pinned_roots.reserve(args.size() + 16);
        for (const auto& a : args) pinned_roots.push_back(a);
        CallbackFrame root_guard(callbacks_, receiver, pinned_roots);

        const auto pin = [&](Value v) {
            if (v.bits && (v.kind == Kind::Object || v.kind == Kind::ObjectArray || v.kind == Kind::Array ||
                           v.kind == Kind::BoxedStruct || v.kind == Kind::Struct || v.kind == Kind::String ||
                           v.kind == Kind::Delegate || v.kind == Kind::StructArray)) {
                pinned_roots.push_back(v);
            }
        };

        // Canonical RuntimeType handle -> plan_.classes token (0x02xxxxxx for local, 0x01xxxxxx for imported).
        std::map<uint32_t, uint32_t> plan_token_cache;
        const auto plan_token_of = [&](uint32_t type_id) -> uint32_t {
            if ((type_id >> 24) == 2 && plan_.classes.count(type_id)) return type_id;
            if (member_query::imported_type(type_id)) {
                const auto it = plan_token_cache.find(type_id);
                if (it != plan_token_cache.end()) return it->second;
                for (const auto& [tok, cls] : plan_.classes) {
                    (void)cls;
                    if ((tok >> 24) == 1 && member_queries_.imported(plan_, tok) == type_id) {
                        plan_token_cache.emplace(type_id, tok);
                        return tok;
                    }
                }
                plan_token_cache.emplace(type_id, 0u);
            }
            return 0u;
        };

        const auto canonical_type_of = [&](uint32_t token) -> uint32_t {
            if (registered_type(token) && !registered_rank(token)) {
                // A metadata-only external struct may have no executable layout.
                // Recover its checked TypeRef to enumerate its declared members.
                for (const auto& [source, type] : plan_.types) {
                    if ((source >> 24) == 1 && type == Type{Kind::TypeHandle, token})
                        return member_queries_.imported(plan_, source);
                }
            }
            if (plan_.literal_types.count(token)) {
                const auto kind = plan_.types.at(token).kind;
                return ctor_cor_element(static_cast<uint32_t>(kind)) ? static_cast<uint32_t>(kind) : token;
            }
            if ((token >> 24) == 1 && plan_.dependencies) {
                if (const auto* rg = plan_.dependencies->reflected_generic(*plan_.image, token))
                    return rg->handle;
                return member_queries_.imported(plan_, token);
            }
            return token;
        };

        const auto to_host_value = [&](Value v) -> LinkedCtorInvoke::HostValue {
            if (!v.bits) {
                if (v.kind == Kind::Null || v.kind == Kind::Object || v.kind == Kind::String ||
                    v.kind == Kind::ObjectArray || v.kind == Kind::Array || v.kind == Kind::MemberArray ||
                    v.kind == Kind::Delegate || v.kind == Kind::Exception || v.kind == Kind::BoxedStruct)
                    return {};
            }
            if (v.kind == Kind::Object && v.bits == heap_.missing_parameter) {
                return {v.bits, Kind::Object, core_classes_.sentinel(plan_, true)};
            }
            if (v.kind == Kind::Object && storage_.is_db_null(v.bits)) {
                return {v.bits, Kind::Object, core_classes_.sentinel(plan_, false)};
            }
            if (v.kind == Kind::String) return {v.bits, Kind::String, static_cast<uint32_t>(Kind::String)};
            if (v.kind == Kind::BoxedStruct) {
                const uint32_t raw = values_.type(v.bits);
                return {v.bits, Kind::BoxedStruct, canonical_type_of(raw)};
            }
            if (v.kind == Kind::BoxedDecimal) return {v.bits, Kind::BoxedDecimal, static_cast<uint32_t>(Kind::Decimal)};
            if (v.kind == Kind::Struct) {
                const uint32_t raw = values_.type(v.bits);
                return {v.bits, Kind::Struct, canonical_type_of(raw)};
            }
            const uint32_t tid = builtin(Call{{}, {}, 0, Builtin::ObjectGetType}, v, {}, site).bits;
            return {v.bits, v.kind, tid};
        };

        const auto build_ctor_candidate = [&](uint32_t ctor_id) -> LinkedCtorInvoke::CtorCandidate {
            const auto meta = member_queries_.ctor_meta(local_tables, ctor_id);
            const auto& img = meta.module ? meta.module->image : *plan_.image;
            const auto& tbl = meta.module ? meta.module->tables : local_tables;
            const auto rid = meta.raw_token & 0xffffffu;
            const auto& fn = img.methods.at(rid - 1);

            LinkedCtorInvoke::CtorCandidate cand{};
            cand.id = ctor_id;
            cand.owner_type = meta.owner;
            cand.attributes = meta.flags;
            cand.is_static = meta.is_static || ((meta.flags & 0x10u) != 0);
            cand.is_public = (meta.flags & 7u) == 6u;
            cand.binding_flags = (cand.is_public ? 16u : 32u) | (cand.is_static ? 8u : 4u);
            cand.calling_conv = cand.is_static ? 1u : 0x21u; // Standard (1) | HasThis (0x20)

            // Decode parameter types from ECMA-335 MethodDef signature blob.
            const auto sig_tree = metadata::read_method_signature(
                meta.module ? meta.module->pe : local_pe, tbl, meta.raw_token);
            const auto& children = sig_tree.signature.children;
            const size_t pcount = children.size() > 1 ? children.size() - 1 : 0;
            cand.param_types.reserve(pcount);
            cand.param_optional.assign(pcount, false);
            cand.param_has_default.assign(pcount, false);
            cand.param_is_param_array.assign(pcount, false);
            cand.param_defaults.resize(pcount);

            const auto resolve_node = [&](const metadata::TypeNode& node) -> uint32_t {
                using El = metadata::ElementType;
                switch (node.kind) {
                case El::Boolean: return static_cast<uint32_t>(Kind::Boolean);
                case El::Char:    return static_cast<uint32_t>(Kind::Character);
                case El::I1:      return static_cast<uint32_t>(Kind::I8);
                case El::U1:      return static_cast<uint32_t>(Kind::U8);
                case El::I2:      return static_cast<uint32_t>(Kind::I16);
                case El::U2:      return static_cast<uint32_t>(Kind::U16);
                case El::I4:      return static_cast<uint32_t>(Kind::I32);
                case El::U4:      return static_cast<uint32_t>(Kind::U32);
                case El::I8:      return static_cast<uint32_t>(Kind::I64);
                case El::U8:      return static_cast<uint32_t>(Kind::U64);
                case El::R4:      return static_cast<uint32_t>(Kind::F32);
                case El::R8:      return static_cast<uint32_t>(Kind::F64);
                case El::String:  return static_cast<uint32_t>(Kind::String);
                case El::Object:  return static_cast<uint32_t>(Kind::Object);
                case El::NativeInt: return static_cast<uint32_t>(Kind::BoxIntPtr);
                case El::NativeUInt: return static_cast<uint32_t>(Kind::BoxUIntPtr);
                case El::SzArray: {
                    if (node.children.size() == 1) {
                        const auto elem_kind = static_cast<uint32_t>(node.children[0].kind);
                        for (const auto& arr : array_identities) {
                            if (arr.element == elem_kind) return array_vector_id(arr);
                        }
                    }
                    return static_cast<uint32_t>(Kind::ObjectArray);
                }
                case El::Class:
                case El::ValueType: {
                    const uint32_t tok = node.type_token;
                    if ((tok >> 24) == 1) {
                        const uint32_t r = tok & 0xffffffu;
                        const auto& src_mod = meta.module ? *meta.module : Module(*plan_.image);
                        if (runtime_type(src_mod, r, "Decimal")) return static_cast<uint32_t>(Kind::Decimal);
                        if (runtime_type(src_mod, r, "DateTime")) return static_cast<uint32_t>(Kind::DateTime);
                        if (runtime_type(src_mod, r, "TimeSpan")) return static_cast<uint32_t>(Kind::TimeSpan);
                        if (runtime_type(src_mod, r, "Type")) return static_cast<uint32_t>(Kind::RuntimeType);
                    }
                    return member_queries_.resolve_named_param(plan_, meta.owner, tok);
                }
                default:
                    site.error(5, "unsupported constructor parameter metadata type");
                }
            };

            for (size_t i = 0; i < pcount; ++i) {
                cand.param_types.push_back(resolve_node(children[i + 1]));
            }

            // Read Param table rows for Optional / HasDefault flags.
            const auto pbegin = tbl.get(6, rid, 5);
            const auto pend = rid < tbl.count(6) ? tbl.get(6, rid + 1, 5) : tbl.count(8) + 1;
            for (uint32_t r = pbegin; r < pend && r <= tbl.count(8); ++r) {
                const uint32_t seq = tbl.get(8, r, 1);
                if (seq == 0 || seq > pcount) continue;
                const uint32_t pflags = tbl.get(8, r, 0);
                cand.param_optional[seq - 1] = (pflags & 0x10u) != 0;
                cand.param_has_default[seq - 1] = (pflags & 0x1000u) != 0;
            }
            (void)fn;
            return cand;
        };

        const auto find_plan_ctor_key = [&](uint32_t ctor_id) -> uint32_t {
            const auto meta = member_queries_.ctor_meta(local_tables, ctor_id);
            if (!meta.module) {
                if (!plan_.methods.count(meta.raw_token))
                    site.error(5, "unplanned local constructor target");
                return meta.raw_token;
            }
            for (const auto& [key, fn] : plan_.methods) {
                if (fn.origin == &meta.module->image && fn.method && fn.method->token == meta.raw_token)
                    return key;
            }
            site.error(5, "unplanned imported constructor target");
        };

        const auto capture_fault = [&](const Raised& fault, LinkedCtorInvoke::HostException& out) {
            out.id = fault.id;
            const auto& rec = exception_types_.at(fault.id - 1);
            out.type_name = rec.reason ? rec.reason : "System.Exception";
            out.message = rec.message ? strings_.text(rec.message) : std::u16string{};
            out.hresult = rec.hresult.value_or(0u);
        };

        const auto unbox_for_param = [&](const LinkedCtorInvoke::HostValue& hv, Type expected) -> Value {
            if (!hv.bits) {
                if (expected.kind == Kind::I32) return Value::number(0);
                if (expected.kind == Kind::I64) return Value::from({Kind::I64, 0});
                if (expected.kind == Kind::F32) return Value::from({Kind::F32, 0});
                if (expected.kind == Kind::F64) return Value::from({Kind::F64, 0});
                if (expected.kind == Kind::Struct) {
                    const uint32_t vid = values_.create(expected.token);
                    pin({vid, Kind::Struct});
                    return {vid, Kind::Struct};
                }
                if (expected.kind == Kind::Decimal) return {0, Kind::Decimal};
                return {0, expected.kind};
            }
            if (expected.kind == Kind::I32) {
                if (hv.kind == Kind::I32) return Value::number(static_cast<int32_t>(hv.bits));
                if (hv.kind == Kind::Object) {
                    const auto bk = boxed_kind(storage_.type(static_cast<uint32_t>(hv.bits)));
                    return Value::number(storage_.unbox(static_cast<uint32_t>(hv.bits), bk));
                }
                site.error(6, "System.ArgumentException");
            }
            if (expected.kind == Kind::I64) {
                if (hv.kind == Kind::I64) return Value::from({Kind::I64, hv.bits});
                if (hv.kind == Kind::Object) {
                    const auto bk = boxed_kind(storage_.type(static_cast<uint32_t>(hv.bits)));
                    if (bk == Kind::I64 || bk == Kind::U64)
                        return Value::from({Kind::I64, storage_.unbox_i64(static_cast<uint32_t>(hv.bits), bk)});
                    const int32_t raw = storage_.unbox(static_cast<uint32_t>(hv.bits), bk);
                    const uint64_t widened = (bk == Kind::U8 || bk == Kind::U16 || bk == Kind::U32 || bk == Kind::Character)
                        ? static_cast<uint64_t>(static_cast<uint32_t>(raw))
                        : static_cast<uint64_t>(static_cast<int64_t>(raw));
                    return Value::from({Kind::I64, widened});
                }
                site.error(6, "System.ArgumentException");
            }
            if (expected.kind == Kind::F32) {
                if (hv.kind == Kind::F32) return Value::from({Kind::F32, hv.bits});
                if (hv.kind == Kind::Object) {
                    const auto bk = boxed_kind(storage_.type(static_cast<uint32_t>(hv.bits)));
                    if (bk == Kind::F32)
                        return Value::from({Kind::F32, static_cast<uint32_t>(storage_.unbox_i64(static_cast<uint32_t>(hv.bits), Kind::F32))});
                }
                site.error(6, "System.ArgumentException");
            }
            if (expected.kind == Kind::F64) {
                if (hv.kind == Kind::F64) return Value::from({Kind::F64, hv.bits});
                if (hv.kind == Kind::Object) {
                    const auto bk = boxed_kind(storage_.type(static_cast<uint32_t>(hv.bits)));
                    if (bk == Kind::F64)
                        return Value::from({Kind::F64, storage_.unbox_i64(static_cast<uint32_t>(hv.bits), Kind::F64)});
                }
                site.error(6, "System.ArgumentException");
            }
            if (expected.kind == Kind::Struct) {
                if (hv.kind == Kind::BoxedStruct || hv.kind == Kind::Struct) {
                    const uint32_t copy = values_.clone(static_cast<uint32_t>(hv.bits));
                    pin({copy, Kind::Struct});
                    return {copy, Kind::Struct};
                }
                site.error(6, "System.ArgumentException");
            }
            if (expected.kind == Kind::Decimal) {
                if (hv.kind == Kind::BoxedDecimal || hv.kind == Kind::Decimal)
                    return {static_cast<uint32_t>(hv.bits), Kind::Decimal};
                site.error(6, "System.ArgumentException");
            }
            if (expected.kind == Kind::String) {
                if (hv.kind == Kind::String) return {static_cast<uint32_t>(hv.bits), Kind::String};
                site.error(6, "System.ArgumentException");
            }
            return {static_cast<uint32_t>(hv.bits), hv.kind};
        };

        const auto run_type_cctor = [&](uint32_t type_id, LinkedCtorInvoke::HostException& err) {
            if ((type_id >> 24) == 2 && plan_.classes.count(type_id)) {
                try {
                    initialize(type_id, site);
                } catch (const Raised& fault) {
                    capture_fault(fault, err);
                }
            }
        };

        // Construct LinkedCtorInvoke::Host callbacks.
        LinkedCtorInvoke::Host host{};
        // Callback constructors and CoreLib IL must consume the same live instruction budget.
        host.charge_instruction = [&]() {
            if (!remaining_) return false;
            --remaining_;
            return true;
        };

        host.constructors = [&](uint32_t type_id) -> std::vector<LinkedCtorInvoke::CtorCandidate> {
            std::vector<LinkedCtorInvoke::CtorCandidate> out;
            type_id = member_queries_.member_scope(plan_, type_id, true);
            if ((type_id >> 24) == 2 && plan_.classes.count(type_id)) {
                for (const auto id : member_queries_.declared_ctors(local_tables, type_id))
                    out.push_back(build_ctor_candidate(id));
            } else if (member_query::imported_type(type_id)) {
                for (const auto id : member_queries_.declared_ctors(local_tables, type_id))
                    out.push_back(build_ctor_candidate(id));
            }
            return out;
        };

        host.constructor_info = [&](uint32_t ctor_id) -> LinkedCtorInvoke::CtorCandidate {
            return build_ctor_candidate(ctor_id);
        };

        host.cor_element_type = [&](uint32_t type_id) -> uint32_t {
            if (const auto cor = ctor_cor_element(type_id)) return cor;
            if (member_query::byref_element(type_id)) return 0x10u;
            if (array_identity(type_id) || struct_array_element(plan_, type_id)) return 0x1du;
            if (type_id == static_cast<uint32_t>(Kind::Decimal) ||
                type_id == static_cast<uint32_t>(Kind::DateTime) ||
                type_id == static_cast<uint32_t>(Kind::TimeSpan)) return 0x11u;
            if ((type_id >> 24) == 2 && plan_.classes.count(type_id)) {
                const auto tag = enum_storage_tag(local_tables, *plan_.image, plan_.classes, type_id);
                if (tag) return static_cast<uint32_t>(tag);
                return plan_.classes.at(type_id).value_type ? 0x11u : 0x12u;
            }
            if (member_query::imported_type(type_id)) {
                uint32_t def = 0;
                const auto& mod = member_queries_.imported_definition(type_id, def);
                return mod.classes.at(def).value_type ? 0x11u : 0x12u;
            }
            return 0x12u;
        };

        host.type_attributes = [&](uint32_t type_id) -> uint32_t {
            if ((type_id >> 24) == 2 && plan_.classes.count(type_id))
                return plan_.classes.at(type_id).attributes;
            if (member_query::imported_type(type_id)) {
                uint32_t def = 0;
                const auto& mod = member_queries_.imported_definition(type_id, def);
                return mod.classes.at(def).attributes;
            }
            if (plan_.dependencies) {
                if (const auto* rg = plan_.dependencies->reflected_generic(*plan_.image, type_id)) {
                    if (rg->module) {
                        const auto* img = plan_.dependencies->reflected_image(rg->module);
                        const auto* mod = img ? plan_.dependencies->diagnostic_module(*img) : nullptr;
                        if (mod && mod->classes.count(rg->metadata_owner))
                            return mod->classes.at(rg->metadata_owner).attributes;
                    }
                }
            }
            // Primitives, String, Object, Array are Public | Sealed (Object is Public).
            if (type_id == static_cast<uint32_t>(Kind::Object)) return 0x00000001u;
            return 0x00000101u; // Public | Sealed
        };

        host.is_value_type = [&](uint32_t type_id) -> bool {
            const auto cor = ctor_cor_element(type_id);
            if (cor >= 2 && cor <= 13) return true;
            if (cor == 24 || cor == 25) return true;
            if (type_id == static_cast<uint32_t>(Kind::Decimal) ||
                type_id == static_cast<uint32_t>(Kind::DateTime) ||
                type_id == static_cast<uint32_t>(Kind::TimeSpan)) return true;
            if ((type_id >> 24) == 2 && plan_.classes.count(type_id))
                return plan_.classes.at(type_id).value_type;
            if (member_query::imported_type(type_id)) {
                uint32_t def = 0;
                const auto& mod = member_queries_.imported_definition(type_id, def);
                return mod.classes.at(def).value_type;
            }
            return false;
        };

        host.is_interface = [&](uint32_t type_id) -> bool {
            if ((type_id >> 24) == 2 && plan_.classes.count(type_id))
                return plan_.classes.at(type_id).is_interface;
            if (member_query::imported_type(type_id)) {
                uint32_t def = 0;
                const auto& mod = member_queries_.imported_definition(type_id, def);
                return mod.classes.at(def).is_interface;
            }
            return false;
        };

        host.is_primitive = [&](uint32_t type_id) -> bool {
            const auto cor = ctor_cor_element(type_id);
            return (cor >= 2 && cor <= 13) || cor == 24 || cor == 25;
        };

        host.is_enum = [&](uint32_t type_id) -> bool {
            return (type_id >> 24) == 2 && plan_.enums.count(type_id) != 0;
        };

        host.is_array = [&](uint32_t type_id) -> bool {
            return array_identity(type_id) != nullptr || struct_array_element(plan_, type_id) != 0;
        };

        host.is_byref = [&](uint32_t type_id) -> bool {
            return member_query::byref_element(type_id) != 0;
        };

        host.is_byref_like = [&](uint32_t type_id) -> bool {
            if ((type_id >> 24) == 2 && plan_.classes.count(type_id))
                return image_queries_.byref_like(plan_, type_id);
            return false;
        };

        host.is_nullable_of_t = [&](uint32_t type_id) -> bool {
            return type_id == static_cast<uint32_t>(Kind::NullableInt) ||
                   properties::nullable_element(plan_, type_id) != 0;
        };

        host.contains_generic_parameters = [&](uint32_t type_id) -> bool {
            if ((type_id >> 24) == 2 && plan_.classes.count(type_id))
                return plan_.classes.at(type_id).generic;
            if (member_query::imported_type(type_id)) {
                uint32_t def = 0;
                const auto& module = member_queries_.imported_definition(type_id, def);
                return module.classes.at(def).generic &&
                       member_queries_.type_definition(plan_, type_id) == type_id;
            }
            if (type_id == nullable_definition_id) return true;
            if (plan_.dependencies) {
                if (const auto* rg = plan_.dependencies->reflected_generic(*plan_.image, type_id)) {
                    return rg->definition == type_id && rg->arguments.empty();
                }
            }
            return false;
        };

        host.is_generic_type = [&](uint32_t type_id) -> bool {
            if ((type_id >> 24) == 2 && plan_.classes.count(type_id))
                return plan_.classes.at(type_id).generic;
            if (member_query::imported_type(type_id)) {
                uint32_t def = 0;
                const auto& module = member_queries_.imported_definition(type_id, def);
                return module.classes.at(def).generic;
            }
            if (type_id == nullable_definition_id) return true;
            if (plan_.dependencies && plan_.dependencies->reflected_generic(*plan_.image, type_id))
                return true;
            return member_query::constructed(type_id);
        };

        host.is_generic_parameter = [&](uint32_t) -> bool { return false; };

        host.element_type = [&](uint32_t type_id) -> uint32_t {
            if (const auto br = member_query::byref_element(type_id)) return br;
            if (const auto* arr = array_identity(type_id)) return static_cast<uint32_t>(arr->element_kind);
            return struct_array_element(plan_, type_id);
        };

        host.base_type = [&](uint32_t type_id) -> uint32_t {
            if (type_id == static_cast<uint32_t>(Kind::Object) || host.is_interface(type_id)) return 0u;
            if ((type_id >> 24) == 2 && plan_.classes.count(type_id)) {
                const auto& cls = plan_.classes.at(type_id);
                if (cls.extends_object) return static_cast<uint32_t>(Kind::Object);
                if ((cls.base >> 24) == 2) return cls.base;
                if ((cls.base >> 24) == 1 && plan_.dependencies)
                    return member_queries_.imported(plan_, cls.base);
            }
            if (member_query::imported_type(type_id)) {
                return member_queries_.base(plan_, local_pe, local_tables, type_id);
            }
            return static_cast<uint32_t>(Kind::Object);
        };

        host.enum_underlying_type = [&](uint32_t type_id) -> uint32_t {
            if ((type_id >> 24) == 2 && plan_.classes.count(type_id)) {
                const auto tag = enum_storage_tag(local_tables, *plan_.image, plan_.classes, type_id);
                if (tag) return member_query::member_scalar(tag);
            }
            return static_cast<uint32_t>(Kind::I32);
        };

        host.is_assignable_from = [&](uint32_t target, uint32_t source) -> bool {
            if (target == source || target == static_cast<uint32_t>(Kind::Object)) return true;
            if (!target || !source) return false;
            if (member_query::byref_element(target) || member_query::byref_element(source)) return false;
            if (member_query::imported_type(target) || member_query::imported_type(source)) {
                // Walk inheritance chain using canonical handles.
                uint32_t cur = source;
                for (uint32_t d = 0; d < 64 && cur; ++d) {
                    if (cur == target) return true;
                    const uint32_t next = host.base_type(cur);
                    if (!next || next == cur) break;
                    cur = next;
                }
                return false;
            }
            const auto ans = core_classes_.relation(plan_, properties::Id::AssignableFrom, target, source);
            return ans > 0;
        };

        host.type_name = [&](uint32_t type_id, bool full) -> std::u16string {
            if (type_id == static_cast<uint32_t>(Kind::Object)) return full ? u"System.Object" : u"Object";
            if (type_id == static_cast<uint32_t>(Kind::String)) return full ? u"System.String" : u"String";
            if (type_id == static_cast<uint32_t>(Kind::Decimal)) return full ? u"System.Decimal" : u"Decimal";
            if (type_id == static_cast<uint32_t>(Kind::DateTime)) return full ? u"System.DateTime" : u"DateTime";
            if (type_id == static_cast<uint32_t>(Kind::TimeSpan)) return full ? u"System.TimeSpan" : u"TimeSpan";
            for (const auto& part : array_identities) {
                if (type_id == static_cast<uint32_t>(part.element_kind)) {
                    auto name = part.name.substr(0, part.name.size() - 2);
                    if (!full) name.remove_prefix(name.rfind('.') + 1);
                    return std::u16string(name.begin(), name.end());
                }
            }
            if (const auto* arr = array_identity(type_id)) {
                auto name = arr->name;
                if (!full) name.remove_prefix(name.rfind('.') + 1);
                return std::u16string(name.begin(), name.end());
            }
            if ((type_id >> 24) == 2 && plan_.classes.count(type_id)) {
                const auto prop = full ? properties::Id::FullName : properties::Id::Name;
                const auto sid = image_queries_.local_name(plan_, strings_, type_id, prop);
                return sid ? strings_.text(sid) : u"";
            }
            if (member_query::imported_type(type_id)) {
                uint32_t def = 0;
                const auto& mod = member_queries_.imported_definition(type_id, def);
                const auto rid = def & 0xffffffu;
                const auto name = mod.tables.string(mod.tables.get(2, rid, 1));
                const auto ns = mod.tables.string(mod.tables.get(2, rid, 2));
                const std::string s = (full && !ns.empty()) ? (std::string(ns) + "." + std::string(name))
                                                            : std::string(name);
                return std::u16string(s.begin(), s.end());
            }
            if (plan_.dependencies) {
                if (const auto* rg = plan_.dependencies->reflected_generic(*plan_.image, type_id)) {
                    if (rg->module) {
                        const auto* img = plan_.dependencies->reflected_image(rg->module);
                        const auto* mod = img ? plan_.dependencies->diagnostic_module(*img) : nullptr;
                        if (mod) {
                            const auto rid = rg->metadata_owner & 0xffffffu;
                            const auto name = mod->tables.string(mod->tables.get(2, rid, 1));
                            const auto ns = mod->tables.string(mod->tables.get(2, rid, 2));
                            const std::string s = (full && !ns.empty()) ? (std::string(ns) + "." + std::string(name))
                                                                        : std::string(name);
                            return std::u16string(s.begin(), s.end());
                        }
                    }
                }
            }
            return u"Type";
        };

        constexpr uint32_t object_ctor_sentinel = 0x06fffffeu;

        host.activation_info = [&](uint32_t type_id) -> LinkedCtorInvoke::ActivationSpec {
            LinkedCtorInvoke::ActivationSpec spec{};
            if (host.contains_generic_parameters(type_id)) {
                spec.supported = false;
                spec.error_type = "System.ArgumentException";
                spec.error_message = u"Cannot create an instance of an open generic type.";
                return spec;
            }
            if (host.is_interface(type_id)) {
                spec.supported = false;
                spec.error_type = "System.MissingMethodException";
                spec.error_message = u"Cannot create an instance of an interface.";
                return spec;
            }
            if ((host.type_attributes(type_id) & 0x80u) != 0) {
                spec.supported = false;
                spec.error_type = "System.MissingMethodException";
                spec.error_message = u"Cannot create an abstract class.";
                return spec;
            }
            if (type_id == static_cast<uint32_t>(Kind::String) || host.is_array(type_id)) {
                spec.supported = false;
                spec.error_type = "System.MissingMethodException";
                spec.error_message = u"No parameterless constructor defined.";
                return spec;
            }
            if (type_id == static_cast<uint32_t>(Kind::Object)) {
                spec.supported = true;
                spec.is_value_type = false;
                spec.has_default_ctor = true;
                spec.ctor_is_public = true;
                spec.default_ctor_id = object_ctor_sentinel;
                return spec;
            }
            if (host.is_primitive(type_id) ||
                type_id == static_cast<uint32_t>(Kind::Decimal) ||
                type_id == static_cast<uint32_t>(Kind::DateTime) ||
                type_id == static_cast<uint32_t>(Kind::TimeSpan) ||
                host.is_enum(type_id)) {
                spec.supported = true;
                spec.is_value_type = true;
                spec.has_default_ctor = false;
                spec.ctor_is_public = true;
                return spec;
            }
            const bool is_vt = host.is_value_type(type_id);
            const uint32_t ptok = plan_token_of(type_id);
            if (!ptok) {
                spec.supported = false;
                spec.error_type = "System.MissingMethodException";
                spec.error_message = u"No parameterless constructor defined.";
                return spec;
            }
            spec.supported = true;
            spec.is_value_type = is_vt;
            spec.ctor_is_public = is_vt;
            for (const auto& c : host.constructors(type_id)) {
                if (!c.is_static && c.param_types.empty()) {
                    spec.has_default_ctor = true;
                    spec.default_ctor_id = c.id;
                    spec.ctor_is_public = c.is_public;
                    break;
                }
            }
            return spec;
        };

        host.allocate_uninitialized = [&](uint32_t type_id) -> LinkedCtorInvoke::HostValue {
            if (type_id == static_cast<uint32_t>(Kind::Object)) {
                const uint32_t ref = storage_.object(0);
                pin({ref, Kind::Object});
                return {ref, Kind::Object, type_id};
            }
            if (host.is_primitive(type_id)) {
                const auto k = static_cast<Kind>(type_id);
                const uint32_t ref = (k == Kind::I64 || k == Kind::U64 || k == Kind::F32 || k == Kind::F64)
                    ? storage_.box_i64(0, k)
                    : storage_.box(0, k);
                pin({ref, Kind::Object});
                return {ref, Kind::Object, type_id};
            }
            if (type_id == static_cast<uint32_t>(Kind::Decimal)) {
                const auto d = decimals_.from_bits({0, 0, 0, 0});
                return {d.bits, Kind::BoxedDecimal, type_id};
            }
            if (host.is_enum(type_id)) {
                const auto underlying = static_cast<Kind>(host.enum_underlying_type(type_id));
                const uint32_t ref = (underlying == Kind::I64 || underlying == Kind::U64)
                    ? storage_.box_i64(0, underlying)
                    : storage_.box(0, underlying);
                boxed_enums_.emplace(ref, type_id);
                pin({ref, Kind::Object});
                return {ref, Kind::Object, type_id};
            }
            const uint32_t ptok = plan_token_of(type_id);
            if (!ptok) site.error(5, "unplanned type allocation");
            if (plan_.classes.at(ptok).value_type) {
                const uint32_t raw = values_.create(ptok);
                const uint32_t box = values_.box(raw);
                pin({box, Kind::BoxedStruct});
                return {box, Kind::BoxedStruct, type_id};
            }
            const uint32_t ref = storage_.object(ptok);
            pin({ref, Kind::Object});
            return {ref, Kind::Object, type_id};
        };

        host.allocate_value_type = [&](uint32_t type_id, const LinkedCtorInvoke::HostValue* src) -> LinkedCtorInvoke::HostValue {
            if (src && src->bits) {
                if (src->kind == Kind::Struct) {
                    const uint32_t box = values_.box(static_cast<uint32_t>(src->bits));
                    pin({box, Kind::BoxedStruct});
                    return {box, Kind::BoxedStruct, type_id};
                }
                if (src->kind == Kind::BoxedStruct) return *src;
            }
            return host.allocate_uninitialized(type_id);
        };

        host.init_default_value = [&](uint32_t type_id) -> LinkedCtorInvoke::HostValue {
            if (host.is_primitive(type_id)) {
                const auto k = static_cast<Kind>(type_id);
                if (k == Kind::I64 || k == Kind::U64) return {0, Kind::I64, type_id};
                if (k == Kind::F32) return {0, Kind::F32, type_id};
                if (k == Kind::F64) return {0, Kind::F64, type_id};
                return {0, Kind::I32, type_id};
            }
            if (type_id == static_cast<uint32_t>(Kind::Decimal)) {
                const auto d = decimals_.from_bits({0, 0, 0, 0});
                return {d.bits, Kind::Decimal, type_id};
            }
            if (host.is_enum(type_id)) return {0, Kind::I32, type_id};
            const uint32_t ptok = plan_token_of(type_id);
            if (!ptok || !plan_.classes.at(ptok).value_type) site.error(5, "unplanned default value initialization");
            const uint32_t vid = values_.create(ptok);
            pin({vid, Kind::Struct});
            return {vid, Kind::Struct, type_id};
        };

        host.convert_primitive = [&](const LinkedCtorInvoke::HostValue& val, uint32_t target_cor,
                                     LinkedCtorInvoke::HostException& err) -> LinkedCtorInvoke::HostValue {
            if (!val.bits || val.kind != Kind::Object) {
                err.type_name = "System.InvalidCastException";
                return {};
            }
            const auto bk = boxed_kind(storage_.type(static_cast<uint32_t>(val.bits)));
            double dv = 0.0;
            int64_t sv = 0;
            uint64_t uv = 0;
            bool is_float = false;
            if (bk == Kind::I64) {
                sv = static_cast<int64_t>(storage_.unbox_i64(static_cast<uint32_t>(val.bits), bk));
                uv = static_cast<uint64_t>(sv);
                dv = static_cast<double>(sv);
            } else if (bk == Kind::U64) {
                uv = storage_.unbox_i64(static_cast<uint32_t>(val.bits), bk);
                sv = static_cast<int64_t>(uv);
                dv = static_cast<double>(uv);
            } else if (bk == Kind::F32) {
                const uint32_t bits32 = static_cast<uint32_t>(storage_.unbox_i64(static_cast<uint32_t>(val.bits), bk));
                float fv = 0.0f;
                std::memcpy(&fv, &bits32, sizeof(fv));
                dv = static_cast<double>(fv);
                is_float = true;
            } else if (bk == Kind::F64) {
                const uint64_t bits64 = storage_.unbox_i64(static_cast<uint32_t>(val.bits), bk);
                std::memcpy(&dv, &bits64, sizeof(dv));
                is_float = true;
            } else {
                const int32_t raw = storage_.unbox(static_cast<uint32_t>(val.bits), bk);
                if (bk == Kind::U8 || bk == Kind::U16 || bk == Kind::U32 || bk == Kind::Character || bk == Kind::Boolean) {
                    uv = static_cast<uint32_t>(raw);
                    sv = static_cast<int64_t>(uv);
                    dv = static_cast<double>(uv);
                } else {
                    sv = raw;
                    uv = static_cast<uint64_t>(sv);
                    dv = static_cast<double>(sv);
                }
            }
            if (is_float && target_cor != 12 && target_cor != 13) {
                err.type_name = "System.InvalidCastException";
                return {};
            }
            uint32_t ref = 0;
            Kind dst_kind = Kind::I32;
            switch (target_cor) {
            case 2: dst_kind = Kind::Boolean; ref = storage_.box(sv != 0 ? 1 : 0, dst_kind); break;
            case 3: dst_kind = Kind::Character; ref = storage_.box(static_cast<int32_t>(uv & 0xffffu), dst_kind); break;
            case 4: dst_kind = Kind::I8; ref = storage_.box(static_cast<int8_t>(sv), dst_kind); break;
            case 5: dst_kind = Kind::U8; ref = storage_.box(static_cast<uint8_t>(uv), dst_kind); break;
            case 6: dst_kind = Kind::I16; ref = storage_.box(static_cast<int16_t>(sv), dst_kind); break;
            case 7: dst_kind = Kind::U16; ref = storage_.box(static_cast<uint16_t>(uv), dst_kind); break;
            case 8: dst_kind = Kind::I32; ref = storage_.box(static_cast<int32_t>(sv), dst_kind); break;
            case 9: dst_kind = Kind::U32; ref = storage_.box(static_cast<int32_t>(static_cast<uint32_t>(uv)), dst_kind); break;
            case 10: dst_kind = Kind::I64; ref = storage_.box_i64(static_cast<uint64_t>(sv), dst_kind); break;
            case 11: dst_kind = Kind::U64; ref = storage_.box_i64(uv, dst_kind); break;
            case 12: {
                dst_kind = Kind::F32;
                const float fv = static_cast<float>(dv);
                uint32_t bits32 = 0;
                std::memcpy(&bits32, &fv, sizeof(bits32));
                ref = storage_.box_i64(bits32, dst_kind);
                break;
            }
            case 13: {
                dst_kind = Kind::F64;
                uint64_t bits64 = 0;
                std::memcpy(&bits64, &dv, sizeof(bits64));
                ref = storage_.box_i64(bits64, dst_kind);
                break;
            }
            default:
                err.type_name = "System.InvalidCastException";
                return {};
            }
            pin({ref, Kind::Object});
            return {ref, Kind::Object, static_cast<uint32_t>(dst_kind)};
        };

        host.call_default_ref_ctor = [&](uint32_t ctor_id, LinkedCtorInvoke::HostValue& target,
                                         LinkedCtorInvoke::HostException& err) {
            if (ctor_id == object_ctor_sentinel) return;
            const uint32_t key = find_plan_ctor_key(ctor_id);
            const auto& fn = plan_.methods.at(key);
            run_type_cctor(fn.owner, err);
            if (!err.type_name.empty()) return;
            std::vector<Value> params{{static_cast<uint32_t>(target.bits), Kind::Object}};
            Storage::CallbackRoot root_obj(storage_, static_cast<uint32_t>(target.bits));
            DelegateBoundary boundary(*this, {static_cast<uint32_t>(target.bits), Kind::Object}, params,
                                      DelegateBoundary::Search::Isolate);
            try {
                enter(key, std::move(params), site);
            } catch (const Raised& fault) {
                capture_fault(fault, err);
            }
        };

        host.call_default_val_ctor = [&](uint32_t ctor_id, LinkedCtorInvoke::HostValue& value_slot,
                                         LinkedCtorInvoke::HostException& err) {
            const uint32_t key = find_plan_ctor_key(ctor_id);
            const auto& fn = plan_.methods.at(key);
            run_type_cctor(fn.owner, err);
            if (!err.type_name.empty()) return;
            std::vector<Value> params{{static_cast<uint32_t>(value_slot.bits), Kind::StructAddress}};
            DelegateBoundary boundary(*this, {static_cast<uint32_t>(value_slot.bits), value_slot.kind}, params,
                                      DelegateBoundary::Search::Isolate);
            try {
                enter(key, std::move(params), site);
            } catch (const Raised& fault) {
                capture_fault(fault, err);
            }
        };

        host.invoke_ctor = [&](uint32_t ctor_id, const std::vector<LinkedCtorInvoke::HostValue>& call_args,
                               LinkedCtorInvoke::HostException& err) -> LinkedCtorInvoke::HostValue {
            const uint32_t key = find_plan_ctor_key(ctor_id);
            const auto& fn = plan_.methods.at(key);
            if (call_args.size() != fn.signature.parameters.size())
                site.error(6, "System.Reflection.TargetParameterCountException");
            run_type_cctor(fn.owner, err);
            if (!err.type_name.empty()) return {};

            const bool is_vt = plan_.classes.at(fn.owner).value_type;
            std::vector<Value> params;
            params.reserve(call_args.size() + 1);
            uint32_t obj_or_val = 0;
            if (is_vt) {
                obj_or_val = values_.create(fn.owner);
                pin({obj_or_val, Kind::Struct});
                params.push_back({obj_or_val, Kind::StructAddress});
            } else {
                obj_or_val = storage_.object(fn.owner);
                pin({obj_or_val, Kind::Object});
                params.push_back({obj_or_val, Kind::Object});
            }
            for (size_t i = 0; i < call_args.size(); ++i) {
                const auto pval = unbox_for_param(call_args[i], fn.signature.parameters[i]);
                pin(pval);
                params.push_back(pval);
            }
            Storage::CallbackRoot root_obj(storage_, is_vt ? 0u : obj_or_val);
            DelegateBoundary boundary(*this, params.front(), params, DelegateBoundary::Search::Isolate);
            try {
                enter(key, std::move(params), site);
            } catch (const Raised& fault) {
                capture_fault(fault, err);
                return {};
            }
            const uint32_t canonical = canonical_type_of(fn.owner);
            if (is_vt) {
                const uint32_t box = values_.box(obj_or_val);
                pin({box, Kind::BoxedStruct});
                return {box, Kind::BoxedStruct, canonical};
            }
            return {obj_or_val, Kind::Object, canonical};
        };

        host.run_cctor = [&](uint32_t type_id, LinkedCtorInvoke::HostException& err) {
            run_type_cctor(type_id, err);
        };

        host.publish_ctor = [&](uint32_t, uint32_t ctor_id) -> uint32_t {
            return ctor_id;
        };

        host.missing_sentinel = [&]() -> uint32_t { return missing_parameter(); };
        host.db_null_sentinel = [&]() -> uint32_t { return storage_.db_null(); };

        // Populate LinkedCtorInvoke::Request from caller arguments.
        LinkedCtorInvoke::Request req{};
        const auto read_type_array = [&](Value arr_val) {
            if (!arr_val.bits) {
                req.has_type_args = false;
                return;
            }
            req.has_type_args = true;
            const auto len = member_queries_.length(arr_val.bits);
            if (len > 64) site.error(7, "type argument limit");
            req.type_args.reserve(len);
            for (uint32_t i = 0; i < len; ++i) {
                const auto item = Value::from(member_queries_.get(arr_val.bits, static_cast<int32_t>(i)));
                if (item.kind != Kind::RuntimeType && item.kind != Kind::Null)
                    site.error(3, "invalid type argument array element");
                req.type_args.push_back(canonical_type_of(static_cast<uint32_t>(item.bits)));
            }
        };
        const auto read_obj_array = [&](Value arr_val) {
            if (!arr_val.bits) {
                req.has_obj_args = false;
                return;
            }
            req.has_obj_args = true;
            const auto len = storage_.length(arr_val.bits);
            if (len < 0 || len > 64) site.error(7, "constructor invocation argument limit");
            req.obj_args.reserve(static_cast<size_t>(len));
            for (int32_t i = 0; i < len; ++i) {
                const auto elem = read_object_array(arr_val, i, site);
                pin(elem);
                req.obj_args.push_back(to_host_value(elem));
            }
        };

        Value obj_arr_arg{};
        switch (entry) {
        case E::GetConstructor1:
            req.receiver_id = canonical_type_of(static_cast<uint32_t>(receiver.bits));
            read_type_array(args.at(0));
            break;
        case E::GetConstructor2:
            req.receiver_id = canonical_type_of(static_cast<uint32_t>(receiver.bits));
            req.binding_flags = args.at(0).bits;
            read_type_array(args.at(1));
            break;
        case E::GetConstructor4:
            req.receiver_id = canonical_type_of(static_cast<uint32_t>(receiver.bits));
            req.binding_flags = args.at(0).bits;
            if (args.at(1).bits || args.at(3).bits) site.error(5, "unsupported custom Binder or ParameterModifier[]");
            read_type_array(args.at(2));
            break;
        case E::GetConstructor5:
            req.receiver_id = canonical_type_of(static_cast<uint32_t>(receiver.bits));
            req.binding_flags = args.at(0).bits;
            if (args.at(1).bits || args.at(4).bits) site.error(5, "unsupported custom Binder or ParameterModifier[]");
            req.calling_convention = args.at(2).bits;
            read_type_array(args.at(3));
            break;
        case E::GetConstructors0:
            req.receiver_id = canonical_type_of(static_cast<uint32_t>(receiver.bits));
            break;
        case E::GetConstructors1:
            req.receiver_id = canonical_type_of(static_cast<uint32_t>(receiver.bits));
            req.binding_flags = args.at(0).bits;
            break;
        case E::CtorInvoke1:
            req.receiver_id = static_cast<uint32_t>(receiver.bits);
            obj_arr_arg = args.at(0);
            read_obj_array(obj_arr_arg);
            break;
        case E::CtorInvoke4:
            req.receiver_id = static_cast<uint32_t>(receiver.bits);
            req.binding_flags = args.at(0).bits;
            if (args.at(1).bits) site.error(5, "unsupported custom Binder");
            obj_arr_arg = args.at(2);
            read_obj_array(obj_arr_arg);
            break;
        case E::ActivatorType:
            req.target_type = canonical_type_of(static_cast<uint32_t>(args.at(0).bits));
            break;
        case E::ActivatorTypeBool:
            req.target_type = canonical_type_of(static_cast<uint32_t>(args.at(0).bits));
            req.non_public = args.at(1).bits != 0;
            break;
        case E::ActivatorTypeArgs:
            req.target_type = canonical_type_of(static_cast<uint32_t>(args.at(0).bits));
            obj_arr_arg = args.at(1);
            read_obj_array(obj_arr_arg);
            break;
        case E::ActivatorType5:
            req.target_type = canonical_type_of(static_cast<uint32_t>(args.at(0).bits));
            req.binding_flags = args.at(1).bits;
            if (args.at(2).bits) site.error(5, "unsupported custom Binder");
            obj_arr_arg = args.at(3);
            read_obj_array(obj_arr_arg);
            break;
        case E::ActivatorType6:
            req.target_type = canonical_type_of(static_cast<uint32_t>(args.at(0).bits));
            req.binding_flags = args.at(1).bits;
            if (args.at(2).bits) site.error(5, "unsupported custom Binder");
            obj_arr_arg = args.at(3);
            read_obj_array(obj_arr_arg);
            if (args.at(5).bits) {
                req.has_activation_attrs = true;
                req.activation_attrs_len = static_cast<uint32_t>(storage_.length(args.at(5).bits));
            }
            break;
        case E::ActivatorGenericT: {
            uint32_t tid = ctor->generic_type_id();
            if ((tid >> 24) == 1 && plan_.dependencies) tid = member_queries_.imported(plan_, tid);
            req.target_type = tid;
            break;
        }
        }

        // Execute genuine .NET 10.0.14 System.Private.CoreLib IL!
        interp::Options options;
        options.budget = remaining_;
        options.max_depth = depth_ - static_cast<uint32_t>(frames_.size());
        LinkedCtorInvoke::Trace* events = nullptr;
#ifdef NOVACLR_BCL_AUDIT
        LinkedCtorInvoke::Trace captured;
        events = &captured;
        linked_event(frame, ins, ctor->image(), ctor->target(), "enter");
#endif
        const auto result = ctor->execute(req, host, options, events);
        const auto& outcome = result.execution;
#ifdef NOVACLR_BCL_AUDIT
        const auto* digest = ctor->image().sha256.data();
        for (const auto& event : captured) {
            priority_linked(digest, event.caller->token, event.site->il,
                            event.site->op == 0x7a ? 0u : event.site->operand,
                            digest, event.callee->token, event.callee->type.c_str(),
                            event.callee->name.c_str(), event.kind);
        }
        linked_event(frame, ins, ctor->image(), ctor->target(), outcome.status ? "unwind" : "return");
        priority_trace(ctor->target().type.c_str(), ctor->target().name.c_str(),
                       frame.function->method->token, ins.il, outcome.status ? 0x20001u : 0x20000u,
                       ctor->target().token);
#endif

        if (outcome.status == 6) {
            const auto& thrown = result.thrown;
            if (thrown.id && !thrown.inner_id) {
                // Propagate the exact user constructor exception (e.g. DoNotWrapExceptions).
                const auto& rec = exception_types_.at(thrown.id - 1);
                throw Raised{{6, outcome.method->token, outcome.il_offset, rec.reason,
                              outcome.image, plan_.image, frame.function->method->token, ins.il}, thrown.id};
            }
            const char* reason = ctor_exception_reason(thrown.type_name);
            const auto id = exception_id(reason, site);
            auto& record = exception_types_.at(id - 1);
            if (thrown.inner_id) {
                record.inner = thrown.inner_id;
                record.arity = 2;
            } else {
                record.arity = 1;
            }
            if (!thrown.parameter.empty()) record.parameter = strings_.create(thrown.parameter);
            if (!thrown.message.empty()) {
                record.original = strings_.create(thrown.message);
                record.message = exception_text(strings_, reason, record.original, record.parameter);
            }
            if (thrown.hresult) record.hresult = thrown.hresult;
            throw Raised{{6, outcome.method->token, outcome.il_offset, reason,
                          outcome.image, plan_.image, frame.function->method->token, ins.il}, id};
        }
        if (outcome.status) {
            throw ir::Error{outcome.status, outcome.method->token, outcome.il_offset, outcome.reason,
                            outcome.image, plan_.image, frame.function->method->token, ins.il};
        }

        // Push result onto caller evaluation stack.
        if (entry >= E::GetConstructor1 && entry <= E::GetConstructor5) {
            const uint64_t handle = member_queries_.publish_ctor_handle(req.receiver_id, result.ctor_id);
            frame.stack.push_back(Value::from({handle ? Kind::ReflectedCtor : Kind::Null, handle}));
            return;
        }
        if (entry == E::GetConstructors0 || entry == E::GetConstructors1) {
            const uint32_t arr_id = member_queries_.ctor_array(req.receiver_id, result.ctors, field_refs_);
            frame.stack.push_back({arr_id, Kind::MemberArray});
            return;
        }
        if (entry == E::ActivatorGenericT) {
            const auto res_type = ctor->generic_result();
            if (res_type.kind == Kind::Struct) {
                if (result.value.kind == Kind::BoxedStruct) {
                    const uint32_t copy = values_.clone(static_cast<uint32_t>(result.value.bits));
                    frame.stack.push_back({copy, Kind::Struct});
                } else {
                    frame.stack.push_back({static_cast<uint32_t>(result.value.bits), Kind::Struct});
                }
            } else if (res_type.kind == Kind::I32 || res_type.kind == Kind::I64 ||
                       res_type.kind == Kind::F32 || res_type.kind == Kind::F64 ||
                       res_type.kind == Kind::Decimal) {
                frame.stack.push_back(unbox_for_param(result.value, res_type));
            } else if (res_type.kind == Kind::String) {
                frame.stack.push_back({static_cast<uint32_t>(result.value.bits), Kind::String});
            } else {
                frame.stack.push_back({static_cast<uint32_t>(result.value.bits),
                                       result.value.bits ? result.value.kind : Kind::Null});
            }
            return;
        }
        // ConstructorInfo.Invoke / non-generic Activator.CreateInstance -> System.Object
        if (!result.value.bits) {
            frame.stack.push_back({0, Kind::Null});
        } else {
            frame.stack.push_back({static_cast<uint32_t>(result.value.bits), result.value.kind});
        }
    }
