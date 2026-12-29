    // Included inside LinkedInterpolation::NumericRun from linked_interpolation_number.inc.
    // All tokens below belong strictly to the SHA-256-verified .NET 10.0.14 CoreLib image.
    // Caller metadata is read only through genuine VM boundaries (GetEnumValuesAndNames,
    // MetadataImport, ModuleHandle.ResolveType, RuntimeTypeHandle.ConstructName).

    static constexpr uint32_t hash_buckets_base = 0x30000000u;
    static constexpr uint32_t hash_buckets_limit = 0x3fffffffu;
    static constexpr uint32_t enum_name_base = 0x40000000u;
    static constexpr uint32_t enum_name_limit = 0x4fffffffu;
    static constexpr uint32_t enum_array_base = 0x50000000u;
    static constexpr uint32_t enum_array_limit = 0x5fffffffu;
    static constexpr uint32_t enum_cast_cache_id = 0x60000001u;
    static constexpr uint32_t two_objects_id = 0x60000002u;
    static constexpr uint32_t meta_small_base = 0x60000010u;
    static constexpr uint32_t primes_data = 0x04002595u;
    static constexpr uint32_t flags_attr_type = 0x0200012du;
    static constexpr uint32_t object_core_type = 0x020000a5u;
    static constexpr uint32_t string_core_type = 0x020000c9u;
    static constexpr uint32_t attribute_core_type = 0x0200007bu;
    static constexpr uint32_t iequatable_def_type = 0x02000163u;
    static constexpr uint32_t iequatable_rt_type = 0x70000163u;
    static constexpr uint32_t icomparable_storage_type = 0x7000015fu;
    static constexpr uint32_t generic_sort_helper_type = 0x70000a9cu;
    static constexpr uint32_t obj_eq_comparer_type = 0x70000aa4u;
    static constexpr uint32_t caller_module_global_type = 0x82000001u;
    static constexpr uint32_t core_module_global_type = 0x02000001u;

    const Module* caller_module = nullptr;
    const EnumNameIntern* enum_intern = nullptr;
    uint32_t enum_owner = 0;        // Active enum TypeDef with 0x80000000u high bit (when known).
    uint8_t enum_tag = 0;           // CorElementType 4..11 for the active enum.
    uint64_t enum_bits = 0;         // Raw bits of the boxed enum or underlying value.
    uint32_t box_type_id = 0;       // RuntimeType ID of the boxed object passed to Enum.Format/ToString.
    uint8_t box_cor_type = 0;       // CorElementType of boxed value.
    EnumResult enum_result{};
    // Bounded scratch state for ValueStringBuilder, TwoObjects, MetadataEnumResult,
    // and out-of-order string construction (HexConverter::ToCharsBuffer / FormatFlagNames).
    std::u16string enum_string_buf;
    std::vector<uint8_t> enum_string_mask;
    uint32_t enum_string_written = 0;
    std::array<std::array<int32_t, 16>, 2> meta_small{};
    struct MetaEnumSlot {
        int32_t length = 0;
        Word large{Role::Null};
    };
    std::array<MetaEnumSlot, 2> meta_enums{};
    uint32_t meta_enum_count = 0;
    std::array<Word, 2> two_objects{};
    Word vsb_array{Role::Null};
    Word vsb_span{};
    uint32_t vsb_pos = 0;

    static bool is_enum_value_array_id(uint32_t id) {
        return id >= enum_array_base && id <= enum_array_limit;
    }
    static bool is_enum_name_array_id(uint32_t id) {
        return id >= enum_name_base && id <= enum_name_limit;
    }
    static bool is_hash_buckets_id(uint32_t id) {
        return id >= hash_buckets_base && id <= hash_buckets_limit;
    }
    static bool is_meta_small_id(uint32_t id) {
        return id >= meta_small_base && id < meta_small_base + 2u;
    }

    uint32_t enum_width() const {
        require(enum_tag >= 4 && enum_tag <= 11);
        return 1u << ((enum_tag - 4u) / 2u);
    }

    static uint8_t storage_tag_of(uint8_t tag) {
        return static_cast<uint8_t>(tag | 1u); // I1->U1, I2->U2, I4->U4, I8->U8
    }

    static uint32_t storage_core_type(uint8_t tag) {
        return primitive_receiver(storage_tag_of(tag)).type;
    }

    bool is_caller_enum_type(uint32_t type_id) const {
        if (!caller_module || !(type_id & 0x80000000u)) return false;
        const uint32_t td = type_id & 0x7fffffffu;
        return td >> 24 == 2 && enum_storage_tag(*caller_module, td) != 0;
    }

    uint8_t caller_enum_tag(uint32_t type_id) const {
        if (!caller_module || !(type_id & 0x80000000u)) return 0;
        return enum_storage_tag(*caller_module, type_id & 0x7fffffffu);
    }

    static std::u16string decode_utf8_name(std::string_view utf8) {
        std::u16string out;
        for (size_t i = 0; i < utf8.size();) {
            uint32_t cp = static_cast<uint8_t>(utf8[i++]);
            if (cp >= 0x80u) {
                const unsigned tail = cp < 0xe0u ? 1u : cp < 0xf0u ? 2u : 3u;
                cp &= 0x3fu >> tail;
                for (unsigned n = 0; n < tail && i < utf8.size(); ++n)
                    cp = (cp << 6) | (static_cast<uint8_t>(utf8[i++]) & 0x3fu);
            }
            if (cp > 0xffffu) {
                cp -= 0x10000u;
                out.push_back(static_cast<char16_t>(0xd800u + (cp >> 10)));
                cp = 0xdc00u + (cp & 0x3ffu);
            }
            out.push_back(static_cast<char16_t>(cp));
        }
        return out;
    }

    std::u16string format_type_name(uint32_t type_id) const {
        if (type_id & 0x80000000u) {
            require(caller_module != nullptr);
            const uint32_t td = type_id & 0x7fffffffu;
            require((td >> 24) == 2);
            const auto& t = caller_module->tables;
            std::vector<uint32_t> chain;
            uint32_t cur = td & 0xffffffu;
            for (uint32_t guard = 0; cur && guard < 16; ++guard) {
                chain.push_back(cur);
                uint32_t enclosing = 0;
                for (uint32_t r = 1; r <= t.count(41); ++r) {
                    if (t.get(41, r, 0) == cur) {
                        enclosing = t.get(41, r, 1);
                        break;
                    }
                }
                cur = enclosing;
            }
            std::string full;
            const auto outer = chain.back();
            const auto ns = t.string(t.get(2, outer, 2));
            if (!ns.empty()) {
                full.append(ns);
                full.push_back('.');
            }
            for (size_t i = chain.size(); i > 0; --i) {
                if (i != chain.size()) full.push_back('+');
                full.append(t.string(t.get(2, chain[i - 1], 1)));
            }
            return decode_utf8_name(full);
        }
        switch (type_id) {
        case bool_type: return u"System.Boolean";
        case char_type: return u"System.Char";
        case 0x020001c4: return u"System.SByte";
        case byte_type: return u"System.Byte";
        case 0x0200016d: return u"System.Int16";
        case 0x02000208: return u"System.UInt16";
        case int_type: return u"System.Int32";
        case 0x02000209: return u"System.UInt32";
        case long_type: return u"System.Int64";
        case ulong_type: return u"System.UInt64";
        case 0x020001c6: return u"System.Single";
        case double_type: return u"System.Double";
        case 0x02000171: return u"System.IntPtr";
        case 0x0200020c: return u"System.UIntPtr";
        case string_core_type: return u"System.String";
        case object_core_type: return u"System.Object";
        case enum_base_type: return u"System.Enum";
        case value_type: return u"System.ValueType";
        case runtime_type_token: return u"System.RuntimeType";
        case flags_attr_type: return u"System.FlagsAttribute";
        case 0x02000081: return u"System.Decimal";
        case 0x0200007e: return u"System.DateTime";
        default: fail(5, "unsupported runtime type name");
        }
    }

    uint32_t core_cor_element_type(uint32_t type_id) const {
        if (const auto tag = caller_enum_tag(type_id)) return tag;
        switch (type_id) {
        case bool_type: return 2;
        case char_type: return 3;
        case 0x020001c4: return 4;
        case byte_type: return 5;
        case 0x0200016d: return 6;
        case 0x02000208: return 7;
        case int_type: return 8;
        case 0x02000209: return 9;
        case long_type: return 10;
        case ulong_type: return 11;
        case 0x020001c6: return 12;
        case double_type: return 13;
        case string_core_type: return 14;
        case 0x02000171: return 24;
        case 0x0200020c: return 25;
        case object_core_type: return 28;
        default: return 18; // ELEMENT_TYPE_CLASS
        }
    }

    uint32_t enum_table_flags(uint32_t id) const {
        if (id == iequatable_def_type) return 0x000c0030u; // Interface + GenericTypeDefinition
        if (id == iequatable_rt_type || id == icomparable_storage_type) return 0x000c0010u; // Interface + Constructed
        if (is_caller_enum_type(id)) return 0x00060000u; // ValueType
        if (id == runtime_type_token || id == object_core_type || id == string_core_type ||
            id == enum_base_type || id == value_type || id == flags_attr_type ||
            id == attribute_core_type || (id & 0x80000000u) || (id & 0x20000000u)) return 0u;
        return 0xffffffffu;
    }

    uint32_t enum_parent_table(uint32_t id) const {
        if (is_caller_enum_type(id)) return enum_base_type;
        if (id == flags_attr_type) return attribute_core_type;
        if (id == attribute_core_type || id == runtime_type_token || id == string_core_type ||
            id == value_type || (id & 0x20000000u)) return object_core_type;
        if (id == enum_base_type) return value_type;
        if (id == object_core_type) return 0;
        if (id & 0x80000000u) {
            if (caller_module) {
                const uint32_t td = id & 0x7fffffffu;
                const auto it = caller_module->classes.find(td);
                if (it != caller_module->classes.end() && it->second.value_type) return value_type;
            }
            return object_core_type;
        }
        return 0xffffffffu;
    }

    bool enum_can_cast(uint32_t src, uint32_t dst) const {
        if (src == dst) return true;
        if (dst == object_core_type) return true;
        if (dst == icomparable_storage_type &&
            (src == byte_type || src == 0x02000208u || src == 0x02000209u || src == ulong_type)) return true;
        if (dst == iequatable_rt_type) return false; // RuntimeType does not implement IEquatable<RuntimeType>
        if (dst == flags_attr_type) return src == flags_attr_type;
        if (dst == enum_base_type) return is_caller_enum_type(src);
        if (dst == value_type) {
            return is_caller_enum_type(src) || src == bool_type || src == char_type ||
                   src == 0x020001c4u || src == byte_type || src == 0x0200016du || src == 0x02000208u ||
                   src == int_type || src == 0x02000209u || src == long_type || src == ulong_type;
        }
        return false;
    }

    uint32_t enum_constrained_op(uint32_t caller_tok, uint32_t operand, uint32_t width) const {
        if (operand == 0x0a000986) return 0x06001f16u; // DontNegate::NegateIfNeeded
        if (caller_tok == 0x06001ed9 || caller_tok == 0x06001ede) {
            if (operand == 0x0a000135) {
                switch (width) {
                case 1: return 0x06000dbfu; // Byte::op_Equality
                case 2: return 0x06001609u; // Int16::op_Equality
                case 4: return 0x0600169bu; // Int32::op_Equality
                case 8: return 0x0600172du; // Int64::op_Equality
                default: break;
                }
            }
            return 0;
        }
        if (operand == 0x0a00013c) { // IComparable<TStorage>::CompareTo
            switch (width) {
            case 1: return 0x06000d7eu;
            case 2: return 0x0600274fu;
            case 4: return 0x060027e0u;
            case 8: return 0x06002871u;
            default: return 0;
            }
        }
        // INumberBase / IComparisonOperators / IBitwiseOperators / IEqualityOperators on TStorage
        switch (operand) {
        case 0x0a000134: // get_Zero
            return width == 1 ? 0x06000dd2u : width == 2 ? 0x060027a3u :
                   width == 4 ? 0x06002834u : width == 8 ? 0x060028c5u : 0u;
        case 0x0a000135: // op_Equality
            return width == 1 ? 0x06000dbfu : width == 2 ? 0x06002790u :
                   width == 4 ? 0x06002821u : width == 8 ? 0x060028b2u : 0u;
        case 0x0a000136: // op_LessThanOrEqual
            return width == 1 ? 0x06000db9u : width == 2 ? 0x0600278au :
                   width == 4 ? 0x0600281bu : width == 8 ? 0x060028acu : 0u;
        case 0x0a000137: // op_BitwiseAnd
            return width == 1 ? 0x06000db4u : width == 2 ? 0x06002785u :
                   width == 4 ? 0x06002816u : width == 8 ? 0x060028a7u : 0u;
        case 0x0a000138: // op_OnesComplement
            return width == 1 ? 0x06000db7u : width == 2 ? 0x06002788u :
                   width == 4 ? 0x06002819u : width == 8 ? 0x060028aau : 0u;
        default: return 0;
        }
    }

    Word enum_static_field(const Method& caller, const Instruction& ins, uint32_t depth, uint32_t width) {
        auto& data = pool();
        const auto op = ins.operand;
        if (op == 0x04000554) return wide(0); // IntPtr.Zero
        if (op == 0x04000608) return number(0); // SR.s_usingResourceKeys = false
        if (op == 0x04000324) return object(object_core_type); // RuntimeType.ObjectType
        if (op == 0x04000323) return object(value_type); // RuntimeType.ValueType
        if (op == 0x040015dc) { // CastCache.s_table (empty zeroed table -> TryGet returns Maybe)
            return {Role::IntArray, 1, enum_cast_cache_id, 32, 4};
        }
        if (op == 0x0a00012c) { // <>c__62<TStorage>.<>9__62_0
            const auto it = data.hex_delegates.find(width);
            return it == data.hex_delegates.end() ? Word{Role::Null} : it->second;
        }
        auto run_cctor = [&](uint32_t cctor_tok, uint32_t cctor_width) {
            if (depth <= 1) fail(7, "enum static initializer depth");
            const auto& cctor = definition(graph.image_, cctor_tok);
            Arguments args{};
            if (observer) observer(graph.image_, caller, ins, cctor, "enter");
            const auto res = run(cctor, args, depth - 1, cctor_width);
            method = caller.token;
            offset = ins.il;
            require(res.role == Role::Empty);
            if (observer) observer(graph.image_, caller, ins, cctor, "return");
        };
        if (op == 0x0400025c) { // Enum.s_underlyingTypes
            if (data.underlying_types.role == Role::Empty) run_cctor(0x0600053au, 2);
            require(data.underlying_types.role == Role::TypeArray);
            return data.underlying_types;
        }
        if (op == 0x04001800) { // PseudoCustomAttribute.s_pca
            if (data.pseudo_ca_set.role == Role::Empty) run_cctor(0x060086deu, 2);
            require(data.pseudo_ca_set.role == Role::HashSetObj);
            return data.pseudo_ca_set;
        }
        if (op == 0x0a001f93) { // EqualityComparer<RuntimeType>.<Default>k__BackingField
            if (data.eq_comparer_rt.role == Role::Empty) run_cctor(0x0600a2c7u, 2);
            require(data.eq_comparer_rt.role == Role::EqComparer);
            return data.eq_comparer_rt;
        }
        if (op == 0x0a00012d) { // <>c__62<TStorage>.<>9
            if (!data.hex_closures.count(width)) run_cctor(0x06000545u, width);
            return data.hex_closures.at(width);
        }
        if (op == 0x0a001f7a) { // ArraySortHelper<TStorage, string>.s_defaultArraySortHelper
            if (!data.sort_helpers.count(width)) run_cctor(0x0600a2a4u, width);
            return data.sort_helpers.at(width);
        }
        return {};
    }

    bool enum_set_static_field(uint32_t op, Word v, uint32_t width) {
        auto& data = pool();
        switch (op) {
        case 0x0400025c:
            require(v.role == Role::TypeArray);
            data.underlying_types = v;
            return true;
        case 0x04001800:
            require(v.role == Role::HashSetObj);
            data.pseudo_ca_set = v;
            return true;
        case 0x0a001f93:
            require(v.role == Role::EqComparer);
            data.eq_comparer_rt = v;
            return true;
        case 0x0a000149:
            require(v.role == Role::HexClosure);
            data.hex_closures[width] = v;
            return true;
        case 0x0a00012c:
            require(v.role == Role::HexDelegate);
            data.hex_delegates[width] = v;
            return true;
        case 0x0a001f7a:
            require(v.role == Role::SortHelper);
            data.sort_helpers[width] = v;
            return true;
        default: return false;
        }
    }

    bool enum_field_read(Word owner, uint32_t token, bool byref, Word& out) {
        auto& data = pool();
        const auto v = value(owner);
        switch (v.role) {
        case Role::EnumData:
            require(method == 0x06008114 && token == 0x040015f7 && byref);
            out = {Role::EnumAddress, 1, v.id, v.count};
            return true;
        case Role::Type:
            if (token == 0x04000321) { // RuntimeType.m_cache
                auto& handle = data.type_gc_handles[v.id];
                out = byref ? Word{Role::TypeCacheFieldAddr, 1, v.id} : wide(handle);
                return true;
            }
            if (token == 0x04000322) { // RuntimeType.m_handle
                out = table(v.id);
                return true;
            }
            return false;
        case Role::RuntimeTypeCache: {
            auto& cache = data.type_caches.at(v.id);
            if (token == 0x04000349) { // m_genericCache
                out = byref ? Word{Role::GenericCacheAddr, 1, v.id} : cache.generic_cache;
                return true;
            }
            if (token == 0x04000336) { out = object(cache.runtime_type); return true; }
            if (token == 0x0400033c) { // m_toString
                if (byref) out = {Role::TypeCacheNameAddr, 1, v.id};
                else out = cache.to_string ? text_value(cache.to_string) : Word{Role::Null};
                return true;
            }
            if (token == 0x0400033e) { out = number(cache.is_global); return true; }
            return false;
        }
        case Role::RuntimeModule:
            if (token == 0x0400182d) { // m_runtimeType
                const auto it = data.module_runtime_types.find(v.id);
                out = it == data.module_runtime_types.end() ? Word{Role::Null} : object(it->second);
                return true;
            }
            if (token == 0x0400182f) { out = wide(v.id); return true; } // m_pData
            return false;
        case Role::ModuleHandle:
            if (token == 0x04000310) { out = {Role::RuntimeModule, v.id, v.id}; return true; }
            return false;
        case Role::EnumInfoObj: {
            const auto& info = data.enum_infos.at(v.id);
            if (token == 0x0a00012b || token == 0x0a000142) { out = number(info.has_flags); return true; }
            if (token == 0x0a00010a || token == 0x0a000144) { out = info.names; return true; }
            if (token == 0x0a00010c || token == 0x0a000143) { out = info.values; return true; }
            if (token == 0x0a00010b || token == 0x0a000145) { out = number(info.sequential); return true; }
            return false;
        }
        case Role::HashSetObj: {
            const auto& hs = data.hash_sets.at(v.id);
            if (token == 0x0a002011) { out = hs.buckets; return true; }
            if (token == 0x0a00200e) { out = hs.entries; return true; }
            if (token == 0x0a002006) { out = hs.comparer; return true; }
            if (token == 0x0a00200d) { out = number(static_cast<uint32_t>(hs.count)); return true; }
            if (token == 0x0a002012) { out = number(static_cast<uint32_t>(hs.free_list)); return true; }
            if (token == 0x0a002013) { out = number(static_cast<uint32_t>(hs.free_count)); return true; }
            if (token == 0x0a002014) { out = wide(hs.fast_mod); return true; }
            if (token == 0x0a00201f) { out = number(static_cast<uint32_t>(hs.version)); return true; }
            return false;
        }
        case Role::HashEntryAddr: {
            const auto& entry = data.hash_entry_arrays.at(v.id).at(static_cast<size_t>(v.bits));
            if (token == 0x0a00201a) { out = number(static_cast<uint32_t>(entry.hash_code)); return true; }
            if (token == 0x0a002015) { out = number(static_cast<uint32_t>(entry.next)); return true; }
            if (token == 0x0a002016) { out = entry.value; return true; }
            return false;
        }
        case Role::MetadataImport:
            if (token == 0x0400178e) { out = wide(v.id); return true; }
            return false;
        case Role::MetadataEnum: {
            require(v.id < meta_enum_count);
            auto& me = meta_enums[v.id];
            if (token == 0x0400178a) { out = number(static_cast<uint32_t>(me.length)); return true; }
            if (token == 0x0400178b) {
                require(byref);
                out = {Role::MetaSmallBuf, 0, v.id, 16, 4};
                return true;
            }
            if (token == 0x0400178c) { out = byref ? address(me.large) : me.large; return true; }
            return false;
        }
        case Role::MetaSmallBuf:
            if (token == 0x0400178d && byref) {
                out = {Role::MetaSmallBuf, 0, v.id, 16, 4};
                return true;
            }
            return false;
        case Role::MetadataToken:
            if (token == 0x04001789) { out = number(static_cast<uint32_t>(v.bits)); return true; }
            return false;
        case Role::CustomAttrRec:
            if (token == 0x040017d8) {
                if (byref) {
                    require(owner.role == Role::Slot && owner.slot);
                    out = {Role::CustomAttrCtorAddr, 0, 0, 0, 1, owner.slot};
                } else out = {Role::MetadataToken, v.id};
                return true;
            }
            if (token == 0x040017d7) {
                require(byref && owner.role == Role::Slot && owner.slot);
                out = {Role::CustomAttrBlobAddr, 0, 0, 0, 1, owner.slot};
                return true;
            }
            return false;
        case Role::CustomAttrCtorAddr:
            if (token == 0x04001789 && byref) { out = v; return true; }
            return false;
        case Role::ConstArray:
            if (token == 0x04001787) { out = number(v.count); return true; }
            if (token == 0x04001788) {
                out = byref ? Word{Role::ConstArrayPtr, 0, static_cast<uint32_t>(v.bits), v.count} : wide(v.bits);
                return true;
            }
            return false;
        case Role::ListBuilder:
            if (token == 0x0a000197) { out = number(v.count); return true; }
            return false;
        case Role::ValueBuilder:
            if (token == 0x04001164) { out = vsb_array; return true; }
            if (token == 0x04001165) { out = byref ? address(vsb_span) : vsb_span; return true; }
            if (token == 0x04001166) { out = number(vsb_pos); return true; }
            return false;
        case Role::Span:
            if (token == 0x0a0001fa || token == 0x0a0001fc || token == 0x0a000011 ||
                token == 0x0a00002b || token == 0x0a000443 || token == 0x0a000763 ||
                token == 0x0a000068 || token == 0x0a0001fd || token == 0x0a000166) {
                out = number(v.count);
                return true;
            }
            return false;
        case Role::Pointer:
            if (v.id == enum_cast_cache_id) {
                // CastCacheEntry fields (_version, _source, _targetAndResult) and RawData.Data read from zeroed table -> 0.
                if (token == 0x040015f7 && byref) { out = v; return true; }
                if (token == 0x0400164d) { out = byref ? v : number(0); return true; }
                if (token == 0x0400164e || token == 0x0400164f) { out = byref ? v : wide(0); return true; }
                if (token == 0x04000e58) { out = number(0); return true; }
                if (token == 0x04000e59) { out = wide(0); return true; }
            }
            return false;
        default: return false;
        }
    }

    bool enum_field_write(Word owner, uint32_t token, Word v) {
        auto& data = pool();
        if (owner.role == Role::EnumError) {
            if (token == 0x040002a3 && v.role == Role::String && v.id) enum_result.message = v.id;
            else if (token == 0x040003b1 && (v.role == Role::String || v.role == Role::Null))
                enum_result.parameter = v.role == Role::String ? v.id : 0;
            else if (token == 0x040002af) enum_result.hresult = u32(v);
            else require(token == 0x040002ae && v.role == Role::I4);
            return true;
        }
        if (owner.role == Role::RuntimeTypeCache) {
            auto& cache = data.type_caches.at(owner.id);
            if (token == 0x04000338) return true; // m_typeCode
            if (token == 0x04000336) { require(v.role == Role::Type); cache.runtime_type = v.id; return true; }
            if (token == 0x0400033e) { cache.is_global = u32(v) != 0; return true; }
            return false;
        }
        if (owner.role == Role::RuntimeModule && token == 0x0400182d) {
            require(v.role == Role::Type);
            data.module_runtime_types[owner.id] = v.id;
            return true;
        }
        if (owner.role == Role::EnumInfoObj) {
            auto& info = data.enum_infos.at(owner.id);
            if (token == 0x0a000142) { info.has_flags = u32(v) != 0; return true; }
            if (token == 0x0a000143) { require(v.role == Role::EnumValues); info.values = v; return true; }
            if (token == 0x0a000144) { require(v.role == Role::EnumNames || v.role == Role::Null); info.names = v; return true; }
            if (token == 0x0a000145) { info.sequential = u32(v) != 0; return true; }
            return false;
        }
        if (owner.role == Role::HashSetObj) {
            auto& hs = data.hash_sets.at(owner.id);
            if (token == 0x0a002011) { hs.buckets = v; return true; }
            if (token == 0x0a00200e) { hs.entries = v; return true; }
            if (token == 0x0a002006) { hs.comparer = v; return true; }
            if (token == 0x0a00200d) { hs.count = static_cast<int32_t>(u32(v)); return true; }
            if (token == 0x0a002012) { hs.free_list = static_cast<int32_t>(u32(v)); return true; }
            if (token == 0x0a002013) { hs.free_count = static_cast<int32_t>(u32(v)); return true; }
            if (token == 0x0a002014) { hs.fast_mod = v.bits; return true; }
            if (token == 0x0a00201f) { hs.version = static_cast<int32_t>(u32(v)); return true; }
            return false;
        }
        if (owner.role == Role::HashEntryAddr) {
            auto& entry = data.hash_entry_arrays.at(owner.id).at(static_cast<size_t>(owner.bits));
            if (token == 0x0a00201a) { entry.hash_code = static_cast<int32_t>(u32(v)); return true; }
            if (token == 0x0a002015) { entry.next = static_cast<int32_t>(u32(v)); return true; }
            if (token == 0x0a002016) { entry.value = v; return true; }
            return false;
        }
        if (owner.role == Role::Slot && owner.slot) {
            auto& target = *owner.slot;
            if (target.role == Role::ValueBuilder ||
                (method == 0x06004bfe && (token >= 0x04001164 && token <= 0x04001166))) {
                target = {Role::ValueBuilder, 1, 1};
                if (token == 0x04001164) { vsb_array = v; return true; }
                if (token == 0x04001165) { vsb_span = v; return true; }
                if (token == 0x04001166) { vsb_pos = u32(v); return true; }
                return false;
            }
            if (token == 0x0400178a && target.role == Role::MetadataEnum) {
                meta_enums.at(target.id).length = static_cast<int32_t>(u32(v));
                return true;
            }
            if (token == 0x04001789) { // MetadataToken.Value
                target = {Role::MetadataToken, u32(v)};
                return true;
            }
            if (token == 0x0400178e) { // MetadataImport.m_metadataImport2
                target = {Role::MetadataImport, v.bits, static_cast<uint32_t>(v.bits)};
                return true;
            }
            if (token == 0x04000310) { // ModuleHandle.m_ptr
                require(v.role == Role::RuntimeModule);
                target = {Role::ModuleHandle, v.id, v.id};
                return true;
            }
            if (token == 0x04001708) { // QCallTypeHandle._ptr
                if (target.role == Role::Empty) target = {Role::QCallType};
                return true;
            }
            if (token == 0x04001709) { // QCallTypeHandle._handle
                require(v.role == Role::Table || (v.role == Role::I8 && !v.bits));
                target = {Role::QCallType, v.bits, v.id};
                return true;
            }
            if (token == 0x04001704) { // QCallModule._ptr
                if (target.role == Role::Empty) target = {Role::QCallModule};
                return true;
            }
            if (token == 0x04001705) { // QCallModule._module
                target = {Role::QCallModule, v.bits, static_cast<uint32_t>(v.bits)};
                return true;
            }
            if (token == 0x040016ff) { // StringHandleOnStack._ptr
                require(v.role == Role::SlotPointer && v.slot);
                target = v;
                target.role = Role::StringStackHandle;
                return true;
            }
        }
        return false;
    }

    Word enum_instance(uint32_t ctor, uint32_t width) {
        auto& data = pool();
        switch (ctor) {
        case 0x06001310: return {Role::EnumError, 1}; // FormatException
        case 0x06000c95: case 0x06000c97: return {Role::EnumError, 2}; // ArgumentNullException
        case 0x06000c87: case 0x06000c8a: return {Role::EnumError, 3}; // ArgumentException
        case 0x060008ff: { // RuntimeTypeCache
            const auto id = ++data.next_handle;
            data.type_caches[id] = {};
            return {Role::RuntimeTypeCache, id, id};
        }
        case 0x06000543: { // EnumInfo<TStorage>
            const auto id = ++data.next_handle;
            data.enum_infos[id] = {};
            return {Role::EnumInfoObj, id, id};
        }
        case 0x06000546: return {Role::HexClosure, width, width};
        case 0x0600a3a7: { // HashSet<RuntimeType>
            const auto id = ++data.next_handle;
            data.hash_sets[id] = {};
            return {Role::HashSetObj, id, id};
        }
        case 0x0600a2e1: return {Role::EqComparer, 1, 1};
        default: return {};
        }
    }

    bool enum_service(uint32_t target, uint32_t member, Arguments& args, uint32_t width, Word& out) {
        auto& data = pool();
        const auto a = args[0], b = args[1], c = args[2], d = args[3];
        switch (target) {
        case 0x06001f56: // SR.GetResourceString(string)
            require(a.role == Role::String && a.id);
            out = text_value(strings.create(linked_resource(graph.image_, strings.text(a.id))));
            return true;
        case 0x06008159: // MethodTable.GetPrimitiveCorElementType
            require(a.role == Role::Table);
            out = number(core_cor_element_type(a.id));
            return true;
        case 0x06008110: // RuntimeHelpers.IsBitwiseEquatable<T>
            out = number(1);
            return true;
        case 0x060078a1: case 0x06004f37: case 0x0600513f: case 0x0600531f:
            out = number(0);
            return true;
        case 0x06008380: // Unsafe.AsRef<T>(in T)
            out = a;
            return true;
        case 0x0600837c: // Unsafe.AddByteOffset<T>(ref T, nint)
            out = a.id == enum_cast_cache_id ? a : move(a, b.bits);
            return true;
        case 0x0600073b: { // RuntimeTypeHandle.GetGCHandle(QCallTypeHandle, GCHandleType)
            require(a.role == Role::QCallType && a.id);
            const auto handle = ++data.next_handle;
            data.gc_handles[handle] = {Role::Null};
            out = wide(handle);
            return true;
        }
        case 0x0600073d: // RuntimeTypeHandle.FreeGCHandle
            out = wide(0);
            return true;
        case 0x06007aac: { // GCHandle.InternalCompareExchange(IntPtr, object, object)
            auto& slot_val = data.gc_handles.at(a.bits);
            const auto prev = slot_val;
            if (prev.role == c.role && prev.bits == c.bits && prev.id == c.id) slot_val = b;
            out = prev;
            return true;
        }
        case 0x06003dfe: { // Interlocked.CompareExchange(ref long, long, long)
            if (a.role == Role::TypeCacheFieldAddr) {
                auto& current = data.type_gc_handles[a.id];
                const auto prev = current;
                if (prev == c.bits) current = b.bits;
                out = wide(prev);
                return true;
            }
            require(a.role == Role::Slot && a.slot);
            const auto prev = *a.slot;
            if (prev.bits == c.bits) *a.slot = b;
            out = prev;
            return true;
        }
        case 0x06000724: { // RuntimeTypeHandle.GetModuleIfExists(RuntimeType)
            require(a.role == Role::Type);
            const uint32_t mod_id = (a.id & 0x80000000u) ? 1u : 2u;
            out = {Role::RuntimeModule, mod_id, mod_id};
            return true;
        }
        case 0x06000727: // RuntimeTypeHandle.GetAttributes(RuntimeType)
            require(a.role == Role::Type);
            out = number(0);
            return true;
        case 0x0600080f: { // ModuleHandle.GetModuleType(QCallModule, ObjectHandleOnStack)
            require(a.role == Role::QCallModule && b.role == Role::StackHandle && b.slot);
            *b.slot = object(a.id == 1 ? caller_module_global_type : core_module_global_type);
            out = {};
            return true;
        }
        case 0x06000728: // RuntimeTypeHandle.GetElementTypeHandle(IntPtr)
            out = wide(0); // Enum / RuntimeType / primitives have no element type.
            return true;
        case 0x0600072c: // RuntimeTypeHandle.GetToken(RuntimeType)
            require(a.role == Role::Type);
            out = number(a.id & 0x7fffffffu);
            return true;
        case 0x06000762: // RuntimeTypeHandle.IsGenericVariable
            out = number(0);
            return true;
        case 0x0600076c: { // RuntimeTypeHandle.IsEquivalentTo(QCallTypeHandle, QCallTypeHandle)
            require(a.role == Role::QCallType && b.role == Role::QCallType);
            out = number(a.id == b.id ? 1u : 0u);
            return true;
        }
        case 0x06008177: { // TypeHandle.CanCastTo_NoCacheLookup(IntPtr, IntPtr)
            require(a.role == Role::Table && b.role == Role::Table);
            out = number(enum_can_cast(a.id, b.id) ? 1u : 0u);
            return true;
        }
        case 0x06000752: { // RuntimeTypeHandle.GetInstantiation(QCallTypeHandle, ObjectHandleOnStack, BOOL)
            require(a.role == Role::QCallType && b.role == Role::StackHandle && b.slot);
            const auto arr_id = ++data.next_handle;
            data.type_arrays[arr_id].assign(a.id == iequatable_def_type ? 1u : 0u, object(object_core_type));
            *b.slot = {Role::TypeArray, arr_id, arr_id, static_cast<uint32_t>(data.type_arrays[arr_id].size())};
            out = {};
            return true;
        }
        case 0x06000755: { // RuntimeTypeHandle.Instantiate(QCallTypeHandle, IntPtr*, int, ObjectHandleOnStack)
            require(a.role == Role::QCallType && a.id == iequatable_def_type && u32(c) == 1 &&
                    d.role == Role::StackHandle && d.slot);
            *d.slot = object(iequatable_rt_type);
            out = {};
            return true;
        }
        case 0x06000714: { // RuntimeTypeHandle.CreateInstanceForAnotherGenericParameter(QCallTypeHandle, IntPtr*, int, ObjectHandleOnStack)
            require(a.role == Role::QCallType && d.role == Role::StackHandle && d.slot);
            if (a.id == generic_sort_helper_type) {
                *d.slot = {Role::SortHelper, width, width};
            } else if (a.id == obj_eq_comparer_type) {
                *d.slot = {Role::EqComparer, 1, 1};
            } else fail(5, "unsupported generic parameter instantiation");
            out = {};
            return true;
        }
        case 0x060004ce: { // Enum.GetEnumValuesAndNames(QCallTypeHandle, ObjectHandleOnStack values, ObjectHandleOnStack names, BOOL getNames)
            require(caller_module != nullptr && a.role == Role::QCallType &&
                    b.role == Role::StackHandle && b.slot && c.role == Role::StackHandle && c.slot);
            const uint32_t td = a.id & 0x7fffffffu;
            const auto tag = enum_storage_tag(*caller_module, td);
            require((a.id & 0x80000000u) && tag >= 4 && tag <= 11);
            const uint32_t elem_w = 1u << ((tag - 4u) / 2u);
            const auto& t = caller_module->tables;
            const uint32_t rid = td & 0xffffffu;
            const uint32_t first = t.get(2, rid, 4) + 1;
            const uint32_t limit_row = rid == t.count(2) ? t.count(4) + 1 : t.get(2, rid + 1, 4);
            const uint32_t count = limit_row > first ? limit_row - first : 0u;
            require(count <= 65536u);
            std::map<uint32_t, std::pair<size_t, size_t>> const_blobs;
            for (uint32_t r = 1; r <= t.count(11); ++r) {
                const auto parent = t.get(11, r, 1);
                const auto fld = parent >> 2;
                if ((parent & 3u) == 0 && fld >= first && fld < limit_row) {
                    const auto blob = t.blob(t.get(11, r, 2));
                    require(t.get(11, r, 0) == tag && blob.size == elem_w);
                    const_blobs.emplace(fld, std::pair<size_t, size_t>{blob.offset, blob.size});
                }
            }
            const uint32_t val_id = enum_array_base + (++data.next_handle);
            require(val_id <= enum_array_limit);
            auto& raw_vals = data.enum_value_arrays[val_id];
            raw_vals.reserve(size_t{count} * elem_w);
            const bool get_names = u32(d) != 0;
            uint32_t nam_id = 0;
            std::vector<uint32_t>* names_vec = nullptr;
            if (get_names) {
                nam_id = enum_name_base + (++data.next_handle);
                require(nam_id <= enum_name_limit);
                names_vec = &data.enum_name_arrays[nam_id];
                names_vec->reserve(count);
            }
            for (uint32_t fld = first; fld < limit_row; ++fld) {
                const auto [off, sz] = const_blobs.at(fld);
                (void)sz;
                for (uint32_t k = 0; k < elem_w; ++k)
                    raw_vals.push_back(caller_module->image.bytes.at(off + k));
                if (names_vec) {
                    const auto name = decode_utf8_name(t.string(t.get(4, fld, 1)));
                    const auto sid = enum_intern && *enum_intern ? (*enum_intern)(td, name) : strings.create(name);
                    names_vec->push_back(sid);
                }
            }
            *b.slot = {Role::EnumValues, 1, val_id, count, elem_w};
            if (get_names) *c.slot = {Role::EnumNames, 1, nam_id, count, 4};
            out = {};
            return true;
        }
        case 0x060084c2: // MetadataImport.GetMetadataImport(RuntimeModule)
            require(a.role == Role::RuntimeModule);
            out = wide(a.id);
            return true;
        case 0x060084fa: { // MetadataImport.<Enum>g____PInvoke|8_0(scope, type, parent, int* len, int* small, ObjectHandleOnStack large)
            require(caller_module != nullptr && a.bits == 1 && u32(b) == 0x0c000000u &&
                    d.role == Role::Slot && d.slot && args[4].role == Role::MetaSmallBuf &&
                    args[5].role == Role::StackHandle && args[5].slot);
            const uint32_t rid = u32(c) & 0xffffffu;
            const auto& t = caller_module->tables;
            std::vector<int32_t> tokens;
            for (uint32_t r = 1; r <= t.count(12); ++r) {
                if (t.get(12, r, 0) == ((rid << 5) | 3u))
                    tokens.push_back(static_cast<int32_t>(0x0c000000u | r));
            }
            const auto cnt = static_cast<uint32_t>(tokens.size());
            if (cnt <= 16u) {
                auto& buf = meta_small.at(args[4].id);
                for (uint32_t i = 0; i < cnt; ++i) buf[i] = tokens[i];
            } else {
                const auto arr_id = hash_buckets_base + (++data.next_handle);
                require(arr_id <= hash_buckets_limit);
                data.int_arrays[arr_id] = std::move(tokens);
                *args[5].slot = {Role::HashBuckets, arr_id, arr_id, cnt};
            }
            *d.slot = number(cnt);
            out = {};
            return true;
        }
        case 0x060084ea: { // MetadataImport.GetCustomAttributeProps(scope, caToken, out int tkCtor, out ConstArray blob)
            require(caller_module != nullptr && a.bits == 1 && (u32(b) >> 24) == 12 &&
                    c.role == Role::CustomAttrCtorAddr && c.slot &&
                    d.role == Role::CustomAttrBlobAddr && d.slot);
            const auto& t = caller_module->tables;
            const uint32_t r = u32(b) & 0xffffffu;
            require(r && r <= t.count(12));
            const auto coded = t.get(12, r, 1);
            const uint32_t tk_ctor = (coded & 7u) == 3 ? (0x0a000000u | (coded >> 3)) :
                                     (coded & 7u) == 2 ? (0x06000000u | (coded >> 3)) : 0u;
            require(tk_ctor != 0);
            const auto blob = t.blob(t.get(12, r, 2));
            c.slot->id = tk_ctor;
            c.slot->bits = blob.offset;
            c.slot->count = static_cast<uint32_t>(blob.size);
            out = number(0); // S_OK
            return true;
        }
        case 0x060084db: { // MetadataImport.GetParentToken(scope, tk, out int parent)
            require(caller_module != nullptr && a.bits == 1 && c.role == Role::Slot && c.slot);
            const auto& t = caller_module->tables;
            const uint32_t tk = u32(b);
            uint32_t parent_tok = 0;
            if (tk >> 24 == 10) {
                const auto p = t.get(10, tk & 0xffffffu, 0);
                if ((p & 7u) == 1) parent_tok = 0x01000000u | (p >> 3);
                else if ((p & 7u) == 0) parent_tok = 0x02000000u | (p >> 3);
                else if ((p & 7u) == 4) parent_tok = 0x1b000000u | (p >> 3);
            } else if (tk >> 24 == 6) {
                const auto it = caller_module->owners.find(tk);
                if (it != caller_module->owners.end()) parent_tok = it->second;
            }
            require(parent_tok != 0);
            *c.slot = number(parent_tok);
            out = number(0);
            return true;
        }
        case 0x060084e8: { // MetadataImport.GetMemberRefProps(scope, tk, out ConstArray sig)
            require(caller_module != nullptr && a.bits == 1 && (u32(b) >> 24) == 10 &&
                    c.role == Role::Slot && c.slot);
            const auto blob = caller_module->tables.blob(caller_module->tables.get(10, u32(b) & 0xffffffu, 2));
            *c.slot = {Role::ConstArray, blob.offset, 1, static_cast<uint32_t>(blob.size)};
            out = number(0);
            return true;
        }
        case 0x060084e4: { // MetadataImport.GetSigOfMethodDef(scope, tk, out ConstArray sig)
            require(caller_module != nullptr && a.bits == 1 && (u32(b) >> 24) == 6 &&
                    c.role == Role::Slot && c.slot);
            const auto blob = caller_module->tables.blob(caller_module->tables.get(6, u32(b) & 0xffffffu, 4));
            *c.slot = {Role::ConstArray, blob.offset, 1, static_cast<uint32_t>(blob.size)};
            out = number(0);
            return true;
        }
        case 0x060084f6: { // MetadataImport.IsValidToken(scope, tk)
            require(caller_module != nullptr && a.bits == 1);
            const uint32_t tk = u32(b);
            const uint32_t tbl = tk >> 24;
            const uint32_t rid = tk & 0xffffffu;
            const bool ok = (tbl == 1 || tbl == 2 || tbl == 6 || tbl == 10 || tbl == 0x1b) &&
                            rid && rid <= caller_module->tables.count(tbl);
            out = number(ok ? 1u : 0u);
            return true;
        }
        case 0x06000805: { // ModuleHandle.ResolveType(QCallModule, int tk, ..., ObjectHandleOnStack out)
            require(caller_module != nullptr && a.role == Role::QCallModule && a.id == 1 &&
                    args[6].role == Role::StackHandle && args[6].slot);
            const uint32_t tk = u32(b);
            uint32_t resolved = 0;
            if (tk >> 24 == 2) {
                resolved = tk | 0x80000000u;
            } else if (tk >> 24 == 1) {
                const uint32_t rid = tk & 0xffffffu;
                if (bcl::net10::is_runtime_ref(caller_module->tables, rid, caller_module->image.bytes,
                                               "System", "FlagsAttribute"))
                    resolved = flags_attr_type;
                else resolved = 0x20000000u | rid; // Opaque non-Flags external attribute TypeRef.
            } else if (tk >> 24 == 0x1b) {
                resolved = 0x20000000u | (tk & 0xffffffu);
            }
            require(resolved != 0);
            *args[6].slot = object(resolved);
            out = {};
            return true;
        }
        case 0x0600078f: // RuntimeMethodHandle.IsCAVisibleFromDecoratedType
            require(a.role == Role::QCallType);
            out = number(a.id == flags_attr_type ? 1u : 0u);
            return true;
        case 0x06000748: { // RuntimeTypeHandle.ConstructName(QCallTypeHandle, flags, StringHandleOnStack)
            require(a.role == Role::QCallType && c.role == Role::StringStackHandle && c.slot);
            *c.slot = text_value(strings.create(format_type_name(a.id)));
            out = {};
            return true;
        }
        case 0x06000909: // not used
            return false;
        case 0x06008108: { // RuntimeHelpers.GetHashCode(object)
            if (a.role == Role::Type) {
                auto& h = data.type_hashes[a.id];
                if (!h) h = (++data.next_handle) * 2654435761u | 1u;
                out = number(h);
                return true;
            }
            return false;
        }
        default:
            (void)member;
            return false;
        }
    }

    // Handle enum-specific newarr, ldelem, ldelema, stelem, ldlen, ldobj, stobj, initobj, box, unbox.any.
    bool enum_array_create(uint32_t operand, uint32_t length, Word& out) {
        auto& data = pool();
        if (operand == runtime_type_token || operand == 0x020000cb) { // RuntimeType[] or Type[]
            require(length <= 64);
            const auto id = ++data.next_handle;
            data.type_arrays[id].assign(length, Word{Role::Null});
            out = {Role::TypeArray, id, id, length};
            return true;
        }
        if (operand == 0x1b0008bd) { // HashSet<RuntimeType>.Entry[]
            require(length <= 256);
            const auto id = ++data.next_handle;
            data.hash_entry_arrays[id].assign(length, {});
            out = {Role::HashEntries, id, id, length};
            return true;
        }
        if (operand == int_type && method == 0x0600a3d5) { // HashSet<RuntimeType>._buckets (int[])
            require(length <= 256);
            const auto id = hash_buckets_base + (++data.next_handle);
            require(id <= hash_buckets_limit);
            data.int_arrays[id].assign(length, 0);
            out = {Role::HashBuckets, id, id, length};
            return true;
        }
        return false;
    }

    bool enum_is_instance(Word v, uint32_t type, bool& matched) const {
        if (v.role == Role::RuntimeTypeCache && type == 0x020000b9u) {
            matched = true;
            return true;
        }
        if (v.role == Role::String && type == string_core_type) {
            matched = true;
            return true;
        }
        if (v.role == Role::EnumBox && type == enum_base_type) {
            matched = is_caller_enum_type(v.id);
            return true;
        }
        if (v.role == Role::EnumBox && type == object_core_type) {
            matched = true;
            return true;
        }
        if (v.role == Role::EnumInfoObj && (type == generic_type_parameter || type == 0x1b000004)) {
            matched = true;
            return true;
        }
        if (v.role == Role::SortHelper && type == 0x1b000893) {
            matched = true;
            return true;
        }
        if (v.role == Role::EqComparer && (type == 0x1b000002 || type == 0x1b000461)) {
            matched = true;
            return true;
        }
        if (type == 0x020000c1 || type == 0x020008c4 || type == 0x02000ae1 ||
            type == 0x02000161 || type == 0x02000179 || type == 0x02000165) {
            // CompositeCacheEntry, TypeBuilder, NonRandomizedStringEqualityComparer,
            // ICustomFormatter, ISpanFormattable, IFormattable on RuntimeType/EnumInfo/Null -> false.
            if (v.role == Role::Type || v.role == Role::EnumInfoObj || v.role == Role::EqComparer ||
                v.role == Role::Null) {
                matched = false;
                return true;
            }
        }
        return false;
    }

    bool enum_finalize_pending_string(Word& ret) {
        if (ret.role == Role::String && ret.id == output_id &&
            (method == 0x060009b0 || method == 0x06000511)) {
            require(method == allocating_method && enum_string_written == pending.length() * 2u);
            allocating_method = 0;
            std::memcpy(pending.region(0, pending.length()), enum_string_buf.data(),
                        size_t{pending.length()} * 2);
            enum_string_buf.clear();
            enum_string_mask.clear();
            enum_string_written = 0;
            ret = text_value(pending.publish(strings));
            return true;
        }
        return false;
    }
