// Included inside novaclr::vm::typed, beside generic_query. The public
// overloads, the RuntimeType filters and DefaultBinder run their original IL.
// Candidate metadata belongs to the calling loader and never to this graph.
namespace member_search {
namespace {

constexpr auto builder = "System.RuntimeType+ListBuilder`1";
constexpr auto span = "System.ReadOnlySpan`1";
constexpr auto writable_span = "System.Span`1";
constexpr auto unicode_info = "System.Globalization.CharUnicodeInfo";
constexpr auto cache = "System.RuntimeType+RuntimeTypeCache";
constexpr auto member_cache = "System.RuntimeType+RuntimeTypeCache+MemberInfoCache`1";
constexpr auto member_map = "System.Reflection.CerHashtable`2";
constexpr auto method_info = "System.Reflection.RuntimeMethodInfo";
constexpr auto ctor_info = "System.Reflection.RuntimeConstructorInfo";
constexpr auto property_info = "System.Reflection.RuntimePropertyInfo";
constexpr auto field_info = "System.Reflection.RuntimeFieldInfo";
constexpr auto rt_field_info = "System.Reflection.RtFieldInfo";
constexpr auto ambiguous = "System.Reflection.AmbiguousMatchException";
constexpr auto range_error = "System.ArgumentOutOfRangeException";
constexpr auto text_builder = "System.Text.ValueStringBuilder";
constexpr auto type_aux = "System.Runtime.CompilerServices.MethodTableAuxiliaryData";

bool managed(const Module& core, const Method& method) {
    const auto& name = method.name;
    const auto& type = method.type;
    if (type == "System.Type")
        return name == "GetMethod" || name == "GetConstructor" || name == "GetProperty" ||
               name == "GetField" || name == "GetFields" || name == "get_IsInterface" || name == "IsSubclassOf" ||
               name == "get_DefaultBinder" ||
               name == "GetTypeFromHandle" || name == "get_IsValueType" ||
               name == "get_IsPrimitive" || name == "get_IsByRef" || name == "op_Equality" ||
               name == "get_IsNested" || name == "get_HasElementType" ||
               name == "GetRootElementType" || name == "FormatTypeName" ||
               name == "op_Inequality" || name == "Equals" || name == "GetTypeCode" || name == "GetRuntimeTypeCode";
    if (type == "System.RuntimeType")
        return name == "GetMethodImpl" || name == "GetMethodImplCommon" || name == "GetConstructorImpl" ||
               name == "GetPropertyImpl" || name == "GetPropertyCandidates" || name == "IsEquivalentTo" ||
               name == "GetField" || name == "GetFields" || name == "GetFieldCandidates" ||
               name == "FilterApplyPrefixLookup" ||
               name == "GetMethodCandidates" || name == "GetConstructorCandidates" || name == "FilterHelper" ||
               name == "FilterApplyMethodInfo" || name == "FilterApplyConstructorInfo" ||
               name == "FilterApplyMethodBase" || name == "get_UnderlyingSystemType" ||
               name == "IsAssignableFrom" || name == "IsPrimitiveImpl" || name == "IsByRefImpl" ||
               name == "GetCorElementType" || name == "GetNativeTypeHandle" || name == "get_TypeHandle" ||
               name == "GetTypeCodeImpl" || name == "get_IsActualEnum" || name == "get_Cache" ||
               name == "get_BaseType" || name == "GetBaseType" || name == "get_IsActualInterface" ||
               name == "GetParentType" || name == "get_DeclaringType" || name == "GetUnderlyingNativeHandle" ||
               name == "HasElementTypeImpl" || name == "GetElementType" || name == "get_Name" ||
               name == "ToString" || name == "IsValueTypeImpl" || name == "GetEnumUnderlyingType";
    if (type == "System.Enum")
        return name == "InternalGetUnderlyingType" || name == ".cctor";
    if (type == "System.DefaultBinder")
        return name == ".ctor" || name == "SelectMethod" || name == "ExactBinding" ||
               name == "SelectProperty" || name == "FindMostSpecificProperty" ||
               name == "FindMostSpecificMethod" || name == "FindMostSpecific" || name == "FindMostSpecificType" ||
               name == "CompareMethodSig" || name == "CanChangePrimitive" || name == "get_PrimitiveConversions" ||
               name == "GetHierarchyDepth" || name == "FindMostDerivedNewSlotMeth";
    if (type == builder)
        return name == ".ctor" || name == "get_Item" || name == "get_Count" || name == "Add" || name == "ToArray";
    if (type == property_info)
        return name == "get_BindingFlags" || name == "get_DeclaringType" || name == "get_PropertyType" ||
               name == "GetIndexParameters" || name == "GetIndexParametersSpan" || name == "get_Signature" ||
               name == "get_Name" || name == "ToString";
    if (type == field_info)
        return name == "get_BindingFlags" || name == "get_DeclaringType" || name == "ToString";
    if (type == rt_field_info)
        return name == "System.IRuntimeFieldInfo.get_Value" || name == "get_FieldType" ||
               name == "get_Name" || name == "Equals";
    if (type == "System.Reflection.FieldInfo")
        return name == "op_Equality" || name == "op_Inequality";
    if (type == "System.Reflection.Metadata.MetadataUpdater") return name == "get_IsSupported";
    if (type == ctor_info || type == method_info)
        return name == "get_BindingFlags" || name == "GetParametersAsSpan" || name == "FetchNonReturnParameters" ||
               name == "get_DeclaringType" || name == "get_CallingConvention" || name == "get_Signature" ||
               name == "get_Name" || name == "ToString" || name == "get_ReturnType" ||
               name == "get_IsGenericMethod" || name == "get_GenericParameterCount" ||
               name == "System.IRuntimeMethodInfo.get_Value";
    if (type == cache)
        return name == "GetFieldList" || name == "GetPropertyList" || name == "GetMethodList" ||
               name == "GetConstructorList" || name == "GetMemberList" ||
               name == "GetMemberCache" || name == "get_TypeCode" || name == "set_TypeCode" ||
               name == "get_IsGlobal" || name == "GetRuntimeType" || name == "GetEnclosingType" ||
               name == "GetName" || name == "GetToString" || name == "ConstructName";
    if (type == "System.Reflection.MethodBase") return name == "GetParameterTypes" || name == "AppendParameters";
    if (type == "System.ThrowHelper") return name == "GetAmbiguousMatchException";
    if (type == "System.SR")
        return name == "get_Arg_AmbiguousMatchException_MemberInfo" || name == "UsingResourceKeys" ||
               name == "get_ArgumentOutOfRange_Generic_MustBeNonNegative" ||
               (name == "Format" && method.parameter_count == 3);
    if (type == range_error)
        return name == "ThrowIfNegative" || name == "ThrowNegative" || (name == ".ctor" && method.parameter_count == 3);
    if (type == "System.ArgumentException") return name == ".ctor" && method.parameter_count == 2;
    if (type == "System.Int32") return name == "IsNegative";
    if (type == ambiguous || type == "System.SystemException" || type == "System.Exception")
        return (name == ".ctor" && method.parameter_count <= 1) || name == "set_HResult";
    if (type == "System.Signature")
        return name == "get_CallingConvention" || name == "get_ReturnType" || name == "get_Arguments";
    if (type == "System.RuntimeMethodHandle")
        return name == "GetName" || name == "GetUtf8Name" || (method.il_size &&
               (name == "HasMethodInstantiation" || name == "GetGenericParameterCount" ||
                name == "ConstructInstantiation" || name == "EnsureNonNullMethodInfo"));
    if (type == "System.RuntimeMethodHandleInternal" || type == "System.Runtime.CompilerServices.QCallTypeHandle" ||
        type == "System.Runtime.CompilerServices.StringHandleOnStack" || type == "System.TwoObjects")
        return name == ".ctor";
    if (type == "<PrivateImplementationDetails>")
        return name == "InlineArrayAsReadOnlySpan" || name == "InlineArrayFirstElementRef" ||
               name == "InlineArrayElementRef";
    if (type == "System.Runtime.InteropServices.MemoryMarshal") return name == "CreateReadOnlySpan" || name == "GetReference";
    if (type == type_aux || type == "System.Runtime.CompilerServices.TypeDesc")
        return name == "get_ExposedClassObject";
    if (type == member_cache) return name == "GetMemberList";
    if (type == member_map) return name == "get_Item" || name == "GetHashCodeHelper";
    if (type == "System.Runtime.InteropServices.GCHandle") return name == "InternalGet";
    if (type == "System.Threading.Volatile") return name == "Read";
    if (type == "System.GC") return name == "KeepAlive";
    if (type == "System.String") return name == "op_Equality" || name == "Equals" || name == "GetNonRandomizedHashCode" ||
        name == "ToLowerInvariant" || name == "GetRawStringData" || (name == "FastAllocateString" && method.il_size) ||
        name == "get_Length" || (name == "Format" && method.parameter_count == 3);
    if (type == "System.Globalization.GlobalizationMode" || type == "System.Globalization.GlobalizationMode+Settings")
        return name == "get_Invariant";
    if (type == "System.Globalization.TextInfo" || type == "System.Globalization.InvariantModeCasing" ||
        type == "System.Globalization.SurrogateCasing") return name == "ToLower";
    if (type == unicode_info)
        return name == "ToLower" || name == "GetCategoryCasingTableOffsetNoBoundsChecks" ||
               name == "get_CategoryCasingLevel1Index" || name == "get_CategoryCasingLevel2Index" ||
               name == "get_CategoryCasingLevel3Index" || name == "get_LowercaseValues";
    if (type == "System.Char") return name == "IsHighSurrogate" || name == "IsLowSurrogate" || name == "IsBetween";
    if (type == "System.Text.UnicodeUtility")
        return name == "GetScalarFromUtf16SurrogatePair" || name == "GetUtf16SurrogatesFromSupplementaryPlaneScalar" ||
               name == "IsValidCodePoint";
    if (type == "System.MemoryExtensions") return name == "AsSpan" && method.parameter_count == 1;
    if (type == "System.Numerics.BitOperations") return name == "RotateLeft";
    if (type == span || type == writable_span)
        return name == ".ctor" || name == "get_Length" || name == "get_IsEmpty" ||
               name == "get_Item" || name == "op_Implicit" || name == "Slice" || name == "CopyTo" || name == "ToArray";
    if (type == "System.Array") return name == "Clone" || name == "Resize";
    if (type == "System.Object") return name == ".ctor" || name == "MemberwiseClone";
    if (type == "System.Buffer") return name == "Memmove" || name == "BulkMoveWithWriteBarrier";
    if (type == "System.Threading.Interlocked")
        return name == "CompareExchange" && ((method.calling_convention & 0x10u) ||
               (method.signature_size > 2 && core.image.bytes.at(method.signature_offset + 2) == 0x1c));
    if (type == "System.Runtime.CompilerServices.Unsafe") return name == "IsNullRef";
    if (type == "System.Runtime.CompilerServices.ObjectHandleOnStack") return name == ".ctor" || name == "Create";
    if (type == "System.RuntimeFieldHandle")
        return name == "GetRuntimeFieldInfo" || name == "IsNullHandle" || name == "GetRVAFieldInfo";
    if (type == "System.RuntimeFieldHandleInternal") return name == ".ctor";
    if (type == "System.Reflection.RtFieldInfo") return name == "System.IRuntimeFieldInfo.get_Value";
    if (type == "System.RuntimeTypeHandle")
        return name == "CanCastTo" || name == "IsPrimitive" || name == "IsByRef" ||
               name == ".ctor" || name == "ToIntPtr" || name == "get_Value" ||
               name == "GetRuntimeType" || name == "HasElementType" || name == "GetDeclaringType" ||
               name == "GetElementType" ||
               name == "GetNativeHandle" || name == "GetRuntimeTypeChecked" || name == "GetRuntimeTypeFromHandle" ||
               ((name == "ConstructName" || name == "IsEquivalentTo") && method.il_size);
    if (type == "System.Runtime.CompilerServices.TypeHandle")
        return name == ".ctor" || name == "get_IsTypeDesc" || name == "AsMethodTable" ||
               name == "AsTypeDesc" || name == "TypeHandleOf" ||
               name == "CanCastToForReflection" || name == "TryCanCastTo" || name == "CanCastToWorker" ||
               (name == "GetCorElementType" && method.il_size);
    if (type == "System.Runtime.CompilerServices.CastHelpers") return name == "IsNullableForType";
    if (type == "System.Runtime.CompilerServices.MethodTable")
        return name == "get_IsNullable" || name == "get_IsPrimitive" || name == "get_IsValueType" ||
               name == "get_HasComponentSize" || name == "get_ContainsGCPointers" || name == "get_IsInterface";
    if (type == "System.Runtime.CompilerServices.RuntimeHelpers")
        return name == "IsPrimitiveType" || name == "IsKnownConstant" || name == "CreateSpan" ||
               name == "GetSpanDataFrom" || name == "GetRawData" || name == "GetRawObjectDataSize";
    return (type == "System.Reflection.Binder" && name == ".ctor") ||
           (type == "System.Reflection.MethodInfo" && name == "op_Equality") ||
           (type == "System.Reflection.RuntimeParameterInfo" && name == "get_ParameterType") ||
           (type == "System.Reflection.SignatureTypeExtensions" && name == "MatchesParameterTypeExactly") ||
           (type == "System.Math" && name == "Min");
}

struct Graph {
    const Module& core;
    std::map<uint32_t, Function> functions;
    std::map<uint32_t, const Method*> calls;
    std::map<std::pair<uint32_t, uint32_t>, const Method*> overrides;
    std::map<const Contract*, Bound> casts;
    const Bound* cast_lookup = nullptr;
    const generic_query::Body* guard = nullptr;
    const generic_query::Body* utf8_ctor = nullptr;
    const generic_query::Body* utf8_text = nullptr;
    const Method* type_display = nullptr;
    const Method* member_display = nullptr;
    const Method* enum_cctor = nullptr;
    uint32_t enum_types_field = 0;
    const Method* entry_method = nullptr;
    std::unique_ptr<generic_query::DiagnosticProgram> diagnostics;
    std::unique_ptr<LinkedInterpolation> buffers;
    std::unique_ptr<LinkedInterpolation> signed_format;
    const Method* is_negative = nullptr;
    uint32_t int_token = 0;
    std::map<uint32_t, uint32_t> literals;
    std::map<uint32_t, uint32_t> tables;
    uint32_t enum_token = 0;
    uint32_t value_type_token = 0;
    uint32_t array_token = 0;
    uint32_t string_token = 0, char_token = 0, byte_token = 0;
    std::map<uint32_t, std::vector<uint8_t>> unicode_tables;
    uint32_t void_token = 0;
    uint32_t runtime_token = 0;
    uint32_t binder_token = 0;
    uint32_t conversion_token = 0;
    uint32_t list_element = 0;
    uint32_t index_element = 0;
    uint32_t rt_field_token = 0;
    bool property = false;
    bool field_mode = false;
    bool field_list = false;
    std::unique_ptr<LinkedArrayEmpty> empty_indices;
    std::map<uint32_t, uint32_t> arguments;
    size_t bytes = 0;

    Graph(const Module& module, uint32_t token, std::map<const generic_query::Declaration*, generic_query::Body>& bodies)
        : core(module) {
        // MethodImpl resolution, field contracts and supported intrinsic edges
        // below describe this exact x64 CoreLib. A different build is unbound.
        constexpr std::string_view digest = "69d56e12535d3a8f2f8f89ac8f97577e6dc788d26f2e7b69be8fb5f6ff17ff28";
        constexpr auto hex = "0123456789abcdef";
        size_t i = 0;
        for (const auto value : core.image.sha256) {
            require(digest[i] == hex[value >> 4] && digest[i + 1] == hex[value & 15], "unsupported binder image");
            i += 2;
        }
        generic_query::Binding linker{{core, {}, {}}, bodies};
        linker.index();
        for (const auto& part : array_identities) {
            const auto name = part.name.substr(0, part.name.size() - 2);
            const auto token_id = linker.types.at(std::string(name));
            const auto type_id = static_cast<uint32_t>(part.element_kind);
            literals.emplace(token_id, type_id);
            tables.emplace(type_id, token_id);
        }
        enum_token = linker.types.at("System.Enum");
        value_type_token = linker.types.at("System.ValueType");
        array_token = linker.types.at("System.Array");
        string_token = linker.types.at("System.String");
        char_token = linker.types.at("System.Char");
        byte_token = linker.types.at("System.Byte");
        void_token = linker.types.at("System.Void");
        runtime_token = linker.types.at("System.RuntimeType");
        binder_token = linker.types.at("System.Reflection.Binder");
        conversion_token = linker.types.at("System.DefaultBinder+Primitives");
        const auto& t = core.tables;
        const auto underlying = t.get(2, conversion_token & mask, 4);
        require(core.classes.at(conversion_token).base == enum_token &&
                t.string(t.get(4, underlying, 1)) == "value__" &&
                linker.matches(t.blob(t.get(4, underlying, 2)), {6, 8}),
                "invalid primitive conversion enum");
        tables.emplace(enum_token, enum_token);
        tables.emplace(value_type_token, value_type_token);
        tables.emplace(array_token, array_token);
        const auto decimal_token = linker.types.at("System.Decimal");
        const auto datetime_token = linker.types.at("System.DateTime");
        literals.emplace(decimal_token, static_cast<uint32_t>(Kind::Decimal));
        literals.emplace(datetime_token, static_cast<uint32_t>(Kind::DateTime));
        tables.emplace(static_cast<uint32_t>(Kind::Decimal), decimal_token);
        tables.emplace(static_cast<uint32_t>(Kind::DateTime), datetime_token);
        const auto null_check = linker.method_named("System.ArgumentNullException", "ThrowIfNull", {0,2,1,0x1c,0xe});
        guard = &linker.bind(null_check, 0x28, nullptr, 1);
        bytes = linker.total;
        const auto guard_bytes = bytes;
        const auto& root = definition(token);
        property = root.name == "GetProperty";
        field_mode = root.name == "GetField" || root.name == "GetFields";
        field_list = root.name == "GetFields";
        rt_field_token = linker.types.at(rt_field_info);
        const bool display_only = root.type == "System.Reflection.MethodInfo" && root.name == "MakeGenericMethod";
        require(display_only || (root.type == "System.Type" &&
                (root.name == "GetMethod" || root.name == "GetConstructor" || property || field_mode)),
                "unexpected member entry");
        const bool ctor = root.name == "GetConstructor";
        int_token = linker.types.at("System.Int32");
        is_negative = &definition(linker.method_named("System.Int32", "IsNegative", {0,1,2,8}));
        linker.check_layout(MdUtf8, {"m_pStringHeap", "m_StringHeapByteLength"});
        linker.check_layout(QCallType, {"_ptr", "_handle"});
        linker.check_layout(StringHandle, {"_ptr"});
        linker.check_layout(MethodHandleType, {"m_handle"});
        linker.check_layout(AuxiliaryData, {"Flags", "LoaderModule", "ExposedClassObjectRaw"});
        const auto md = generic_query::md_utf8;
        utf8_ctor = &linker.bind(linker.method_named(md, ".ctor", {0x20,1,1,0xf,1}), 0x73, nullptr, 1);
        utf8_text = &linker.bind(linker.method_named(md, "ToString", {0x20,0,14}), 0x6f, nullptr, 1);
        type_display = &definition(linker.method_named("System.RuntimeType", "ToString", {0x20,0,14}));
        const auto display_type = field_mode ? field_info : property ? property_info : ctor ? ctor_info : method_info;
        member_display = &definition(linker.method_named(display_type, "ToString", {0x20,0,14}));
        bind(*type_display, ctor);
        bind(*member_display, ctor);
        enum_cctor = &definition(linker.method_named("System.Enum", ".cctor", {0, 0, 1}));
        bind(*enum_cctor, ctor);
        const auto& enum_init = functions.at(enum_cctor->token).code;
        require(enum_init.size() >= 2 && enum_init[enum_init.size() - 2].op == 0x80 &&
                enum_init.back().op == 0x2a, "invalid enum table initializer");
        enum_types_field = enum_init[enum_init.size() - 2].operand;
        list_element = linker.types.at(field_mode ? "System.Reflection.FieldInfo" :
                                       property ? "System.Reflection.PropertyInfo" :
                                       ctor ? "System.Reflection.ConstructorInfo" : "System.Reflection.MethodInfo");
        if (property || field_list) {
            index_element = property ? linker.types.at("System.Reflection.ParameterInfo") : list_element;
            require(!core.classes.at(index_element).value_type, "invalid property index element type");
            const auto empty = linker.method_named("System.Array", "Empty", {0x10, 1, 0, 0x1d, 0x1e, 0});
            empty_indices = std::make_unique<LinkedArrayEmpty>(core, empty, linker.types.at("System.Array"),
                Kind::ObjectArray, local_vector_identity(index_element), &core.image, index_element);
            bytes += empty_indices->initializer().method->il_size;
        }
        require(!core.classes.at(list_element).value_type, "invalid member vector element type");
        entry_method = display_only ? &root : (root.il_size ? &root : &resolve(token, ctor));
        if (!display_only) bind(*entry_method, ctor);
        for (const auto& edge : calls) {
            const auto& method = *edge.second;
            if (method.type == "System.RuntimeMethodHandle" && method.name == "ConstructInstantiation" &&
                !method.il_size) linker.check_import(method, "RuntimeMethodHandle_ConstructInstantiation");
            if (method.type == "System.SpanHelpers" && method.name == "Memmove")
                require(linker.intrinsics.count(method.token) &&
                        linker.matches({method.signature_offset, method.signature_size}, {0,3,1,0x10,5,0x10,5,0x19}),
                        "invalid casing copy intrinsic");
            if (method.type == "System.RuntimeTypeHandle" && !method.il_size) {
                if (method.name == "ConstructName") linker.check_import(method, "RuntimeTypeHandle_ConstructName");
                if (method.name == "IsEquivalentTo") linker.check_import(method, "RuntimeTypeHandle_IsEquivalentTo");
                if (method.name == "GetDeclaringTypeHandle")
                    linker.check_import(method, "RuntimeTypeHandle_GetDeclaringTypeHandle");
                if (method.name == "GetDeclaringTypeHandleForGenericVariable")
                    linker.check_import(method, "RuntimeTypeHandle_GetDeclaringTypeHandleForGenericVariable");
            }
            if (method.type == "System.Runtime.CompilerServices.RuntimeHelpers" &&
                method.name == "AllocateUninitializedClone")
                linker.check_import(method, "ObjectNative_AllocateUninitializedClone");
            if (method.type == "System.RuntimeFieldHandle" && method.name == "<GetRVAFieldInfo>g____PInvoke|24_0")
                linker.check_import(method, "RuntimeFieldHandle_GetRVAFieldInfo");
            if (method.type == "System.Runtime.CompilerServices.TypeHandle" && !method.il_size) {
                if (method.name == "CanCastTo_NoCacheLookup")
                    linker.check_import(method, "TypeHandle_CanCastTo_NoCacheLookup");
                if (method.name == "GetCorElementType")
                    linker.check_import(method, "TypeHandle_GetCorElementType");
            }
            if (method.type != cache_type || method.name != "TryGet") continue;
            Linker probe{{core, linker.types, linker.intrinsics}, casts};
            probe.check_layout(CastEntry, {"_version", "_source", "_targetAndResult"});
            probe.check_layout(VolatileUInt, {"Value"});
            probe.check_layout(VolatileWord, {"Value"});
            cast_lookup = &probe.bind(method.token);
            Interpreter verifier;
            for (const auto& item : casts)
                if (item.first->service == Service::Managed) verifier.run<true>(item.second, {}, 1);
            bytes += probe.total;
        }
        require(bytes <= 32768, "member search graph limit");
        // Reuse the original FormatHelper graph and the existing closed
        // ArrayPool<Char> interpreter. Their IL has separate binding limits.
        diagnostics = std::make_unique<generic_query::DiagnosticProgram>(linker);
        buffers = std::make_unique<LinkedInterpolation>(core);
        if (functions.count(0x06000cb1)) {
            const auto& target = *diagnostics->methods.at(0x06001662).fn.method;
            signed_format = std::make_unique<LinkedInterpolation>(core, target);
            bytes += signed_format->bytes();
        }
        bytes += linker.total - guard_bytes + buffers->bytes();
    }

    const Method& definition(uint32_t token) const {
        require(token >> 24 == 6 && (token & mask) && (token & mask) <= core.image.methods.size(),
                "member search requires MethodDef");
        const auto& method = core.image.methods.at((token & mask) - 1);
        require(method.token == token && core.owners.count(token), "invalid binder MethodDef");
        return method;
    }

    const Method& lookup(uint32_t owner, std::string_view name, size_t offset, size_t size) const {
        const auto& t = core.tables;
        const auto rid = owner & mask;
        const auto last = rid == t.count(2) ? t.count(6) + 1 : t.get(2, rid + 1, 5);
        const auto* sig = core.image.bytes.data() + offset;
        const Method* found = nullptr;
        for (auto i = t.get(2, rid, 5); i < last; ++i) {
            const auto& m = definition(0x06000000u | i);
            if (m.name != name || m.signature_size != size ||
                !std::equal(sig, sig + size, core.image.bytes.data() + m.signature_offset)) continue;
            require(!found, "ambiguous binder signature");
            found = &m;
        }
        require(found, "missing binder signature");
        return *found;
    }

    const Method& resolve(uint32_t token, bool ctor) const {
        const auto& t = core.tables;
        if (token >> 24 == 43) {
            const auto coded = t.get(43, token & mask, 0);
            token = (coded & 1 ? 0x0a000000u : 0x06000000u) | (coded >> 1);
        }
        if (token >> 24 == 10) {
            const auto row = token & mask;
            const auto parent = t.get(10, row, 0);
            require((parent & 7) == 4, "unsupported binder MemberRef");
            const auto spec = metadata::read_type_spec(core.pe, t, 0x1b000000u | (parent >> 3), {2, 1});
            require(spec.type.kind == metadata::ElementType::GenericInst && !spec.type.children.empty(),
                    "invalid binder TypeSpec");
            const auto sig = t.blob(t.get(10, row, 2));
            const auto& target = lookup(spec.type.children[0].type_token, t.string(t.get(10, row, 1)),
                                        sig.offset, sig.size);
            if (target.type == builder) {
                require(spec.type.children.size() == 2 && spec.type.children[1].kind == metadata::ElementType::Class &&
                        spec.type.children[1].type_token == list_element, "invalid member list instantiation");
            }
            return target;
        }
        const auto& m = definition(token);
        std::string_view impl;
        if (m.type == "System.Type" && (m.name == "GetMethodImpl" || m.name == "GetConstructorImpl" ||
            m.name == "GetPropertyImpl" || m.name == "IsEquivalentTo" ||
            (field_mode && ((m.name == "GetField" && m.parameter_count == 2) ||
                       (m.name == "GetFields" && m.parameter_count == 1))) ||
            m.name == "IsAssignableFrom" || m.name == "get_UnderlyingSystemType" ||
            m.name == "IsPrimitiveImpl" || m.name == "IsByRefImpl" || m.name == "get_TypeHandle" ||
            m.name == "GetTypeCodeImpl" || m.name == "IsValueTypeImpl" || m.name == "get_BaseType" ||
            m.name == "GetElementType" || m.name == "HasElementTypeImpl" || m.name == "GetEnumUnderlyingType"))
            impl = "System.RuntimeType";
        if (m.type == "System.Reflection.Binder" && (m.name == "SelectMethod" || m.name == "SelectProperty"))
            impl = "System.DefaultBinder";
        if (property && m.type == "System.Reflection.PropertyInfo" &&
            (m.name == "GetIndexParameters" || m.name == "get_PropertyType")) impl = property_info;
        if (field_mode && m.type == "System.Reflection.FieldInfo" && m.name == "get_FieldType") impl = rt_field_info;
        if (m.type == "System.Reflection.ParameterInfo" && m.name == "get_ParameterType")
            impl = "System.Reflection.RuntimeParameterInfo";
        if (m.type == "System.Object" && m.name == "Equals" && m.parameter_count == 1)
            impl = "System.String";  // Only the CerHashtable<string, T[]> key is an Object receiver.
        if (m.type == "System.IRuntimeFieldInfo" && m.name == "get_Value") {
            for (const auto& method : core.image.methods)
                if (method.type == "System.Reflection.RtFieldInfo")
                    return lookup(core.owners.at(method.token), "System.IRuntimeFieldInfo.get_Value",
                                  m.signature_offset, m.signature_size);
            throw metadata::ParseError{5, m.signature_offset, "unbound runtime field handle"};
        }
        if ((m.type == "System.Reflection.MethodBase" && (m.name == "GetParametersAsSpan" ||
             m.name == "get_CallingConvention" || m.name == "get_IsGenericMethod")) ||
            (m.type == "System.Reflection.MemberInfo" && (m.name == "get_DeclaringType" || m.name == "get_Name")) ||
            (m.type == "System.Reflection.MethodInfo" && (m.name == "get_ReturnType" ||
                                                          m.name == "get_GenericParameterCount")))
            impl = field_mode && m.type == "System.Reflection.MemberInfo"
                       ? (m.name == "get_Name" ? rt_field_info : field_info) :
                   property && m.type == "System.Reflection.MemberInfo" ? property_info :
                   ctor ? ctor_info : method_info;
        if (m.type == "System.IRuntimeMethodInfo" && m.name == "get_Value") {
            for (const auto& method : core.image.methods)
                if (method.type == (ctor ? ctor_info : method_info))
                    return lookup(core.owners.at(method.token), "System.IRuntimeMethodInfo.get_Value",
                                  m.signature_offset, m.signature_size);
            throw metadata::ParseError{5, m.signature_offset, "unbound runtime method handle"};
        }
        if (impl.empty()) return m;
        for (const auto& method : core.image.methods)
            if (method.type == impl)
                return lookup(core.owners.at(method.token), m.name, m.signature_offset, m.signature_size);
        throw metadata::ParseError{5, m.signature_offset, "unbound binder override"};
    }

    const Method& call(const Method& caller, uint32_t operand) const {
        const auto it = overrides.find({caller.token, operand});
        return it == overrides.end() ? *calls.at(operand) : *it->second;
    }

    void bind(const Method& method, bool ctor) {
        const bool empty = empty_indices && empty_indices->entry().method == &method;
        if ((!empty && !managed(core, method)) || functions.count(method.token)) return;
        require(method.il_size && method.il_size <= 1024 && !method.has_sections && method.max_stack <= 16 &&
                method.local_count <= 24 && method.parameter_count < 12, "unsupported binder method body");
        auto& fn = functions[method.token];
        fn.origin = &core.image;
        fn.method = &method;
        fn.owner = core.owners.at(method.token);
        decode(core, fn);
        if (method.type == unicode_info && !fn.code.empty() && fn.code.front().op == 0x7f) {
            require(fn.code.size() == 4 && fn.code[1].op == 0x20 && fn.code[2].op == 0x73 &&
                    fn.code[3].op == 0x2a, "invalid Unicode table getter");
            const auto field = fn.code.front().operand;
            unicode_tables.emplace(field, metadata::read_core_byte_data(core.pe, core.tables, field, fn.code[1].operand));
        }
        bytes += method.il_size;
        require(bytes <= 32768, "member search graph limit");
        for (const auto& ins : fn.code) {
            if (ins.op != 0x28 && ins.op != 0x6f && ins.op != 0x73) continue;
            // Type and MethodBase implement the same MemberInfo slots. Bind
            // each virtual receiver using the IL site, not just the operand.
            if (ins.op == 0x6f && ins.operand >> 24 == 6) {
                const auto& slot = definition(ins.operand);
                const bool member = slot.type == "System.Reflection.MemberInfo" &&
                    (slot.name == "get_Name" || slot.name == "get_DeclaringType");
                const bool stringify = slot.type == "System.Object" && slot.name == "ToString";
                if ((method.type == "System.Type" && member) || stringify) {
                    require(ins.constraint || method.type == "System.Type", "unbound binder display slot");
                    const auto owner = ins.constraint ? ins.constraint : runtime_token;
                    const auto& target = lookup(owner, slot.name, slot.signature_offset, slot.signature_size);
                    overrides.emplace(std::make_pair(method.token, ins.operand), &target);
                    bind(target, ctor);
                    continue;
                }
                if (field_mode && method.type == "System.Reflection.FieldInfo" && method.name == "op_Equality" &&
                    slot.type == "System.Object" && slot.name == "Equals" && slot.parameter_count == 1) {
                    const auto& target = lookup(rt_field_token, "Equals", slot.signature_offset, slot.signature_size);
                    overrides.emplace(std::make_pair(method.token, ins.operand), &target);
                    bind(target, ctor);
                    continue;
                }
            }
            const bool repeat = calls.count(ins.operand) != 0;
            const auto& target = resolve(ins.operand, ctor);
            if (repeat) {
                if (property && target.type == "System.Buffer" && target.name == "Memmove" &&
                    method.type == span && (method.name == "ToArray" || method.name == "CopyTo")) {
                    const auto spec = metadata::read_method_spec(core.pe, core.tables, ins.operand, {1, 0});
                    require(spec.arguments.size() == 1 && spec.arguments.front().kind == metadata::ElementType::Var &&
                            !spec.arguments.front().variable, "invalid index parameter vector operation");
                }
                continue;
            }
            if (target.type == range_error && (target.name == "ThrowIfNegative" || target.name == "ThrowNegative")) {
                const bool outer = target.name == "ThrowIfNegative";
                const auto spec = metadata::read_method_spec(core.pe, core.tables, ins.operand,
                    outer ? metadata::GenericScope{} : metadata::GenericScope{0, 1});
                const auto expected = outer ? metadata::ElementType::I4 : metadata::ElementType::MethodVar;
                require(ins.op == 0x28 && (outer ? method.type == "System.Type" && method.name == "GetMethod" :
                         method.type == range_error && method.name == "ThrowIfNegative") &&
                        spec.arguments.size() == 1 && spec.arguments.front().kind == expected &&
                        !spec.arguments.front().variable, "invalid generic count guard");
                arguments.emplace(ins.operand, int_token);
            }
            if (target.type == "System.Numerics.INumberBase`1" && target.name == "IsNegative") {
                require(method.type == range_error && method.name == "ThrowIfNegative" &&
                        ins.op == 0x28 && ins.constraint == 0x1b00002b && ins.operand == 0x0a00024b,
                        "invalid constrained integer sign slot");
                calls.emplace(ins.operand, is_negative);
                bind(*is_negative, ctor);
                continue;
            }
            if (target.type == "System.Runtime.CompilerServices.TypeHandle" && target.name == "TypeHandleOf") {
                const auto spec = metadata::read_method_spec(core.pe, core.tables, ins.operand);
                const bool string = method.type == "System.String" && method.name == "FastAllocateString";
                require(spec.arguments.size() == 1 &&
                        (string ? spec.arguments.front().kind == metadata::ElementType::String :
                         spec.arguments.front().type_token == enum_token), "unexpected handle instantiation");
                arguments.emplace(ins.operand, string ? string_token : enum_token);
            }
            if (target.type == "System.Runtime.CompilerServices.RuntimeHelpers" && target.name == "CreateSpan") {
                const auto spec = metadata::read_method_spec(core.pe, core.tables, ins.operand);
                require(spec.arguments.size() == 1 && spec.arguments.front().type_token == conversion_token,
                        "unexpected binder span instantiation");
                arguments.emplace(ins.operand, conversion_token);
            }
            if (target.type == "System.Threading.Interlocked" && target.name == "CompareExchange" &&
                method.type == "System.Type" && method.name == "get_DefaultBinder") {
                const auto spec = metadata::read_method_spec(core.pe, core.tables, ins.operand);
                require(spec.arguments.size() == 1 && spec.arguments.front().type_token == binder_token,
                        "unexpected default binder slot");
                arguments.emplace(ins.operand, binder_token);
            }
            // Both ListBuilder<T> and ReadOnlySpan<char>.CopyTo reach the same
            // Buffer.Memmove<!!0> body. Forward the closed type on each frame.
            const bool resize = target.type == "System.Array" && target.name == "Resize";
            const bool move = target.type == "System.Buffer" && target.name == "Memmove";
            const bool probe = target.type == runtime && target.name == "IsReferenceOrContainsReferences";
            if (empty_indices && empty_indices->entry().method == &target) {
                const bool copy = (method.type == span || method.type == builder) && method.name == "ToArray";
                const auto spec = metadata::read_method_spec(core.pe, core.tables, ins.operand, {1, 0});
                require(spec.arguments.size() == 1, "invalid parameter array arity");
                const auto& element = spec.arguments.front();
                require(copy ? element.kind == metadata::ElementType::Var && !element.variable :
                               method.type == property_info && method.name == "GetIndexParametersSpan" &&
                               element.kind == metadata::ElementType::Class && element.type_token == index_element,
                        "invalid empty index parameter vector");
                arguments.emplace(ins.operand, index_element);
            } else if (move && property && method.type == span && method.name == "ToArray") {
                // GetIndexParameters copies a ReadOnlySpan<ParameterInfo>.
                // The same Memmove body also services Array.Resize<PropertyInfo>.
                const auto spec = metadata::read_method_spec(core.pe, core.tables, ins.operand, {1, 0});
                require(spec.arguments.size() == 1 && spec.arguments.front().kind == metadata::ElementType::Var &&
                        !spec.arguments.front().variable, "invalid index parameter vector operation");
                arguments.emplace(ins.operand, index_element);
            } else if (resize || move || probe) {
                const bool from_span = method.type == span &&
                    ((move && method.name == "CopyTo") || (probe && method.name == ".ctor"));
                const bool type_var = resize || from_span;
                const auto spec = metadata::read_method_spec(core.pe, core.tables, ins.operand,
                    type_var ? metadata::GenericScope{1, 0} : metadata::GenericScope{0, 1});
                const auto kind = type_var ? metadata::ElementType::Var : metadata::ElementType::MethodVar;
                require((from_span || method.type == (resize ? builder : move ? "System.Array" : "System.Buffer")) &&
                        spec.arguments.size() == 1 && spec.arguments.front().kind == kind &&
                        !spec.arguments.front().variable, "invalid member vector operation");
                if (from_span) arguments.emplace(ins.operand, move ? char_token : byte_token);
                else if (!probe) arguments.emplace(ins.operand, list_element);
            }
            calls.emplace(ins.operand, &target);
            bind(target, ctor);
        }
    }

    bool returns(const Method& method) const {
        const auto result = (method.calling_convention & 0x10) ? 3u : 2u;
        require(result < method.signature_size && method.parameter_count < 128, "bad binder return signature");
        return core.image.bytes.at(method.signature_offset + result) != 1;
    }
};

enum class Tag { Integer, Type, Method, Parameter, Text, Array, Address, Element, Cache, Builder, Binder,
                 MethodTable, Field, CacheHandle, Members, Map, Table, TextAddress, CastCache,
                 CloneHandle, VectorTable, VectorData, Rva, Auxiliary, Exposed, Signature, MethodHandle,
                 TextHandle, TypeHandle, Exception, MdName, Utf8, NameSlot, DisplayBuilder,
                 DisplaySpan, TypeDescriptor, TextInfo, TextSpan, UnicodeSpan, UnicodeAddress, BoxedInt };
struct Value {
    uint32_t bits = 0;
    Tag tag = Tag::Integer;
    uint32_t element = 0;
};
using Args = std::array<Value, 12>;

struct Engine {
    const Graph& graph;
    generic_query::Runner& common;
    const LinkedTypeQuery::Search& request;
    bool ctor;
    // Interior references are indices into this query's own slot and array
    // tables. No pointer or managed address is exported to the outer frame.
    std::vector<Value> slots{{}, {}, {}, {1}, {}, {}};
    std::vector<std::vector<Value>> arrays{{}};
    std::map<uint32_t, LinkedTypeQuery::Candidate> members{};
    std::map<uint32_t, Value> parameter_arrays{};
    std::map<uint32_t, Value> type_codes{};
    std::map<uint32_t, Value> enclosing_types{}, member_displays{}, member_names{};
    Value property_name{}, empty_parameters{}, enum_types{};
    std::map<std::pair<uint32_t, bool>, Value> type_names{};
    // Keep char arrays and pool state confined to the failure path.
    struct DisplayStorage {
        Chars characters{};
        StringPool texts{};
        LinkedInterpolation::NumberStatics statics{characters};
        LinkedInterpolation::Buffer buffer{};
    };
    std::unique_ptr<DisplayStorage> storage{};
    uint32_t hresult = 0;
    std::map<uint32_t, uint32_t> table_ids{};
    LinkedTypeTest::Cache cast_cache{};
    size_t bucket = 0;
    Value conversions{};
    Value candidates{}, keys{}, entries{}, empty_types{};

#include "vm/typed/linked_member_casing.inc"

    Value allocate(uint32_t length) {
        if (arrays.size() > 512 || length > 128) throw metadata::ParseError{7, 0, "binder array limit"};
        arrays.emplace_back(length);
        return {static_cast<uint32_t>(arrays.size() - 1), Tag::Array};
    }

    std::vector<Value>& items(Value array) {
        require(array.tag == Tag::Array && array.bits && array.bits < arrays.size(), "invalid binder array");
        return arrays[array.bits];
    }

    Value& item(Value array, uint32_t index) {
        auto& data = items(array);
        require(index < data.size(), "invalid binder array offset");
        return data[index];
    }

    Value& address(Value ref) {
        if (ref.tag == Tag::Element) return item({ref.bits, Tag::Array}, ref.element);
        if (ref.tag == Tag::NameSlot) return type_names.at({ref.bits, ref.element != 0});
        require(ref.tag == Tag::Address && ref.bits && ref.bits < slots.size(), "invalid binder address");
        return slots[ref.bits];
    }

    Value parameters(Value member) {
        require(member.tag == Tag::Method && members.count(member.bits), "invalid parameter owner");
        auto& array = parameter_arrays[member.bits];
        if (!array.bits) {
            const auto ids = request.parameters(member.bits);
            require(ids.size() == members.at(member.bits).count, "invalid parameter count");
            array = allocate(static_cast<uint32_t>(ids.size()));
            for (uint32_t i = 0; i < ids.size(); ++i) item(array, i) = {ids[i], Tag::Parameter};
        }
        return array;
    }

    // A private loader owns the member descriptors. Project its name index
    // as one immutable cache view for this request. CoreLib still probes
    // CerHashtable, filters candidates and applies the binder's overload rules.
    Value descriptors() {
        if (candidates.bits) return candidates;
        const bool list_all = ctor || graph.field_list;
        const auto list = request.members(list_all, ignore_case, list_all ? std::u16string_view{} : key_text(cache_key));
        candidates = allocate(static_cast<uint32_t>(list.size()));
        for (uint32_t i = 0; i < list.size(); ++i) {
            require(members.emplace(list[i].token, list[i]).second, "duplicate private member");
            item(candidates, i) = {list[i].token, Tag::Method};
        }
        return candidates;
    }

    uint32_t element(uint32_t id) const {
        for (const auto& part : array_identities)
            if (id == static_cast<uint32_t>(part.element_kind)) return part.element;
        if (array_identity(id)) return variable_rank(id) ? 0x14u : 0x1du;
        if (id == graph.enum_token || id == graph.value_type_token || id == graph.array_token ||
            id == graph.binder_token) return 0x12u;
        if (id == graph.void_token) return 0x01u;
        if (id == graph.conversion_token) return 0x08u;
        return request.element(id);
    }

    // Low bits encode TypeDesc tags in CoreLib. Carry the original loader
    // identity separately so shifting never truncates the high generation tag.
    Value table(uint32_t id) {
        if (!id) return {};
        auto& index = table_ids[id];
        if (!index) index = static_cast<uint32_t>(table_ids.size());
        const bool descriptor = ((id >> 24) == 0xf3 && element(id) == 0x1eu) ||
            (common.declaration.owner && (common.parameter(id) || element(id) == 0x10));
        return {(index << 3) | (descriptor ? 2u : 0u), Tag::MethodTable, id};
    }

    Value field(Value owner, uint32_t token, bool ref, const Value* store) {
        const auto& t = graph.core.tables;
        const auto name = t.string(t.get(token >> 24, token & mask, 1));
        if (store && owner.tag == Tag::Address) {
            if (token == 0x040016ff || token == 0x04001708) {
                require(store->tag == Tag::Address && store->bits, "invalid name handle slot");
                address(owner) = {store->bits, token == 0x040016ff ? Tag::TextHandle : Tag::TypeHandle};
                return {};
            }
            if (token == 0x04001709) {
                auto& slot = address(owner);
                require(slot.tag == Tag::TypeHandle && store->tag == Tag::Type &&
                        address({slot.bits, Tag::Address}).bits == store->bits, "invalid type name handle");
                slot.element = store->bits;
                return {};
            }
            if (token == 0x040002fa) {
                require(store->tag == Tag::MethodHandle, "invalid private method handle");
                address(owner) = *store;
                return {};
            }
            if (name == "_ptr") {
                require(store->tag == Tag::Address && address(*store).tag == Tag::Array, "invalid clone object handle");
                address(owner) = {store->bits, Tag::CloneHandle};
                return {};
            }
            if (name == "m_handle") {
                require(store->tag == Tag::Field && store->bits, "invalid runtime field handle");
                address(owner) = *store;
                return {};
            }
            if (name == "_reference") {
                if (store->tag == Tag::TextAddress || store->tag == Tag::UnicodeAddress) {
                    address(owner) = begin_span(*store);
                    return {};
                }
                require(store->tag == Tag::Element && !store->element, "invalid span backing array");
                address(owner) = {store->bits, Tag::Array};
                return {};
            }
            if (name == "_length") {
                auto& value = address(owner);
                if (value.tag == Tag::TextSpan || value.tag == Tag::UnicodeSpan) {
                    require(value.element == store->bits || (value.tag == Tag::TextSpan && store->bits < value.element),
                            "invalid casing span length");
                    value.element = store->bits;
                    return {};
                }
                require(items(address(owner)).size() == store->bits, "unexpected binder span size");
                return {};
            }
            if (name == "m_asTAddr" || name == "m_type") {
                require(store->tag == Tag::Type && store->bits, "invalid type handle");
                address(owner) = *store;
                return {};
            }
        }
        if (!store && !ref && name == "Value" && (owner.tag == Tag::Address || owner.tag == Tag::Element))
            return address(owner);
        if (owner.tag == Tag::Address) owner = address(owner);
        if (owner.tag == Tag::Builder) {
            const auto key = name == "_items" ? 0u : name == "_item" ? 1u : name == "_capacity" ? 2u : 3u;
            require(key != 3 || name == "_count", "unknown list field");
            const Value location{owner.bits + key, Tag::Address};
            if (store) address(location) = *store;
            return ref ? location : address(location);
        }
        if (owner.tag == Tag::Cache && name == "m_typeCode") {
            auto& code = type_codes[owner.bits];
            if (store) code = *store;
            return code;
        }
        if (owner.tag == Tag::Cache && name == "m_enclosingType") {
            auto& value = enclosing_types[owner.bits];
            if (store) value = *store;
            return value;
        }
        if (owner.tag == Tag::Method && (name == "m_toString" || name == "m_name")) {
            if (graph.property && name == "m_name" && !store) {
                // The caller and the linked diagnostic graph use separate
                // string handles. All candidates share the exact lookup key.
                if (!property_name.bits) property_name = {common.text(request.key).word(), Tag::Text};
                return property_name;
            }
            if (graph.field_mode && name == "m_name" && !store) {
                auto& cached = member_names[owner.bits];
                if (!cached.bits) {
                    const auto raw = request.method_name(owner.bits);
                    std::u16string u16;
                    u16.reserve(raw.size());
                    for (unsigned char ch : raw) u16.push_back(static_cast<char16_t>(ch));
                    cached = {common.text(std::move(u16)).word(), Tag::Text};
                }
                return cached;
            }
            auto& value = name == "m_toString" ? member_displays[owner.bits] : member_names[owner.bits];
            if (store) {
                require(store->tag == Tag::Text && store->bits, "invalid method text");
                value = *store;
            }
            return value;
        }
        if (graph.field_mode && owner.tag == Tag::Method && name == "m_fieldType" && !store) {
            return {request.return_type(owner.bits), Tag::Type};
        }
        if (owner.tag == Tag::Exception && store) {
            if (name == "_message") {
                require(store->tag == Tag::Text, "invalid ambiguous match message");
                common.outcome.message = common.string({store->bits, generic_query::Tag::Text});
            } else if (name == "_paramName" && owner.bits == 2) {
                require(store->tag == Tag::Text, "invalid generic count parameter");
                common.outcome.parameter = common.string({store->bits, generic_query::Tag::Text});
            } else if (name == "_actualValue" && owner.bits == 2) {
                require(store->tag == Tag::BoxedInt && store->bits == request.generic_count,
                        "invalid generic count exception value");
                common.outcome.actual = store->bits;
            } else if (name == "_HResult") hresult = store->bits;
            else require(name == "_xcode", "invalid ambiguous match exception field");
            return {};
        }
        require(!store, "unexpected binder field write");
        if (owner.tag == Tag::TypeDescriptor && name == "_exposedClassObject" && ref)
            return {owner.element, Tag::Exposed};
        if (owner.tag == Tag::Auxiliary && name == "ExposedClassObjectRaw" && ref)
            return {owner.bits, Tag::Exposed};
        if (owner.tag == Tag::Cache && (name == "m_name" || name == "m_toString")) {
            auto& cached = type_names[{owner.bits, name == "m_name"}];
            return ref ? Value{owner.bits, Tag::NameSlot, name == "m_name"} : cached;
        }
        if (owner.tag == Tag::Text) {
            if (name == "_firstChar" && ref) return {owner.bits, Tag::TextAddress};
            if (name == "_stringLength" && !ref) return {static_cast<uint32_t>(key_text(owner.bits).size())};
        }
        if (!ref && (owner.tag == Tag::TextSpan || owner.tag == Tag::UnicodeSpan)) {
            if (name == "_length") return {owner.element};
            if (name == "_reference") return owner.tag == Tag::TextSpan ?
                span_data.at(owner.bits) : Value{owner.bits, Tag::UnicodeAddress};
        }
        if (owner.tag == Tag::Cache && ref) {
            const auto cache_name = graph.field_mode ? "m_fieldInfoCache" :
                                    graph.property ? "m_propertyInfoCache" :
                                    ctor ? "m_constructorInfoCache" : "m_methodInfoCache";
            require(owner.bits == request.owner && name == cache_name,
                    "invalid cache field");
            slots[2] = {owner.bits, Tag::Members};
            return {2, Tag::Address};
        }
        if (owner.tag == Tag::Members && owner.bits == request.owner) {
            const bool list_all = ctor || graph.field_list;
            if (ref && list_all && name == "m_cacheComplete") return {3, Tag::Address};
            if (!ref && list_all && name == "m_allMembers") return descriptors();
            if (ref && !list_all && name == (ignore_case ? "m_cisMemberInfos" : "m_csMemberInfos")) {
                slots[4] = {cache_key, Tag::Map};
                return {4, Tag::Address};
            }
        }
        if (owner.tag == Tag::Map && ref && name == "m_Table") {
            slots[5] = {owner.bits, Tag::Table};
            return {5, Tag::Address};
        }
        if (ref && owner.tag == Tag::Array && name == "Data") return {owner.bits, Tag::VectorData};
        require(!ref, "unexpected binder field address");
        if (owner.tag == Tag::Table && owner.bits == cache_key) {
            if (name == "m_keys") {
                if (!keys.bits) {
                    keys = allocate(1);
                    item(keys, 0) = {owner.bits, Tag::Text};
                }
                return keys;
            }
            if (name == "m_values") {
                if (!entries.bits) {
                    const auto list = descriptors();
                    entries = allocate(1);
                    item(entries, 0) = list;
                }
                return entries;
            }
        }
        if (owner.tag == Tag::Type && name == "m_cache") return {owner.bits, Tag::CacheHandle};
        if (owner.tag == Tag::Cache && name == "m_isGlobal") return {};
        if (owner.tag == Tag::Cache && name == "m_runtimeType") return {owner.bits, Tag::Type};
        if (owner.tag == Tag::Method && name == "m_reflectedTypeCache") return {request.owner, Tag::Cache};
        if (owner.tag == Tag::Method && name == "m_declaringType")
            return {graph.field_mode ? request.declaring_type(owner.bits) : request.owner, Tag::Type};
        if (owner.tag == Tag::Method && name == "m_handle") return {owner.bits, Tag::MethodHandle};
        if (owner.tag == Tag::Method && name == "m_signature") return {owner.bits, Tag::Signature};
        if (owner.tag == Tag::Signature && name == "_managedCallingConventionAndArgIteratorFlags")
            return {(members.at(owner.bits).flags & 8u) ? 1u : 0x21u};
        if (graph.property && owner.tag == Tag::Signature && name == "_arguments") {
            const auto params = parameters({owner.bits, Tag::Method});
            const auto count = static_cast<uint32_t>(items(params).size());
            const auto args = allocate(count);
            for (uint32_t i = 0; i < count; ++i) item(args, i) = {item(params, i).bits, Tag::Type};
            return args;
        }
        if (owner.tag == Tag::Signature && name == "_returnTypeORfieldType") {
            const auto id = request.return_type(owner.bits);
            return {id ? id : graph.void_token, Tag::Type};
        }
        if (owner.tag == Tag::Field && (name == "m_ptr" || name == "m_fieldHandle")) return owner;
        if (owner.tag == Tag::Method && name == "m_bindingFlags") return {members.at(owner.bits).flags};
        if (owner.tag == Tag::Method && name == "m_parameters") return parameters(owner);
        if (owner.tag == Tag::Type && (name == "m_handle" || name == "m_type")) return owner;
        if (owner.tag == Tag::Type && name == "m_asTAddr") return table(owner.bits);
        if (owner.tag == Tag::MethodTable && name == "Flags") {
            if (owner.element == request.owner && request.interface_owner) return {0xc0000u};
            const auto kind = element(owner.element);
            // Only actual scalars, arrays and loader definitions are admitted
            // here. No Nullable<T> layout exists in these projections.
            const bool primitive = kind >= 2 && kind <= 13 &&
                (graph.tables.count(owner.element) || owner.element == graph.conversion_token);
            return {primitive ? 0x60000u : (kind == 0x11 || (kind >= 4 && kind <= 11)) ? 0x40000u : 0u};
        }
        if (owner.tag == Tag::MethodTable && name == "ParentMethodTable") {
            if (graph.field_mode) {
                const auto parent = request.parent_type(owner.element);
                return parent ? table(parent) : Value{};
            }
            if (owner.element == request.owner)
                return request.interface_owner ? Value{} : table(static_cast<uint32_t>(Kind::Object));
            if (owner.element == static_cast<uint32_t>(Kind::Object)) return {};
            const auto actual = graph.tables.find(owner.element);
            if (actual != graph.tables.end()) return table(graph.core.classes.at(actual->second).base);
            const auto kind = element(owner.element);
            if (array_identity(owner.element) || kind == 0x1du) return table(graph.array_token);
            if (kind == 0x10u) return {};
            if (kind == 0x12u) return table(static_cast<uint32_t>(Kind::Object));
            if (kind == 0x11u) return table(graph.value_type_token);
            if (kind >= 4 && kind <= 11) return table(graph.enum_token);
            require(false, "unsupported primitive type parent");
        }
        if (owner.tag == Tag::MethodTable && name == "AuxiliaryData") return {owner.element, Tag::Auxiliary};
        // The projected references are eight bytes wide in the x64 image.
        // Array raw data includes the length and padding before element zero.
        if (owner.tag == Tag::VectorTable) {
            if (name == "BaseSize") return {24};
            if (name == "ComponentSize") return {8};
            if (name == "Flags") return {0x81000008u};
        }
        if (owner.tag == Tag::Array && name == "Length") return {static_cast<uint32_t>(items(owner).size())};
        if (owner.tag == Tag::Parameter && name == "ClassImpl") return {owner.bits, Tag::Type};
        if (owner.tag == Tag::Array && name == "_length") return {static_cast<uint32_t>(items(owner).size())};
        if (owner.tag == Tag::Array && name == "_reference") return {owner.bits, Tag::Element};
        throw metadata::ParseError{5, 0, "unsupported binder field"};
    }

    Value service(const Method& m, const Args& args, uint32_t type_argument) {
        const auto& name = m.name;
        const auto& type = m.type;
        const auto a = args[0], b = args[1], c = args[2];
        if (type == "System.String" && name == "FastAllocateString") {
            require(m.impl_flags == 0x1000 && !m.il_size && a.tag == Tag::MethodTable &&
                    a.element == graph.string_token && b.bits == request.key.size() && b.bits && normalized.empty(),
                    "invalid binder string allocation");
            normalized.resize(b.bits);
            return {output_key, Tag::Text};
        }
        if (type == "System.SpanHelpers" && name == "Memmove") {
            copy_text(a, b, c.bits);
            return {};
        }
        if (type == "System.Runtime.CompilerServices.Unsafe") {
            if (a.tag == Tag::UnicodeAddress) return unicode_pointer(name, a, b.bits);
            if (a.tag == Tag::TextAddress && name == "Add") return advance_text(a, b.bits);
            if (a.tag == Tag::TextAddress && name == "As") return a;
        }
        if (type == "System.String" && name == "Concat" && m.parameter_count == 3) {
            require(a.tag == Tag::Text && b.tag == Tag::Text && c.tag == Tag::Text, "invalid field display concat");
            std::u16string out = common.string({a.bits, generic_query::Tag::Text});
            out += common.string({b.bits, generic_query::Tag::Text});
            out += common.string({c.bits, generic_query::Tag::Text});
            return {common.text(std::move(out)).word(), Tag::Text};
        }
        if (type == "System.RuntimeTypeHandle" && name == "IsGenericVariable") {
            require(m.impl_flags == 0x1000 && a.tag == Tag::Type &&
                    (graph.field_mode || a.bits == request.owner || a.bits == static_cast<uint32_t>(Kind::Object)),
                    "unsupported hierarchy type");
            return {};  // prepare_search rejects open owners and generic variables.
        }
        if (type == "System.RuntimeTypeHandle" && name == "GetDeclaringTypeHandleForGenericVariable") {
            require(!m.il_size && a.tag == Tag::Type &&
                    ((common.declaration.owner && common.parameter(a.bits)) ||
                     ((a.bits >> 24) == 0xf3 && element(a.bits) == 0x1eu)),
                    "invalid method variable");
            return {request.enclosing(a.bits), Tag::Type};
        }
        if (type == "System.RuntimeTypeHandle" && name == "GetDeclaringTypeHandle") {
            require(!m.il_size && a.tag == Tag::Type, "invalid declaring type handle");
            if (a.bits == graph.void_token || graph.tables.count(a.bits)) return {};
            const auto id = request.enclosing(a.bits);
            return id ? Value{id, Tag::Type} : Value{};
        }
        if (type == "System.RuntimeTypeHandle" && name == "GetElementTypeHandle") {
            require(m.impl_flags == 0x1000 && a.tag == Tag::Type, "invalid array element handle");
            if (const auto* part = array_identity(a.bits)) return {static_cast<uint32_t>(part->element_kind), Tag::Type};
            const auto id = request.component(a.bits);
            require(id, "invalid array element");
            return {id, Tag::Type};
        }
        if (type == "System.RuntimeTypeHandle" && name == "IsEquivalentTo") {
            require(!m.il_size && a.tag == Tag::TypeHandle && b.tag == Tag::TypeHandle &&
                    a.element && b.element, "unsupported property return type equivalence");
            (void)element(a.element);
            (void)element(b.element);
            return {a.element == b.element};
        }
        if (type == "System.RuntimeTypeHandle" && name == "ConstructName") {
            require(!m.il_size && a.tag == Tag::TypeHandle && a.element &&
                    c.tag == Tag::TextHandle && b.bits <= 1, "invalid type name call");
            const auto text = a.element == graph.void_token ?
                std::u16string(b.bits ? u"System.Void" : u"Void") : request.type_name(a.element, b.bits != 0);
            address({c.bits, Tag::Address}) = {common.text(text).word(), Tag::Text};
            return {};
        }
        if (type == "System.SR" && name == "GetResourceString") {
            require(a.tag == Tag::Text, "invalid member resource key");
            const auto& key = common.string({a.bits, generic_query::Tag::Text});
            return {common.text(linked_resource(graph.core.image, key)).word(), Tag::Text};
        }
        if (type == "System.RuntimeMethodHandle" &&
            (name == "GetGenericParameterCount" || name == "HasMethodInstantiation")) {
            require(m.impl_flags == 0x1000 && a.tag == Tag::MethodHandle && members.count(a.bits),
                    "invalid private instantiation");
            if (common.declaration.owner) {
                require(name == "HasMethodInstantiation" && common.declaration.owner == a.bits,
                        "unrelated method definition");
                return {!common.declaration.formals.empty()};
            }
            const auto arity = members.at(a.bits).generic_arity;
            return {name == "GetGenericParameterCount" ? arity : static_cast<uint32_t>(arity != 0)};
        }
        if (type == "System.RuntimeMethodHandle" && name == "ConstructInstantiation") {
            auto& destination = address({c.bits, Tag::Address});
            require(!m.il_size && a.tag == Tag::MethodHandle && members.count(a.bits) &&
                    b.tag == Tag::Integer && !b.bits && c.tag == Tag::TextHandle && !destination.bits,
                    "invalid method instantiation");
            if (common.declaration.owner) {
                const auto& declaration = common.declaration;
                require(a.bits == declaration.owner && a.bits == common.rejected.owner && !declaration.formals.empty(),
                        "invalid method display instantiation");
                std::u16string text = u"[";
                for (size_t i = 0; i < declaration.formals.size(); ++i) {
                    const auto id = declaration.formals[i];
                    const auto* parameter = common.parameter(id);
                    require(parameter && parameter->owner == a.bits && parameter->position == i &&
                            parameter->declaring_type == request.owner, "invalid method parameter identity");
                    if (i) text += u",";
                    text += common.display_name(id);
                }
                text += u"]";
                destination = {common.text(std::move(text)).word(), Tag::Text};
                return {};
            }
            require(members.at(a.bits).generic_arity && request.method_instantiation,
                    "invalid method name call");
            destination = {common.text(request.method_instantiation(a.bits)).word(), Tag::Text};
            return {};
        }
        if (type == "System.RuntimeMethodHandle" && name == "GetUtf8NameInternal") {
            require(m.impl_flags == 0x1000 && a.tag == Tag::MethodHandle && members.count(a.bits),
                    "invalid name descriptor");
            common.heap_names.push_back(request.method_name(a.bits));
            return {static_cast<uint32_t>(common.heap_names.size() - 1), Tag::Utf8};
        }
        if (type == "System.Runtime.CompilerServices.TypeHandle" && name == "CanCastTo_NoCacheLookup") {
            require(a.tag == Tag::MethodTable && b.tag == Tag::MethodTable && !m.il_size, "invalid type comparison");
            const auto compatible = request.can_cast(a.element, b.element);
            auto& entry = cast_cache.entries.at(bucket);
            entry.source = a.bits;
            entry.target_and_result = b.bits | static_cast<uint32_t>(compatible);
            entry.version += 2;
            return {compatible};
        }
        if (type == "System.Runtime.CompilerServices.TypeHandle" && name == "GetCorElementType") {
            require(!m.il_size && a.tag == Tag::MethodTable && a.bits, "missing type handle");
            return {element(a.element)};
        }
        if (type == "System.Runtime.CompilerServices.Unsafe" &&
            (name == "As" || name == "AsRef" || name == "AsPointer")) {
            if (name == "As" && a.tag == Tag::Address && address(a).tag == Tag::Array &&
                address(a).bits == inline_objects.bits && inline_objects.bits)
                return {inline_objects.bits, Tag::Element};
            if (a.tag == Tag::Rva) {
                require(name == "As" && a.bits == conversions.bits << 2, "invalid binder span pointer");
                return {conversions.bits, Tag::Element};
            }
            require(a.tag == Tag::Cache || a.tag == Tag::Text || a.tag == Tag::Table || a.tag == Tag::Exposed ||
                    a.tag == Tag::Address || a.tag == Tag::Element || a.tag == Tag::Array,
                    "invalid binder reinterpretation");
            return a;
        }
        if (type == "System.Threading.Interlocked" && name == "CompareExchangeObject") {
            require(m.impl_flags == 0x1000 && a.tag == Tag::Address && a.bits == 1 &&
                    b.tag == Tag::Binder && !c.bits, "invalid default binder exchange");
            const auto before = address(a);
            if (before.bits == c.bits) address(a) = b;
            return before;
        }
        if (type == "System.Runtime.CompilerServices.RuntimeHelpers" && name == "AllocateUninitializedClone") {
            require(a.tag == Tag::CloneHandle, "invalid member clone handle");
            const Value slot{a.bits, Tag::Address};
            const auto count = static_cast<uint32_t>(items(address(slot)).size());
            address(slot) = allocate(count);
            return {};
        }
        if (type == "System.Runtime.CompilerServices.RuntimeHelpers" && name == "GetMethodTable") {
            (void)items(a);
            return {a.bits, Tag::VectorTable};
        }
        if (type == "System.Runtime.CompilerServices.RuntimeHelpers" && name == "IsReferenceOrContainsReferences") {
            require(type_argument == graph.list_element || type_argument == graph.byte_token ||
                    type_argument == graph.char_token || (graph.property && type_argument == graph.index_element), "unbound member copy type");
            // The two elementary types have no reference fields. The member
            // vector argument is a validated class from the pinned core image.
            return {type_argument == graph.list_element || (graph.property && type_argument == graph.index_element)};
        }
        if (type == "System.Runtime.InteropServices.MemoryMarshal" && name == "GetArrayDataReference") {
            (void)items(a);
            return {a.bits, Tag::Element};
        }
        if (type == "System.RuntimeFieldHandle" && name == "<GetRVAFieldInfo>g____PInvoke|24_0") {
            require(a.tag == Tag::Field && b.tag == Tag::Address && c.tag == Tag::Address,
                    "missing primitive conversion data");
            if (!conversions.bits) {
                const auto data = metadata::read_core_u32_data(graph.core.pe, graph.core.tables, a.bits);
                conversions = allocate(static_cast<uint32_t>(data.size()));
                for (uint32_t i = 0; i < data.size(); ++i) item(conversions, i) = {data[i]};
            }
            address(b) = {conversions.bits << 2, Tag::Rva};
            address(c) = {static_cast<uint32_t>(items(conversions).size()) * 4u};
            return {1};
        }
        if (type == "System.Runtime.CompilerServices.MethodTable" && name == "GetPrimitiveCorElementType") {
            require(m.impl_flags == 0x1000 && a.tag == Tag::MethodTable && a.bits,
                    "missing enum underlying type handle");
            const auto kind = element(a.element);
            require(kind >= 2 && kind <= 13, "unsupported enum underlying type");
            return {kind};
        }
        if (type == "System.Runtime.CompilerServices.MethodTable" && name == "GetNumInstanceFieldBytes") {
            require(m.impl_flags == 0x1000 && a.tag == Tag::MethodTable && a.element == graph.conversion_token,
                    "unbound primitive conversion field size");
            return {sizeof(uint32_t)};
        }
        if (type == "System.Runtime.CompilerServices.Unsafe" && name == "Add") {
            require(a.tag == Tag::Element && b.bits < items({a.bits, Tag::Array}).size(), "bad span offset");
            return {a.bits, Tag::Element, b.bits};
        }
        if (type == "System.Buffer" && name == "BulkMoveWithWriteBarrierInternal") {
            const bool raw = a.tag == Tag::VectorData;
            require(m.impl_flags == 0x1000 && (raw || a.tag == Tag::Element) && b.tag == a.tag &&
                    a.bits != b.bits && !a.element && !b.element && c.bits % 8u == 0,
                    "invalid binder block copy");
            const auto& from = items({b.bits, Tag::Array});
            auto& to = items({a.bits, Tag::Array});
            if (raw) require(from.size() == to.size() && c.bits / 8u == from.size() + 1u,
                             "invalid member array clone length");
            const auto count = c.bits / 8u - static_cast<uint32_t>(raw);
            require(count <= from.size() && count <= to.size(), "invalid binder copy length");
            std::copy_n(from.begin(), count, to.begin());
            return {};
        }
        throw metadata::ParseError{5, m.signature_offset, "unbound binder call"};
    }

#include "vm/typed/linked_member_display.inc"

    Value invoke(const Method& method, const Instruction& ins, const Method& target, Args& args, uint32_t depth,
                 uint32_t caller_argument) {
        const bool construct = ins.op == 0x73;
        const auto record_slot = static_cast<uint32_t>(slots.size());
        const bool record = construct && (target.type == span || target.type == writable_span ||
            target.type == "System.RuntimeTypeHandle" ||
            target.type == "System.RuntimeMethodHandleInternal" ||
            target.type == "System.Runtime.CompilerServices.QCallTypeHandle" ||
            target.type == "System.Runtime.CompilerServices.StringHandleOnStack" ||
            target.type == "System.Runtime.CompilerServices.TypeHandle" || target.type == "System.RuntimeFieldHandleInternal" ||
            target.type == "System.Runtime.CompilerServices.ObjectHandleOnStack");
        if (record) {
            slots.emplace_back();
            args[0] = {record_slot, Tag::Address};
        }
        if (construct && target.type == "System.DefaultBinder") args[0] = {1, Tag::Binder};
        if (construct && target.type == ambiguous) args[0] = {1, Tag::Exception};
        if (construct && target.type == range_error) args[0] = {2, Tag::Exception};
        if (target.type == builder && target.name == ".ctor") {
            const auto index = static_cast<uint32_t>(slots.size());
            slots.resize(index + 4);
            address(args[0]) = {index, Tag::Builder};
        }
        const auto found = graph.functions.find(target.token);
        const auto type = graph.arguments.find(ins.operand);
        auto type_argument = type != graph.arguments.end() ? type->second :
            (target.type == runtime && target.name == "IsReferenceOrContainsReferences" ? caller_argument : 0u);
        if (target.type == "System.Buffer" && target.name == "Memmove") {
            if (graph.property && method.type == span && method.name == "ToArray")
                type_argument = graph.index_element;
            else if (method.type == span && method.name == "CopyTo")
                type_argument = graph.char_token;
        }
        const bool probe = graph.cast_lookup && graph.cast_lookup->fn.method == &target;
        const bool display = &target == graph.utf8_ctor->fn.method || &target == graph.utf8_text->fn.method ||
            &target == &graph.buffers->entry() || (graph.diagnostics->methods.count(target.token) &&
            ((target.type == "System.String" && target.name == "FormatHelper") ||
             (target.type == "System.MemoryExtensions" && (target.name == "AsSpan" || target.name == "TrimEnd")) ||
             (target.type == text_builder && (target.name == "Append" || target.name == "ToString"))));
        if (found == graph.functions.end() && &target != graph.guard->fn.method && !probe && !display) {
            common.event(method, ins, target, "service");
            if (target.type == "System.Threading.Thread" && target.name == "FastPollGC") {
                if (common.options.on_safepoint) {
                    ir::Instruction site{ir::Op::Call, ins.il};
                    site.immediate = ins.operand;
                    common.options.on_safepoint(common.options.user, method, site, depth);
                }
                return {};
            }
            return service(target, args, type_argument);
        }
        common.event(method, ins, target, "enter");
        Value result;
        try {
            if (found != graph.functions.end()) {
                result = run(found->second, args, depth + 1, type_argument);
            } else if (display) {
                result = display_call(target, args, depth + 1);
            } else if (probe) {
                require(args[0].tag == Tag::CastCache && args[1].tag == Tag::MethodTable &&
                        args[2].tag == Tag::MethodTable, "invalid reflection cache key");
                Interpreter runner{&common.plan, &cast_cache, 0, 0, &common.options, common.trace};
                runner.caller_depth = depth;
                runner.result = common.outcome.execution;
                const Arguments inputs{{{S::Table, 1}, {S::Native, args[1].bits}, {S::Native, args[2].bits}}};
                try {
                    const auto cell = runner.run<false>(*graph.cast_lookup, inputs, 1);
                    require(cell.kind == S::Integer && cell.value <= 2, "invalid reflection cast result");
                    result.bits = static_cast<uint32_t>(cell.value);
                    bucket = runner.candidate;
                } catch (...) {
                    common.outcome.execution = runner.result;
                    throw;
                }
                common.outcome.execution.steps = runner.result.steps;
            } else {
                generic_query::Inputs values{};
                values[0] = {args[0].bits, generic_query::Tag::Type};
                values[1] = {args[1].bits, generic_query::Tag::Text};
                common.run(*graph.guard, values, depth + 1);
            }
        } catch (...) {
            common.event(method, ins, target, "unwind");
            throw;
        }
        common.event(method, ins, target, "return");
        if (record) {
            result = slots.at(record_slot);
            slots.resize(record_slot);
            return result;
        }
        return construct && !display ? args[0] : result;
    }

    static bool compare(uint32_t op, uint32_t a, uint32_t b) {
        const auto left = static_cast<int32_t>(a), right = static_cast<int32_t>(b);
        switch (op) {
        case 0x2e: case 0xfe01: return a == b;
        case 0x2f: return left >= right;
        case 0x30: case 0xfe02: return left > right;
        case 0x31: return left <= right;
        case 0x32: case 0xfe04: return left < right;
        case 0x33: return a != b;
        case 0x34: return a >= b;
        case 0x35: case 0xfe03: return a > b;
        case 0x36: return a <= b;
        case 0x37: case 0xfe05: return a < b;
        default: throw metadata::ParseError{5, 0, "unsupported binder comparison"};
        }
    }

    std::map<uint32_t, Value> literals{};
    Value inline_objects{};

    Value run(const Function& fn, const Args& args, uint32_t depth, uint32_t type_argument = 0) {
        const auto& method = *fn.method;
        const auto& options = common.options;
        if (method.type == member_cache && method.name == "GetMemberList") {
            ignore_case = args[1].bits == 2;
            cache_key = args[2].bits;
            const bool list_all = ctor || graph.field_list;
            require(args[0].tag == Tag::Members && args[0].bits == request.owner &&
                    args[1].bits == (list_all ? 0u : (request.flags & 1u) ? 2u : 1u) &&
                    (list_all ? !cache_key : args[2].tag == Tag::Text && cache_key ==
                        (normalized.empty() ? input_key : output_key)) &&
                    args[3].bits == (graph.field_mode ? 2u : graph.property ? 3u : static_cast<uint32_t>(ctor)),
                    "unsupported runtime member cache view");
        }
        if (depth > 24 || depth > options.max_depth)
            throw metadata::ParseError{7, 0, "member search depth"};
        if (options.on_enter) options.on_enter(options.user, method, depth);
        const auto argc = method.parameter_count + !(method.flags & 0x10u);
        const auto base = static_cast<uint32_t>(slots.size());
        const auto locals = base + argc;
        if (base > 65536) throw metadata::ParseError{7, 0, "member search storage limit"};
        slots.insert(slots.end(), args.begin(), args.begin() + argc);
        slots.resize(locals + method.local_count);
        std::array<Value, 16> stack{};
        uint32_t top = 0;
        const auto push = [&](Value value) {
            require(top < method.max_stack, "binder evaluation stack overflow");
            stack[top++] = value;
        };
        const auto pop = [&]() {
            require(top, "binder evaluation stack underflow");
            return stack[--top];
        };

        auto& result = common.outcome.execution;
        for (uint32_t pc = 0;;) {
            require(pc < fn.code.size(), "invalid binder branch");
            const auto& ins = fn.code[pc];
            result.method = &method;
            result.il_offset = ins.il;
            if (result.steps >= options.budget) throw metadata::ParseError{7, 0, "member search step limit"};
            ++result.steps;
            const auto id = ins.operand;
            bool jump = false;
            switch (ins.op) {
            case 0x02: case 0x03: case 0x04: case 0x05: case 0x0e: push(slots.at(base + id)); break;
            case 0x06: case 0x07: case 0x08: case 0x09: case 0x11: push(slots.at(locals + id)); break;
            case 0x0a: case 0x0b: case 0x0c: case 0x0d: case 0x13: slots.at(locals + id) = pop(); break;
            case 0x0f: push({base + id, Tag::Address}); break;
            case 0x10: slots.at(base + id) = pop(); break;
            case 0x12: push({locals + id, Tag::Address}); break;
            case 0x14: push({}); break;
            case 0x15: case 0x16: case 0x17: case 0x18: case 0x19: case 0x1a: case 0x1b: case 0x1c:
            case 0x1d: case 0x1e: case 0x1f: case 0x20: push({id}); break;
            case 0x25: { const auto value = pop(); push(value); push(value); break; }
            case 0x26: pop(); break;
            case 0x28: case 0x6f: case 0x73: {
                const auto& target = graph.call(method, id);
                const auto count = target.parameter_count + !(target.flags & 0x10u);
                Args inputs{};
                require(count <= inputs.size(), "binder argument limit");
                for (auto i = count; i > static_cast<uint32_t>(ins.op == 0x73); --i) inputs[i - 1] = pop();
                if (ins.op == 0x6f) require(inputs[0].bits, "null internal binder receiver");
                const auto value = invoke(method, ins, target, inputs, depth, type_argument);
                if (ins.op == 0x73 || graph.returns(target)) push(value);
                break;
            }
            case 0x2a: {
                const auto value = graph.returns(method) ? pop() : Value{};
                require(top == 0 && value.tag != Tag::Address, "invalid binder return");
                // Builder storage may be returned by value, with the backing
                // list retained only until this one lookup has returned.
                if (value.tag != Tag::Builder) slots.resize(base);
                return value;
            }
            case 0x2b: case 0x38: jump = true; break;
            case 0x2c: case 0x39: jump = !pop().bits; break;
            case 0x2d: case 0x3a: jump = pop().bits != 0; break;
            case 0x2e: case 0x2f: case 0x30: case 0x31: case 0x32: case 0x33: case 0x34: case 0x35:
            case 0x36: case 0x37: case 0x3b: case 0x3c: case 0x3d: case 0x3e: case 0x3f: case 0x40:
            case 0x41: case 0x42: case 0x43: case 0x44: {
                const auto b = pop(), a = pop();
                jump = compare(ins.op > 0x37 ? ins.op - 13 : ins.op, a.bits, b.bits);
                break;
            }
            case 0x45: {
                const auto index = pop().bits;
                pc = index < ins.targets.size() ? ins.targets[index] : pc + 1;
                continue;
            }
            case 0x47: case 0x48: case 0x49: {
                const auto data = pop();
                if (data.tag == Tag::TextAddress && ins.op == 0x49) push({read_text(data)});
                else push({read_unicode(data, ins.op)});
                break;
            }
            case 0x4a: case 0x50: {
                const auto location = pop();
                if (ins.op == 0x50 && location.tag == Tag::CacheHandle) push({location.bits, Tag::Cache});
                else if (ins.op == 0x50 && location.tag == Tag::Exposed) push({location.bits, Tag::Type});
                else push(address(location));
                break;
            }
            case 0x4b: {
                const auto data = pop();
                const auto index = data.element / 2;
                const auto key = key_text(cache_key);
                require(data.tag == Tag::TextAddress && data.bits == cache_key && !(data.element & 3u) &&
                        index < key.size(), "invalid UTF-16 cache key offset");
                const uint32_t high = index + 1 < key.size() ? key[index + 1] : 0;
                push({key[index] | (high << 16)});
                break;
            }
            case 0x53: {
                const auto value = pop(), data = pop();
                if (data.tag == Tag::TextAddress) write_text(data, value.bits);
                else address(data) = {value.bits & 0xffffu};
                break;
            }
            case 0x51: case 0x52: case 0x54: { const auto value = pop(); address(pop()) = value; break; }
            case 0x58: case 0x59: case 0x5a: case 0x5f: case 0x60: case 0x61: case 0x62: case 0x64: {
                const auto b = pop().bits;
                const auto left = pop();
                if (left.tag == Tag::MethodTable && ins.op == 0x5f && b == ~2u) {
                    require((left.bits & 2u) && method.name == "AsTypeDesc", "invalid type descriptor");
                    push({left.bits & b, Tag::TypeDescriptor, left.element});
                    break;
                }
                if (left.tag == Tag::TextAddress && ins.op == 0x58) {
                    require(b <= UINT32_MAX - left.element, "cache key offset overflow");
                    push({left.bits, left.tag, left.element + b});
                    break;
                }
                const auto a = left.bits;
                push({ins.op == 0x58 ? a + b : ins.op == 0x59 ? a - b : ins.op == 0x5a ? a * b :
                      ins.op == 0x5f ? a & b : ins.op == 0x60 ? a | b : ins.op == 0x61 ? a ^ b :
                      ins.op == 0x62 ? a << (b & 31u) : a >> (b & 31u)});
                break;
            }
            case 0x5d: {
                const auto b = pop().bits, a = pop().bits;
                require(a <= INT32_MAX && b && b <= INT32_MAX, "invalid hash bucket");
                push({a % b});
                break;
            }
            case 0x5c: {
                const auto b = pop().bits, a = pop().bits;
                require(b, "invalid binder span element size");
                push({a / b});
                break;
            }
            case 0x66: push({~pop().bits}); break;
            case 0x6e:
                require(method.name == "Slice" && top && stack[top - 1].bits <= INT32_MAX,
                        "invalid casing slice argument");
                break;
            case 0xd1: push({pop().bits & 0xffffu}); break;
            case 0x69: case 0xd3: case 0xe0: break;
            case 0x71: {
                require(type_argument == graph.binder_token, "unexpected binder reference load");
                push(address(pop()));
                break;
            }
            case 0x72: {
                auto& value = literals[id];
                if (!value.bits) {
                    auto text = metadata::UserStringHeap(graph.core.pe).read(id, method.il_offset + ins.il + 1, 1024);
                    value = {common.text(std::move(text)).word(), Tag::Text};
                }
                push(value);
                break;
            }
            case 0x74:
                require(top && (id == graph.runtime_token ? stack[top - 1].tag == Tag::Type :
                        stack[top - 1].tag == Tag::Array), "invalid binder cast");
                break;
            case 0x75: {
                const auto value = pop();
                const auto& t = graph.core.tables;
                const auto type = t.string(t.get(2, id & mask, 1));
                require(type == "RuntimeType" || type == "SignatureType" || type == "MethodInfo" || type == "String" ||
                        type == "ConstructorInfo" || type == "RtFieldInfo" || type == "FieldInfo", "unbound binder type test");
                const bool actual = (value.tag == Tag::Type && type == "RuntimeType") ||
                    (value.tag == Tag::Text && type == "String") ||
                    (value.tag == Tag::Method &&
                     (type == (ctor ? "ConstructorInfo" : "MethodInfo") ||
                      (graph.field_mode && (type == "RtFieldInfo" || type == "FieldInfo"))));
                push(actual ? value : Value{});
                break;
            }
            case 0x7a: {
                const auto error = pop();
                if (method.type == range_error && method.name == "ThrowNegative") {
                    require(error.tag == Tag::Exception && error.bits == 2 && hresult == 0x80131502u &&
                            common.outcome.actual == request.generic_count && !common.outcome.message.empty() &&
                            !common.outcome.parameter.empty(), "invalid generic count exception");
                    common.event(method, ins, method, "throw");
                    throw metadata::ParseError{6, 0, range_error};
                }
                require(error.tag == Tag::Exception && error.bits == 1 && hresult == 0x8000211du &&
                        !common.outcome.message.empty(), "invalid ambiguous match exception");
                common.event(method, ins, method, "throw");
                throw metadata::ParseError{6, 0, ambiguous};
            }
            case 0x7b: case 0x7c: push(field(pop(), id, ins.op == 0x7c, nullptr)); break;
            case 0x7d: { const auto value = pop(); field(pop(), id, false, &value); break; }
            case 0x80:
                if (graph.enum_cctor && &method == graph.enum_cctor && id == graph.enum_types_field &&
                    !enum_types.bits) {
                    enum_types = pop();
                    require(items(enum_types).size() == 26, "invalid enum underlying type table");
                    break;
                }
                require(graph.empty_indices && &fn == &graph.empty_indices->initializer() &&
                        type_argument == graph.index_element && !empty_parameters.bits,
                        "invalid empty parameter array store");
                empty_parameters = pop();
                require(items(empty_parameters).empty(), "invalid empty parameter array");
                break;
            case 0x7e: case 0x7f: {
                if (ins.op == 0x7e && graph.enum_cctor && method.type == "System.Enum" &&
                    method.name == "InternalGetUnderlyingType" && id == graph.enum_types_field) {
                    if (!enum_types.bits) {
                        common.event(method, ins, *graph.enum_cctor, "enter");
                        try {
                            run(graph.functions.at(graph.enum_cctor->token), {}, depth + 1, 0);
                        } catch (...) {
                            common.event(method, ins, *graph.enum_cctor, "unwind");
                            throw;
                        }
                        common.event(method, ins, *graph.enum_cctor, "return");
                        require(enum_types.bits, "missing enum underlying type table");
                    }
                    push(enum_types);
                    break;
                }
                if (graph.empty_indices && &method == graph.empty_indices->entry().method) {
                    require(ins.op == 0x7e && id == graph.empty_indices->entry().code.front().operand &&
                            type_argument == graph.index_element, "invalid empty parameter array load");
                    if (!empty_parameters.bits)
                        run(graph.empty_indices->initializer(), {}, depth + 1, type_argument);
                    push(empty_parameters);
                    break;
                }
                if (ins.op == 0x7e && id == 0x04000388) {
                    // Reuse a single array for Type.EmptyTypes, in this
                    // engine's slot space, even across multiple displays.
                    require(!common.arrays.empty() && common.arrays.front().empty(), "invalid Type.EmptyTypes");
                    if (!empty_types.bits) empty_types = allocate(0);
                    push(empty_types);
                    break;
                }
                if (ins.op == 0x7f && method.type == unicode_info && graph.unicode_tables.count(id)) {
                    push({id, Tag::UnicodeAddress});
                    break;
                }
                if (ins.op == 0x7e && id == 0x04000b10 && method.name == "ToLowerInvariant") {
                    push({1, Tag::TextInfo});
                    break;
                }
                if (ins.op == 0x7e && id == 0x04000a35 && method.name == "get_Invariant") {
                    push({1});  // GlobalizationMode.Settings, as in linked_casing.inc.
                    break;
                }
                if (ins.op == 0x7e && id == 0x040003d8 && method.type == unicode_info) {
                    push({1});  // BitConverter.IsLittleEndian on the bound x64 image.
                    break;
                }
                if (ins.op == 0x7e && id == 0x04000381 && request.key.empty()) {
                    push({input_key, Tag::Text});  // String.Empty.
                    break;
                }
                if (ins.op == 0x7e && id == 0x04000554) {
                    push({});  // IntPtr.Zero in RuntimeTypeHandle.GetDeclaringType.
                    break;
                }
                if (ins.op == 0x7e && method.type == "System.SR" && method.name == "UsingResourceKeys") {
                    push({});  // No AppContext resource-key override.
                    break;
                }
                if (ins.op == 0x7e && method.name == "GetSpanDataFrom") {
                    push({1});  // The bound x64 implementation is little-endian.
                    break;
                }
                if (ins.op == 0x7e && method.name == "TryCanCastTo") {
                    push({1, Tag::CastCache});
                    break;
                }
                if (ins.op == 0x7e && method.type == "System.RuntimeType" && method.name == "get_Cache") {
                    push({});
                    break;
                }
                if (ins.op == 0x7e && method.type == "System.Reflection.Metadata.MetadataUpdater" &&
                    method.name == "get_IsSupported") {
                    push({});
                    break;
                }
                require(method.name == "get_DefaultBinder", "unexpected binder static field");
                push(ins.op == 0x7e ? slots[1] : Value{1, Tag::Address});
                break;
            }
            case 0x8c:
                if (method.type == range_error && method.name == "ThrowNegative") {
                    require(type_argument == graph.int_token && id == 0x1b00002b, "invalid count box");
                    push({pop().bits, Tag::BoxedInt});
                    break;
                }
                require(top && (stack[top - 1].tag == Tag::Text || (type_argument == graph.binder_token &&
                        (stack[top - 1].tag == Tag::Binder || !stack[top - 1].bits))), "invalid binder boxing");
                break;
            case 0x8d: push(allocate(pop().bits)); break;
            case 0x8e: push({static_cast<uint32_t>(items(pop()).size())}); break;
            case 0x8f: {
                const auto index = pop().bits;
                const auto array = pop();
                require(ins.read_only && array.bits == keys.bits && index < items(array).size(),
                        "invalid cache key address");
                push({array.bits, Tag::Element, index});
                break;
            }
            case 0x94: case 0x9a: case 0xa3: { const auto index = pop(); push(item(pop(), index.bits)); break; }
            case 0x9e: case 0xa2: case 0xa4: {
                const auto value = pop(), index = pop();
                item(pop(), index.bits) = value;
                break;
            }
            case 0xd0: {
                if (id >> 24 == 4 && method.name == "get_PrimitiveConversions") push({id, Tag::Field});
                else if (id >> 24 == 27 && type_argument) push({type_argument, Tag::Type});
                else {
                    require(id >> 24 == 2, "unsupported binder token");
                    const auto found = graph.literals.find(id);
                    push({found != graph.literals.end() ? found->second : id, Tag::Type});
                }
                break;
            }
            case 0xd2: push({pop().bits & 255u}); break;
            case 0xfe15:
                if (method.type == "System.TwoObjects") {
                    require(id == fn.owner && !inline_objects.bits, "invalid inline argument buffer");
                    inline_objects = allocate(2);
                    address(pop()) = inline_objects;
                } else address(pop()) = {};
                break;
            case 0xfe1c:
                require(method.type == "System.Buffer" && method.name == "Memmove" && id >> 24 == 27 &&
                        (type_argument == graph.list_element || type_argument == graph.char_token ||
                     (graph.property && type_argument == graph.index_element)),
                        "unbound binder element size");
                push({type_argument == graph.char_token ? 2u : static_cast<uint32_t>(sizeof(uintptr_t))});
                break;
            case 0xfe01: case 0xfe02: case 0xfe03: case 0xfe04: case 0xfe05: {
                const auto b = pop(), a = pop();
                push({compare(ins.op, a.bits, b.bits)});
                break;
            }
            default: throw metadata::ParseError{5, 0, "unsupported binder instruction"};
            }
            pc = jump ? ins.target : pc + 1;
        }
    }

    uint32_t execute(const Method& entry, LinkedTypeQuery::Entry which) {
        const bool has_count = LinkedTypeQuery::search_count(which);
        const bool has_flags = LinkedTypeQuery::search_flags(which);
        const bool has_binder = LinkedTypeQuery::search_binder(which);
        const bool has_convention = LinkedTypeQuery::search_convention(which);
        const bool has_modifiers = LinkedTypeQuery::search_modifiers(which);
        Args args{};
        args[0] = {request.owner, Tag::Type};
        uint32_t index = 1;
        if (graph.field_mode) {
            args[index++] = {request.name ? input_key : 0u, Tag::Text};
            if (has_flags) args[index++] = {request.flags};
            require(index == entry.parameter_count + 1u, "unexpected field search arity");
            const auto value = run(graph.functions.at(entry.token), args, 1);
            if (!value.bits) return 0;
            require(value.tag == Tag::Method && members.count(value.bits), "invalid field search result");
            return request.publish(value.bits);
        }
        if (!ctor) args[index++] = {request.name ? input_key : 0u, Tag::Text};
        if (has_count) args[index++] = {request.generic_count};
        if (has_flags) args[index++] = {request.flags};
        if (has_binder) args[index++] = {};
        if (has_convention) args[index++] = {request.calling_convention};
        if (graph.property && entry.parameter_count == 3 && request.property_type)
            args[index++] = {properties::identity(common.plan, request.property_type), Tag::Type};
        else if (graph.property && entry.parameter_count == 3) ++index;
        if (request.arguments) {
            args[index] = allocate(static_cast<uint32_t>(request.arguments->size()));
            for (uint32_t i = 0; i < request.arguments->size(); ++i)
                item(args[index], i) = {properties::identity(common.plan, request.arguments->at(i)), Tag::Type};
        }
        ++index;
        if (has_modifiers) args[index++] = {};
        require(index == entry.parameter_count + 1u, "unexpected member search arity");
        const auto value = run(graph.functions.at(entry.token), args, 1);
        if (!value.bits) return 0;
        require(value.tag == Tag::Method && members.count(value.bits), "invalid member search result");
        return request.publish(value.bits);
    }

    std::vector<uint32_t> execute_list(const Method& entry, bool has_flags) {
        Args args{};
        args[0] = {request.owner, Tag::Type};
        uint32_t index = 1;
        if (has_flags) args[index++] = {request.flags};
        require(graph.field_list && index == entry.parameter_count + 1u, "unexpected field list arity");
        const auto value = run(graph.functions.at(entry.token), args, 1);
        require(value.tag == Tag::Array, "invalid field list result");
        const auto& elems = items(value);
        std::vector<uint32_t> out;
        out.reserve(elems.size());
        for (const auto& elem : elems) {
            require(elem.tag == Tag::Method && members.count(elem.bits), "invalid field list element");
            out.push_back(request.publish(elem.bits));
        }
        return out;
    }
};

#include "vm/typed/linked_method_display.inc"
} // namespace
} // namespace member_search
