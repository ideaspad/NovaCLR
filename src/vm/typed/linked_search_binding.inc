// Reachability is computed for the closed element layout and scalar capabilities
// only. Metadata, signatures, generic parents and target bodies all belong to
// the same CoreLib image. No external or inherited slot is accepted here.
struct LinkedListItem::Search::Binder {
    const Module& core;
    const metadata::Tables& t;
    Search& plan;
    metadata::MethodSignatureReader reader;
    using Types = std::initializer_list<uint8_t>;
    using Tree = metadata::TypeNode;

    bool matches(metadata::FileRange blob, Types bytes) const {
        return blob.size == bytes.size() &&
               std::equal(bytes.begin(), bytes.end(), core.image.bytes.data() + blob.offset);
    }

    bool named(uint32_t owner, std::string_view name, std::string_view space) const {
        const auto row = owner & mask;
        return owner >> 24 == 2 && row && row <= t.count(2) &&
               t.string(t.get(2, row, 1)) == name && t.string(t.get(2, row, 2)) == space;
    }

    bool nested(uint32_t owner, std::string_view name) const {
        if (!named(owner, name, "")) return false;
        const auto& cls = core.classes.at(owner);
        return !cls.initializer && cls.generic && named(cls.enclosing, "SpanHelpers", "System") &&
               reader.type_arity(owner) == 1;
    }

    const Method& find(uint32_t owner, std::string_view name, Types signature) const {
        const auto row = owner & mask;
        const auto end = row == t.count(2) ? t.count(6) + 1 : t.get(2, row + 1, 5);
        const Method* found = nullptr;
        for (auto r = t.get(2, row, 5); r < end; ++r) {
            if (t.string(t.get(6, r, 3)) != name || !matches(t.blob(t.get(6, r, 4)), signature)) continue;
            require(!found, "ambiguous search dependency");
            found = &definition(core, 0x06000000u | r);
        }
        require(found && core.owners.at(found->token) == owner, "missing search dependency");
        return *found;
    }

    static bool mvar(const Tree& node, uint32_t index = 0) {
        return node.kind == E::MethodVar && node.variable == index;
    }

    Tree parent(uint32_t token, metadata::GenericScope scope) const {
        const auto row = token & mask;
        require(token >> 24 == 10 && row && row <= t.count(10), "invalid search MemberRef");
        const auto coded = t.get(10, row, 0);
        require((coded & 7u) == 4, "missing search TypeSpec");
        auto type = metadata::read_type_spec(core.pe, t, 0x1b000000u | (coded >> 3), scope).type;
        require(type.kind == E::GenericInst && !type.children.empty() && type.children[0].kind == E::Class,
                "invalid search generic parent");
        return type;
    }

    static constexpr auto list_name = "System.Collections.Generic.List`1";
    const char* comparison_name() const {
        switch (plan.comparison_type()) {
        case E::U1: return "Byte";
        case E::I2: return "Int16";
        case E::I4: return "Int32";
        case E::I8: return "Int64";
        default: throw metadata::ParseError{5, 0, "invalid array comparison type"};
        }
    }
    static constexpr auto policy_name = "System.SpanHelpers+DontNegate`1";
    static constexpr auto index_fault = "ThrowArgumentOutOfRange_IndexMustBeLessOrEqualException";
    static constexpr auto start_fault = "ThrowStartIndexArgumentOutOfRange_ArgumentOutOfRange_IndexMustBeLessOrEqual";
    static constexpr auto count_fault = "ThrowCountArgumentOutOfRange_ArgumentOutOfRange_Count";

    static constexpr auto strict_start = "ThrowStartIndexArgumentOutOfRange_ArgumentOutOfRange_IndexMustBeLess";
    static constexpr auto strict_index = "ThrowArgumentOutOfRange_IndexMustBeLessException";
    static constexpr auto negative_index = "ThrowIndexArgumentOutOfRange_NeedNonNegNumException";
    static constexpr auto negative_length = "ThrowLengthArgumentOutOfRange_ArgumentOutOfRange_NeedNonNegNum";

#include "vm/typed/linked_predicate_binding.inc"

#include "vm/typed/linked_search_comparer.inc"

    void check(Part id, const Method& method) {
        if (id == DefaultComparer || id == ComparerIndex || id == FloatEquals || id == IsNaN)
            return check_comparer(id, method);
        if (id == Invoke) return check_invoke(method);
        const auto owner = core.owners.at(method.token);
        const auto row = method.token & mask;
        const auto blob = t.blob(t.get(6, row, 4));
        const auto sig = reader.read(method.token);
        const auto& cls = core.classes.at(owner);
        require(method.il_size && !(method.impl_flags & ~0x0348u) &&
                sig.signature.children.size() == method.parameter_count + 1u &&
                (id < WholeArray || id == Erase || linked_static_body(method)), "invalid search static shape");
        const auto match = [&](std::string_view type, std::string_view name, uint16_t flags, Types bytes) {
            const auto pos = type.rfind('.');
            require(method.type == type && method.name == name && method.flags == flags && matches(blob, bytes) &&
                    (id == Negator || (pos != std::string_view::npos && named(owner, type.substr(pos + 1), type.substr(0, pos)))),
                    "wrong search declaration");
        };
        if (id < WholeArray || id == Erase)
            require(named(owner, "List`1", "System.Collections.Generic") && !cls.enclosing &&
                    reader.type_arity(owner) == 1, "wrong search list owner");
        else if (id == Negator)
            require(nested(owner, "DontNegate`1"), "wrong search negator owner");
        else
            require(!cls.enclosing && !cls.generic && !reader.type_arity(owner), "wrong scalar search owner");
        constexpr auto unsafe = "System.Runtime.CompilerServices.Unsafe";
        switch (id) {
        case Contains: case Remove:
            match(list_name, id == Remove ? "Remove" : "Contains", 0x1e6, {0x20, 1, 2, 0x13, 0}); break;
        case GetCount: match(list_name, "get_Count", 0x9e6, {0x20, 0, 8}); break;
        case Exists: case TrueForAll: case Find: case FindLast: case FindIndex: case FindStart:
        case FindSlice: case RemoveAll: predicate_signature(id, method); break;
        case Index: match(list_name, plan.index_name(), plan.backwards ? 0x86 : 0x1e6, {0x20, 1, 8, 0x13, 0}); break;
        case Start: match(list_name, plan.index_name(), 0x86, {0x20, 2, 8, 0x13, 0, 8}); break;
        case Slice: match(list_name, plan.index_name(), 0x86, {0x20, 3, 8, 0x13, 0, 8, 8}); break;
        case Erase: match(list_name, "RemoveAt", 0x1e6, {0x20, 1, 1, 8}); break;
        case RemoveRange: match(list_name, "RemoveRange", 0x86, {0x20, 2, 1, 8, 8}); break;
        case Reverse: match(list_name, "Reverse", 0x86, {0x20, 0, 1}); break;
        case ReverseRange: match(list_name, "Reverse", 0x86, {0x20, 2, 1, 8, 8}); break;
        case ReverseArray: match("System.Array", "Reverse", 0x96, {0x10, 1, 1, 1, 0x1d, 0x1e, 0}); break;
        case ReverseSegment: match("System.Array", "Reverse", 0x96, {0x10, 1, 3, 1, 0x1d, 0x1e, 0, 8, 8}); break;
        case ReverseSpan: match("System.SpanHelpers", "Reverse", 0x96, {0x10, 1, 2, 1, 0x10, 0x1e, 0, 0x19}); break;
        case ReverseLane:
            require(!plan.references, "reverse reference cast");
            match("System.SpanHelpers", "Reverse", 0x96, {0, 2, 1, 0x10, static_cast<uint8_t>(plan.lane), 0x19});
            break;
        case EndianI4: case EndianI8: case EndianU4: case EndianU8: {
            const auto tag = static_cast<uint8_t>(id == EndianI4 ? E::I4 : id == EndianI8 ? E::I8 :
                                                  id == EndianU4 ? E::U4 : E::U8);
            match("System.Buffers.Binary.BinaryPrimitives", "ReverseEndianness", 0x96, {0, 1, tag, tag});
            break;
        }
        case RotateLeft: case RotateRight:
            match("System.Numerics.BitOperations", id == RotateLeft ? "RotateLeft" : "RotateRight",
                  0x96, {0, 2, 9, 9, 8}); break;
        case Read4: case Read8: match(unsafe, "ReadUnaligned", 0x96, {0x10, 1, 1, 0x1e, 0, 0x10, 5}); break;
        case Write4: case Write8: match(unsafe, "WriteUnaligned", 0x96, {0x10, 1, 2, 1, 0x10, 5, 0x1e, 0}); break;
        case ReverseInner:
            match("System.SpanHelpers", "ReverseInner", 0x91, {0x10, 1, 2, 1, 0x10, 0x1e, 0, 0x19}); break;
        case BadLength: match("System.ThrowHelper", negative_length, 0x93, {0, 0, 1}); break;
        case Shift: {
            const auto& args = sig.signature.children;
            require(Run::system_type(core, owner, "Array") && method.name == "Copy" &&
                    method.flags == 0x96 && !sig.generic_arity && !sig.signature.calling_convention &&
                    args.size() == 6 && args[0].kind == E::Void &&
                    args[1].kind == E::Class && args[1].type_token == owner && args[2].kind == E::I4 &&
                    args[3].kind == E::Class && args[3].type_token == owner && args[4].kind == E::I4 &&
                    args[5].kind == E::I4, "invalid range removal copy");
            break;
        }
        case WholeArray: match("System.Array", plan.index_name(), 0x96, {0x10, 1, 2, 8, 0x1d, 0x1e, 0, 0x1e, 0}); break;
        case ArrayStart: match("System.Array", plan.index_name(), 0x96, {0x10, 1, 3, 8, 0x1d, 0x1e, 0, 0x1e, 0, 8}); break;
        case ArraySlice: match("System.Array", plan.index_name(), 0x96, {0x10, 1, 4, 8, 0x1d, 0x1e, 0, 0x1e, 0, 8, 8}); break;
        case Span: match("System.SpanHelpers", plan.span_name(), 0x93, {0x10, 1, 3, 8, 0x10, 0x1e, 0, 0x1e, 0, 8}); break;
        case Policy: case Scalar:
            match("System.SpanHelpers", id == Policy || plan.backwards ? plan.span_name() : "NonPackedIndexOfValueType",
                  id == Policy || plan.backwards ? 0x91 : 0x93, {0x10, 2, 3, 8, 0x10, 0x1e, 0, 0x1e, 0, 8}); break;
        case Packed: match("System.PackedSpanHelpers", "get_PackedIndexOfIsSupported", 0x896, {0, 0, 2}); break;
        case Equal: {
            const auto tag = static_cast<uint8_t>(plan.comparison_type());
            const auto type = std::string("System.") + comparison_name();
            const auto name = "System.Numerics.IEqualityOperators<" + type + "," + type + ",System.Boolean>.op_Equality";
            match(type, name, 0x91, {0, 2, 2, tag, tag});
            break;
        }
        case Negator: match(policy_name, "NegateIfNeeded", 0x96, {0, 1, 2, 2}); break;
        case BadIndex: case BadStart: case BadCount:
            match("System.ThrowHelper", id == BadIndex ? index_fault : id == BadStart ? start_fault : count_fault,
                  0x93, {0, 0, 1}); break;
        case BadStrictStart: case BadStrictIndex: case BadNegative:
            match("System.ThrowHelper", id == BadStrictStart ? strict_start :
                  id == BadStrictIndex ? strict_index : negative_index, 0x93, {0, 0, 1}); break;
        case HasReferences: {
            match("System.Runtime.CompilerServices.RuntimeHelpers", "IsReferenceOrContainsReferences",
                  0x96, {0x10, 1, 0, 2});
            Tree storage_type;
            storage_type.kind = plan.element;
            bool has_references = false;
            require(!method.impl_flags && cls.attributes == 0x100181 &&
                    query_reference_layout(core, storage_type, has_references) && has_references == plan.references,
                    "unsupported list or array element layout");
            break;
        }
        case BadEnums: // Run::bind checks both exact enum declarations.
            require(method.type == "System.ThrowHelper" && method.name == "ThrowArgumentOutOfRangeException" &&
                    method.flags == 0x93 && method.parameter_count == 2, "invalid search throw helper"); break;
        case BadWindow:
            require(method.type == "System.ThrowHelper" && method.name == "ThrowArgumentException" &&
                    method.flags == 0x93 && method.parameter_count == 1, "invalid range throw helper"); break;
        case BadArray: // Run::bind also verifies the ExceptionArgument enum.
            require(method.type == "System.ThrowHelper" && method.name == "ThrowArgumentNullException" &&
                    method.flags == 0x93 && method.parameter_count == 1, "invalid array throw helper"); break;
        case Bits: match("System.Runtime.CompilerServices.RuntimeHelpers", "IsBitwiseEquatable", 0x93, {0x10, 1, 0, 2}); break;
        case First: match("System.Runtime.InteropServices.MemoryMarshal", "GetArrayDataReference", 0x96,
                          {0x10, 1, 1, 0x10, 0x1e, 0, 0x1d, 0x1e, 0}); break;
        case As: match(unsafe, "As", 0x96, {0x10, 2, 1, 0x10, 0x1e, 1, 0x10, 0x1e, 0}); break;
        case Cast: match(unsafe, "BitCast", 0x96, {0x10, 2, 1, 0x1e, 1, 0x1e, 0}); break;
        case Offset: match(unsafe, "Add", 0x96, {0x10, 1, 2, 0x10, 0x1e, 0, 0x10, 0x1e, 0, 8}); break;
        case NativeOffset: match(unsafe, "Add", 0x96, {0x10, 1, 2, 0x10, 0x1e, 0, 0x10, 0x1e, 0, 0x19}); break;
        case SignedOffset: match(unsafe, "Add", 0x96, {0x10, 1, 2, 0x10, 0x1e, 0, 0x10, 0x1e, 0, 0x18}); break;
        case Decrement: match(unsafe, "Subtract", 0x96, {0x10, 1, 2, 0x10, 0x1e, 0, 0x10, 0x1e, 0, 8}); break;
        case AddressLess: match(unsafe, "IsAddressLessThan", 0x96, {0x10, 1, 2, 2, 0x10, 0x1e, 0, 0x10, 0x1e, 0}); break;
        case Avx2: match("System.Runtime.Intrinsics.X86.Avx2", "get_IsSupported", 0x896, {0, 0, 2}); break;
        case VectorWide: match("System.Runtime.Intrinsics.Vector512", "get_IsHardwareAccelerated", 0x896, {0, 0, 2}); break;
        case Sse: match("System.Runtime.Intrinsics.X86.Sse2", "get_IsSupported", 0x896, {0, 0, 2}); break;
        case Vector: match("System.Runtime.Intrinsics.Vector128", "get_IsHardwareAccelerated", 0x896, {0, 0, 2}); break;
        default: throw metadata::ParseError{5, 0, "invalid search part"};
        }
        // The actual closure of a reinterpretation can use two distinct
        // types. These MethodSpecs are checked at their caller in generic().
        if ((reverses(plan.root) && id != plan.root) || id == As || id == Cast) return;
        if (sig.generic_arity || id == Negator) {
            Tree integer;
            const bool comparison = id == Span || id == Policy || id == Scalar ||
                                    id == Negator || id == Offset || id == NativeOffset;
            integer.kind = comparison ? plan.comparison_type() : plan.element;
            std::vector<Tree> declaring, arguments(sig.generic_arity, integer);
            if (id == Negator) declaring.push_back(integer);
            if (id == Policy || id == Scalar) {
                Tree value;
                value.kind = E::ValueType;
                value.type_token = negator_owner;
                auto& policy = arguments.at(1);
                policy.kind = E::GenericInst;
                policy.children = {value, integer};
            }
            metadata::validate_generic_method_constraints(core.pe, t, method.token, declaring, arguments);
        }
    }

    uint32_t negator_owner = 0;

    Edge constrained(const Instruction& ins) const {
        const auto constraint = metadata::read_type_spec(core.pe, t, ins.constraint, {0, 2}).type;
        const bool equality = mvar(constraint);
        require(equality || mvar(constraint, 1), "invalid search constraint");
        const auto reference = parent(ins.operand, {0, 2});
        const auto& args = reference.children;
        const auto iface = args[0].type_token;
        require(equality ?
                named(iface, "IEqualityOperators`3", "System.Numerics") && args.size() == 4 &&
                mvar(args[1]) && mvar(args[2]) && args[3].kind == E::Boolean :
                nested(iface, "INegator`1") && args.size() == 2 && mvar(args[1]),
                "wrong constrained search interface");
        require((core.classes.at(iface).attributes & 0x20u) && reader.type_arity(iface) == args.size() - 1,
                "invalid search interface");
        uint32_t concrete = negator_owner;
        if (equality) {
            concrete = 0;
            for (uint32_t i = 1; i <= t.count(2); ++i) {
                if (!named(0x02000000u | i, comparison_name(), "System")) continue;
                require(!concrete, "ambiguous search integer");
                concrete = 0x02000000u | i;
            }
        }
        require(concrete, "missing search receiver type");
        const char* name = equality ? "op_Equality" : "NegateIfNeeded";
        const Types eq{0, 2, 0x13, 2, 0x13, 0, 0x13, 1};
        const Types negate{0, 1, 2, 2};
        const auto signature = equality ? eq : negate;
        const auto row = ins.operand & mask;
        require(t.string(t.get(10, row, 1)) == name && matches(t.blob(t.get(10, row, 2)), signature),
                "invalid search interface member");
        const auto& slot = find(iface, name, signature);
        require((slot.flags & 0x456u) == 0x456u && !slot.il_size, "expected abstract static search slot");
        const Method* body = nullptr;
        for (uint32_t i = 1; i <= t.count(25); ++i) {
            if (t.get(25, i, 0) != (concrete & mask)) continue;
            const auto decl = t.get(25, i, 2);
            const auto member = decl >> 1;
            if (!(decl & 1) || t.string(t.get(10, member, 1)) != name ||
                !matches(t.blob(t.get(10, member, 2)), signature)) continue;
            const auto declared = parent(0x0a000000u | member, {equality ? 0u : 1u, 0});
            const auto& parameters = declared.children;
            if (parameters[0].type_token != iface || parameters.size() != args.size()) continue;
            if (equality ? parameters[1].kind != plan.comparison_type() ||
                           parameters[2].kind != plan.comparison_type() ||
                           parameters[3].kind != E::Boolean : !variable(parameters[1])) continue;
            const auto impl = t.get(25, i, 1);
            require(!body && !(impl & 1), "ambiguous search MethodImpl");
            body = &definition(core, 0x06000000u | (impl >> 1));
        }
        require(body && core.owners.at(body->token) == concrete, "missing search MethodImpl");
        return {equality ? Equal : Negator, body};
    }

    Edge generic(Part id, const Instruction& ins) {
        const auto scope = reader.method_scope(plan.nodes[id].body.method->token);
        const auto spec = metadata::read_method_spec(core.pe, t, ins.operand, scope);
        const auto& method = definition(core, spec.method_token);
        const auto& args = spec.arguments;
        require(!args.empty() && args.size() == reader.method_scope(method.token).method_arity,
                "invalid search MethodSpec arity");
        if (reverses(id) || id == ArraySlice) {
            auto closed = args;
            for (auto& type : closed) {
                if (variable(type) || mvar(type)) type.kind = id == ReverseInner ? plan.lane : plan.element;
            }
            metadata::validate_generic_method_constraints(core.pe, t, method.token, {}, closed);
        }
        if (id == ReverseRange) {
            require(args.size() == 1 && variable(args[0]), "wrong list reverse instantiation");
            return {ReverseSegment, &method};
        }
        if (id == ReverseArray || id == ReverseSegment) {
            require(args.size() == 1 && mvar(args[0]), "wrong array reverse instantiation");
            if (method.name == "GetArrayDataReference") return {First, &method};
            return {method.name == "Add" ? Offset : ReverseSpan, &method};
        }
        if (id == ReverseSpan) {
            if (args.size() == 1 && mvar(args[0])) {
                if (plan.references && method.name == "ReverseInner") return {ReverseInner, &method};
                return {HasReferences, &method};
            }
            require(!plan.references && args.size() == 2 && mvar(args[0]) && args[1].kind == plan.lane,
                    "wrong reverse cast");
            return {As, &method};
        }
        if (id == ReverseLane) {
            if (plan.lane == E::U1 && (method.name == "ReadUnaligned" || method.name == "WriteUnaligned")) {
                require(args.size() == 1 && (args[0].kind == E::I4 || args[0].kind == E::I8),
                        "wrong reverse transfer width");
                const bool wide = args[0].kind == E::I8;
                if (method.name == "ReadUnaligned") return {wide ? Read8 : Read4, &method};
                return {wide ? Write8 : Write4, &method};
            }
            require(args.size() == 1 && args[0].kind == plan.lane, "wrong reverse element type");
            return {method.name == "Add" ? SignedOffset : ReverseInner, &method};
        }
        if (id == ReverseInner) {
            require(args.size() == 1 && mvar(args[0]), "wrong reverse byref type");
            if (method.name == "Subtract") return {Decrement, &method};
            if (method.name == "IsAddressLessThan") return {AddressLess, &method};
            const auto sig = reader.read(method.token);
            const auto& types = sig.signature.children;
            return {types.size() == 3 && types[2].kind == E::NativeUInt ? NativeOffset : Offset, &method};
        }
        if (id == RemoveAll || id == RemoveRange) {
            require(args.size() == 1 && variable(args[0]), "invalid predicate layout query");
            return {HasReferences, &method};
        }
        if (id == Index || id == Start || id == Slice) {
            require(args.size() == 1 && variable(args[0]), "invalid List search instantiation");
            return {ArraySlice, &method};
        }
        if (id == WholeArray || id == ArrayStart) {
            require(args.size() == 1 && mvar(args[0]), "invalid array search instantiation");
            return {ArraySlice, &method};
        }
        if (id == ArraySlice) {
            if (args.size() == 1 && mvar(args[0]))
                return {method.name == "GetArrayDataReference" ? First : Bits, &method};
            if (args.size() == 1 && args[0].kind == plan.comparison_type())
                return {method.name == "Add" ? Offset : Span, &method};
            require(args.size() == 2 && mvar(args[0]) && args[1].kind == plan.comparison_type(), "invalid search cast");
            return {method.name == "As" ? As : Cast, &method};
        }
        if (id == Span) {
            require(args.size() == 2 && mvar(args[0]) && args[1].kind == E::GenericInst &&
                    args[1].children.size() == 2 && args[1].children[0].kind == E::ValueType &&
                    mvar(args[1].children[1]), "invalid span search policy");
            const auto owner = args[1].children[0].type_token;
            require(nested(owner, "DontNegate`1") && (!negator_owner || negator_owner == owner),
                    "wrong span search policy");
            negator_owner = owner;
            return {plan.backwards ? Scalar : Policy, &method};
        }
        if (id == Policy) {
            require(args.size() == 2 && mvar(args[0]) && mvar(args[1], 1), "wrong scalar instantiation");
            return {Scalar, &method};
        }
        require(id == Scalar && args.size() == 1 && mvar(args[0]), "unknown search intrinsic");
        return {NativeOffset, &method};
    }

    Edge resolve(Part id, const Instruction& ins) {
        if (plan.floating() && (id == ComparerIndex || (id == ArraySlice && ins.operand >> 24 == 10)))
            return comparer_member(id, ins);
        if (ins.constraint) {
            require(id == Scalar, "unexpected constrained search call");
            return constrained(ins);
        }
        if (ins.operand >> 24 == 43) return generic(id, ins);
        if (ins.operand >> 24 == 10) {
            require(id == Remove || id == Contains || id == Reverse || plan.predicate() ||
                    (plan.backwards && id <= Slice), "unexpected search MemberRef");
            const auto owner = plan.nodes[id].body.owner;
            const auto type = parent(ins.operand, {1, 0});
            if (plan.predicate()) return predicate_member(id, ins, type);
            const auto row = ins.operand & mask;
            require(type.children.size() == 2 && type.children[0].type_token == owner && variable(type.children[1]),
                    "wrong list search parent");
            const auto name = t.string(t.get(10, row, 1));
            const auto blob = t.blob(t.get(10, row, 2));
            if (id == Reverse) {
                if (name == "get_Count" && matches(blob, {0x20, 0, 8}))
                    return {GetCount, &find(owner, name, {0x20, 0, 8})};
                require(name == "Reverse" && matches(blob, {0x20, 2, 1, 8, 8}), "invalid list reverse call");
                return {ReverseRange, &find(owner, name, {0x20, 2, 1, 8, 8})};
            }
            if (plan.backwards) {
                if (id == Slice && name == "get_Count" && matches(blob, {0x20, 0, 8}))
                    return {GetCount, &find(owner, name, {0x20, 0, 8})};
                require(id != Slice && name == "LastIndexOf" && matches(blob, {0x20, 3, 8, 0x13, 0, 8, 8}),
                        "invalid reverse search member");
                return {Slice, &find(owner, name, {0x20, 3, 8, 0x13, 0, 8, 8})};
            }
            if (name == "IndexOf" && matches(blob, {0x20, 1, 8, 0x13, 0}))
                return {Index, &find(owner, name, {0x20, 1, 8, 0x13, 0})};
            require(id == Remove && name == "RemoveAt" && matches(blob, {0x20, 1, 1, 8}),
                    "invalid search removal");
            return {Erase, &find(owner, name, {0x20, 1, 1, 8})};
        }
        const auto& method = definition(core, ins.operand);
        if (id == FloatEquals) return {IsNaN, &method};
        if (id == EndianI4 || id == EndianU8) return {EndianU4, &method};
        if (id == EndianI8) return {EndianU8, &method};
        if (id == EndianU4) return {method.name == "RotateLeft" ? RotateLeft : RotateRight, &method};
        if (id == ReverseSpan) return {ReverseLane, &method};
        if (id == ReverseLane) {
            if (plan.lane == E::U1 && method.name == "ReverseEndianness") {
                const auto sig = reader.read(method.token);
                const auto& types = sig.signature.children;
                return {types.size() == 2 && types[1].kind == E::I8 ? EndianI8 : EndianI4, &method};
            }
            if (method.type == "System.Runtime.Intrinsics.Vector512") return {VectorWide, &method};
            return {method.name == "get_IsSupported" ? Avx2 : Vector, &method};
        }
        if (id == ReverseArray || id == ReverseSegment) {
            if (method.name == negative_index) return {BadNegative, &method};
            if (method.name == negative_length) return {BadLength, &method};
            return {method.name == "ThrowArgumentException" ? BadWindow : BadArray, &method};
        }
        if (id == RemoveRange || id == ReverseRange) {
            if (id == RemoveRange && method.name == "Copy") return {Shift, &method};
            if (method.name == negative_index) return {BadNegative, &method};
            if (method.name == "ThrowArgumentOutOfRangeException") return {BadEnums, &method};
            return {BadWindow, &method};
        }
        if (id == Policy) return {Packed, &method};
        if (id == Scalar) return {Vector, &method};
        if (id == Packed) return {Sse, &method};
        if (plan.backwards && (id == Start || id == Slice))
            return {id == Start ? BadStrictIndex : method.name == negative_index ? BadNegative : BadEnums, &method};
        if (plan.backwards && method.name == strict_start &&
            (id == FindSlice || id == ArraySlice)) return {BadStrictStart, &method};
        if (id == Start || id == Slice) return {method.name == index_fault ? BadIndex : BadCount, &method};
        require((id >= WholeArray && id <= ArraySlice) || plan.predicate(), "unexpected search MethodDef");
        return {method.name == start_fault ? BadStart : method.name == count_fault ? BadCount : BadArray, &method};
    }

    // A single ThrowHelper MethodDef can be called with distinct enum values
    // from several branches. Bind each callsite to its actual constant inputs.
    void exception(Part id, size_t pc, const Arguments& args) {
        auto& node = plan.nodes.at(id);
        const auto& caller = *node.body.method;
        const auto& site = node.body.code.at(pc);
        auto& edge = node.edges.at(pc);
        const bool null = edge.part == BadArray;
        const bool message = edge.part == BadWindow;
        const bool pair = edge.part == BadEnums;
        const auto arg = static_cast<uint32_t>(args[0].value);
        const auto resource = static_cast<uint32_t>(args[1].value);
        require((!null && !pair && !message) || (args[0].known && (!pair || args[1].known)),
                "dynamic exception selector");
        if (edge.fault) {
            require(edge.arg == arg && edge.resource == resource, "ambiguous exception selector");
            return;
        }
        plan.faults.push_back(std::unique_ptr<LinkedListItem>{new LinkedListItem()});
        auto& fault = *plan.faults.back();
        edge.fault = &fault;
        edge.arg = arg;
        edge.resource = resource;
        fault.body_.origin = &core.image;
        fault.body_.method = &caller;
        if (null) fault.null_helper_ = edge.target;
        else fault.helper_ = edge.target;
        const interp::Options options;
        interp::Result checked;
        Run{fault, &core, &fault, checked, options, nullptr}.call(caller, site, null ? NullThrow : Throw, 1,
            null || pair || message ? Run::Value{Run::Tag::Number, arg} : Run::Value{},
            pair ? Run::Value{Run::Tag::Number, resource} : Run::Value{});
        require(checked.status == 6 && checked.method == edge.target && checked.image == &core.image &&
                (null ? fault.services_[2] && !fault.null_parameter_.empty() :
                        fault.services_[0] && fault.services_[1] && fault.parameter_.empty() == message &&
                        !fault.message_.empty()),
                "incomplete search exception graph");
    }

    void check_lane_locals(const std::vector<Tree>& locals) const {
        const auto scalar = [&](size_t i, E tag) {
            require(locals.at(i).kind == tag, "wrong reverse scalar local");
        };
        const auto reference = [&](size_t i, E tag) {
            const auto& value = locals.at(i);
            require(value.kind == E::ByRef && value.children.size() == 1 && value.children[0].kind == tag,
                    "wrong reverse byref local");
        };
        const auto vector = [&](size_t i, std::string_view type, E tag) {
            const auto& value = locals.at(i);
            const auto& parts = value.children;
            require(value.kind == E::GenericInst && parts.size() == 2 && parts[0].kind == E::ValueType &&
                    parts[1].kind == tag && named(parts[0].type_token, type, "System.Runtime.Intrinsics"),
                    "wrong reverse vector local");
        };
        for (size_t i = 0; i < 3; ++i) scalar(i, E::NativeInt);
        if (plan.lane == E::U1) {
            vector(3, "Vector512`1", E::U1);
            vector(4, "Vector256`1", E::U1);
            vector(6, "Vector256`1", E::U1);
            vector(8, "Vector128`1", E::U1);
            for (auto i : {5, 7, 9, 12}) scalar(i, E::NativeInt);
            for (auto i : {10, 11}) scalar(i, E::I8);
            for (auto i : {13, 14}) scalar(i, E::I4);
        } else if (plan.lane == E::Char) {
            for (auto i : {3, 4, 12, 13}) reference(i, E::U2);
            for (auto i : {8, 9}) reference(i, E::U1);
            for (auto i : {7, 11}) scalar(i, E::NativeInt);
            vector(5, "Vector512`1", E::U2);
            vector(6, "Vector256`1", E::U1);
            vector(10, "Vector256`1", E::U1);
            vector(14, "Vector128`1", E::U2);
        } else {
            for (auto i : {4, 6}) scalar(i, E::NativeInt);
            vector(3, "Vector512`1", plan.lane);
            vector(5, "Vector256`1", plan.lane);
            vector(7, "Vector128`1", plan.lane);
        }
    }

    void load(Part id, const Method& method) {
        auto& node = plan.nodes.at(id);
        auto& fn = node.body;
        const auto header = core.pe.method_body(method.rva, t.offset(6, method.token & mask, 0),
                                                {t.count(1), t.count(2), t.count(27)});
        const auto count = id == ReverseInner ? 3u : id == ReverseLane ? (plan.width() <= 2 ? 15u : 8u) :
                           id == ComparerIndex ? 3u : id == Scalar ? (plan.backwards ? 1u : 13u) :
                           id == ArraySlice ? (plan.backwards ? 8u : 4u) :
                           id == Remove || id == TrueForAll ? 1u :
                           id == RemoveAll || id == FindSlice || id == Find || id == FindLast ? 2u : 0u;
        require(!header.has_sections && !method.has_sections && header.il.offset == method.il_offset &&
                header.il.size == method.il_size && method.il_size && method.il_size <= 2048 &&
                header.local_signature == method.local_signature && method.local_count == count &&
                header.max_stack == method.max_stack &&
                method.max_stack <= (id == ReverseLane ? 2u + 64u / plan.width() : stack_limit) &&
                (method.local_signature != 0) == (count != 0), "invalid search method header");
        if (count) {
            const auto blob = t.blob(t.get(17, method.local_signature & mask, 0));
            const auto scope = reader.method_scope(method.token);
            const auto locals = metadata::decode_local_signature_tree(core.image.bytes.data() + blob.offset,
                blob.size, blob.offset, {t.count(2), t.count(1), scope.type_arity, scope.method_arity});
            require(locals.size() == count, "invalid search local count");
            if (id == ReverseInner) {
                for (size_t i = 0; i < 2; ++i)
                    require(locals[i].kind == E::ByRef && locals[i].children.size() == 1 &&
                            mvar(locals[i].children[0]), "invalid reverse reference local");
                require(mvar(locals[2]), "invalid reverse element local");
            } else if (id == ReverseLane) {
                check_lane_locals(locals);
            } else if (id == Scalar) {
                // Remaining locals are SIMD-only and cannot be read or written on this profile.
                require(locals[0].kind == E::NativeUInt, "wrong scalar offset type");
            } else {
                for (size_t i = 0; i < locals.size(); ++i)
                    require((id == Find || id == FindLast) && i == 1 ? variable(locals[i]) : locals[i].kind == E::I4,
                            "wrong search local");
            }
        }
        fn.method = &method;
        fn.origin = &core.image;
        fn.owner = core.owners.at(method.token);
        decode(core, fn);
        node.edges.resize(fn.code.size());
        if (id == Packed)
            require(fn.code.size() == 2 && fn.code[0].op == 0x28 && fn.code[1].op == 0x2a,
                    "wrong packed capability query");
        if (id < WholeArray && id != Remove && id != Exists && id != Reverse && !(plan.backwards && id == FindStart)) {
            for (const auto& ins : fn.code) {
                if (ins.op != 0x7b || !linked_list_load(core, method, ins.il, LinkedField::ListSize)) continue;
                require(!plan.size_field || plan.size_field == ins.operand, "conflicting search size field");
                plan.size_field = ins.operand;
            }
            require(plan.size_field, "missing search size");
            for (const auto& ins : fn.code) {
                if ((ins.op != 0x7b && ins.op != 0x7d) || ins.operand == plan.size_field) continue;
                if (ins.op == 0x7b && array_field(core, ins.operand, plan.size_field)) {
                    require(!plan.items_field || plan.items_field == ins.operand, "wrong search array field");
                    plan.items_field = ins.operand;
                    continue;
                }
                const auto row = ins.operand & mask;
                require((id == RemoveAll || id == RemoveRange || id == ReverseRange) && ins.operand >> 24 == 10 &&
                        row && row <= t.count(10) &&
                        t.get(10, row, 0) == t.get(10, plan.size_field & mask, 0) &&
                        t.string(t.get(10, row, 1)) == "_version" && matches(t.blob(t.get(10, row, 2)), {6, 8}) &&
                        (!plan.version_field || plan.version_field == ins.operand), "wrong search version field");
                plan.version_field = ins.operand;
            }
        }
    }

    void bind(Part id, const Method& method);
    std::map<std::array<uint32_t, 3>, Edge> targets{};

    void link(Part id, size_t pc) {
        auto& node = plan.nodes.at(id);
        const auto& site = node.body.code.at(pc);
        const std::array<uint32_t, 3> key{id, site.operand, site.constraint};
        auto& target = targets[key];
        if (!target.target) {
            target = resolve(id, site);
            const auto& method = *target.target;
            if (target.part < Parts) {
                bind(target.part, method);
            } else {
                check(target.part, method);
                if (target.part == Erase) {
                    const LinkedTarget closed{&core.image, &method, {{8}, {}}};
                    plan.erase = std::make_unique<LinkedListItem>(core, closed);
                } else if (target.part == Shift) {
                    require(id == RemoveRange && !plan.shift, "ambiguous range removal copy");
                    plan.shift = std::make_unique<ArrayMove>(core, *node.body.method, site, method);
                }
            }
        }
        const bool dispatch = target.part == Invoke || target.part == ComparerIndex || target.part == FloatEquals;
        require((site.op == 0x6f) == dispatch, "invalid search dispatch opcode");
        node.edges[pc] = target;
    }
};
