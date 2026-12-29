// Original .NET 10 CoreLib System.Array.Fill<T>(T[], T, Int32, Int32)
// verification and execution. Included by linked_list_item.cpp.
struct LinkedArrayFill::CoreGraph {
    enum Scope : uint16_t {
        ArrayType = 256,
        ObjectType,
        TypeClass,
        TypeInfo,
        RuntimeType,
        TypeHandleStruct,
        ValueType,
        GcType,
        SpanType,
        SpanHelpers,
        ThrowHelper,
        SrType,
        ArgNullType,
        ArgRangeType,
        ExArgEnum,
        ExResEnum,
        VectorType,
        HelpersType,
        UnsafeType,
        NativeHandleType,
        MethodTableType,
        AuxDataType,
        MemoryMarshalType,
        ScopeEnd
    };

    enum Role : uint8_t {
        FillRange,
        SpanCtor,
        SpanFill,
        SpanHelpersFill,
        FromHandle,
        IsValueType,
        RuntimeIsValueImpl,
        GetNativeHandle,
        TypeHandleCtor,
        IsTypeDesc,
        AsMethodTable,
        MtIsValueType,
        KeepAlive,
        ObjectGetType,
        GetRuntimeType,
        ExposedClass,
        TypeInequality,
        TypeEquality,
        // Exception helper IL methods executed on guard faults.
        ThrowNull,
        ThrowStart,
        ThrowCount,
        GetRangeEx,
        GetArgName,
        GetResStr,
        ManagedCount,
        // VM intrinsic / boundary services and unreachable checked targets.
        TypeIsValueVirtual = ManagedCount,
        IsSubclassOf,
        GetMethodTable,
        GetRuntimeTypeSlow,
        AsPointer,
        TypeEquals,
        ArrayDataRef,
        UnsafeAdd,
        HasRefs,
        VectorAccel,
        SrLookup,
        NullCtor,
        RangeCtor,
        RoleCount
    };

    enum FieldId : uint8_t {
        NoField,
        SpanReference,
        SpanLength,
        HandleType,
        RuntimeHandle,
        NativeAddr,
        TableFlags,
        TableAux,
        AuxExposedRaw
    };

    enum class Tag : uint8_t {
        Empty,
        Array,
        Element,
        I32,
        Native,
        Byref,
        SpanValue,
        SpanAddr,
        TypeHandleVal,
        TypeHandleAddr,
        TypeObject,
        NativeHandleVal,
        NativeHandleAddr,
        MethodTablePtr,
        AuxPtr,
        RawClassSlot,
        ClassPtr,
        Text,
        ErrorObj
    };

    struct Word {
        Tag tag = Tag::Empty;
        uint64_t value = 0;
        bool known = false;
    };

    struct Edge {
        Role target = RoleCount;
        FieldId field = NoField;
        uint32_t token_id = 0;
    };

    struct Body {
        Function fn;
        std::vector<Edge> edges;
        uint32_t skip_end = 0;  // For SpanHelpersFill: scalar entry PC after SIMD region.
    };

    struct SrGetter {
        Function fn;
        std::u16string key;
        std::u16string message;
    };

    const Image* image = nullptr;
    std::array<Body, RoleCount> bodies{};
    std::map<uint32_t, std::u16string> arg_names;
    std::map<uint32_t, SrGetter> res_getters;
    uint32_t runtime_type_owner = 0;
    size_t total_bytes = 0;

    static constexpr uint32_t id_element_type = 0x100u;
    static constexpr uint32_t id_expected_array = 0x200u;
    static constexpr uint32_t id_covariant_array = 0x204u;
    static constexpr uint32_t id_value_type = 0x300u;

    struct Rule {
        Scope owner;
        const char* name;
        uint16_t flags;
        uint16_t impl;
        Tag result;
        std::initializer_list<Tag> args;
        std::initializer_list<uint16_t> sig;
    };

    static const Rule& rule(Role role) {
        static const std::array<Rule, RoleCount> rules = {{
            // FillRange
            {ArrayType, "Fill", 0x0096, 0, Tag::Empty,
             {Tag::Array, Tag::Element, Tag::I32, Tag::I32},
             {0x10, 1, 4, 1, 0x1d, 0x1e, 0, 0x1e, 0, 8, 8}},
            // SpanCtor
            {SpanType, ".ctor", 0x1883, 0x0100, Tag::Empty,
             {Tag::SpanAddr, Tag::Byref, Tag::I32},
             {0x20, 2, 1, 0x10, 0x13, 0, 8}},
            // SpanFill
            {SpanType, "Fill", 0x0086, 0x0100, Tag::Empty,
             {Tag::SpanAddr, Tag::Element},
             {0x20, 1, 1, 0x13, 0}},
            // SpanHelpersFill
            {SpanHelpers, "Fill", 0x0096, 0, Tag::Empty,
             {Tag::Byref, Tag::Native, Tag::Element},
             {0x10, 1, 3, 1, 0x10, 0x1e, 0, 0x19, 0x1e, 0}},
            // FromHandle
            {TypeClass, "GetTypeFromHandle", 0x0096, 0, Tag::TypeObject,
             {Tag::TypeHandleVal},
             {0, 1, 0x12, TypeClass, 0x11, TypeHandleStruct}},
            // IsValueType
            {TypeClass, "get_IsValueType", 0x0886, 0, Tag::I32,
             {Tag::TypeObject},
             {0x20, 0, 2}},
            // RuntimeIsValueImpl
            {RuntimeType, "IsValueTypeImpl", 0x00c4, 0, Tag::I32,
             {Tag::TypeObject},
             {0x20, 0, 2}},
            // GetNativeHandle
            {RuntimeType, "GetNativeTypeHandle", 0x0083, 0, Tag::NativeHandleVal,
             {Tag::TypeObject},
             {0x20, 0, 0x11, NativeHandleType}},
            // TypeHandleCtor
            {NativeHandleType, ".ctor", 0x1886, 0x0100, Tag::Empty,
             {Tag::NativeHandleAddr, Tag::Native},
             {0x20, 1, 1, 0x0f, 1}},
            // IsTypeDesc
            {NativeHandleType, "get_IsTypeDesc", 0x0886, 0x0100, Tag::I32,
             {Tag::NativeHandleAddr},
             {0x20, 0, 2}},
            // AsMethodTable
            {NativeHandleType, "AsMethodTable", 0x0086, 0x0100, Tag::MethodTablePtr,
             {Tag::NativeHandleAddr},
             {0x20, 0, 0x0f, 0x11, MethodTableType}},
            // MtIsValueType
            {MethodTableType, "get_IsValueType", 0x0886, 0, Tag::I32,
             {Tag::MethodTablePtr},
             {0x20, 0, 2}},
            // KeepAlive
            {GcType, "KeepAlive", 0x0096, 0x0008, Tag::Empty,
             {Tag::TypeObject},
             {0, 1, 1, 0x1c}},
            // ObjectGetType
            {ObjectType, "GetType", 0x0086, 0, Tag::TypeObject,
             {Tag::Array},
             {0x20, 0, 0x12, TypeClass}},
            // GetRuntimeType
            {TypeHandleStruct, "GetRuntimeType", 0x0093, 0x0100, Tag::TypeObject,
             {Tag::MethodTablePtr},
             {0, 1, 0x12, RuntimeType, 0x0f, 0x11, MethodTableType}},
            // ExposedClass
            {AuxDataType, "get_ExposedClassObject", 0x0886, 0, Tag::TypeObject,
             {Tag::AuxPtr},
             {0x20, 0, 0x12, RuntimeType}},
            // TypeInequality
            {TypeClass, "op_Inequality", 0x0896, 0, Tag::I32,
             {Tag::TypeObject, Tag::TypeObject},
             {0, 2, 2, 0x12, TypeClass, 0x12, TypeClass}},
            // TypeEquality
            {TypeClass, "op_Equality", 0x0896, 0, Tag::I32,
             {Tag::TypeObject, Tag::TypeObject},
             {0, 2, 2, 0x12, TypeClass, 0x12, TypeClass}},
            // ThrowNull
            {ThrowHelper, "ThrowArgumentNullException", 0x0093, 0, Tag::Empty,
             {Tag::I32},
             {0, 1, 1, 0x11, ExArgEnum}},
            // ThrowStart
            {ThrowHelper, "ThrowStartIndexArgumentOutOfRange_ArgumentOutOfRange_IndexMustBeLessOrEqual",
             0x0093, 0, Tag::Empty, {}, {0, 0, 1}},
            // ThrowCount
            {ThrowHelper, "ThrowCountArgumentOutOfRange_ArgumentOutOfRange_Count",
             0x0093, 0, Tag::Empty, {}, {0, 0, 1}},
            // GetRangeEx
            {ThrowHelper, "GetArgumentOutOfRangeException", 0x0091, 0, Tag::ErrorObj,
             {Tag::I32, Tag::I32},
             {0, 2, 0x12, ArgRangeType, 0x11, ExArgEnum, 0x11, ExResEnum}},
            // GetArgName
            {ThrowHelper, "GetArgumentName", 0x0091, 0, Tag::Text,
             {Tag::I32},
             {0, 1, 0x0e, 0x11, ExArgEnum}},
            // GetResStr
            {ThrowHelper, "GetResourceString", 0x0091, 0, Tag::Text,
             {Tag::I32},
             {0, 1, 0x0e, 0x11, ExResEnum}},
            // TypeIsValueVirtual
            {TypeClass, "IsValueTypeImpl", 0x01c4, 0, Tag::I32,
             {Tag::TypeObject},
             {0x20, 0, 2}},
            // IsSubclassOf
            {TypeClass, "IsSubclassOf", 0x01c6, 0, Tag::I32,
             {Tag::TypeObject, Tag::TypeObject},
             {0x20, 1, 2, 0x12, TypeClass}},
            // GetMethodTable
            {HelpersType, "GetMethodTable", 0x0093, 0, Tag::MethodTablePtr,
             {Tag::Array},
             {0, 1, 0x0f, 0x11, MethodTableType, 0x1c}},
            // GetRuntimeTypeSlow
            {TypeHandleStruct, "GetRuntimeTypeFromHandleSlow", 0x0091, 0x0008, Tag::TypeObject,
             {Tag::MethodTablePtr},
             {0, 1, 0x12, RuntimeType, 0x18}},
            // AsPointer
            {UnsafeType, "AsPointer", 0x0096, 0x0100, Tag::ClassPtr,
             {Tag::RawClassSlot},
             {0x10, 1, 1, 0x0f, 1, 0x10, 0x1e, 0}},
            // TypeEquals
            {TypeClass, "Equals", 0x01c6, 0, Tag::I32,
             {Tag::TypeObject, Tag::TypeObject},
             {0x20, 1, 2, 0x12, TypeClass}},
            // ArrayDataRef
            {MemoryMarshalType, "GetArrayDataReference", 0x0096, 0, Tag::Byref,
             {Tag::Array},
             {0x10, 1, 1, 0x10, 0x1e, 0, 0x1d, 0x1e, 0}},
            // UnsafeAdd
            {UnsafeType, "Add", 0x0096, 0x0100, Tag::Byref,
             {Tag::Byref, Tag::Native},
             {0x10, 1, 2, 0x10, 0x1e, 0, 0x10, 0x1e, 0, 0x18}},
            // HasRefs
            {HelpersType, "IsReferenceOrContainsReferences", 0x0096, 0, Tag::I32,
             {},
             {0x10, 1, 0, 2}},
            // VectorAccel
            {VectorType, "get_IsHardwareAccelerated", 0x0896, 0, Tag::I32,
             {},
             {0, 0, 2}},
            // SrLookup
            {SrType, "GetResourceString", 0x0093, 0, Tag::Text,
             {Tag::Text},
             {0, 1, 0x0e, 0x0e}},
            // NullCtor
            {ArgNullType, ".ctor", 0x1886, 0, Tag::ErrorObj,
             {Tag::Text},
             {0x20, 1, 1, 0x0e}},
            // RangeCtor
            {ArgRangeType, ".ctor", 0x1886, 0, Tag::ErrorObj,
             {Tag::Text, Tag::Text},
             {0x20, 2, 1, 0x0e, 0x0e}},
        }};
        return rules.at(role);
    }

    struct Binder;
    struct Execution;

    CoreGraph(const Module& core, const Method& entry);
};

struct LinkedArrayFill::CoreGraph::Binder {
    CoreGraph& graph;
    const Module& core;
    const metadata::Tables& t;
    std::array<uint32_t, ScopeEnd - ArrayType> owners{};

    static void check(bool ok, const char* why) {
        require(ok, why);
    }

    uint32_t owner(Scope s) const { return owners.at(s - ArrayType); }

    std::vector<uint8_t> blob(uint32_t table, uint32_t row, uint32_t col) const {
        const auto range = t.blob(t.get(table, row, col));
        const auto* data = core.image.bytes.data() + range.offset;
        return {data, data + range.size};
    }

    std::vector<uint8_t> method_sig(const Method& m) const {
        const auto* data = core.image.bytes.data() + m.signature_offset;
        return {data, data + m.signature_size};
    }

    static uint32_t read_compressed(const std::vector<uint8_t>& raw, size_t& pos) {
        check(pos < raw.size(), "truncated CoreLib signature");
        const uint8_t first = raw[pos++];
        if ((first & 0x80u) == 0) return first;
        if ((first & 0xc0u) == 0x80u) {
            check(pos < raw.size(), "truncated CoreLib signature");
            return ((uint32_t{first & 0x3fu}) << 8) | raw[pos++];
        }
        check((first & 0xe0u) == 0xc0u && pos + 3 <= raw.size(), "invalid CoreLib signature integer");
        const uint32_t b1 = raw[pos++], b2 = raw[pos++], b3 = raw[pos++];
        return ((uint32_t{first & 0x1fu}) << 24) | (b1 << 16) | (b2 << 8) | b3;
    }

    bool system_type(uint32_t type, std::string_view name) const {
        const auto cls = core.classes.find(type);
        return cls != core.classes.end() && !cls->second.generic && !cls->second.enclosing &&
               t.string(t.get(2, type & mask, 2)) == "System" &&
               t.string(t.get(2, type & mask, 1)) == name;
    }

    bool sig_matches(const std::vector<uint8_t>& raw, std::initializer_list<uint16_t> spec) const {
        size_t pos = 0;
        for (const auto item : spec) {
            if (pos >= raw.size()) return false;
            if (item < ArrayType) {
                if (raw[pos++] != item) return false;
            } else {
                const auto expected = (owner(static_cast<Scope>(item)) & mask) << 2;
                if (read_compressed(raw, pos) != expected) return false;
            }
        }
        return pos == raw.size();
    }

    void resolve_types() {
        struct TypeSpecRule {
            const char* space;
            const char* name;
            bool generic;
        };
        constexpr const char* helpers = "System.Runtime.CompilerServices";
        constexpr std::array<TypeSpecRule, ScopeEnd - ArrayType> specs = {{
            {"System", "Array", false},
            {"System", "Object", false},
            {"System", "Type", false},
            {"System.Reflection", "TypeInfo", false},
            {"System", "RuntimeType", false},
            {"System", "RuntimeTypeHandle", false},
            {"System", "ValueType", false},
            {"System", "GC", false},
            {"System", "Span`1", true},
            {"System", "SpanHelpers", false},
            {"System", "ThrowHelper", false},
            {"System", "SR", false},
            {"System", "ArgumentNullException", false},
            {"System", "ArgumentOutOfRangeException", false},
            {"System", "ExceptionArgument", false},
            {"System", "ExceptionResource", false},
            {"System.Numerics", "Vector", false},
            {helpers, "RuntimeHelpers", false},
            {helpers, "Unsafe", false},
            {helpers, "TypeHandle", false},
            {helpers, "MethodTable", false},
            {helpers, "MethodTableAuxiliaryData", false},
            {"System.Runtime.InteropServices", "MemoryMarshal", false},
        }};
        for (const auto& entry : core.classes) {
            const auto row = entry.first & mask;
            const auto name = t.string(t.get(2, row, 1));
            const auto space = t.string(t.get(2, row, 2));
            for (size_t i = 0; i < specs.size(); ++i) {
                if (name != specs[i].name || space != specs[i].space) continue;
                const auto& cls = entry.second;
                check(!owners[i] && cls.generic == specs[i].generic && !cls.enclosing,
                      "unexpected CoreLib Array.Fill type");
                owners[i] = entry.first;
            }
        }
        for (size_t i = 0; i < specs.size(); ++i) check(owners[i] != 0, "missing CoreLib Array.Fill type");
        check(core.classes.at(owner(RuntimeType)).base == owner(TypeInfo) &&
              core.classes.at(owner(TypeInfo)).base == owner(TypeClass),
              "invalid CoreLib RuntimeType hierarchy");
        check(core.classes.at(owner(SpanType)).base == owner(ValueType) &&
              core.classes.at(owner(NativeHandleType)).base == owner(ValueType) &&
              core.classes.at(owner(TypeHandleStruct)).base == owner(ValueType),
              "invalid CoreLib value-type hierarchy");
        check(system_type(core.classes.at(owner(ExArgEnum)).base, "Enum") &&
              system_type(core.classes.at(owner(ExResEnum)).base, "Enum"),
              "invalid CoreLib exception enum");
        graph.runtime_type_owner = owner(RuntimeType);

        // Verify Span<T> exact two instance fields: _reference and _length.
        const auto span_rid = owner(SpanType) & mask;
        const auto span_end = span_rid == t.count(2) ? t.count(4) + 1 : t.get(2, span_rid + 1, 4);
        bool saw_ref = false, saw_len = false;
        for (auto f = t.get(2, span_rid, 4); f < span_end; ++f) {
            if (t.get(4, f, 0) & 0x10u) continue;
            const auto fname = t.string(t.get(4, f, 1));
            const auto fsig = blob(4, f, 2);
            if (fname == "_reference" && fsig == std::vector<uint8_t>{6, 0x10, 0x13, 0}) {
                check(!saw_ref, "duplicate Span._reference");
                saw_ref = true;
            } else if (fname == "_length" && fsig == std::vector<uint8_t>{6, 8}) {
                check(!saw_len, "duplicate Span._length");
                saw_len = true;
            } else {
                check(false, "unexpected Span<T> instance field");
            }
        }
        check(saw_ref && saw_len, "incomplete Span<T> layout");
    }

    void resolve_methods(const Method& entry) {
        for (unsigned i = 0; i < RoleCount; ++i) {
            const auto role = static_cast<Role>(i);
            const auto& spec = rule(role);
            auto& fn = graph.bodies[role].fn;
            const auto type_token = owner(spec.owner);
            const auto rid = type_token & mask;
            const auto end = rid == t.count(2) ? t.count(6) + 1 : t.get(2, rid + 1, 5);
            for (auto r = t.get(2, rid, 5); r < end; ++r) {
                const auto& m = definition(core, 0x06000000u | r);
                if (m.name != spec.name || !sig_matches(method_sig(m), spec.sig)) continue;
                check(!fn.method && core.owners.at(m.token) == type_token &&
                      m.flags == spec.flags && m.impl_flags == spec.impl,
                      "unexpected CoreLib Array.Fill method attributes");
                fn.method = &m;
                fn.origin = &core.image;
                fn.owner = type_token;
            }
            check(fn.method != nullptr, "missing CoreLib Array.Fill method");
        }
        check(graph.bodies[FillRange].fn.method == &entry, "mismatched Array.Fill target");
#ifdef NOVACLR_NUMERICS_AVX2
        check(false, "vectorized Array.Fill requires the accelerated graph");
#endif
        // Verify self-recursive intrinsic bodies so ordinary IL is never replaced by a service.
        const auto check_self_intrinsic = [&](Role role, bool one_arg) {
            auto& fn = graph.bodies[role].fn;
            const auto& m = *fn.method;
            const auto header = core.pe.method_body(m.rva, t.offset(6, m.token & mask, 0),
                                                    {t.count(1), t.count(2), t.count(27)});
            check(!header.has_sections && !m.has_sections && !m.local_signature && !m.local_count &&
                  header.il.offset == m.il_offset && header.il.size == m.il_size &&
                  m.il_size == (one_arg ? 7u : 6u), "invalid Array.Fill intrinsic header");
            decode(core, fn);
            if (one_arg) {
                check(fn.code.size() == 3 && fn.code[0].op == 0x02 && fn.code[1].op == 0x28 &&
                      fn.code[2].op == 0x2a, "expected self-recursive unary intrinsic");
            } else {
                check(fn.code.size() == 2 && fn.code[0].op == 0x28 && fn.code[1].op == 0x2a,
                      "expected self-recursive nullary intrinsic");
            }
            const auto call_op = fn.code[one_arg ? 1 : 0].operand;
            if (call_op >> 24 == 6) {
                check(call_op == m.token, "wrong self-recursive MethodDef intrinsic");
            } else {
                const auto scope = metadata::MethodSignatureReader(core.pe, t).method_scope(m.token);
                const auto ms = metadata::read_method_spec(core.pe, t, call_op, scope);
                check(ms.method_token == m.token && ms.arguments.size() == 1 &&
                      ms.arguments[0].kind == E::MethodVar && ms.arguments[0].variable == 0,
                      "wrong self-recursive MethodSpec intrinsic");
            }
        };
        check_self_intrinsic(VectorAccel, false);
        check_self_intrinsic(HasRefs, false);
        check_self_intrinsic(GetMethodTable, true);
        check_self_intrinsic(ArrayDataRef, true);
    }

    bool span_parent(uint32_t member_row, bool method_var) const {
        const auto parent = t.get(10, member_row, 0);
        if ((parent & 7u) != 4) return false;
        const auto spec_row = parent >> 3;
        if (!spec_row || spec_row > t.count(27)) return false;
        return sig_matches(blob(27, spec_row, 0),
                           {0x15, 0x11, SpanType, 1, static_cast<uint16_t>(method_var ? 0x1e : 0x13), 0});
    }

    bool type_spec_mvar(uint32_t token) const {
        return token >> 24 == 27 && (token & mask) && (token & mask) <= t.count(27) &&
               blob(27, token & mask, 0) == std::vector<uint8_t>{0x1e, 0};
    }

    bool type_spec_mvar_array(uint32_t token) const {
        return token >> 24 == 27 && (token & mask) && (token & mask) <= t.count(27) &&
               blob(27, token & mask, 0) == std::vector<uint8_t>{0x1d, 0x1e, 0};
    }

    FieldId bind_field(Role role, const Instruction& ins) const {
        const auto token = ins.operand;
        const bool store = ins.op == 0x7d;
        const bool addr = ins.op == 0x7c;
        if (token >> 24 == 10) {
            const auto row = token & mask;
            check(!addr && row && row <= t.count(10) && (role == SpanCtor || role == SpanFill) &&
                  span_parent(row, false), "unexpected Span field reference");
            const auto name = t.string(t.get(10, row, 1));
            const auto sig = blob(10, row, 2);
            if (name == "_reference" && sig == std::vector<uint8_t>{6, 0x10, 0x13, 0}) {
                check(store == (role == SpanCtor), "invalid Span._reference access");
                return SpanReference;
            }
            if (name == "_length" && sig == std::vector<uint8_t>{6, 8}) {
                check(store == (role == SpanCtor), "invalid Span._length access");
                return SpanLength;
            }
            check(false, "unknown Span field");
        }
        check(token >> 24 == 4 && core.owners.count(token), "expected local CoreLib field");
        const auto field_owner = core.owners.at(token);
        const auto rid = token & mask;
        const auto name = t.string(t.get(4, rid, 1));
        const auto flags = t.get(4, rid, 0);
        const auto sig = blob(4, rid, 2);
        if (role == FromHandle && !store && !addr && field_owner == owner(TypeHandleStruct) &&
            name == "m_type" && flags == 3 && sig_matches(sig, {6, 0x12, RuntimeType}))
            return HandleType;
        if (role == GetNativeHandle && !store && !addr && field_owner == owner(RuntimeType) &&
            name == "m_handle" && flags == 3 && sig == std::vector<uint8_t>{6, 0x18})
            return RuntimeHandle;
        if ((role == TypeHandleCtor || role == IsTypeDesc || role == AsMethodTable) && !addr &&
            store == (role == TypeHandleCtor) && field_owner == owner(NativeHandleType) &&
            name == "m_asTAddr" && flags == 0x21 && sig == std::vector<uint8_t>{6, 0x0f, 1})
            return NativeAddr;
        if (role == MtIsValueType && !store && !addr && field_owner == owner(MethodTableType) &&
            name == "Flags" && flags == 1 && sig == std::vector<uint8_t>{6, 9})
            return TableFlags;
        if (role == GetRuntimeType && !store && !addr && field_owner == owner(MethodTableType) &&
            name == "AuxiliaryData" && flags == 6 && sig_matches(sig, {6, 0x0f, 0x11, AuxDataType}))
            return TableAux;
        if (role == ExposedClass && addr && field_owner == owner(AuxDataType) &&
            name == "ExposedClassObjectRaw" && flags == 1 && sig == std::vector<uint8_t>{6, 0x18})
            return AuxExposedRaw;
        check(false, "unexpected CoreLib Array.Fill field");
        return NoField;
    }

    Role bind_call(Role caller, const Instruction& ins) const {
        const auto token = ins.operand;
        const auto row = token & mask;
        const bool is_spec = token >> 24 == 43;
        uint32_t target_def = token;
        if (is_spec) {
            check(row && row <= t.count(43), "invalid Array.Fill MethodSpec");
            const auto coded = t.get(43, row, 0);
            check(!(coded & 1u) && (coded >> 1) && (coded >> 1) <= t.count(6),
                  "expected local CoreLib MethodDef in MethodSpec");
            target_def = 0x06000000u | (coded >> 1);
            const auto spec_blob = blob(43, row, 1);
            if (caller == ExposedClass) {
                check(spec_blob == std::vector<uint8_t>{0x0a, 1, 0x18} &&
                      target_def == graph.bodies[AsPointer].fn.method->token && ins.op == 0x28,
                      "invalid ExposedClass Unsafe.AsPointer");
                return AsPointer;
            }
            if (caller == SpanFill) {
                check(spec_blob == std::vector<uint8_t>{0x0a, 1, 0x13, 0} &&
                      target_def == graph.bodies[SpanHelpersFill].fn.method->token && ins.op == 0x28,
                      "invalid Span.Fill target");
                return SpanHelpersFill;
            }
            check(spec_blob == std::vector<uint8_t>{0x0a, 1, 0x1e, 0} && ins.op == 0x28,
                  "invalid generic Array.Fill helper instantiation");
            if (caller == FillRange) {
                if (target_def == graph.bodies[ArrayDataRef].fn.method->token) return ArrayDataRef;
                if (target_def == graph.bodies[UnsafeAdd].fn.method->token) return UnsafeAdd;
            } else if (caller == SpanHelpersFill) {
                if (target_def == graph.bodies[HasRefs].fn.method->token) return HasRefs;
                if (target_def == graph.bodies[UnsafeAdd].fn.method->token) return UnsafeAdd;
            }
            check(false, "unexpected MethodSpec in Array.Fill graph");
        }
        if (token >> 24 == 10) {
            check(caller == FillRange && row && row <= t.count(10) && span_parent(row, true),
                  "unexpected MemberRef in Array.Fill graph");
            const auto name = t.string(t.get(10, row, 1));
            const auto sig = blob(10, row, 2);
            if (ins.op == 0x73 && name == ".ctor" && sig_matches(sig, rule(SpanCtor).sig)) return SpanCtor;
            if (ins.op == 0x28 && name == "Fill" && sig_matches(sig, rule(SpanFill).sig)) return SpanFill;
            check(false, "unexpected Span MemberRef in Array.Fill");
        }
        check(token >> 24 == 6, "expected local MethodDef in Array.Fill graph");
        for (unsigned i = 0; i < RoleCount; ++i) {
            const auto role = static_cast<Role>(i);
            if (graph.bodies[role].fn.method->token != target_def) continue;
            const bool virt = role == TypeIsValueVirtual || role == IsSubclassOf ||
                              role == ObjectGetType || role == TypeEquals;
            const bool ctor = role == TypeHandleCtor || role == NullCtor || role == RangeCtor;
            const uint32_t expected_op = virt ? 0x6fu : ctor ? 0x73u : 0x28u;
            check(ins.op == expected_op, "wrong Array.Fill call opcode");
            const bool allowed =
                (caller == FillRange &&
                 (role == ThrowNull || role == ThrowStart || role == ThrowCount ||
                  role == FromHandle || role == IsValueType || role == ObjectGetType ||
                  role == TypeInequality)) ||
                (caller == SpanHelpersFill && role == VectorAccel) ||
                (caller == IsValueType && role == TypeIsValueVirtual) ||
                (caller == RuntimeIsValueImpl &&
                 (role == GetNativeHandle || role == IsTypeDesc || role == FromHandle ||
                  role == IsSubclassOf || role == AsMethodTable || role == MtIsValueType ||
                  role == KeepAlive)) ||
                (caller == GetNativeHandle && role == TypeHandleCtor) ||
                (caller == ObjectGetType &&
                 (role == GetMethodTable || role == GetRuntimeType || role == KeepAlive)) ||
                (caller == GetRuntimeType &&
                 (role == ExposedClass || role == GetRuntimeTypeSlow)) ||
                (caller == TypeInequality && role == TypeEquality) ||
                (caller == TypeEquality && role == TypeEquals) ||
                (caller == ThrowNull && (role == GetArgName || role == NullCtor)) ||
                ((caller == ThrowStart || caller == ThrowCount) && role == GetRangeEx) ||
                (caller == GetRangeEx && (role == GetArgName || role == GetResStr || role == RangeCtor));
            check(allowed, "inaccessible helper in Array.Fill graph");
            return role == TypeIsValueVirtual ? RuntimeIsValueImpl : role;
        }
        check(false, "unknown call target in Array.Fill graph");
        return RoleCount;
    }

    void check_locals(Role role, const Method& m) const {
        const uint32_t expected =
            role == FillRange ? 2u :
            role == SpanHelpersFill ? 7u :
            role == RuntimeIsValueImpl ? 1u : 0u;
        check(m.local_count == expected && (m.local_signature != 0) == (expected != 0),
              "unexpected Array.Fill local count");
        if (!expected) return;
        const auto scope = metadata::MethodSignatureReader(core.pe, t).method_scope(m.token);
        const auto range = t.blob(t.get(17, m.local_signature & mask, 0));
        const auto locals = metadata::decode_local_signature_tree(
            core.image.bytes.data() + range.offset, range.size, range.offset,
            {t.count(2), t.count(1), scope.type_arity, scope.method_arity});
        check(locals.size() == expected, "Array.Fill local signature count mismatch");
        if (role == FillRange) {
            check(locals[0].kind == E::I4 && locals[1].kind == E::GenericInst &&
                  locals[1].children.size() == 2 && locals[1].children[0].kind == E::ValueType &&
                  locals[1].children[0].type_token == owner(SpanType) &&
                  locals[1].children[1].kind == E::MethodVar && locals[1].children[1].variable == 0,
                  "unexpected Array.Fill locals");
        } else if (role == SpanHelpersFill) {
            check(locals[0].kind == E::NativeUInt && locals[6].kind == E::NativeUInt,
                  "unexpected SpanHelpers.Fill scalar locals");
        } else if (role == RuntimeIsValueImpl) {
            check(locals[0].kind == E::ValueType && locals[0].type_token == owner(NativeHandleType),
                  "unexpected RuntimeType.IsValueTypeImpl local");
        }
    }

    void decode_body(Role role) {
        auto& body = graph.bodies[role];
        auto& fn = body.fn;
        const auto& m = *fn.method;
        const auto header = core.pe.method_body(m.rva, t.offset(6, m.token & mask, 0),
                                                {t.count(1), t.count(2), t.count(27)});
        const uint32_t max_il = (role == SpanHelpersFill || role == GetArgName || role == GetResStr) ? 2048u : 512u;
        check(!header.has_sections && !m.has_sections && header.il.offset == m.il_offset &&
              header.il.size == m.il_size && m.il_size && m.il_size <= max_il &&
              header.local_signature == m.local_signature && header.max_stack == m.max_stack &&
              m.max_stack <= stack_limit, "invalid Array.Fill method header");
        check_locals(role, m);
        graph.total_bytes += m.il_size;
        decode(core, fn);
        body.edges.resize(fn.code.size());
        if (role == SpanHelpersFill) {
            const auto& code = fn.code;
            check(code.size() > 4 && code[0].op == 0x28 && bind_call(role, code[0]) == HasRefs &&
                  code[1].op == 0x3a && code[2].op == 0x28 && bind_call(role, code[2]) == VectorAccel &&
                  code[3].op == 0x39 && code[1].target == code[3].target &&
                  code[3].target > 4 && code[3].target < code.size(),
                  "invalid SpanHelpers.Fill capability guards");
            body.skip_end = static_cast<uint32_t>(code[3].target);
        }
        if (role == GetArgName || role == GetResStr) return;  // Switch arms validated dynamically below.
        for (size_t i = 0; i < fn.code.size(); ++i) {
            const auto& ins = fn.code[i];
            check(!ins.constraint && !ins.tail && !ins.alignment && !ins.is_volatile && !ins.read_only,
                  "unexpected prefix in Array.Fill body");
            if (role == SpanHelpersFill && i >= 4 && i < body.skip_end) continue;
            auto& edge = body.edges[i];
            if (ins.op == 0x28 || ins.op == 0x6f || ins.op == 0x73) {
                edge.target = bind_call(role, ins);
            } else if (ins.op == 0x7b || ins.op == 0x7c || ins.op == 0x7d) {
                edge.field = bind_field(role, ins);
            } else if (ins.op == 0xd0) {
                if (role == FillRange && type_spec_mvar(ins.operand)) {
                    edge.token_id = id_element_type;
                } else if (role == FillRange && type_spec_mvar_array(ins.operand)) {
                    edge.token_id = id_expected_array;
                } else if (role == RuntimeIsValueImpl && ins.operand == owner(ValueType)) {
                    edge.token_id = id_value_type;
                } else {
                    check(false, "unexpected ldtoken in Array.Fill graph");
                }
            } else if (ins.op == 0x75) {
                check(role == TypeEquality && ins.operand == owner(RuntimeType),
                      "unexpected isinst in Type.op_Equality");
            } else if (ins.op == 0x81) {
                check(role == SpanHelpersFill && type_spec_mvar(ins.operand),
                      "unexpected stobj in SpanHelpers.Fill");
            } else if (ins.op == 0xa4) {
                check(role == FillRange && type_spec_mvar(ins.operand),
                      "unexpected stelem in Array.Fill");
            }
        }
    }

    void bind_sr_getter(uint32_t selector, const Method& getter) {
        if (graph.res_getters.count(selector)) {
            check(graph.res_getters.at(selector).fn.method == &getter, "conflicting SR getter");
            return;
        }
        check(core.owners.at(getter.token) == owner(SrType) && getter.flags == 0x0893 &&
              !getter.impl_flags && getter.name.compare(0, 4, "get_") == 0 &&
              sig_matches(method_sig(getter), {0, 0, 0x0e}) &&
              !getter.has_sections && !getter.local_signature && !getter.local_count &&
              getter.il_size && getter.il_size <= 128 && getter.max_stack <= stack_limit,
              "invalid SR getter for Array.Fill");
        SrGetter entry;
        entry.fn.method = &getter;
        entry.fn.origin = &core.image;
        entry.fn.owner = owner(SrType);
        decode(core, entry.fn);
        const auto& code = entry.fn.code;
        check(code.size() == 3 && code[0].op == 0x72 && code[1].op == 0x28 && code[2].op == 0x2a &&
              code[1].operand == graph.bodies[SrLookup].fn.method->token,
              "unexpected SR getter body");
        entry.key = metadata::UserStringHeap(core.pe).read(
            code[0].operand, getter.il_offset + code[0].il + 1, 1024);
        check(!entry.key.empty(), "empty SR resource key");
        try {
            entry.message = linked_resource(core, entry.key);
        } catch (const StorageError& e) {
            throw metadata::ParseError{e.status, 0, e.reason};
        }
        graph.total_bytes += getter.il_size;
        graph.res_getters.emplace(selector, std::move(entry));
    }

    void bind_exception_arm(Role helper, uint32_t selector) {
        const auto& fn = graph.bodies[helper].fn;
        const auto& m = *fn.method;
        const auto& code = fn.code;
        check(code.size() >= 2 && code[0].op == 0x02 && code[1].op == 0x45 &&
              selector < code[1].targets.size(), "invalid ThrowHelper switch");
        const size_t pc = code[1].targets[selector];
        check(pc >= 2 && pc + 1 < code.size(), "out-of-range ThrowHelper arm");
        if (helper == GetArgName) {
            check(code[pc].op == 0x72 && code[pc + 1].op == 0x2a, "invalid GetArgumentName arm");
            const auto literal = metadata::UserStringHeap(core.pe).read(
                code[pc].operand, m.il_offset + code[pc].il + 1, 1024);
            check(!literal.empty(), "empty argument name literal");
            const auto it = graph.arg_names.find(selector);
            if (it != graph.arg_names.end()) check(it->second == literal, "ambiguous argument name");
            else graph.arg_names.emplace(selector, literal);
        } else {
            check(code[pc].op == 0x28 && code[pc + 1].op == 0x2a, "invalid GetResourceString arm");
            bind_sr_getter(selector, definition(core, code[pc].operand));
        }
    }

    void verify_exceptions() {
        // Walk ThrowNull(2), ThrowStart(), ThrowCount() statically to bind
        // only the exact argument names and SR getters reached by Array.Fill.
        const auto walk_throw = [&](Role entry, std::optional<uint32_t> arg0) {
            const auto& fn = graph.bodies[entry].fn;
            const auto& edges = graph.bodies[entry].edges;
            std::vector<uint32_t> nums;
            bool saw_throw = false;
            for (size_t i = 0; i < fn.code.size(); ++i) {
                const auto& ins = fn.code[i];
                if (ins.op == 0x02) {
                    check(arg0.has_value(), "missing ThrowHelper constant");
                    nums.push_back(*arg0);
                } else if (ins.op >= 0x15 && ins.op <= 0x20) {
                    nums.push_back(ins.operand);
                } else if (ins.op == 0x28) {
                    const auto callee = edges[i].target;
                    if (callee == GetArgName) {
                        check(nums.size() == 1, "bad GetArgName stack");
                        bind_exception_arm(GetArgName, nums.back());
                        nums.pop_back();
                    } else if (callee == GetRangeEx) {
                        check(nums.size() == 2, "bad GetRangeEx stack");
                        bind_exception_arm(GetArgName, nums[0]);
                        bind_exception_arm(GetResStr, nums[1]);
                        nums.clear();
                    } else {
                        check(false, "unexpected ThrowHelper call");
                    }
                } else if (ins.op == 0x73) {
                    check(edges[i].target == NullCtor && nums.empty(), "bad ThrowNull ctor");
                } else if (ins.op == 0x7a) {
                    check(nums.empty() && i + 1 == fn.code.size(), "bad ThrowHelper throw");
                    saw_throw = true;
                } else {
                    check(false, "unexpected ThrowHelper instruction");
                }
            }
            check(saw_throw, "ThrowHelper does not terminate with throw");
        };
        // Check GetRangeEx body structure once: ldarg.0; call GetArgName; ldarg.1; call GetResStr; newobj RangeCtor; ret
        {
            const auto& fn = graph.bodies[GetRangeEx].fn;
            const auto& edges = graph.bodies[GetRangeEx].edges;
            check(fn.code.size() == 6 && fn.code[0].op == 0x02 && fn.code[1].op == 0x28 &&
                  edges[1].target == GetArgName && fn.code[2].op == 0x03 && fn.code[3].op == 0x28 &&
                  edges[3].target == GetResStr && fn.code[4].op == 0x73 && edges[4].target == RangeCtor &&
                  fn.code[5].op == 0x2a, "unexpected GetArgumentOutOfRangeException body");
        }
        // Discover the exact constant argument passed to ThrowNull inside FillRange.
        uint32_t null_arg = UINT32_MAX;
        bool saw_start = false, saw_count = false;
        const auto& fill_code = graph.bodies[FillRange].fn.code;
        const auto& fill_edges = graph.bodies[FillRange].edges;
        for (size_t i = 0; i < fill_code.size(); ++i) {
            if (fill_code[i].op != 0x28) continue;
            if (fill_edges[i].target == ThrowNull) {
                check(i > 0 && fill_code[i - 1].op >= 0x15 && fill_code[i - 1].op <= 0x20,
                      "expected constant ExceptionArgument for ThrowNull");
                null_arg = fill_code[i - 1].operand;
            } else if (fill_edges[i].target == ThrowStart) {
                saw_start = true;
            } else if (fill_edges[i].target == ThrowCount) {
                saw_count = true;
            }
        }
        check(null_arg != UINT32_MAX && saw_start && saw_count, "missing Array.Fill guard throws");
        walk_throw(ThrowNull, null_arg);
        walk_throw(ThrowStart, std::nullopt);
        walk_throw(ThrowCount, std::nullopt);
    }

    void verify_all();
};

struct LinkedArrayFill::CoreGraph::Execution {
    const CoreGraph& graph;
    const Closure* closure = nullptr;
    const Target* target = nullptr;
    const interp::Options* options = nullptr;
    LinkedListItem::Trace* trace = nullptr;
    Fault* fault = nullptr;
    interp::Result result{};
    bool verify = false;

    uint32_t fill_start = 0;
    uint32_t fill_count = 0;
    uint64_t span_reference = 0;
    uint32_t span_length = 0;
    bool span_created = false;
    uint32_t native_handle_addr = 0;

    struct Frame {
        bool reached = false;
        std::array<Word, 4> args{};
        std::array<Word, stack_limit> stack{};
        std::array<Word, 7> locals{};
        size_t top = 0;
    };

    void fail_at(int32_t status, const Method& method, uint32_t il, const char* reason) {
        result.status = status;
        result.method = &method;
        result.image = graph.image;
        result.il_offset = il;
        result.reason = reason;
    }

    void event(const Method& caller, const Instruction& site, const Method& callee, const char* kind) {
        if (trace) trace->at(trace->used++) = {&caller, &site, &callee, kind};
    }

    static Tag local_tag(Role role, uint32_t slot) {
        if (role == FillRange) return slot == 0 ? Tag::I32 : Tag::SpanValue;
        if (role == SpanHelpersFill) return (slot == 0 || slot == 6) ? Tag::Native : Tag::Empty;
        if (role == RuntimeIsValueImpl) return slot == 0 ? Tag::NativeHandleVal : Tag::Empty;
        return Tag::Empty;
    }

    Word run_exception_switch(Role helper, const Method& caller, const Instruction& site,
                              uint32_t selector, uint32_t depth, std::u16string& out_text) {
        const auto& fn = graph.bodies[helper].fn;
        const auto& method = *fn.method;
        if (depth >= options->max_depth) {
            fail_at(7, caller, site.il, "array fill exception depth");
            return {};
        }
        const ir::Instruction call_ins{ir::Op::Call, site.il, 0, 0, 1, helper, site.operand};
        if (options->on_safepoint) options->on_safepoint(options->user, caller, call_ins, depth);
        if (options->on_call) options->on_call(options->user, caller, call_ins, method);
        event(caller, site, method, "enter");
        if (options->on_enter) options->on_enter(options->user, method, depth + 1);
        const auto& code = fn.code;
        // Execute: ldarg.0; switch; <arm>; ret
        if (result.steps + 4 > options->budget) {
            fail_at(7, method, code[0].il, "array fill instruction budget");
            return {};
        }
        result.steps += 2;  // ldarg.0, switch
        if (selector >= code[1].targets.size()) {
            fail_at(3, method, code[1].il, "invalid ThrowHelper selector");
            return {};
        }
        const size_t pc = code[1].targets[selector];
        ++result.steps;  // ldstr or call SR.get_*
        if (helper == GetArgName) {
            const auto found = graph.arg_names.find(selector);
            if (found == graph.arg_names.end()) {
                fail_at(3, method, code[pc].il, "unbound argument name");
                return {};
            }
            out_text = found->second;
        } else {
            const auto found = graph.res_getters.find(selector);
            if (found == graph.res_getters.end()) {
                fail_at(3, method, code[pc].il, "unbound resource getter");
                return {};
            }
            const auto& getter = found->second;
            const auto& sr_method = *getter.fn.method;
            if (depth + 1 >= options->max_depth) {
                fail_at(7, method, code[pc].il, "array fill resource depth");
                return {};
            }
            const ir::Instruction sr_call{ir::Op::Call, code[pc].il, 0, 0, 0, 0, code[pc].operand};
            if (options->on_safepoint) options->on_safepoint(options->user, method, sr_call, depth + 1);
            if (options->on_call) options->on_call(options->user, method, sr_call, sr_method);
            event(method, code[pc], sr_method, "enter");
            if (options->on_enter) options->on_enter(options->user, sr_method, depth + 2);
            if (result.steps + 3 > options->budget) {
                fail_at(7, sr_method, getter.fn.code[0].il, "array fill instruction budget");
                return {};
            }
            result.steps += 3;  // ldstr, call SR.GetResourceString, ret
            event(sr_method, getter.fn.code[1], *graph.bodies[SrLookup].fn.method, "service");
            event(method, code[pc], sr_method, "return");
            out_text = getter.message;
        }
        ++result.steps;  // ret
        event(caller, site, method, "return");
        return {Tag::Text, selector};
    }

    void run_throw_helper(Role role, const Method& caller, const Instruction& site,
                          uint32_t arg0, uint32_t depth) {
        const auto& fn = graph.bodies[role].fn;
        const auto& method = *fn.method;
        const auto& edges = graph.bodies[role].edges;
        if (depth >= options->max_depth) {
            fail_at(7, caller, site.il, "array fill call depth");
            return;
        }
        const ir::Instruction call_ins{ir::Op::Call, site.il, 0, 0, method.parameter_count, role, site.operand};
        if (options->on_safepoint) options->on_safepoint(options->user, caller, call_ins, depth);
        if (options->on_call) options->on_call(options->user, caller, call_ins, method);
        event(caller, site, method, "enter");
        if (options->on_enter) options->on_enter(options->user, method, depth + 1);
        std::array<uint32_t, 4> nums{};
        size_t ntop = 0;
        std::u16string param, message;
        const char* reason = nullptr;
        for (size_t i = 0; i < fn.code.size(); ++i) {
            const auto& ins = fn.code[i];
            if (result.steps >= options->budget) {
                fail_at(7, method, ins.il, "array fill instruction budget");
                return;
            }
            ++result.steps;
            if (ins.op == 0x02) {
                nums[ntop++] = arg0;
            } else if (ins.op >= 0x15 && ins.op <= 0x20) {
                nums[ntop++] = ins.operand;
            } else if (ins.op == 0x28) {
                const auto callee = edges[i].target;
                if (callee == GetArgName) {
                    run_exception_switch(GetArgName, method, ins, nums[--ntop], depth + 1, param);
                    if (result.status) return;
                } else if (callee == GetRangeEx) {
                    const auto res_sel = nums[--ntop];
                    const auto arg_sel = nums[--ntop];
                    const auto& factory = graph.bodies[GetRangeEx];
                    const auto& fm = *factory.fn.method;
                    if (depth + 1 >= options->max_depth) {
                        fail_at(7, method, ins.il, "array fill factory depth");
                        return;
                    }
                    const ir::Instruction fcall{ir::Op::Call, ins.il, 0, 0, 2, GetRangeEx, ins.operand};
                    if (options->on_safepoint) options->on_safepoint(options->user, method, fcall, depth + 1);
                    if (options->on_call) options->on_call(options->user, method, fcall, fm);
                    event(method, ins, fm, "enter");
                    if (options->on_enter) options->on_enter(options->user, fm, depth + 2);
                    // Execute 6-instruction GetArgumentOutOfRangeException body.
                    for (size_t k = 0; k < factory.fn.code.size(); ++k) {
                        const auto& fins = factory.fn.code[k];
                        if (result.steps >= options->budget) {
                            fail_at(7, fm, fins.il, "array fill instruction budget");
                            return;
                        }
                        ++result.steps;
                        if (fins.op == 0x28 && factory.edges[k].target == GetArgName) {
                            run_exception_switch(GetArgName, fm, fins, arg_sel, depth + 2, param);
                            if (result.status) return;
                        } else if (fins.op == 0x28 && factory.edges[k].target == GetResStr) {
                            run_exception_switch(GetResStr, fm, fins, res_sel, depth + 2, message);
                            if (result.status) return;
                        } else if (fins.op == 0x73 && factory.edges[k].target == RangeCtor) {
                            event(fm, fins, *graph.bodies[RangeCtor].fn.method, "service");
                            reason = exception_reason(graph.bodies[RangeCtor].fn.method->type);
                        }
                    }
                    event(method, ins, fm, "return");
                }
            } else if (ins.op == 0x73 && edges[i].target == NullCtor) {
                event(method, ins, *graph.bodies[NullCtor].fn.method, "service");
                reason = exception_reason(graph.bodies[NullCtor].fn.method->type);
            } else if (ins.op == 0x7a) {
                event(method, ins, method, "throw");
                if (fault) {
                    fault->reason = reason;
                    fault->parameter = std::move(param);
                    fault->message = std::move(message);
                    fault->null_argument = (role == ThrowNull);
                }
                fail_at(6, method, ins.il, reason ? reason : "System.Exception");
                event(caller, site, method, "unwind");
                return;
            }
        }
        fail_at(3, method, static_cast<uint32_t>(method.il_size), "ThrowHelper returned");
    }

    Word invoke_service(Role target_role, const std::array<Word, 4>& args,
                        const Method& caller, const Instruction& site) {
        switch (target_role) {
        case GetMethodTable:
            return {Tag::MethodTablePtr,
                    target->exact_array ? id_expected_array : id_covariant_array};
        case AsPointer:
            return {Tag::ClassPtr, args[0].value};
        case ArrayDataRef:
            return {Tag::Byref, 0};
        case UnsafeAdd: {
            const auto base = args[0].value;
            const auto delta = args[1].value;
            if (base > target->extent || delta > target->extent - base) {
                fail_at(3, caller, site.il, "invalid Array.Fill byref offset");
                return {};
            }
            return {Tag::Byref, base + delta};
        }
        case HasRefs:
            return {Tag::I32, closure->has_references ? 1u : 0u, true};
        case VectorAccel:
            return {Tag::I32, 0u, true};
        default:
            fail_at(5, caller, site.il, "unsupported Array.Fill service");
            return {};
        }
    }

    Word execute_body(Role role, const std::array<Word, 4>& initial_args, uint32_t depth) {
        const auto& body = graph.bodies[role];
        const auto& fn = body.fn;
        const auto& method = *fn.method;
        const auto& code = fn.code;
        const auto& spec = rule(role);

        std::vector<Frame> incoming;
        std::vector<size_t> pending;
        Frame frame{};
        frame.reached = true;
        frame.args = initial_args;
        if (verify) {
            incoming.resize(code.size());
            incoming.at(0) = frame;
            pending.push_back(0);
        } else {
            if (depth > options->max_depth) {
                fail_at(7, method, 0, "array fill call depth");
                return {};
            }
            if (options->on_enter) options->on_enter(options->user, method, depth);
        }

        const auto merge = [&](size_t dest_pc, const Frame& next_frame) {
            require(dest_pc < incoming.size(), "invalid Array.Fill branch target");
            require(!(role == SpanHelpersFill && dest_pc >= 4 && dest_pc < body.skip_end),
                    "branch enters excluded SIMD Fill region");
            auto& dest = incoming[dest_pc];
            if (!dest.reached) {
                dest = next_frame;
                dest.reached = true;
                pending.push_back(dest_pc);
                return;
            }
            require(dest.top == next_frame.top, "Array.Fill stack height mismatch");
            bool changed = false;
            for (size_t i = 0; i < dest.top; ++i) {
                require(dest.stack[i].tag == next_frame.stack[i].tag, "Array.Fill stack type mismatch");
                if (dest.stack[i].known &&
                    (!next_frame.stack[i].known || dest.stack[i].value != next_frame.stack[i].value)) {
                    dest.stack[i].known = false;
                    changed = true;
                }
            }
            for (size_t i = 0; i < dest.locals.size(); ++i) {
                if (dest.locals[i].tag != Tag::Empty && next_frame.locals[i].tag == Tag::Empty) {
                    dest.locals[i] = {};
                    changed = true;
                }
            }
            if (changed) pending.push_back(dest_pc);
        };

        const auto push = [&](Word w) {
            require(w.tag != Tag::Empty && frame.top < method.max_stack && frame.top < frame.stack.size(),
                    "Array.Fill stack overflow");
            frame.stack[frame.top++] = w;
        };
        const auto pop = [&](Tag expected) -> Word {
            require(frame.top && frame.stack[frame.top - 1].tag == expected,
                    "Array.Fill stack type mismatch");
            return frame.stack[--frame.top];
        };
        const auto pop_any = [&]() -> Word {
            require(frame.top, "Array.Fill stack underflow");
            return frame.stack[--frame.top];
        };

        size_t pc = 0;
        size_t returns = 0;
        while (verify ? !pending.empty() : pc < code.size()) {
            if (verify) {
                pc = pending.back();
                pending.pop_back();
                frame = incoming[pc];
            } else {
                if (result.steps >= options->budget || (trace && trace->used >= (1u << 20))) {
                    fail_at(7, method, code[pc].il, "array fill execution limit");
                    return {};
                }
                ++result.steps;
            }
            if (role == SpanHelpersFill && pc >= 4 && pc < body.skip_end) {
                if (verify) require(false, "reached excluded SIMD Fill region");
                fail_at(5, method, code[pc].il, "unreachable SIMD Fill region");
                return {};
            }
            const auto& ins = code[pc];
            const auto& edge = body.edges[pc];
            const size_t next_pc = pc + 1;
            bool fallthrough = true;
            bool jumped = false;

            const auto branch = [&](bool known, bool take) {
                if (verify) {
                    if (!known || take) merge(ins.target, frame);
                    if (!known || !take) merge(next_pc, frame);
                    fallthrough = false;
                } else if (take) {
                    if (ins.target <= pc && options->on_safepoint) {
                        const ir::Instruction poll{ir::Op::Bge, ins.il, 0, 0, 0,
                                                   static_cast<uint32_t>(ins.target)};
                        options->on_safepoint(options->user, method, poll, depth);
                    }
                    pc = ins.target;
                    jumped = true;
                }
            };

            switch (ins.op) {
            case 0x00: break;
            case 0x02: case 0x03: case 0x04: case 0x05: {
                require(ins.operand < spec.args.size(), "invalid Array.Fill argument");
                push(frame.args.at(ins.operand));
                break;
            }
            case 0x06: case 0x07: case 0x08: case 0x09: case 0x11: {
                const auto expected = local_tag(role, ins.operand);
                require(expected != Tag::Empty && frame.locals.at(ins.operand).tag == expected,
                        "uninitialized Array.Fill local");
                push(frame.locals[ins.operand]);
                break;
            }
            case 0x0a: case 0x0b: case 0x0c: case 0x0d: case 0x13: {
                const auto expected = local_tag(role, ins.operand);
                require(expected != Tag::Empty, "unsupported Array.Fill local write");
                auto v = pop(expected);
                if (verify) v.known = false;
                frame.locals[ins.operand] = v;
                break;
            }
            case 0x0f: {
                require(role == FromHandle && ins.operand == 0, "unexpected ldarga.s");
                push({Tag::TypeHandleAddr, frame.args[0].value});
                break;
            }
            case 0x12: {
                if (role == FillRange && ins.operand == 1) {
                    require(frame.locals[1].tag == Tag::SpanValue, "uninitialized Span local");
                    push({Tag::SpanAddr, frame.locals[1].value});
                } else if (role == RuntimeIsValueImpl && ins.operand == 0) {
                    require(frame.locals[0].tag == Tag::NativeHandleVal, "uninitialized TypeHandle local");
                    push({Tag::NativeHandleAddr, frame.locals[0].value});
                } else {
                    require(false, "unexpected ldloca.s");
                }
                break;
            }
            case 0x15: case 0x16: case 0x17: case 0x18: case 0x19: case 0x1a:
            case 0x1b: case 0x1c: case 0x1d: case 0x1e: case 0x1f: case 0x20:
                push({Tag::I32, ins.operand, true});
                break;
            case 0x25: {
                require(frame.top && (role == SpanHelpersFill || role == GetRuntimeType),
                        "unexpected dup in Array.Fill");
                push(frame.stack[frame.top - 1]);
                break;
            }
            case 0x26:
                require(role == GetRuntimeType, "unexpected pop in Array.Fill");
                (void)pop(Tag::TypeObject);
                break;
            case 0x2b: case 0x38:
                branch(true, true);
                break;
            case 0x2c: case 0x39: case 0x2d: case 0x3a: {
                const auto cond = pop_any();
                require(cond.tag == Tag::I32 || cond.tag == Tag::Array ||
                        cond.tag == Tag::Native || cond.tag == Tag::TypeObject,
                        "invalid Array.Fill branch operand");
                const bool on_true = (ins.op == 0x2d || ins.op == 0x3a);
                branch(cond.known, (cond.value != 0) == on_true);
                break;
            }
            case 0x32: case 0x3f: {
                const auto right = pop(Tag::I32);
                const auto left = pop(Tag::I32);
                const auto a = interp::signed_bits(static_cast<uint32_t>(left.value));
                const auto b = interp::signed_bits(static_cast<uint32_t>(right.value));
                branch(left.known && right.known, a < b);
                break;
            }
            case 0x33: case 0x40: {
                const auto right = pop(Tag::TypeObject);
                const auto left = pop(Tag::TypeObject);
                branch(left.known && right.known, left.value != right.value);
                break;
            }
            case 0x36: case 0x43: {
                const auto right = pop(Tag::I32);
                const auto left = pop(Tag::I32);
                branch(left.known && right.known,
                       static_cast<uint32_t>(left.value) <= static_cast<uint32_t>(right.value));
                break;
            }
            case 0x37: case 0x44: {
                const auto right = pop(Tag::Native);
                const auto left = pop(Tag::Native);
                branch(left.known && right.known, left.value < right.value);
                break;
            }
            case 0x50: {
                require(role == ExposedClass, "unexpected ldind.ref");
                const auto ptr = pop(Tag::ClassPtr);
                push({Tag::TypeObject, ptr.value});
                break;
            }
            case 0x58: {
                const auto right = pop_any();
                require(right.tag == Tag::I32 || right.tag == Tag::Native, "invalid add operand");
                const auto left = pop(right.tag);
                const uint64_t sum = right.tag == Tag::I32
                    ? static_cast<uint32_t>(left.value) + static_cast<uint32_t>(right.value)
                    : left.value + right.value;
                push({right.tag, sum, left.known && right.known});
                break;
            }
            case 0x59: {
                const auto right = pop(Tag::I32);
                const auto left = pop(Tag::I32);
                const uint32_t diff = static_cast<uint32_t>(left.value) - static_cast<uint32_t>(right.value);
                push({Tag::I32, diff, left.known && right.known});
                break;
            }
            case 0x5f: {
                const auto right = pop_any();
                require(right.tag == Tag::I32 || right.tag == Tag::Native, "invalid and operand");
                const auto left = pop(right.tag);
                const uint64_t masked = right.tag == Tag::I32
                    ? (static_cast<uint32_t>(left.value) & static_cast<uint32_t>(right.value))
                    : (left.value & right.value);
                push({right.tag, masked, left.known && right.known});
                break;
            }
            case 0x66: {
                require(role == SpanHelpersFill, "unexpected not instruction");
                const auto val = pop(Tag::Native);
                push({Tag::Native, ~val.value, val.known});
                break;
            }
            case 0x69: {
                const auto val = pop(Tag::Native);
                push({Tag::I32, static_cast<uint32_t>(val.value), val.known});
                break;
            }
            case 0xd3: {
                const auto val = pop(Tag::I32);
                const auto signed_val = static_cast<int64_t>(interp::signed_bits(static_cast<uint32_t>(val.value)));
                push({Tag::Native, static_cast<uint64_t>(signed_val), val.known});
                break;
            }
            case 0xe0: {
                const auto val = pop(Tag::I32);
                push({Tag::Native, static_cast<uint32_t>(val.value), val.known});
                break;
            }
            case 0xfe01: {
                const auto right = pop(Tag::I32);
                const auto left = pop(Tag::I32);
                const bool eq = static_cast<uint32_t>(left.value) == static_cast<uint32_t>(right.value);
                push({Tag::I32, eq ? 1u : 0u, left.known && right.known});
                break;
            }
            case 0xfe03: {
                const auto right = pop(Tag::Native);
                const auto left = pop(Tag::Native);
                push({Tag::I32, left.value > right.value ? 1u : 0u, left.known && right.known});
                break;
            }
            case 0x75: {
                require(role == TypeEquality, "unexpected isinst");
                const auto obj = pop(Tag::TypeObject);
                // Every Type instance produced inside this graph is a RuntimeType.
                push({Tag::TypeObject, obj.value, obj.known});
                break;
            }
            case 0xd0: {
                require(edge.token_id != 0, "unbound ldtoken");
                push({Tag::TypeHandleVal, edge.token_id, true});
                break;
            }
            case 0x8e: {
                (void)pop(Tag::Array);
                push({Tag::Native, verify ? 0u : target->extent});
                break;
            }
            case 0x7b: case 0x7c: case 0x7d: {
                switch (edge.field) {
                case HandleType: {
                    const auto addr = pop(Tag::TypeHandleAddr);
                    push({Tag::TypeObject, addr.value});
                    break;
                }
                case RuntimeHandle: {
                    const auto obj = pop(Tag::TypeObject);
                    push({Tag::Native, obj.value});
                    break;
                }
                case NativeAddr: {
                    if (ins.op == 0x7d) {
                        const auto val = pop(Tag::Native);
                        (void)pop(Tag::NativeHandleAddr);
                        if (!verify) native_handle_addr = static_cast<uint32_t>(val.value);
                    } else {
                        const auto addr = pop(Tag::NativeHandleAddr);
                        push({role == AsMethodTable ? Tag::MethodTablePtr : Tag::Native, addr.value});
                    }
                    break;
                }
                case TableFlags: {
                    const auto mt = pop(Tag::MethodTablePtr);
                    uint32_t flags = 0;
                    if (!verify) {
                        if (mt.value != id_element_type) {
                            fail_at(3, method, ins.il, "unexpected MethodTable in get_IsValueType");
                            return {};
                        }
                        flags = closure->is_value_type ? 0x00040000u : 0x00000000u;
                    }
                    push({Tag::I32, flags});
                    break;
                }
                case TableAux: {
                    const auto mt = pop(Tag::MethodTablePtr);
                    push({Tag::AuxPtr, mt.value});
                    break;
                }
                case AuxExposedRaw: {
                    const auto aux = pop(Tag::AuxPtr);
                    push({Tag::RawClassSlot, aux.value});
                    break;
                }
                case SpanReference: {
                    if (ins.op == 0x7d) {
                        const auto ref = pop(Tag::Byref);
                        const auto addr = pop(Tag::SpanAddr);
                        if (!verify) {
                            if (addr.value != 1 || ref.value > target->extent) {
                                fail_at(3, method, ins.il, "invalid Span._reference store");
                                return {};
                            }
                            span_reference = ref.value;
                        }
                    } else {
                        const auto addr = pop(Tag::SpanAddr);
                        if (!verify && addr.value != 1) {
                            fail_at(3, method, ins.il, "invalid Span._reference load");
                            return {};
                        }
                        push({Tag::Byref, verify ? 0u : span_reference});
                    }
                    break;
                }
                case SpanLength: {
                    if (ins.op == 0x7d) {
                        const auto len = pop(Tag::I32);
                        const auto addr = pop(Tag::SpanAddr);
                        if (!verify) {
                            const auto n = static_cast<uint32_t>(len.value);
                            if (addr.value != 1 || n > target->extent - span_reference) {
                                fail_at(3, method, ins.il, "invalid Span._length store");
                                return {};
                            }
                            span_length = n;
                        }
                    } else {
                        const auto addr = pop(Tag::SpanAddr);
                        if (!verify && addr.value != 1) {
                            fail_at(3, method, ins.il, "invalid Span._length load");
                            return {};
                        }
                        push({Tag::I32, verify ? 0u : span_length});
                    }
                    break;
                }
                default:
                    require(false, "unbound Array.Fill field");
                }
                break;
            }
            case 0x81: {
                (void)pop(Tag::Element);
                const auto ref = pop(Tag::Byref);
                if (!verify) {
                    const auto pos = ref.value;
                    if (pos < fill_start || pos - fill_start >= fill_count || pos >= target->extent) {
                        fail_at(3, method, ins.il, "Array.Fill stobj out of range");
                        return {};
                    }
                    try {
                        target->store(static_cast<uint32_t>(pos));
                    } catch (const StorageError& e) {
                        if (e.status == 6) event(method, ins, method, "throw");
                        fail_at(e.status, method, ins.il, e.reason);
                        return {};
                    }
                }
                break;
            }
            case 0xa4: {
                (void)pop(Tag::Element);
                const auto idx = pop(Tag::I32);
                (void)pop(Tag::Array);
                if (!verify) {
                    const auto pos = static_cast<uint32_t>(idx.value);
                    if (pos < fill_start || pos - fill_start >= fill_count || pos >= target->extent) {
                        fail_at(3, method, ins.il, "Array.Fill stelem out of range");
                        return {};
                    }
                    try {
                        target->store(pos);
                    } catch (const StorageError& e) {
                        if (e.status == 6) event(method, ins, method, "throw");
                        fail_at(e.status, method, ins.il, e.reason);
                        return {};
                    }
                }
                break;
            }
            case 0x28: case 0x6f: case 0x73: {
                const auto callee_role = edge.target;
                require(callee_role < RoleCount, "unbound Array.Fill call");
                const auto& callee_spec = rule(callee_role);
                const bool ctor = ins.op == 0x73;
                const size_t first_pop = ctor ? 1u : 0u;
                std::array<Word, 4> call_args{};
                const auto total_params = callee_spec.args.size();
                require(total_params <= call_args.size(), "too many Array.Fill call args");
                for (size_t i = total_params; i > first_pop; --i) {
                    const Tag expected = *(callee_spec.args.begin() + (i - 1));
                    if (callee_role == KeepAlive && role == ObjectGetType && i == 1) {
                        call_args[0] = pop(Tag::Array);
                    } else {
                        call_args[i - 1] = pop(expected);
                    }
                }
                if (callee_role == ThrowNull || callee_role == ThrowStart || callee_role == ThrowCount) {
                    require(!frame.top, "residual stack before ThrowHelper");
                    if (verify) {
                        fallthrough = false;
                        break;
                    }
                    run_throw_helper(callee_role, method, ins,
                                     callee_role == ThrowNull ? static_cast<uint32_t>(call_args[0].value) : 0u,
                                     depth);
                    return {};
                }
                if (verify) {
                    const Tag ret_tag = ctor
                        ? (callee_role == SpanCtor ? Tag::SpanValue : Tag::NativeHandleVal)
                        : callee_spec.result;
                    if (ret_tag != Tag::Empty) {
                        const bool known = callee_role == VectorAccel;
                        push({ret_tag, 0, known});
                    }
                    break;
                }
                if (callee_role == IsSubclassOf || callee_role == GetRuntimeTypeSlow ||
                    callee_role == TypeEquals) {
                    fail_at(5, method, ins.il, "unreachable Array.Fill runtime branch");
                    return {};
                }
                const auto& callee_method = *graph.bodies[callee_role].fn.method;
                if (depth >= options->max_depth) {
                    fail_at(7, method, ins.il, "array fill call depth");
                    return {};
                }
                const ir::Instruction call_ins{ir::Op::Call, ins.il, 0, 0,
                                               callee_method.parameter_count, callee_role, ins.operand};
                if (options->on_safepoint) options->on_safepoint(options->user, method, call_ins, depth);
                if (options->on_call) options->on_call(options->user, method, call_ins, callee_method);
                if (callee_role >= ManagedCount) {
                    event(method, ins, callee_method, "service");
                    const auto sv = invoke_service(callee_role, call_args, method, ins);
                    if (result.status) return {};
                    if (callee_spec.result != Tag::Empty) push(sv);
                } else {
                    if (ctor) {
                        if (callee_role == SpanCtor) {
                            if (span_created) {
                                fail_at(3, method, ins.il, "duplicate Span construction");
                                return {};
                            }
                            span_created = true;
                            call_args[0] = {Tag::SpanAddr, 1};
                        } else if (callee_role == TypeHandleCtor) {
                            native_handle_addr = 0;
                            call_args[0] = {Tag::NativeHandleAddr, 1};
                        }
                    }
                    event(method, ins, callee_method, "enter");
                    const auto ret = execute_body(callee_role, call_args, depth + 1);
                    if (result.status) {
                        if (result.status == 6) event(method, ins, callee_method, "unwind");
                        return {};
                    }
                    event(method, ins, callee_method, "return");
                    if (ctor) {
                        if (callee_role == SpanCtor) push({Tag::SpanValue, 1});
                        else if (callee_role == TypeHandleCtor) push({Tag::NativeHandleVal, native_handle_addr});
                    } else if (callee_spec.result != Tag::Empty) {
                        push(ret);
                    }
                }
                break;
            }
            case 0x2a: {
                Word ret{};
                if (spec.result != Tag::Empty) ret = pop(spec.result);
                require(!frame.top, "leftover operands on Array.Fill return");
                if (verify) {
                    ++returns;
                    fallthrough = false;
                } else {
                    return ret;
                }
                break;
            }
            default:
                require(false, "unsupported Array.Fill instruction");
            }

            if (verify) {
                if (fallthrough) merge(next_pc, frame);
            } else if (!jumped) {
                pc = next_pc;
            }
        }
        if (verify) {
            require(returns > 0, "Array.Fill body has no reachable return");
            for (size_t i = 0; i < incoming.size(); ++i) {
                const bool excluded = (role == SpanHelpersFill && i >= 4 && i < body.skip_end);
                if (excluded) require(!incoming[i].reached, "excluded SIMD Fill block reached");
            }
            return {};
        }
        fail_at(3, method, static_cast<uint32_t>(method.il_size), "missing Array.Fill return");
        return {};
    }
};

void LinkedArrayFill::CoreGraph::Binder::verify_all() {
    for (unsigned i = 0; i < ThrowNull; ++i) {
        const auto role = static_cast<Role>(i);
        const auto& spec = rule(role);
        std::array<Word, 4> args{};
        size_t idx = 0;
        for (const auto tag : spec.args) args[idx++] = {tag, 0, false};
        Execution exec{graph};
        exec.verify = true;
        exec.execute_body(role, args, 1);
    }
}

LinkedArrayFill::CoreGraph::CoreGraph(const Module& core, const Method& entry) : image(&core.image) {
    require(linked_core_module(core), "expected CoreLib module for Array.Fill");
    Binder binder{*this, core, core.tables};
    binder.resolve_types();
    binder.resolve_methods(entry);
    for (unsigned i = 0; i < ManagedCount; ++i) binder.decode_body(static_cast<Role>(i));
    binder.verify_exceptions();
    binder.verify_all();
}

std::shared_ptr<const LinkedArrayFill::CoreGraph> LinkedArrayFill::build_graph(
    const Module& core, const Method& method) {
    return std::make_shared<CoreGraph>(core, method);
}

LinkedArrayFill::LinkedArrayFill(std::shared_ptr<const CoreGraph> graph, Closure closure)
    : graph_(std::move(graph)),
      closure_(closure),
      signature_{{}, {closure.array_type, closure.value_type, {Kind::I32}, {Kind::I32}}, false} {}

const Image& LinkedArrayFill::image() const { return *graph_->image; }
const Method& LinkedArrayFill::target() const { return *graph_->bodies[CoreGraph::FillRange].fn.method; }
size_t LinkedArrayFill::bytes() const { return graph_->total_bytes; }

interp::Result LinkedArrayFill::execute(const Target& target, int32_t start_index, int32_t count,
                                        const interp::Options& options, LinkedListItem::Trace* trace,
                                        Fault* fault) const {
    if (trace) trace->used = 0;
    if (fault) *fault = {};
    CoreGraph::Execution exec{*graph_, &closure_, &target, &options, trace, fault};
    if (!options.max_depth) {
        exec.fail_at(7, this->target(), 0, "array fill call depth");
        return exec.result;
    }
    exec.fill_start = static_cast<uint32_t>(start_index);
    exec.fill_count = static_cast<uint32_t>(count);
    std::array<CoreGraph::Word, 4> args{};
    args[0] = {CoreGraph::Tag::Array, target.array_id};
    args[1] = {CoreGraph::Tag::Element, 0};
    args[2] = {CoreGraph::Tag::I32, static_cast<uint32_t>(start_index)};
    args[3] = {CoreGraph::Tag::I32, static_cast<uint32_t>(count)};
    (void)exec.execute_body(CoreGraph::FillRange, args, 1);
    return exec.result;
}
