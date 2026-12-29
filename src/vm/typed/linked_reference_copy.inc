// Included in LinkedValueArray::Graph. The shared move graph handles equal
// vectors. This graph follows the loaded CopyImpl and CopySlow IL. Its VM
// boundary is the array/type projection, the two CoreLib cast imports,
// validated intrinsics, resource lookup and the existing barrier program.
struct ReferenceCopy {
    enum Action {
        Managed, Table, RuntimeType, Alias, AddSlot, AddBytes, AddInt, AddEntry,
        CanCast, IsInstance, Resource, ScalarFormat, Exception, Shared, ReadByte, Allocate, FieldBytes, Invalid
    };
    struct Target {
        const Method* method = nullptr;
        Action action = Invalid;
        Move::Op shared = Move::BodyCount;
        bool returns = false;
    };
    enum FaultType : uint64_t {
        RankError = 3, SizeError, RangeError, DimensionError, ClearError, NullError, IndexError, TargetRankError
    };
    enum Field {
        XCode, HResult, ErrorMessage, Parameter, Actual,
        Flags, Component, BaseSize, Element, TypeAddress, HandleAddress,
        Cache, RawData, Version, Source, TargetResult, Read32, ReadNative, ArrayBounds, ArrayLength
    };
    std::map<uint32_t, Function> bodies;
    const Function* copy_to = nullptr;
    bool wide_index = false;
    std::map<uint32_t, Target> edges;
    std::map<uint32_t, Field> fields;
    std::map<uint32_t, std::u16string> literals;
    std::map<uint32_t, std::u16string> resources;

    size_t bytes() const {
        size_t total = 0;
        for (const auto& item : bodies) total += item.second.method->il_size;
        return total;
    }

    struct Binder {
        ReferenceCopy& program;
        const Module& core;
        Move::Binder& move;
        const metadata::Tables& t;
        bool dimension = false;
        bool instance = false;

        std::string name(uint32_t token, unsigned depth = 0) const {
            require(token >> 24 == 2 && depth < 4, "invalid array dependency owner");
            const auto row = token & mask;
            const auto space = t.string(t.get(2, row, 2));
            const auto type = t.string(t.get(2, row, 1));
            const auto parent = core.classes.at(token).enclosing;
            if (parent) {
                require(space.empty(), "invalid nested array dependency");
                return name(parent, depth + 1) + "+" + std::string(type);
            }
            return space.empty() ? std::string(type) : std::string(space) + "." + std::string(type);
        }

        // Signatures are decoded against the defining image. Prefixes are
        // pointers, byrefs and SZArrays. A/T are System.Array/Type, M/H are
        // MethodTable/TypeHandle, and D/E/O/R are the nested assignment enum,
        // cast cache entry, object handle and cast result respectively.
        // G/S are the argument/resource selectors. J/K distinguish
        // ArgumentException from ArgumentOutOfRangeException.
        std::string shape(const metadata::TypeNode& type) const {
            switch (type.kind) {
            case E::Void: return "v";
            case E::Boolean: return "b";
            case E::I4: return "i";
            case E::I8: return "l";
            case E::U4: return "u";
            case E::U1: return "y";
            case E::U2: return "h";
            case E::NativeInt: return "n";
            case E::NativeUInt: return "N";
            case E::U8: return "U";
            case E::String: return "s";
            case E::Object: return "o";
            case E::Var: return type.variable ? "?" : "!T";
            case E::MethodVar: return type.variable == 0 ? "!0" : type.variable == 1 ? "!1" : "?";
            case E::RequiredModifier:
                require(type.children.size() == 1 && name(type.type_token) ==
                        "System.Runtime.CompilerServices.IsVolatile", "invalid cast field modifier");
                return "volatile " + shape(type.children[0]);
            case E::Pointer: case E::ByRef: case E::SzArray:
                require(type.children.size() == 1, "invalid array dependency shape");
                return (type.kind == E::ByRef ? "&" : type.kind == E::Pointer ? "*" : "[") + shape(type.children[0]);
            case E::Class: case E::ValueType: {
                const auto owner = name(type.type_token);
                if (type.kind == E::Class) {
                    if (owner == "System.Array") return "A";
                    if (owner == "System.Type") return "T";
                    if (owner == "System.ArgumentException") return "J";
                    if (owner == "System.ArgumentOutOfRangeException") return "K";
                    if (owner == "System.Runtime.CompilerServices.RawData") return "Y";
                    if (owner == "System.Runtime.CompilerServices.RawArrayData") return "Z";
                    return "?";
                }
                if (owner == "System.Runtime.CompilerServices.MethodTable") return "M";
                if (owner == "System.Runtime.CompilerServices.TypeHandle") return "H";
                if (owner == "System.Runtime.CompilerServices.ObjectHandleOnStack") return "O";
                if (owner == "System.Runtime.CompilerServices.CastResult") return "R";
                if (owner == "System.Runtime.CompilerServices.CastCache+CastCacheEntry") return "E";
                if (owner == "System.Array+ArrayAssignType") return "D";
                if (owner == "System.ExceptionArgument") return "G";
                if (owner == "System.ExceptionResource") return "S";
                if (owner == "System.Reflection.CorElementType") return "C";
                if (owner == "System.Threading.Volatile+VolatileUInt32") return "V";
                if (owner == "System.Threading.Volatile+VolatileUIntPtr") return "P";
                if (owner == "Interop+BOOL") return "B";
                return "?";
            }
            default: return "?";
            }
        }

        std::string shapes(const std::vector<metadata::TypeNode>& types) const {
            std::string result;
            for (const auto& type : types) result += shape(type);
            return result;
        }

        void import(const Method& method, const char* symbol) const {
            require(!method.rva && !method.il_size && method.impl_flags == 0x80, "invalid cast import");
            unsigned hits = 0;
            for (uint32_t row = 1; row <= t.count(28); ++row) {
                if (t.get(28, row, 1) != (((method.token & mask) << 1) | 1u)) continue;
                const auto module = t.get(28, row, 3);
                require(t.get(28, row, 0) == 0x101 && t.string(t.get(28, row, 2)) == symbol &&
                        module && module <= t.count(26) && t.string(t.get(26, module, 0)) == "QCall",
                        "invalid cast QCall binding");
                ++hits;
            }
            require(hits == 1, "missing or duplicate cast QCall");
        }

        const Method& constrained(const Instruction& site) const {
            const auto row = site.operand & mask;
            require(site.operand >> 24 == 10 && site.constraint >> 24 == 27 &&
                    shape(metadata::read_type_spec(core.pe, t, site.constraint, {0, 1}).type) == "!0",
                    "invalid constrained array guard");
            const auto parent = t.get(10, row, 0);
            require((parent & 7u) == 4, "array guard interface parent");
            const auto type = metadata::read_type_spec(core.pe, t, 0x1b000000u | (parent >> 3), {0, 1}).type;
            require(type.kind == E::GenericInst && type.children.size() == 2 &&
                    type.children[0].kind == E::Class && shape(type.children[1]) == "!0",
                    "invalid array guard interface");
            const auto member = t.string(t.get(10, row, 1));
            const auto guard = name(type.children[0].type_token);
            const auto sig = move.reader.read(site.operand, {1, 0});
            const bool less = member == "CompareTo";
            require(!sig.generic_arity && (less ?
                    guard == "System.IComparable`1" && site.op == 0x6f &&
                    sig.signature.calling_convention == 0x20 && shapes(sig.signature.children) == "i!T" :
                    guard == "System.Numerics.INumberBase`1" && member == "IsNegative" && site.op == 0x28 &&
                    !sig.signature.calling_convention && shapes(sig.signature.children) == "b!T"),
                    "invalid constrained array dispatch");
            const Method* selected = nullptr;
            for (const auto& method : core.image.methods) {
                if (method.name != member || !LinkedListItem::Run::system_type(core, core.owners.at(method.token), "Int32"))
                    continue;
                if (shapes(move.reader.read(method.token).signature.children) != (less ? "ii" : "bi")) continue;
                require(!selected, "ambiguous constrained Int32 method");
                selected = &method;
            }
            require(selected, "missing constrained Int32 method");
            return *selected;
        }

        void field(uint32_t token) {
            if (program.fields.count(token)) return;
            const auto row = token & mask;
            require(token >> 24 == 4 && row && row <= t.count(4), "invalid reference copy field");
            const auto owner = name(core.owners.at(token));
            const auto member = t.string(t.get(4, row, 1));
            const auto type = shape(move.reader.read_field(token).type);
            struct Binding { const char* owner; const char* member; const char* type; uint32_t flags; Field id; };
            static constexpr Binding bindings[] = {
                {"System.ArgumentOutOfRangeException", "_actualValue", "o", 0x21, Actual},
                {"System.Exception", "_xcode", "i", 0x21, XCode},
                {"System.Exception", "_HResult", "i", 1, HResult},
                {"System.Exception", "_message", "s", 3, ErrorMessage},
                {"System.ArgumentException", "_paramName", "s", 0x21, Parameter},
                {"System.Runtime.CompilerServices.MethodTable", "Flags", "u", 1, Flags},
                {"System.Runtime.CompilerServices.MethodTable", "ComponentSize", "h", 6, Component},
                {"System.Runtime.CompilerServices.MethodTable", "BaseSize", "u", 6, BaseSize},
                {"System.Runtime.CompilerServices.MethodTable", "ElementType", "*v", 6, Element},
                {"System.Runtime.CompilerServices.TypeHandle", "m_asTAddr", "*v", 0x21, TypeAddress},
                {"System.Runtime.CompilerServices.ObjectHandleOnStack", "_ptr", "*v", 1, HandleAddress},
                {"System.Runtime.CompilerServices.CastHelpers", "s_table", "[i", 0x13, Cache},
                {"System.Runtime.CompilerServices.RawData", "Data", "y", 6, RawData},
                {"System.Runtime.CompilerServices.RawArrayData", "Data", "y", 6, ArrayBounds},
                {"System.Runtime.CompilerServices.RawArrayData", "Length", "u", 6, ArrayLength},
                {"System.Runtime.CompilerServices.CastCache+CastCacheEntry", "_version", "u", 3, Version},
                {"System.Runtime.CompilerServices.CastCache+CastCacheEntry", "_source", "N", 3, Source},
                {"System.Runtime.CompilerServices.CastCache+CastCacheEntry", "_targetAndResult", "N", 3, TargetResult},
                {"System.Threading.Volatile+VolatileUInt32", "Value", "volatile u", 6, Read32},
                {"System.Threading.Volatile+VolatileUIntPtr", "Value", "volatile N", 6, ReadNative}
            };
            for (const auto& binding : bindings) {
                if (owner != binding.owner || member != binding.member) continue;
                require(type == binding.type && t.get(4, row, 0) == binding.flags, "invalid reference copy field type");
                program.fields.emplace(token, binding.id);
                return;
            }
            // PerInstInfo is read only on the unreachable Nullable<T> branch.
            require(owner == "System.Runtime.CompilerServices.MethodTable" && member == "PerInstInfo" &&
                    type == "***M", "unknown reference copy field");
        }

        void method(const Method& caller, const Instruction& site, uint32_t caller_arity) {
            const auto token = site.operand;
            const auto inst = token >> 24 == 43 ?
                metadata::read_method_spec(core.pe, t, token, {0, caller_arity}) : metadata::MethodSpec{};
            const auto& callee = site.constraint ? constrained(site) :
                definition(core, inst.method_token ? inst.method_token : token);
            if (callee.type == "System.SR" && callee.name == "Format") {
                require(site.op == 0x28 && token == callee.token &&
                        linked_guard_format(core, caller.token, token), "unregistered range resource format");
                program.edges.emplace(token, Target{&callee, ScalarFormat, Move::BodyCount, true});
                return;
            }
            if (callee.type == "System.ArgumentOutOfRangeException" &&
                (callee.name == "ThrowNegative" || callee.name == "ThrowLess")) {
                require(site.op == 0x28 && caller.type == callee.type && caller_arity == 1 &&
                        caller.name == (callee.name == "ThrowLess" ? "ThrowIfLessThan" : "ThrowIfNegative") &&
                        shapes(inst.arguments) == "!0", "invalid closed matrix guard");
            }
            if (!program.edges.count(token)) bind_target(callee, inst, token);
        }

        void bind_target(const Method& callee, const metadata::MethodSpec& inst, uint32_t token) {
            const auto owner = name(core.owners.at(callee.token));
            const auto& member = callee.name;
            if (!instance && (owner == "System.ThrowHelper" ||
                              (owner == "System.ArgumentNullException" && member == "Throw"))) return;
            // The transfer graph proves dimension zero before entering
            // GetLowerBound. A public query must also bind the failure edge.
            if (!dimension && (owner == "System.IndexOutOfRangeException" ||
                (owner == "System.SR" && member == "get_IndexOutOfRange_ArrayRankIndex"))) return;
            if ((owner == "System.Runtime.CompilerServices.RuntimeHelpers" && member == "GetMethodTable") ||
                (owner == "System.Runtime.CompilerServices.MethodTable" &&
                 (member == "AreSameType" || member == "get_ContainsGCPointers" || member == "get_IsSzArray")) ||
                (!dimension && owner == "System.Array" && member == "get_NativeLength") ||
                (owner == "System.Runtime.InteropServices.MemoryMarshal" && member == "GetArrayDataReference") ||
                (owner == "System.Buffer" && member == "BulkMoveWithWriteBarrier") ||
                (owner == "System.SpanHelpers" && member == "Memmove")) {
                const auto edge = move.edge(token);
                program.edges.emplace(token, Target{edge.method, edge.op == Move::Table ? Table : Shared,
                                                    edge.op, edge.op != Move::Bulk && edge.op != Move::Move});
                return;
            }

            struct Contract {
                const char* type;
                const char* member;
                uint16_t flags, impl;
                const char* signature;
                const char* locals = "";
                const char* arguments = "";
                Action action = Managed;
            };
            constexpr auto table = "System.Runtime.CompilerServices.MethodTable";
            constexpr auto handle = "System.Runtime.CompilerServices.TypeHandle";
            constexpr auto cast = "System.Runtime.CompilerServices.CastHelpers";
            constexpr auto cache = "System.Runtime.CompilerServices.CastCache";
            constexpr auto object = "System.Runtime.CompilerServices.ObjectHandleOnStack";
            constexpr auto unsafe = "System.Runtime.CompilerServices.Unsafe";
            static constexpr Contract contracts[] = {
                {"System.SR", "get_ArgumentOutOfRange_Generic_MustBeNonNegative", 0x893, 0, "s"},
                {"System.SR", "get_ArgumentOutOfRange_Generic_MustBeGreaterOrEqual", 0x893, 0, "s"},
                {"System.ArgumentOutOfRangeException", "ThrowNegative", 0x91, 0, "v!0s", "", "!0"},
                {"System.ArgumentOutOfRangeException", "ThrowLess", 0x91, 0, "v!0!0s", "", "!0"},
                {"System.ArgumentOutOfRangeException", ".ctor", 0x1886, 0, "vsos"},
                {"System.SR", "get_Rank_MustMatch", 0x893, 0, "s"},
                {"System.SR", "get_Arg_LongerThanSrcArray", 0x893, 0, "s"},
                {"System.SR", "get_Arg_LongerThanDestArray", 0x893, 0, "s"},
                {"System.RankException", ".ctor", 0x1886, 0, "vs"},
                {"System.ArgumentException", ".ctor", 0x1886, 0, "vss"},
                {"System.SystemException", ".ctor", 0x1886, 0, "vs"},
                {"System.Exception", ".ctor", 0x1886, 0, "vs"},
                {"System.Exception", ".ctor", 0x1886, 0, "v"},
                {"System.Object", ".ctor", 0x1886, 0, "v"},
                {"System.Exception", "set_HResult", 0x886, 0, "vi"},
                {"System.Array", "CopyTo", 0x1e6, 0, "vAi"},
                {"System.Array", "CopyTo", 0x86, 0, "vAl", "i"},
                {"System.ThrowHelper", "ThrowArgumentException", 0x93, 0, "vS"},
                {"System.ThrowHelper", "ThrowArgumentOutOfRangeException", 0x93, 0, "vGS"},
                {"System.ThrowHelper", "GetArgumentException", 0x91, 0, "JS"},
                {"System.ThrowHelper", "GetArgumentOutOfRangeException", 0x91, 0, "KGS"},
                {"System.ThrowHelper", "GetArgumentName", 0x91, 0, "sG"},
                {"System.ThrowHelper", "GetResourceString", 0x91, 0, "sS"},
                {"System.Array", "Copy", 0x96, 0, "vAiAii", "*MNN&y&y"},
                {"System.Array", "CopyImpl", 0x91, 0, "vAiAiib", "iiDNN&y&y"},
                {"System.Array", "CanAssignArrayType", 0x91, 0, "DAA", "HH*M*MCC"},
                {"System.Array", "CopySlow", 0x91, 0, "vAiAiiD"},
                {"System.Array", "CopyImplCastCheckEachElement", 0x91, 0, "vAiAii", "*M&o&oio"},
                {"System.Array", "CopyImplBoxEachElement", 0x91, 0, "vAiAii", "*MN&y&oio"},
                {"System.Array", "CopyImplUnBoxEachElement", 0x91, 0, "vAiAii", "*MN&o&yio"},
                {"System.Array", "get_Rank", 0x886, 0, "i", "i"},
                {"System.Array", "get_Length", 0x886, 0, "i"},
                {"System.Array", "get_LongLength", 0x886, 0, "l"},
                {"System.Array", "get_NativeLength", 0x883, 0, "N"},
                {"System.Array", "get_ElementMethodTable", 0x881, 0, "*M", "H"},
                {"System.Array", "GetLowerBound", 0x86, 0, "ii", "i"},
                {"System.Array", "GetUpperBound", 0x86, 0, "ii", "i&i"},
                {"System.Array", "GetLength", 0x86, 0, "ii", "i"},
                {"System.Array", "GetLongLength", 0x86, 0, "li"},
                {"System.SR", "get_IndexOutOfRange_ArrayRankIndex", 0x893, 0, "s"},
                {"System.SR", "get_Arg_IndexOutOfRangeException", 0x893, 0, "s"},
                {"System.IndexOutOfRangeException", ".ctor", 0x1886, 0, "vs"},
                {"System.IndexOutOfRangeException", ".ctor", 0x1886, 0, "v"},
                {"System.Type", "op_Equality", 0x896, 0, "bTT"},
                {"System.Type", "op_Inequality", 0x896, 0, "bTT"},
                {"System.Object", "GetType", 0x86, 0, "T", "", "", RuntimeType},
                {"System.ArgumentNullException", "ThrowIfNull", 0x96, 0, "vos"},
                {"System.ArgumentNullException", "Throw", 0x93, 0, "vs"},
                {"System.ArgumentNullException", ".ctor", 0x1886, 0, "vs"},
                {"System.ArgumentException", ".ctor", 0x1886, 0, "vs"},
                {"System.ArgumentOutOfRangeException", ".ctor", 0x1886, 0, "vss"},
                {"System.SR", "get_ArgumentNull_Generic", 0x893, 0, "s"},
                {"System.SR", "get_Arg_RankMultiDimNotSupported", 0x893, 0, "s"},
                {"System.SR", "get_ArgumentOutOfRange_HugeArrayNotSupported", 0x893, 0, "s"},
                {"System.ArgumentOutOfRangeException", "ThrowIfNegative", 0x96, 0, "v!0s", "", "i"},
                {"System.ArgumentOutOfRangeException", "ThrowIfLessThan", 0x96, 0, "v!0!0s", "", "i"},
                {"System.Int32", "CompareTo", 0x1e6, 0, "ii"},
                {"System.Int32", "IsNegative", 0x96, 0, "bi"},
                {"System.GC", "KeepAlive", 0x96, 8, "vo"},
                {"System.SR", "get_ArrayTypeMismatch_CantAssignType", 0x893, 0, "s"},
                {"System.SR", "get_ArrayTypeMismatch_ConstrainedCopy", 0x893, 0, "s"},
                {"System.SR", "get_InvalidCast_DownCastArrayElement", 0x893, 0, "s"},
                {"System.SR", "GetResourceString", 0x93, 0, "ss", "", "", Resource},
                {"System.ArrayTypeMismatchException", ".ctor", 0x1886, 0, "vs", "", "", Exception},
                {"System.InvalidCastException", ".ctor", 0x1886, 0, "vs", "", "", Exception},
                {"System.RuntimeTypeHandle", "InternalAllocNoChecks", 0x93, 0x100, "o*M"},
                {"System.RuntimeTypeHandle", "InternalAllocNoChecks_FastPath", 0x91, 0x1000, "o*M", "", "", Allocate},
                {"System.Runtime.CompilerServices.RuntimeHelpers", "Box", 0x93, 0, "o*M&y"},
                {"System.Runtime.CompilerServices.RuntimeHelpers", "GetMultiDimensionalArrayRank", 0x93, 0x100, "iA"},
                {"System.Runtime.CompilerServices.RuntimeHelpers", "GetMultiDimensionalArrayBounds", 0x93, 0x100, "&iA"},
                {"System.Runtime.CompilerServices.RuntimeHelpers", "GetRawData", 0x93, 0, "&yo"},
                {table, "get_MultiDimensionalArrayRank", 0x886, 0x100, "i"},
                {table, "GetArrayElementTypeHandle", 0x86, 0x100, "H"},
                {table, "GetNumInstanceFieldBytes", 0x86, 0x1000, "u", "", "", FieldBytes},
                {table, "GetNumInstanceFieldBytesIfContainsGCPointers", 0x86, 0x100, "u"},
                {table, "get_IsValueType", 0x886, 0, "b"},
                {table, "get_IsPrimitive", 0x886, 0, "b"},
                {table, "get_IsInterface", 0x886, 0, "b"},
                {table, "get_IsNullable", 0x886, 0x100, "b"},
                {handle, ".ctor", 0x1886, 0x100, "v*v"},
                {handle, "get_IsTypeDesc", 0x886, 0x100, "b"},
                {handle, "AsMethodTable", 0x86, 0x100, "*M"},
                {handle, "AreSameType", 0x96, 0, "bHH"},
                {handle, "CanCastTo", 0x86, 0x100, "bH", "bR"},
                {handle, "TryCanCastTo", 0x91, 0x100, "RHH"},
                {handle, "CanCastToWorker", 0x91, 8, "bHHb"},
                {handle, "CanCastTo_NoCacheLookup", 0x2091, 0x80, "B*v*v", "", "", CanCast},
                {cast, "ChkCastAny", 0x93, 0, "o*vo", "*v"},
                {cast, "Box", 0x93, 0, "o*M&y", "o"},
                {cast, "ChkCastAny_NoCacheLookup", 0x91, 8, "o*vo"},
                {cast, "IsNullableForType", 0x93, 0x100, "b*M*M", "*M"},
                {cast, "IsInstanceOf_NoCacheLookup", 0x91, 0, "b*vbO", "i"},
                {cast, "<IsInstanceOf_NoCacheLookup>g____PInvoke|4_0", 0x2093, 0x80, "i*viO", "", "", IsInstance},
                {object, "Create", 0x93, 0, "O&!0", "", "o"},
                {object, ".ctor", 0x1881, 0, "v*v"},
                {cache, "TryGet", 0x93, 0x100, "R[iNN", "&iii&EuN"},
                {cache, "KeyToBucket", 0x91, 0x100, "i&iNN", "i"},
                {cache, "Element", 0x91, 0x100, "&E&ii"},
                {cache, "TableData", 0x91, 0x100, "&i[i"},
                {cache, "HashShift", 0x91, 0x100, "&i&i"},
                {cache, "TableMask", 0x91, 0x100, "&i&i"},
                {"System.Numerics.BitOperations", "RotateLeft", 0x96, 0x100, "NNi"},
                {"System.Numerics.BitOperations", "RotateLeft", 0x96, 0x100, "UUi"},
                {"System.Threading.Volatile", "Read", 0x96, 0, "u&u"},
                {"System.Threading.Volatile", "Read", 0x96, 0, "N&N"},
                {unsafe, "As", 0x96, 0x100, "!0o", "", "Y", Alias},
                {unsafe, "As", 0x96, 0x100, "!0o", "", "Z", Alias},
                {unsafe, "ReadUnaligned", 0x96, 0x100, "!0&y", "", "y", ReadByte},
                {unsafe, "As", 0x96, 0x100, "&!1&!0", "", "yo", Alias},
                {unsafe, "As", 0x96, 0x100, "&!1&!0", "", "yi", Alias},
                {unsafe, "As", 0x96, 0x100, "&!1&!0", "", "iE", Alias},
                {unsafe, "As", 0x96, 0x100, "&!1&!0", "", "uV", Alias},
                {unsafe, "As", 0x96, 0x100, "&!1&!0", "", "NP", Alias},
                {unsafe, "AsRef", 0x96, 0x100, "&!0&!0", "", "u", Alias},
                {unsafe, "AsRef", 0x96, 0x100, "&!0&!0", "", "N", Alias},
                {unsafe, "AsPointer", 0x96, 0x100, "*v&!0", "", "!0", Alias},
                {unsafe, "Add", 0x96, 0x100, "&!0&!0i", "", "o", AddSlot},
                {unsafe, "Add", 0x96, 0x100, "&!0&!0i", "", "i", AddInt},
                {unsafe, "Add", 0x96, 0x100, "&!0&!0i", "", "E", AddEntry},
                {unsafe, "AddByteOffset", 0x96, 0x100, "&!0&!0N", "", "y", AddBytes},
                {unsafe, "AddByteOffset", 0x96, 0x100, "&!0&!0n", "", "y", AddBytes}
            };
            const auto sig = move.reader.read(callee.token);
            const auto signature = shapes(sig.signature.children);
            const auto parameters = shapes(inst.arguments);
            for (const auto& contract : contracts) {
                if (owner != contract.type || member != contract.member ||
                    signature != contract.signature || parameters != contract.arguments) continue;
                require(callee.flags == contract.flags && callee.impl_flags == contract.impl &&
                        sig.generic_arity == inst.arguments.size() &&
                        sig.signature.calling_convention ==
                            (((callee.flags & 0x10) ? 0 : 0x20) | (sig.generic_arity ? 0x10 : 0)),
                        "invalid reference copy dependency");
                const auto action = contract.action;
                const bool returns = signature.front() != 'v';
                program.edges.emplace(token, Target{&callee, action, Move::BodyCount, returns});
                if (action == CanCast || action == IsInstance)
                    import(callee, action == CanCast ? "TypeHandle_CanCastTo_NoCacheLookup" : "IsInstanceOf_NoCacheLookup");
                else if (action == Allocate || action == FieldBytes)
                    require(!callee.rva && !callee.il_size, "invalid boxed payload InternalCall");
                else if (action == Managed) {
                    auto result = program.bodies.try_emplace(callee.token);
                    if (!result.second) return;
                    auto& fn = result.first->second;
                    fn.method = &callee;
                    fn.origin = &core.image;
                    fn.owner = core.owners.at(callee.token);
                    const auto header = core.pe.method_body(callee.rva, t.offset(6, callee.token & mask, 0),
                                                           {t.count(1), t.count(2), t.count(27)});
                    const bool selector = instance && owner == "System.ThrowHelper" &&
                                          (member == "GetArgumentName" || member == "GetResourceString");
                    require(callee.il_size && callee.il_size <= (selector ? 1024u : 512u) &&
                            callee.max_stack <= stack_limit &&
                            callee.local_count <= 8 && !callee.has_sections && !header.has_sections &&
                            header.max_stack == callee.max_stack && header.local_signature == callee.local_signature &&
                            header.il.offset == callee.il_offset && header.il.size == callee.il_size,
                            "invalid reference copy body");
                    std::string slots;
                    if (callee.local_signature) {
                        require(callee.local_signature >> 24 == 17, "invalid reference copy local signature");
                        const auto blob = t.blob(t.get(17, callee.local_signature & mask, 0));
                        const auto locals = metadata::decode_local_signature_tree(core.image.bytes.data() + blob.offset,
                            blob.size, blob.offset, {t.count(2), t.count(1), 0, sig.generic_arity});
                        require(locals.size() == callee.local_count, "invalid reference copy locals");
                        slots = shapes(locals);
                    }
                    require(slots == contract.locals, "invalid reference copy local types");
                    decode(core, fn);
                    visit(fn, sig.generic_arity);
                } else {
                    require(callee.il_size && callee.rva, "missing reference copy service definition");
                }
                return;
            }
            // Edges outside this closed graph (including Nullable and numeric
            // widening) have no executable target. A reached edge fails closed.
        }

        void visit(const Function& fn, uint32_t arity) {
            const auto& caller = *fn.method;
            for (const auto& ins : fn.code) {
                require(!ins.tail && !ins.alignment && !ins.read_only &&
                        (!ins.is_volatile || ins.op == 0x7b), "unexpected reference copy prefix");
                switch (ins.op) {
                case 0x28: case 0x6f: case 0x73: method(caller, ins, arity); break;
                case 0x8c:
                    require(caller.type == "System.ArgumentOutOfRangeException" &&
                            (caller.name == "ThrowNegative" || caller.name == "ThrowLess") &&
                            arity == 1 && ins.operand >> 24 == 27 &&
                            shape(metadata::read_type_spec(core.pe, t, ins.operand, {0, 1}).type) == "!0",
                            "invalid matrix guard box type");
                    break;
                case 0x7b: case 0x7c: case 0x7d: case 0x7e: field(ins.operand); break;
                case 0x72: {
                    const auto literal = metadata::UserStringHeap(core.pe).read_with_control_flags(
                        ins.operand, caller.il_offset + ins.il + 1, 128);
                    program.literals.emplace(ins.operand, literal);
                    if (caller.type == "System.SR") {
                        require(literal == u"ArgumentOutOfRange_Generic_MustBeNonNegative" ||
                                literal == u"ArgumentOutOfRange_Generic_MustBeGreaterOrEqual" ||
                                literal == u"Rank_MustMatch" || literal == u"Arg_LongerThanSrcArray" ||
                                literal == u"Arg_LongerThanDestArray" ||
                                literal == u"ArrayTypeMismatch_CantAssignType" ||
                                literal == u"ArrayTypeMismatch_ConstrainedCopy" ||
                                literal == u"InvalidCast_DownCastArrayElement" ||
                                (instance && (literal == u"ArgumentNull_Generic" ||
                                              literal == u"Arg_RankMultiDimNotSupported" ||
                                              literal == u"ArgumentOutOfRange_HugeArrayNotSupported")) ||
                                (dimension && (literal == u"IndexOutOfRange_ArrayRankIndex" ||
                                               literal == u"Arg_IndexOutOfRangeException")),
                                "invalid array error resource");
                        program.resources.emplace(ins.operand, linked_resource(core, literal));
                    }
                    break;
                }
                case 0x71:
                    require(name(ins.operand) == "System.Runtime.CompilerServices.TypeHandle",
                            "invalid reference copy handle");
                    break;
                case 0x75: require(name(ins.operand) == "System.RuntimeType", "invalid runtime type test"); break;
                case 0xfe1c: require(name(ins.operand) == "System.IntPtr", "invalid cast table stride"); break;
                }
            }
        }
    };

    void bind(const Module& core, Move& move, Move::Binder& binder, Move::Op entry,
              const Method* instance = nullptr) {
        Binder loader{*this, core, binder, core.tables, false, instance != nullptr};
        if (instance) {
            loader.bind_target(*instance, {}, instance->token);
            const auto found = bodies.find(instance->token);
            require(found != bodies.end() && found->second.method == instance &&
                    std::any_of(bodies.begin(), bodies.end(), [](const auto& item) {
                        return item.second.method->type == "System.Array" && item.second.method->name == "Copy";
                    }), "missing instance array transfer body");
            copy_to = &found->second;
            wide_index = loader.shapes(binder.reader.read(instance->token).signature.children) == "vAl";
        } else loader.visit(move.bodies.at(entry), 0);
        const interp::Options options;
        interp::Result result;
        Move::Execution proof{move, &binder, nullptr, {}, {}, result, options, nullptr};
        proof.references = true;
        for (auto op : {Move::Length, Move::Contains, Move::ArrayData, Move::Bulk}) {
            require(move.bodies[op].method, "missing reference copy primitive");
            Move::Args args{};
            if (op == Move::Bulk)
                args = {{{Tag::To}, {Tag::From}, {Tag::ByteCount}}};
            else args[0] = {op == Move::Contains ? Tag::Type : Tag::Array};
            proof.run(op, 1, args);
            require(!result.status, "invalid reference copy primitive");
        }
        // ConstrainedCopy cannot reach a per-element transfer at run time.
        // Prove the same Memmove program for every root that can call CopyImpl.
        if (entry == Move::Constrained || copy_to) {
            Move::Execution bytes{move, &binder, nullptr, {}, {}, result, options, nullptr};
            bytes.moved = true;
            bytes.run(Move::Move, 1, {{{Tag::To}, {Tag::From}, {Tag::ByteCount}}});
        }
        require(!result.status && move.bodies[Move::Batch].method && move.bodies[Move::Move].method &&
                move.bodies[Move::Pin].method && resources.size() == (instance ? 11u : 8u),
                "missing reference copy dependency");
    }


    // A type identity is an aligned opaque number, never a native pointer.
    // Keep owner and byte offset separate across every helper and GC poll.
    enum SlotKind {
        Number, Array, ArrayTable, Runtime, ElementTable, InstanceTable, Address, BoxAddress,
        NumericBox, Formatted, Object, Handle, Text, Fault, CacheObject, CacheData, CacheEntry,
        CacheField, Dimensions, HeaderWord
    };
    struct Slot {
        SlotKind kind = Number;
        uint64_t bits = 0;
        uint32_t owner = 0;
        Kind object_kind = Kind::Null;
    };
    using Arguments = std::array<Slot, 6>;

    struct Execution {
        const ReferenceCopy& program;
        Move::Execution& move;
        Storage& storage;
        bool reliable;
        const std::u16string*& message;
        size_t completed = 0;
        bool bulk = false;
        bool loaded = false;
        bool checked = false;
        Storage::ObjectElement current{0, Kind::Null};
        const QueryHeader* view = nullptr;
        // The allocated box is not yet in the destination. Conversely, a
        // loaded box can disappear from its source during a safepoint.
        // Protect each local until its payload or reference is published.
        std::optional<Storage::CallbackRoot> pending{};
        uint32_t scalar = 0;
        StructArrayBoxes* boxes = nullptr;
        std::vector<uint8_t> input_bytes{}, output_bytes{};

        size_t value_width() const { return endpoint(scalar).stride; }
        uint32_t value_token() const { return boxes->pool_.array_element_type(scalar); }
        bool tracked() const {
            return boxes && !boxes->pool_.array(scalar).layout->descriptor().reference_offsets.empty();
        }
        bool valid_box() const {
            if (!boxes) return storage.boxed(current.bits);
            const auto record = boxes->resolve(current.bits);
            return record && boxes->pool_.type(record) == value_token();
        }
        static uint64_t struct_type(uint32_t type) { return (uint64_t{1} << 42) | identity(type); }
        uint64_t value_type() const { return boxes ? struct_type(value_token()) : i32_type; }

        MatrixError error{};
        // The throw helper boxes its actual value and the separate Format
        // operands. All are ordinary Int32 boxes and remain roots at calls.
        std::array<std::optional<Storage::CallbackRoot>, 3> guard_roots{};
        size_t guard_count = 0;
        bool stored_message = false;

        Slot guard_box(Slot value) {
            require(move.invalid_matrix && (move.source.numeric || program.copy_to) && value.kind == Number &&
                    value.bits <= UINT32_MAX && guard_count < guard_roots.size(), "invalid matrix guard value");
            const auto id = storage.box(interp::signed_bits(static_cast<uint32_t>(value.bits)));
            guard_roots[guard_count++].emplace(storage, id);
            return {NumericBox, id};
        }

        // Existing LinkedKind::Format resource service, with the actual
        // resource, string and boxed operands placed on the stack by IL.
        Slot format_guard(const Method& method, const Arguments& args) {
            const bool bound = method.parameter_count == 4;
            const auto read_box = [&](Slot value) {
                require(value.kind == NumericBox && value.bits <= UINT32_MAX, "invalid resource box");
                return static_cast<uint32_t>(storage.unbox(static_cast<uint32_t>(value.bits)));
            };
            require(move.invalid_matrix && args[0].kind == Text && program.resources.count(args[0].owner) &&
                    args[1].kind == Text && program.literals.count(args[1].owner) &&
                    error.formatted.empty() && guard_count == method.parameter_count - 1u,
                    "invalid range formatting operands");
            const auto& pattern = program.resources.at(args[0].owner);
            const auto& name = program.literals.at(args[1].owner);
            const auto actual = read_box(args[2]);
            error.formatted = bound ? linked_format(pattern, 8, actual, 8, read_box(args[3]), nullptr, &name) :
                                      linked_format(pattern, name, 8, actual, nullptr);
            return {Formatted, 1};
        }

        // Rank, range and extent failures use the actual constructor chain. Only
        // the live exception object is projected here, with checked fields.
        void store_exception(Field id, Slot receiver, Slot value) {
            require(move.invalid_matrix && receiver.kind == Fault &&
                    (receiver.bits == RankError || receiver.bits == SizeError || receiver.bits == RangeError ||
                     (view && receiver.bits == DimensionError) ||
                     (!view && move.destination.rank && receiver.bits == ClearError) ||
                     (program.copy_to && (receiver.bits == NullError || receiver.bits == IndexError ||
                                          receiver.bits == TargetRankError))),
                    "invalid matrix exception target");
            switch (id) {
            case XCode: case HResult:
                require(value.kind == Number && value.bits <= UINT32_MAX, "invalid exception word");
                if (id == XCode) error.xcode = static_cast<uint32_t>(value.bits);
                else error.hresult = static_cast<uint32_t>(value.bits);
                break;
            case Actual:
                require(receiver.bits == RangeError && value.kind == NumericBox && value.bits <= UINT32_MAX &&
                        !error.actual && storage.boxed(static_cast<uint32_t>(value.bits)), "invalid actual value");
                error.actual = static_cast<uint32_t>(value.bits);
                break;
            case ErrorMessage:
                if (receiver.bits == RangeError) {
                    require(value.kind == Formatted && !error.formatted.empty(), "missing range resource");
                    stored_message = true;
                    break;
                }
                require(value.kind == Text && program.resources.count(value.owner), "invalid matrix message");
                message = &program.resources.at(value.owner);
                break;
            case Parameter:
                require((receiver.bits == SizeError || receiver.bits == RangeError ||
                         (program.copy_to && (receiver.bits == NullError || receiver.bits == IndexError))) &&
                        value.kind == Text && program.literals.count(value.owner),
                        "invalid matrix error argument");
                error.parameter = &program.literals.at(value.owner);
                break;
            default: require(false, "invalid matrix exception field");
            }
        }

        // A local TypeDef identity occupies at most 35 bits after alignment.
        // Both System.Object[] and Int32[] otherwise carry a zero local token.
        static constexpr uint64_t i32_type = uint64_t{1} << 40;
        static constexpr uint64_t i32_array = uint64_t{1} << 41;

        static Slot number(uint64_t value) { return {Number, value}; }
        static uint64_t identity(uint32_t type) { return (uint64_t(type) + 1) << 3; }
        const Move::Endpoint& endpoint(uint32_t owner) const {
            require(owner == move.source.id || owner == move.destination.id, "invalid reference array owner");
            return owner == move.source.id ? move.source : move.destination;
        }
        uint64_t array_identity(uint32_t owner) const {
            if (view) {
                require(owner == view->owner && owner == move.source.id, "invalid query owner");
                return identity(view->type);
            }
            const auto rank = endpoint(owner).rank;
            if (const auto* matrix = endpoint(owner).numeric) {
                const auto type = matrix->matrix_identity(storage, owner);
                require(type && rank, "invalid numeric matrix identity");
                return identity(type);
            }
            if (!rank && owner == scalar)
                return boxes ? (uint64_t{1} << 43) | identity(value_token()) : i32_array;
            if (!rank) return identity(storage.type(owner));
            const auto element = storage.object_vector_element(owner);
            const auto type = element ? reference_matrix_type(element, rank) : object_matrix_type(rank);
            require(reference_matrix(type), "invalid matrix identity");
            return identity(type.token);
        }
        Slot table(Slot value) const {
            if (value.kind == Array) return {ArrayTable, array_identity(value.owner), value.owner};
            require(value.kind == Object && value.bits, "invalid object method table projection");
            if (value.object_kind == Kind::Object) {
                const auto id = static_cast<uint32_t>(value.bits);
                if (boxes) {
                    if (const auto record = boxes->resolve(id))
                        return {InstanceTable, struct_type(boxes->pool_.type(record))};
                }
                return {InstanceTable, storage.boxed(id) ? i32_type : identity(storage.type(id))};
            }
            return {InstanceTable, (uint64_t{1} << 48) | (uint64_t(value.object_kind) << 3)};
        }

        void fail(const Function& fn, const Instruction& ins, int32_t status, const char* reason) {
            // A dimension graph has no transfer body to supply an image.
            // Report the actual IL frame for resource limits and throws.
            auto& result = move.result;
            result.status = status;
            result.image = fn.origin;
            result.method = fn.method;
            result.il_offset = ins.il;
            result.reason = reason;
        }

        Slot field(Field id, Slot receiver, const Instruction& ins) const {
            if (id == TypeAddress) {
                require(receiver.kind == ElementTable, "non-type cast handle");
                return receiver;
            }
            if (id == Flags) {
                require(receiver.kind == ElementTable, "non-element method table flags");
                if (receiver.owner == scalar)
                    return number(boxes ? 0x40000u | (tracked() ? 0x01000000u : 0u) : 0x60000u);
                return number(storage.object_vector_interface(receiver.owner) ? 0xc0000u : 0u);
            }
            if (id == Element || id == Component || id == BaseSize) {
                if (id == BaseSize && receiver.kind == ElementTable && receiver.owner == scalar && tracked())
                    return number(2 * sizeof(uintptr_t) + value_width());
                require(receiver.kind == ArrayTable, "invalid reference array header");
                if (id == Element) {
                    const auto type = receiver.owner == scalar ? value_type() :
                                      identity(storage.object_vector_element(receiver.owner));
                    return {ElementTable, type, receiver.owner};
                }
                if (id == Component) return number(endpoint(receiver.owner).stride);
                return number(endpoint(receiver.owner).base_size());
            }
            if (id == RawData && receiver.kind == Object && ins.op == 0x7c) {
                require(scalar && loaded && receiver.object_kind == Kind::Object && receiver.bits == current.bits &&
                        valid_box(), "invalid boxed reference data");
                return {BoxAddress, 0, current.bits};
            }
            if (id == ArrayLength) {
                require(ins.op == 0x7b && receiver.kind == Array && receiver.owner == move.source.id,
                        "invalid array length owner");
                if (view) return number(static_cast<uint32_t>(view->length));
                require(program.copy_to && !scalar && storage.local_object_vector(receiver.owner),
                        "invalid CopyTo length owner");
                return number(static_cast<uint32_t>(storage.length(receiver.owner)));
            }
            if (id == ArrayBounds) {
                require(ins.op == 0x7c && receiver.kind == Array, "invalid reference array data");
                if (endpoint(receiver.owner).rank) return {Dimensions, 0, receiver.owner};
                require(program.copy_to && !scalar && storage.local_object_vector(receiver.owner),
                        "invalid CopyTo vector data");
                return {Address, 0, receiver.owner};
            }
            // The VM supplies a cold, invocation-local two-entry cast cache.
            // TryGet, hashing, probing and the miss branch all execute in IL.
            if (id == Cache && ins.op == 0x7e) return {CacheObject, 1};
            if (id == RawData && receiver.kind == CacheObject && ins.op == 0x7c) return {CacheData};
            if ((id == Version || id == Source || id == TargetResult) && receiver.kind == CacheEntry)
                return ins.op == 0x7c ? Slot{CacheField, 0, static_cast<uint32_t>(id)} : number(0);
            require(ins.is_volatile && receiver.kind == CacheField &&
                    ((receiver.owner == Version && id == Read32) || (receiver.owner != Version && id == ReadNative)),
                    "invalid cast cache read");
            return number(0);
        }

        int32_t value_index(Slot address) const {
            const auto start = scalar == move.source.id ? move.first : move.last;
            const auto width = value_width();
            const auto offset = completed / sizeof(gc::RefSlot) * width;
            require(scalar && !reliable && !bulk && completed < move.length && address.kind == Address &&
                    address.owner == scalar && address.bits == start + offset &&
                    address.bits % width == 0, "invalid array payload location");
            return static_cast<int32_t>(address.bits / width);
        }

        void payload(const Function& fn, const Instruction& ins, Move::Op op, uint32_t depth, const Arguments& args) {
            const bool box = scalar == move.source.id;
            const auto element = args[box ? 1 : 0];
            const auto index = value_index(element);
            const auto raw = args[box ? 0 : 1];
            require(loaded && !checked && pending && raw.kind == BoxAddress &&
                    raw.owner == current.bits && !raw.bits && valid_box() &&
                    args[2].kind == Number && args[2].bits == value_width() &&
                    op == (tracked() ? Move::Bulk : Move::Move), "invalid boxed transfer");

            transfer_payload(fn, ins, op, depth, box, index);
            if (move.result.status) return;
            if (box) {
                checked = true;
            } else {
                pending.reset();
                loaded = false;
                completed += sizeof(gc::RefSlot);
            }
        }

        void transfer_payload(const Function& fn, const Instruction& ins, Move::Op op, uint32_t depth,
                              bool boxing, int32_t index) {
            Move::Execution bytes{move.plan, nullptr, nullptr, {}, {}, move.result, move.options, move.trace};
            bytes.length = value_width();
            bytes.moved = true;
            const auto record = boxes ? boxes->resolve(current.bits) : 0;
            if (op == Move::Bulk) {
                // The shared CoreLib barrier performs the actual batches. A
                // box is a single checked record, never its entire pool page.
                bytes.references = true;
                bytes.source.tracked = bytes.destination.tracked = &boxes->pool_;
                bytes.source.id = boxing ? scalar : record;
                bytes.destination.id = boxing ? record : scalar;
                (boxing ? bytes.first : bytes.last) = size_t(index) * bytes.length;
                bytes.call(*fn.method, ins, op, depth, {{{Tag::To, bytes.last}, {Tag::From, bytes.first},
                                                         {Tag::ByteCount, bytes.length}}});
                return;
            }

            // No interior page address survives a managed call. Snapshot the
            // bounded payload and commit only after SpanHelpers returns.
            int32_t input = 0, output = 0;
            uint32_t target = 0;
            if (boxes) {
                auto& pool = boxes->pool_;
                const auto element = pool.element_address(scalar, index);
                target = boxing ? record : element;
                input_bytes.resize(bytes.length);
                output_bytes.resize(bytes.length);
                std::memcpy(input_bytes.data(), pool.data(boxing ? element : record), bytes.length);
                bytes.source.input = input_bytes.data();
                bytes.destination.output = output_bytes.data();
            } else {
                input = boxing ? storage.element(scalar, index) : storage.unbox(current.bits);
                bytes.source.input = reinterpret_cast<const unsigned char*>(&input);
                bytes.destination.output = reinterpret_cast<unsigned char*>(&output);
            }
            bytes.source.extent = bytes.destination.extent = bytes.length;
            bytes.call(*fn.method, ins, op, depth, {{{Tag::To}, {Tag::From}, {Tag::ByteCount, bytes.length}}});
            if (move.result.status) return;
            if (boxes) std::memcpy(boxes->pool_.data(target), output_bytes.data(), bytes.length);
            else if (boxing) storage.set_box(current.bits, output);
            else storage.set_element(scalar, index, output);
        }

        Slot primitive(const Function& fn, const Instruction& ins, const Target& target,
                       uint32_t depth, const Arguments& args) {
            const auto a = args[0];
            const auto b = args[1];
            const auto c = args[2];
            if (target.action == Shared) {
                Move::Args shared{};
                switch (target.shared) {
                case Move::Same:
                    require(a.kind == ArrayTable && b.kind == ArrayTable, "invalid array type comparison");
                    shared = {{{Tag::Type, a.bits}, {Tag::Type, b.bits}}};
                    break;
                case Move::Length: case Move::ArrayData:
                    require(a.kind == Array, "invalid reference vector projection");
                    shared[0] = {Tag::Array, a.owner == move.destination.id ? 1u : 0u};
                    break;
                case Move::Vector: case Move::Contains:
                    if (target.shared == Move::Contains && a.kind == ElementTable && scalar && a.owner == scalar) {
                        Move::Execution value{move.plan, nullptr, nullptr, {}, {}, move.result, move.options, move.trace};
                        value.references = tracked();
                        shared[0] = {Tag::Type, a.bits};
                        return number(value.call(*fn.method, ins, Move::Contains, depth, shared).bits);
                    }
                    require(a.kind == ArrayTable, "invalid array layout projection");
                    shared[0] = {Tag::Type, a.bits};
                    break;
                case Move::Move: case Move::Bulk:
                    if (scalar) {
                        payload(fn, ins, target.shared, depth, args);
                        return {};
                    }
                    require(!move.invalid_matrix && target.shared == (move.references ? Move::Bulk : Move::Move),
                            "incorrect matrix transfer path");
                    require(!completed && !bulk && !loaded && a.kind == Address && b.kind == Address &&
                            a.owner == move.destination.id && b.owner == move.source.id &&
                            a.bits == move.last && b.bits == move.first && c.kind == Number && c.bits == move.length &&
                            (move.references ? storage.can_cast_vector(b.owner, a.owner) :
                             move.source.numeric && move.source.numeric == move.destination.numeric &&
                             array_identity(a.owner) == array_identity(b.owner)), "unverified array bulk transfer");
                    if (!move.references) move.moved = true;
                    shared = {{{Tag::To, a.bits}, {Tag::From, b.bits}, {Tag::ByteCount, c.bits}}};
                    bulk = true;
                    break;
                default: require(false, "unknown shared array operation");
                }
                const auto value = move.call(*fn.method, ins, target.shared, depth, shared);
                if (target.shared == Move::ArrayData) return {Address, value.bits, a.owner};
                return number(value.bits);
            }

            move.event(*fn.method, ins, *target.method, "service");
            switch (target.action) {
            case Table: return table(a);
            case RuntimeType:
                require(a.kind == Array, "invalid array type service");
                return {Runtime, array_identity(a.owner), a.owner};
            case ReadByte: {
                require(!loaded && scalar == move.source.id, "invalid boxing read");
                const auto index = value_index(a);
                if (boxes) {
                    auto& pool = boxes->pool_;
                    return number(*pool.data(pool.element_address(scalar, index)));
                }
                const auto value = storage.element(scalar, index);
                return number(static_cast<uint8_t>(value));
            }
            case Allocate:
                require(!reliable && scalar && scalar == move.source.id && a.kind == ElementTable &&
                        a.owner == scalar && !loaded && !checked && !pending && completed < move.length,
                        "invalid array box allocation");
                current = {boxes ? boxes->wrap(boxes->pool_.new_box(value_token())) : storage.box(0), Kind::Object};
                pending.emplace(storage, current.bits);
                loaded = true;
                return {Object, current.bits, 0, current.kind};
            case FieldBytes:
                require(scalar && a.kind == ElementTable && a.owner == scalar, "invalid boxed field size");
                return number(value_width());
            case Alias: return a;
            case AddSlot: case AddBytes: {
                require(b.kind == Number, "invalid reference offset");
                if (a.kind == CacheData && target.action == AddBytes && !a.bits && b.bits == sizeof(uintptr_t))
                    return {CacheData, b.bits};
                require(a.kind == Address, "invalid reference byref");
                const auto stride = target.action == AddSlot ? sizeof(gc::RefSlot) : 1u;
                const auto width = endpoint(a.owner).stride;
                require(target.action != AddSlot || a.owner != scalar, "reference offset on a value vector");
                const uint64_t size = uint64_t(endpoint(a.owner).size(nullptr)) * width;
                require(a.bits <= size && b.bits <= (size - a.bits) / stride, "reference offset outside owner");
                return {Address, a.bits + b.bits * stride, a.owner};
            }
            case AddInt:
                if (a.kind == Dimensions) {
                    const auto rank = endpoint(a.owner).rank;
                    require(b.kind == Number && (view ? b.bits < 2 * rank : b.bits == rank),
                            "invalid bound displacement");
                    return {HeaderWord, b.bits, a.owner};
                }
                require(a.kind == CacheData && b.bits == 1, "invalid cast mask byref");
                return {CacheData, a.bits + sizeof(uint32_t)};
            case AddEntry:
                require(a.kind == CacheData && b.bits >= 1 && b.bits <= 2, "invalid cast bucket");
                return {CacheEntry, b.bits - 1};
            case CanCast:
                require(a.kind == ElementTable && b.kind == ElementTable, "invalid cast import operands");
                // The struct route admits only System.Object as its reference
                // endpoint. The scalar Int32 route also checks disjoint classes.
                if (scalar && (a.owner == scalar || b.owner == scalar))
                    return number(a.owner == scalar && (b.owner == scalar || !storage.type(b.owner)));
                return number(storage.can_cast_vector(a.owner, b.owner));
            case IsInstance: {
                require(a.kind == ElementTable && a.owner == move.destination.id && b.kind == Number &&
                        c.kind == Handle && c.bits == current.bits && c.object_kind == current.kind && loaded,
                        "invalid instance import operands");
                const bool match = storage.matches_vector_slot(a.owner, current);
                if (!match && b.bits) {
                    // The import raised at this call instruction. Preserve
                    // its service event before the caller begins unwinding.
                    move.event(*fn.method, ins, *fn.method, "throw");
                    fail(fn, ins, 6, "System.InvalidCastException");
                }
                return number(match);
            }
            case ScalarFormat: return format_guard(*target.method, args);
            case Resource:
                require(a.kind == Text && program.resources.count(a.owner), "invalid cast resource key");
                return a;
            case Exception: {
                require(b.kind == Text && program.resources.count(b.owner), "invalid array exception text");
                require(!view, "invalid array exception constructor");
                return {Fault, target.method->type == "System.InvalidCastException" ? 2u : 1u, b.owner};
            }
            default: require(false, "unknown reference copy service");
            }
            return {};
        }

        Slot invoke(const Function& caller, const Instruction& ins, const Target& target, uint32_t depth,
                    Arguments& arguments) {
            const auto& method = *target.method;
            if (target.action != Managed) return primitive(caller, ins, target, depth, arguments);
            const auto& options = move.options;
            if (depth >= options.max_depth) {
                fail(caller, ins, 7, view ? "array dimension call depth" : "array cast call depth");
                return {};
            }
            const ir::Instruction site{ir::Op::Call, ins.il, 0, 0, method.parameter_count, 0, ins.operand};
            if (options.on_safepoint) options.on_safepoint(options.user, *caller.method, site, depth);
            if (options.on_call) options.on_call(options.user, *caller.method, site, method);
            move.event(*caller.method, ins, method, "enter");
            if (options.on_enter) options.on_enter(options.user, method, depth + 1);
            auto value = execute(program.bodies.at(method.token), depth + 1, arguments, target.returns);
            if (!move.result.status) {
                move.event(*caller.method, ins, method, "return");
                if (ins.op == 0x73) value = arguments[0];
                if (method.name == "ChkCastAny") {
                    require(loaded && !checked && value.kind == Object && value.bits == current.bits &&
                            value.object_kind == current.kind && arguments[0].kind == ElementTable &&
                            arguments[0].owner == move.destination.id, "invalid checked reference");
                    checked = true;
                }
            }
            return value;
        }

        void reference(bool store, Slot address, Slot& value) {
            const auto width = sizeof(gc::RefSlot);
            require(!reliable && !bulk && completed < move.length && address.kind == Address &&
                    address.owner == (store ? move.destination.id : move.source.id) &&
                    address.bits == (store ? move.last : move.first) + completed && address.bits % width == 0,
                    "unverified individual reference access");
            const auto index = static_cast<int32_t>(address.bits / width);
            if (!store) {
                require(!loaded && !checked, "unexpected nested reference load");
                current = storage.object_element(address.owner, index);
                if (scalar && current.bits && current.kind == Kind::Object)
                    pending.emplace(storage, current.bits);
                value = {Object, current.bits, 0, current.kind};
                loaded = true;
            } else {
                // Only the actual stind.ref publishes a checked element. A
                // failing later cast leaves this prefix and no other writes.
                require(loaded && checked && value.kind == Object && value.bits == current.bits &&
                        value.object_kind == current.kind, "unchecked array element store");
                storage.set_object_element(address.owner, index, current);
                pending.reset();
                checked = loaded = false;
                completed += width;
            }
        }

        Slot execute(const Function& fn, uint32_t depth, Arguments& args, bool returns) {
            auto& method = *fn.method;
            std::array<Slot, stack_limit> stack{};
            std::array<Slot, 8> locals{};
            size_t top = 0, pc = 0;
            const auto push = [&](Slot value) {
                require(top < method.max_stack, "reference copy stack overflow");
                stack[top++] = value;
            };
            const auto pop = [&]() {
                require(top, "reference copy stack underflow");
                return stack[--top];
            };
            while (pc < fn.code.size()) {
                const auto& ins = fn.code[pc++];
                if (move.result.steps >= move.options.budget) {
                    fail(fn, ins, 7, view ? "array dimension instruction budget" : "array cast instruction budget");
                    return {};
                }
                ++move.result.steps;
                const auto slot = ins.operand;
                const auto op = ins.op;
                switch (op) {
                case 0x02: case 0x03: case 0x04: case 0x05: case 0x0e: case 0x0f:
                    push(args.at(slot));
                    break;
                case 0x10: {
                    // CopyImpl stores an Int32 after subtracting the lower
                    // bound. Truncate before converting a crossing-zero index.
                    auto value = pop();
                    require(method.name == "CopyImpl" && (slot == 1 || slot == 3) && value.kind == Number,
                            "invalid transfer argument store");
                    args.at(slot) = number(static_cast<uint32_t>(value.bits));
                    break;
                }
                case 0x06: case 0x07: case 0x08: case 0x09: case 0x11: case 0x12:
                    push(locals.at(slot));
                    break;
                case 0x0a: case 0x0b: case 0x0c: case 0x0d: case 0x13: locals.at(slot) = pop(); break;
                case 0x14: push(number(0)); break;
                case 0x15: case 0x16: case 0x17: case 0x18: case 0x19: case 0x1a: case 0x1b:
                case 0x1c: case 0x1d: case 0x1e: case 0x1f: case 0x20: push(number(slot)); break;
                case 0x21: push(number(ins.wide)); break;
                case 0x25: { const auto value = pop(); push(value); push(value); break; }
                case 0x26: pop(); break;
                case 0x28: case 0x6f: case 0x73: {
                    const auto edge = program.edges.find(slot);
                    require(edge != program.edges.end(), "unsupported reference copy call");
                    const auto& target = edge->second;
                    const auto& callee = *target.method;
                    const bool instance = !(callee.flags & 0x10);
                    const bool ctor = op == 0x73;
                    const bool base = op == 0x28 && callee.name == ".ctor" && method.name == ".ctor" &&
                                      args[0].kind == Fault && move.invalid_matrix;
                    require((!ctor || instance) && (ctor || base) == (callee.name == ".ctor") &&
                            (op != 0x6f || instance), "invalid reference copy site");
                    Arguments passed{};
                    for (auto i = callee.parameter_count; i; --i) passed.at(i - 1u + instance) = pop();
                    if (instance && !ctor) passed[0] = pop();
                    if (base) require(passed[0].kind == Fault && passed[0].bits == args[0].bits,
                                      "wrong exception constructor receiver");
                    if (ctor && method.type == "System.ThrowHelper") {
                        const bool index = method.name == "GetArgumentOutOfRangeException";
                        require(program.copy_to && move.invalid_matrix && !loaded && !bulk && !completed &&
                                (index ? callee.type == "System.ArgumentOutOfRangeException" :
                                 method.name == "GetArgumentException" && callee.type == "System.ArgumentException"),
                                "unexpected CopyTo argument failure");
                        passed[0] = {Fault, index ? IndexError : TargetRankError};
                    } else if (ctor && callee.type == "System.ArgumentNullException") {
                        require(program.copy_to && move.invalid_matrix && !move.destination.id &&
                                method.type == callee.type && method.name == "Throw" && !loaded && !bulk && !completed,
                                "unexpected null destination");
                        passed[0] = {Fault, NullError};
                    } else if (ctor && callee.type == "System.IndexOutOfRangeException") {
                        require(view && method.type == "System.Array" && args[0].kind == Array &&
                                args[0].owner == view->owner && args[1].kind == Number && args[1].bits >= view->rank &&
                                !move.invalid_matrix && (method.name == "GetLength" || method.name == "GetLowerBound" ||
                                                        method.name == "GetUpperBound"),
                                "unexpected matrix dimension exception");
                        move.invalid_matrix = true;
                        passed[0] = {Fault, DimensionError};
                    } else if (ctor && callee.type == "System.ArgumentOutOfRangeException") {
                        require(move.invalid_matrix && (move.source.numeric || program.copy_to) &&
                                !loaded && !bulk && !completed && method.type == callee.type &&
                                (method.name == "ThrowNegative" || method.name == "ThrowLess"),
                                "unexpected matrix argument failure");
                        passed[0] = {Fault, RangeError};
                    } else if (ctor && (callee.type == "System.RankException" ||
                                        callee.type == "System.ArgumentException")) {
                        require(move.invalid_matrix && !loaded && !bulk && !completed && method.name == "CopyImpl",
                                "unexpected array failure");
                        passed[0] = {Fault, callee.type == "System.RankException" ? RankError : SizeError};
                    }
                    auto value = invoke(fn, ins, target, depth, passed);
                    if (move.result.status) return {};
                    if (target.returns || ctor) push(value);
                    break;
                }
                case 0x2a:
                    require(top == (returns ? 1u : 0u), "invalid reference copy return");
                    return returns ? pop() : Slot{};
                case 0x2b: case 0x38: pc = ins.target; break;
                case 0x2c: case 0x39: if (!pop().bits) pc = ins.target; break;
                case 0x2d: case 0x3a: if (pop().bits) pc = ins.target; break;
                case 0x2e: case 0x2f: case 0x30: case 0x31: case 0x32: case 0x33:
                case 0x34: case 0x35: case 0x36: case 0x37: {
                    const auto right = pop().bits;
                    const auto left = pop().bits;
                    const auto a = static_cast<int32_t>(left);
                    const auto b = static_cast<int32_t>(right);
                    if (op == 0x2e ? left == right : op == 0x2f ? a >= b : op == 0x30 ? a > b :
                        op == 0x31 ? a <= b : op == 0x32 ? a < b : op == 0x33 ? left != right :
                        op == 0x34 ? left >= right : op == 0x35 ? left > right :
                        op == 0x36 ? left <= right : left < right) pc = ins.target;
                    break;
                }
                case 0x45: {
                    const auto index = pop().bits;
                    if (index < ins.targets.size()) pc = ins.targets.at(static_cast<size_t>(index));
                    break;
                }
                case 0x4a: {
                    const auto address = pop();
                    if (address.kind == Number) push(address);
                    else if (address.kind == HeaderWord) {
                        const auto& owner = endpoint(address.owner);
                        require(owner.rank && (view ? address.bits < 2 * owner.rank : address.bits == owner.rank),
                                "invalid matrix header load");
                        const auto value = view ? view->word(static_cast<uint32_t>(address.bits)) : owner.lower;
                        push(number(static_cast<uint32_t>(value)));
                    } else {
                        require(address.kind == CacheData && (address.bits == sizeof(uintptr_t) ||
                                address.bits == sizeof(uintptr_t) + sizeof(uint32_t)), "invalid cast header read");
                        push(number(address.bits == sizeof(uintptr_t) ? 63 : 1));
                    }
                    break;
                }
                case 0x50: {
                    Slot value;
                    reference(false, pop(), value);
                    push(value);
                    break;
                }
                case 0x51: {
                    auto value = pop();
                    reference(true, pop(), value);
                    break;
                }
                case 0x58: case 0x59: case 0x5a: case 0x5b: case 0x5c:
                case 0x5f: case 0x60: case 0x61: case 0x62: case 0x64:
                case 0xfe01: case 0xfe03: case 0xfe04: {
                    const auto b = pop().bits;
                    const auto a = pop().bits;
                    require((op != 0x5b && op != 0x5c) || b != 0, "invalid cast divisor");
                    switch (op) {
                    case 0x58: push(number(a + b)); break;
                    case 0x59: push(number(a - b)); break;
                    case 0x5a: push(number(a * b)); break;
                    case 0x5b: case 0x5c: push(number(a / b)); break;
                    case 0x5f: push(number(a & b)); break;
                    case 0x60: push(number(a | b)); break;
                    case 0x61: push(number(a ^ b)); break;
                    case 0x62: push(number(a << (b & 63))); break;
                    case 0x64: push(number(a >> (b & 63))); break;
                    case 0xfe01: push(number(a == b)); break;
                    case 0xfe03: push(number(a > b)); break;
                    case 0xfe04: push(number(static_cast<int32_t>(a) < static_cast<int32_t>(b))); break;
                    }
                    break;
                }
                case 0x69: push(number(static_cast<uint32_t>(pop().bits))); break;
                case 0x6a: {
                    const auto value = pop();
                    require(value.kind == Number, "invalid array index conversion");
                    push(number(static_cast<uint64_t>(static_cast<int32_t>(value.bits))));
                    break;
                }
                case 0x84: {
                    // get_Length checks the unsigned count from RawArrayData.
                    const auto length = pop();
                    require((view || (program.copy_to && method.type == "System.Array" &&
                            method.name == "get_Length")) && length.kind == Number && length.bits <= INT32_MAX,
                            "invalid array length conversion");
                    push(length);
                    break;
                }
                case 0x6e: case 0xd3: case 0xe0: require(top, "invalid cast conversion"); break;
                case 0x71: require(top && stack[top - 1].kind == ElementTable, "invalid handle load"); break;
                case 0x72:
                    require(program.literals.count(slot), "unverified cast literal");
                    push({Text, 1, slot});
                    break;
                case 0x75: require(top && stack[top - 1].kind == Runtime, "invalid runtime type test"); break;
                case 0x8c: push(guard_box(pop())); break;
                case 0x7a: {
                    const auto exception = pop();
                    if (exception.kind == Fault && exception.bits == DimensionError) {
                        require(view && move.invalid_matrix && message && error.hresult && error.xcode &&
                                !error.parameter && !error.actual, "incomplete matrix dimension failure");
                        if (move.matrix_error) *move.matrix_error = error;
                        move.event(method, ins, method, "throw");
                        fail(fn, ins, 6, "System.IndexOutOfRangeException");
                        return {};
                    }
                    const bool same_rank = (move.source.rank ? move.source.rank : 1) ==
                                           (move.destination.rank ? move.destination.rank : 1);
                    if (exception.kind == Fault && (exception.bits == IndexError ||
                            exception.bits == TargetRankError || exception.bits == NullError)) {
                        const bool index = exception.bits == IndexError;
                        const bool rank = exception.bits == TargetRankError;
                        require(program.copy_to && move.invalid_matrix && !loaded && !bulk && !completed &&
                                message && error.hresult && error.xcode && !error.actual && rank == !error.parameter &&
                                (index ? method.name == "ThrowArgumentOutOfRangeException" :
                                 rank ? method.name == "ThrowArgumentException" && move.destination.rank > 1 :
                                        method.name == "Throw" && !move.destination.id),
                                "incomplete CopyTo argument failure");
                        if (move.matrix_error) *move.matrix_error = error;
                        move.event(method, ins, method, "throw");
                        fail(fn, ins, 6, index ? "System.ArgumentOutOfRangeException" :
                                         rank ? "System.ArgumentException" : "System.ArgumentNullException");
                        return {};
                    }
                    if (exception.kind == Fault && exception.bits == RangeError) {
                        require(move.invalid_matrix && (move.source.numeric || program.copy_to) &&
                                !loaded && !bulk && !completed && error.actual && stored_message &&
                                error.hresult && error.xcode && error.parameter && same_rank,
                                "incomplete matrix argument failure");
                        if (move.matrix_error) {
                            *move.matrix_error = std::move(error);
                            message = &move.matrix_error->formatted;
                        }
                        move.event(method, ins, method, "throw");
                        fail(fn, ins, 6, "System.ArgumentOutOfRangeException");
                        return {};
                    }
                    if (exception.kind == Fault && (exception.bits == RankError || exception.bits == SizeError)) {
                        const bool rank = exception.bits == RankError;
                        require(move.invalid_matrix && !loaded && !bulk && !completed && message && error.hresult &&
                                error.xcode && rank == !same_rank &&
                                rank == !error.parameter, "incomplete matrix failure");
                        if (move.matrix_error) *move.matrix_error = error;
                        move.event(method, ins, method, "throw");
                        fail(fn, ins, 6, rank ? "System.RankException" : "System.ArgumentException");
                        return {};
                    }
                    const bool invalid = exception.bits == 2;
                    require(!view && exception.kind == Fault && !bulk && (invalid ?
                            !reliable && loaded && scalar == move.destination.id : !completed && !loaded),
                            "invalid reference array failure");
                    message = &program.resources.at(exception.owner);
                    move.event(method, ins, method, "throw");
                    fail(fn, ins, 6, invalid ? "System.InvalidCastException" : "System.ArrayTypeMismatchException");
                    return {};
                }
                case 0x7b: case 0x7c: case 0x7e:
                    push(field(program.fields.at(slot), op == 0x7e ? Slot{} : pop(), ins));
                    break;
                case 0x7d: {
                    auto value = pop();
                    const auto receiver = pop();
                    const auto id = program.fields.at(slot);
                    if (receiver.kind == Fault) {
                        require(method.name == ".ctor" || method.name == "set_HResult", "invalid exception store");
                        store_exception(id, receiver, value);
                        break;
                    }
                    require(method.name == ".ctor" && ((id == TypeAddress && value.kind == ElementTable) ||
                            (id == HandleAddress && value.kind == Object)), "invalid cast handle construction");
                    if (id == HandleAddress) value.kind = Handle;
                    args[0] = value;
                    break;
                }
                case 0xfe1c: push(number(sizeof(uintptr_t))); break;
                default: require(false, "unsupported reference copy instruction");
                }
            }
            require(false, "missing reference copy return");
            return {};
        }
    };

    // ArrayMove owns ThrowHelper's newobj and throw instructions. Reuse
    // the constructor interpreter for its parameterless exception and the
    // nested resource getter, including the caller's depth and step budget.
    void construct_index(Move::Execution& move, Storage& storage, const Function& fn,
                         const Instruction& ins, uint32_t depth, const std::u16string*& message,
                         MatrixError& error) const {
        const auto& target = edges.at(ins.operand);
        require(target.action == Managed && target.method->type == "System.IndexOutOfRangeException" &&
                target.method->name == ".ctor" && !target.method->parameter_count &&
                fn.method == move.plan.bodies[Move::ThrowIndex].method && ins.op == 0x73 &&
                move.invalid_matrix && move.destination.rank, "invalid matrix range constructor");
        Execution vm{*this, move, storage, false, message};
        Arguments args{{{Fault, ClearError}}};
        const auto receiver = vm.invoke(fn, ins, target, depth, args);
        if (move.result.status) return;
        require(receiver.kind == Fault && receiver.bits == ClearError && message &&
                vm.error.hresult && vm.error.xcode && !vm.error.parameter && !vm.error.actual,
                "incomplete matrix range exception");
        error = std::move(vm.error);
    }

    void dimension(Move::Execution& move, const Function& fn, Storage& storage, const QueryHeader& view,
                   int32_t index, const std::u16string*& message) const {
        Execution vm{*this, move, storage, false, message};
        vm.view = &view;
        Arguments args{{{Array, move.source.id, move.source.id}, Execution::number(static_cast<uint32_t>(index))}};
        const auto result = vm.execute(fn, 1, args, true);
        if (move.result.status) return;
        require(result.kind == Number, "non-numeric array dimension result");
        move.result.value = static_cast<int32_t>(result.bits);
    }

    void run(Move::Execution& move, Move::Op entry, int32_t first, uint64_t last, int32_t count,
             const std::u16string*& message, StructArrayBoxes* boxes = nullptr) const {
        auto& storage = boxes ? boxes->storage_ : *move.source.objects;
        Execution vm{*this, move, storage, entry == Move::Constrained, message};
        vm.boxes = boxes;
        // Distinguish the value owner even when a value is exactly one pointer wide.
        if (boxes) vm.scalar = move.source.tracked ? move.source.id : move.destination.id;
        else if (move.source.stride != move.destination.stride)
            vm.scalar = move.source.stride == sizeof(int32_t) ? move.source.id : move.destination.id;
        const Slot source{Array, move.source.id, move.source.id};
        const Slot destination{Array, move.destination.id, move.destination.id};
        const auto length = Execution::number(static_cast<uint32_t>(count));
        Arguments args{};
        if (copy_to) args = {{source, destination, Execution::number(last)}};
        else if (entry == Move::Prefix) args = {{source, destination, length}};
        else args = {{source, Execution::number(static_cast<uint32_t>(first)), destination,
                      Execution::number(static_cast<uint32_t>(last)), length}};
        vm.execute(copy_to ? *copy_to : move.plan.bodies.at(entry), 1, args, false);
        require(move.result.status || (vm.bulk || (!vm.loaded && vm.completed == move.length)),
                "incomplete reference copy");
    }
};
