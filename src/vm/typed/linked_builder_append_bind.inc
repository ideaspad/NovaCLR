
// Resolve definitions by metadata identity. Token values are image-local,
// including the closed primitive and array arguments on private GC edges.
struct LinkedBuilderAppend::Program::Binder {
    Program& plan;
    const Module& core;
    const metadata::Tables& t;
    std::array<uint32_t, ScopeEnd - Builder> owners{};

    static void check(bool valid, const char* why) {
        if (!valid) unsupported(why);
    }
    uint32_t owner(Scope scope) const { return owners.at(scope - Builder); }

    void types() {
        struct TypeRule { std::string_view space, name; uint32_t attributes; };
        constexpr std::string_view helpers = "System.Runtime.CompilerServices";
        constexpr std::array<TypeRule, ScopeEnd - Builder> types = {{
            {"System.Text", "StringBuilder", 0x102101}, {"System", "Object", 0x102001},
            {"System", "GC", 0x100181}, {"", "GC_ALLOC_FLAGS", 0x105},
            {"System", "Math", 0x100181}, {"System", "SR", 0x100180},
            {"System", "ArgumentOutOfRangeException", 0x102001}, {"System", "OutOfMemoryException", 0x102001},
            {"System", "Type", 0x100081}, {"System.Reflection", "TypeInfo", 0x100081},
            {"System", "RuntimeType", 0x100100}, {"System", "RuntimeTypeHandle", 0x100109},
            {helpers, "ObjectHandleOnStack", 0x100108}, {helpers, "RuntimeHelpers", 0x100181},
            {helpers, "Unsafe", 0x100181},
            {"System", "String", 0x102101}, {"System", "Buffer", 0x100181},
            {"System.Runtime.InteropServices", "MemoryMarshal", 0x100181},
            {"System", "ReadOnlySpan`1", 0x100109}, {"System", "Span`1", 0x100109},
            {"System", "MemoryExtensions", 0x100181}, {"System", "SpanHelpers", 0x100180},
            {"System", "ThrowHelper", 0x100180}, {"System", "ValueType", 0x102081},
            {"System", "Char", 0x102109}, {helpers, "TypeHandle", 0x100108}, {helpers, "MethodTable", 0x100110},
            {"System", "ArgumentException", 0x102001}, {"System", "ArrayTypeMismatchException", 0x102001},
            {"System", "ArgumentNullException", 0x102001}, {"System", "Int32", 0x102109},
            {"", "ChunkEnumerator", 0x10010a}, {"", "ManyChunkInfo", 0x100103},
            {"System", "ReadOnlyMemory`1", 0x100109}, {"System", "Exception", 0x102001},
            {"System", "SystemException", 0x102001}, {"System", "InvalidOperationException", 0x102001},
            {"System.Buffers", "MemoryManager`1", 0x100081}, {helpers, "MethodTableAuxiliaryData", 0x100108},
            {"System", "ExceptionArgument", 0x100},
            {"System.Numerics", "Vector", 0x100181}, {"System.Numerics", "Vector`1", 0x100109},
            {"System", "Array", 0x102081},
            {"System", "Boolean", 0x102109},
            {"System.Runtime.Intrinsics", "Vector128", 0x100181},
            {"System.Runtime.Intrinsics", "Vector128`1", 0x100109},
            {"System.Runtime.Intrinsics", "Vector256`1", 0x100109},
            {"System.Runtime.Intrinsics", "Vector512`1", 0x100109},
            {"System.Collections.Generic", "EqualityComparer`1", 0x102081},
            {"System.Collections.Generic", "GenericEqualityComparer`1", 0x102101},
            {"System", "IEquatable`1", 0x1000a1},
            {"System", "UInt16", 0x102109}
        }};
        const size_t required = (plan.replacing() || plan.appending_bool()) ? types.size() :
                                plan.resizing() ? BooleanType - Builder :
                                (plan.projection() || plan.appending_memory()) ? VectorType - Builder :
                                plan.cursor() ? ManagerType - Builder :
                                (plan.sliced() || plan.reading() || plan.inserting() || plan.appending_builder())
                                    ? CursorType - Builder :
                                (plan.text() ? NullType - Builder : StringType - Builder);
        const auto needed = [&](size_t i) {
            const auto scope = static_cast<Scope>(i + Builder);
            if (plan.root == InternalSlice)
                return (scope >= TypeClass && scope <= TypeHandle) || scope == Helpers || scope == UnsafeType ||
                       scope == StringType || scope == BufferType || scope == SpanHelpers || scope == CharType ||
                       scope == ValueType || scope == NativeHandleType || scope == TableType;
            if (plan.replacing()) {
                return scope == Builder || scope == ObjectType || scope == Gc || scope == Math ||
                       scope == ResourceType || scope == RangeType || (scope >= TypeClass && scope <= TypeHandle) ||
                       scope == Helpers || scope == UnsafeType || scope == MemoryMarshalType ||
                       scope == SpanType || scope == Extensions || scope == SpanHelpers || scope == ThrowHelper ||
                       scope == ValueType || scope == CharType || scope == NativeHandleType || scope == TableType ||
                       scope == ArrayMismatchType || scope >= Vector128Type;
            }
            if (plan.appending_bool()) return scope < NullType || scope == BooleanType;
            if (plan.appending_memory()) return scope < VectorType;
            if (plan.inserting() || plan.appending_builder()) return scope < CursorType;
            if (plan.resizing()) return scope < CursorType || scope == VectorType || scope == VectorElementType ||
                                        (scope == ArrayType && plan.uses(PrefixCopy));
            if (!plan.byte_allocation()) return true;
            return scope == Gc || scope == Flags || (scope >= TypeClass && scope <= UnsafeType);
        };
        for (const auto& entry : core.classes) {
            const auto row = entry.first & mask;
            const auto name = t.string(t.get(2, row, 1));
            for (size_t i = 0; i < required; ++i) {
                if (!needed(i)) continue;
                const auto& spec = types[i];
                if (name != spec.name || t.string(t.get(2, row, 2)) != spec.space) continue;
                const auto& cls = entry.second;
                const bool generic = i == ReadOnlyType - Builder || i == SpanType - Builder ||
                                     i == CharMemoryType - Builder || i == ManagerType - Builder ||
                                     i == VectorElementType - Builder || i == Vector128ElementType - Builder ||
                                     i == Vector256ElementType - Builder || i == Vector512ElementType - Builder ||
                                     i == EqualityComparerType - Builder ||
                                     i == GenericEqualityComparerType - Builder || i == IEquatableType - Builder;
                const bool nested = i == Flags - Builder || i == CursorType - Builder || i == SeriesType - Builder;
                check(!owners[i] && cls.generic == generic && cls.attributes == spec.attributes &&
                      (!!cls.enclosing == nested), "unexpected CoreLib allocation type");
                owners[i] = entry.first;
            }
        }
        for (size_t i = 0; i < required; ++i)
            if (needed(i)) check(owners[i] != 0, "missing CoreLib allocation type");
        if ((plan.text() && plan.root != InternalSlice) || plan.projection()) {
            if (!plan.replacing()) span_layout(ReadOnlyType);
            span_layout(SpanType);
        }
        if (plan.replacing()) {
            metadata::TypeNode u16;
            u16.kind = metadata::ElementType::U2;
            for (auto vt : {Vector128ElementType, Vector256ElementType, Vector512ElementType}) {
                check(core.classes.at(owner(vt)).base == owner(ValueType), "invalid VectorN base");
                metadata::validate_generic_constraints(core.pe, t, owner(vt), {u16});
            }
            check(core.classes.at(owner(UInt16Type)).base == owner(ValueType) &&
                  core.classes.at(owner(EqualityComparerType)).base == owner(ObjectType),
                  "invalid equality comparer hierarchy");
            const auto gen_base = core.classes.at(owner(GenericEqualityComparerType)).base;
            check(gen_base >> 24 == 27 &&
                  signature_matches(blob(core, 27, gen_base & mask, 0), {21, 18, EqualityComparerType, 1, 19, 0}),
                  "invalid GenericEqualityComparer base");
            for (auto ct : {EqualityComparerType, GenericEqualityComparerType, IEquatableType})
                metadata::validate_generic_constraints(core.pe, t, owner(ct), {u16});
            bool implements_equatable = false;
            for (uint32_t row = 1; row <= t.count(9); ++row) {
                if (t.get(9, row, 0) != (owner(UInt16Type) & mask)) continue;
                const auto iface = t.get(9, row, 1);
                if ((iface & 3u) == 2 && (iface >> 2) && (iface >> 2) <= t.count(27) &&
                    signature_matches(blob(core, 27, iface >> 2, 0), {21, 18, IEquatableType, 1, 7})) {
                    implements_equatable = true;
                    break;
                }
            }
            check(implements_equatable, "UInt16 missing IEquatable<UInt16>");
            for (uint32_t row = 1; row <= t.count(25); ++row) {
                const auto type = t.get(25, row, 0);
                if (type != (owner(UInt16Type) & mask) && type != (owner(GenericEqualityComparerType) & mask)) continue;
                const auto decl = t.get(25, row, 2);
                const auto tbl = (decl & 1u) ? 10u : 6u;
                check((decl >> 1) && (decl >> 1) <= t.count(tbl) &&
                      t.string(t.get(tbl, decl >> 1, tbl == 10 ? 1 : 3)) != "Equals",
                      "remapped equality slot");
            }
        }
        if (plan.appending_bool()) {
            const auto token = owner(BooleanType);
            check(core.classes.at(token).base == owner(ValueType), "invalid Boolean base");
            const auto rid = token & mask;
            const auto end = rid == t.count(2) ? t.count(4) + 1 : t.get(2, rid + 1, 4);
            unsigned instance = 0;
            for (auto f = t.get(2, rid, 4); f < end; ++f) {
                const auto flags = t.get(4, f, 0);
                if (flags & 0x10u) continue;
                check(flags == 0x21 && t.string(t.get(4, f, 1)) == "m_value" &&
                      blob(core, 4, f, 2) == Bytes{6, 2}, "invalid Boolean payload");
                ++instance;
            }
            check(instance == 1, "invalid primitive Boolean layout");
        }
        if (plan.resizing()) {
            metadata::TypeNode byte;
            byte.kind = metadata::ElementType::U1;
            check(core.classes.at(owner(VectorElementType)).base == owner(ValueType), "invalid Vector base");
            metadata::validate_generic_constraints(core.pe, t, owner(VectorElementType), {byte});
            if (plan.uses(PrefixCopy))
                check(core.classes.at(owner(ArrayType)).base == owner(ObjectType), "invalid Array base");
        }
        if (plan.cursor() || plan.projection() || plan.appending_memory()) cursor_layout();
        if (plan.projection() || plan.appending_memory()) view_layout();
        if (plan.text() || plan.cursor() || plan.projection()) {
            const auto token = owner(CharType);
            check(core.classes.at(token).base == owner(ValueType), "invalid character base");
            const auto rid = token & mask;
            const auto end = rid == t.count(2) ? t.count(4) + 1 : t.get(2, rid + 1, 4);
            unsigned instance = 0;
            for (auto field = t.get(2, rid, 4); field < end; ++field) {
                const auto flags = t.get(4, field, 0);
                if (flags & 0x10u) continue;
                check(flags == 0x21 && t.string(t.get(4, field, 1)) == "m_value" &&
                      blob(core, 4, field, 2) == Bytes{6, 3}, "invalid character payload");
                ++instance;
            }
            check(instance == 1, "invalid primitive character layout");
            plan.character_type = rid << 2;
        }
        if (plan.root != InternalSlice) {
            check((plan.byte_allocation() || (builder_layout(core, owner(Builder)) &&
                   core.classes.at(owner(Builder)).base == owner(ObjectType))) &&
                  (plan.replacing() || core.classes.at(owner(Flags)).enclosing == owner(Gc)),
                  "unexpected allocation hierarchy");
        }
        check(core.classes.at(owner(RuntimeType)).base == owner(TypeInfo) &&
              core.classes.at(owner(TypeInfo)).base == owner(TypeClass), "unexpected allocation hierarchy");
    }

    bool signature_matches(const Bytes& bytes, const std::vector<uint16_t>& spec) const {
        size_t pos = 0;
        for (const auto item : spec) {
            if (pos >= bytes.size()) return false;
            if (item < Builder) {
                if (bytes[pos++] != item) return false;
            } else if (metadata::accessor::compressed(metadata::ByteReader(bytes), pos) !=
                       ((owner(static_cast<Scope>(item)) & mask) << 2)) return false;
        }
        return pos == bytes.size();
    }

    void qcall(const Method& method) const {
        check(!method.rva && !method.il_size, "expected GC array import");
        uint32_t matches = 0;
        for (uint32_t row = 1; row <= t.count(28); ++row) {
            if (t.get(28, row, 1) != (((method.token & mask) << 1) | 1u)) continue;
            const auto module = t.get(28, row, 3);
            check(t.get(28, row, 0) == 0x101 && t.string(t.get(28, row, 2)) == "GCInterface_AllocateNewArray" &&
                  module && module <= t.count(26) && t.string(t.get(26, module, 0)) == "QCall",
                  "invalid GC array import");
            ++matches;
        }
        check(matches == 1, "missing or duplicate GC array import");
    }

    void find(Role role) {
        const auto& spec = rule(role);
        auto& fn = plan.bodies[role].fn;
        const auto token = owner(spec.scope);
        const auto rid = token & mask;
        const auto end = rid == t.count(2) ? t.count(6) + 1 : t.get(2, rid + 1, 5);
        for (auto row = t.get(2, rid, 5); row < end; ++row) {
            const auto& m = definition(core.image, 0x06000000u | row);
            if (m.name != spec.name || !signature_matches(signature(core.image, m), spec.raw)) continue;
            check(!fn.method && m.token == (0x06000000u | row) && core.owners.at(m.token) == token &&
                  m.flags == spec.flags && m.impl_flags == spec.impl &&
                  m.calling_convention == spec.raw[0] && m.parameter_count == spec.raw[spec.raw[0] == 16 ? 2 : 1],
                  "invalid CoreLib allocation method");
            fn.method = &m;
            fn.origin = &core.image;
            fn.owner = token;
        }
        check(fn.method != nullptr, "missing CoreLib allocation method");
        if (role == AllocateString)
            check(!fn.method->rva && !fn.method->il_size, "expected internal string allocator");
        if (role == NewArray) qcall(*fn.method);
#ifdef NOVACLR_NUMERICS_AVX2
        // A 256-bit Numerics profile cannot use this scalar-only closure.
        check(role != Accelerated, "vectorized SpanHelpers.Fill requires the accelerated graph");
#endif
        if (role == Accelerated || role == Vector128Accel) {
            // This VM supplies the recursive capability intrinsic. A normal
            // getter, even with the same signature, must never be replaced.
            check(!fn.method->local_signature && !fn.method->local_count && !fn.method->has_sections &&
                  fn.method->il_size == 6, "invalid Vector capability");
            decode(core, fn);
            check(fn.code.size() == 2 && fn.code[0].op == 0x28 && fn.code[0].operand == fn.method->token &&
                  fn.code[1].op == 0x2a, "expected recursive Vector capability");
        }
        if (role == BitwiseEquatable) {
            check(!fn.method->local_signature && !fn.method->local_count && !fn.method->has_sections &&
                  fn.method->il_size == 6, "invalid IsBitwiseEquatable intrinsic");
            decode(core, fn);
            check(fn.code.size() == 2 && fn.code[0].op == 0x73 && fn.code[1].op == 0x7a,
                  "expected IsBitwiseEquatable intrinsic stub");
        }
        if (spec.raw[0] == 16) {
            metadata::TypeNode element;
            element.kind = (role == Guard || role == Negative)
                ? metadata::ElementType::I4 : metadata::ElementType::Char;
            if (plan.byte_allocation()) element.kind = metadata::ElementType::U1;
            if (role == ReplaceValue || role == ReplaceValueOther ||
                (role == AddUnsigned && plan.replacing())) element.kind = metadata::ElementType::U2;
            if (role == StringTypeHandle || role == AsText) element.kind = metadata::ElementType::String;
            if (role == AsAddress) element.kind = metadata::ElementType::NativeInt;
            if (role == AsManager) {
                metadata::TypeNode manager;
                manager.kind = metadata::ElementType::GenericInst;
                metadata::TypeNode definition;
                definition.kind = metadata::ElementType::Class;
                definition.type_token = owner(ManagerType);
                manager.children = {definition, element};
                element = std::move(manager);
            }
            if (role == Create || role == AsPointer || role == AsArray) {
                metadata::TypeNode array;
                array.kind = metadata::ElementType::SzArray;
                array.children.push_back(element);
                element = std::move(array);
            }
            std::vector<metadata::TypeNode> closed{element};
            if (role == AsCharacter) closed.push_back(element);
            if (role == AsUShort || role == BitCastUShort || role == AsOther || role == BitCastOther) {
                metadata::TypeNode dest;
                dest.kind = (role == AsUShort || role == BitCastUShort)
                    ? metadata::ElementType::U2 : metadata::ElementType::U1;
                closed.push_back(dest);
            }
            if (role == AsByte) {
                metadata::TypeNode byte;
                byte.kind = metadata::ElementType::U1;
                closed.push_back(byte);
            }
            metadata::validate_generic_method_constraints(core.pe, t, fn.method->token, {}, closed);
        }
    }

#include "vm/typed/linked_builder_span_bind.inc"
#include "vm/typed/linked_builder_cursor_bind.inc"
#include "vm/typed/linked_builder_memory_bind.inc"
    bool method_variable(uint32_t token) const {
        return token >> 24 == 27 && (token & mask) && (token & mask) <= t.count(27) &&
               blob(core, 27, token & mask, 0) == Bytes{30, 0};
    }

    bool type_variable(uint32_t token) const {
        return token >> 24 == 27 && (token & mask) && (token & mask) <= t.count(27) &&
               blob(core, 27, token & mask, 0) == Bytes{19, 0};
    }

    // Both the open MemberRef and the constrained receiver belong to this
    // image. Resolve the actual static interface slot on the closed Int32,
    // or the closed UInt16 IEquatable<UInt16>.Equals slot for Replace.
    Role constrained(Role caller, const Instruction& ins) const {
        if (caller == GenericComparerEquals) {
            check(ins.op == 0x6f && ins.operand >> 24 == 10 && type_variable(ins.constraint),
                  "wrong equality comparer constraint");
            const auto row = ins.operand & mask;
            check(row && row <= t.count(10), "invalid IEquatable MemberRef");
            const auto parent = t.get(10, row, 0);
            check((parent & 7u) == 4 && (parent >> 3) && (parent >> 3) <= t.count(27) &&
                  signature_matches(blob(core, 27, parent >> 3, 0), {21, 18, IEquatableType, 1, 19, 0}) &&
                  t.string(t.get(10, row, 1)) == rule(IEquatableEquals).name &&
                  blob(core, 10, row, 2) == Bytes{32, 1, 2, 19, 0},
                  "wrong IEquatable.Equals slot");
            const auto* decl = plan.bodies[IEquatableEquals].fn.method;
            check(decl && !decl->il_size && decl->flags == 0x5c6 && !decl->impl_flags,
                  "invalid IEquatable.Equals declaration");
            return UInt16Equals;
        }
        check(ins.operand >> 24 == 10 && method_variable(ins.constraint), "wrong numeric guard constraint");
        metadata::TypeNode value;
        value.kind = metadata::ElementType::I4;
        auto slot = metadata::close_method_spec(core.pe, t, ins.operand, {}, {value});
        const auto parent = t.get(10, ins.operand & mask, 0);
        const auto& method = definition(core.image, slot.method_token);
        check(slot.origin.mvid == core.image.mvid && method.type == "System.Numerics.INumberBase`1" &&
              method.name == rule(IsNegative).name && slot.arguments.empty() &&
              slot.declaring_arguments.size() == 1 && slot.declaring_arguments.front().kind == value.kind,
              "wrong numeric guard slot");
        check((parent & 7u) == 4 && (parent >> 3) && (parent >> 3) <= t.count(27),
              "missing constructed numeric interface");
        const auto raw = blob(core, 27, parent >> 3, 0);
        size_t pos = 2;
        check(raw.size() >= 6 && raw[0] == 21 && raw[1] == 18 &&
              metadata::accessor::compressed(metadata::ByteReader(raw), pos) == ((slot.declaring_type & mask) << 2) &&
              pos + 3 == raw.size() && raw[pos] == 1 && raw[pos + 1] == 30 && raw[pos + 2] == 0,
              "open numeric guard receiver mismatch");
        slot.target_mvid = core.image.mvid;
        slot.target_assembly = core.image.assembly_identity;
        const auto target = static_interface_target(core, slot, value.kind);
        check(target.method == plan.bodies[IsNegative].fn.method && target.arguments.empty(),
              "wrong numeric guard implementation");
        return IsNegative;
    }

    static bool view_caller_role(Role role) {
        return role == ViewGetter || (role >= ViewEqual && role <= BaseRange) ||
               (role >= SystemFaultCtor && role <= SetResult);
    }

    Role call(Role caller, const Instruction& ins) const {
        const auto row = ins.operand & mask;
        if (ins.constraint) return constrained(caller, ins);
        const bool generic = ins.operand >> 24 == 43;
        uint32_t token = ins.operand;
        if (generic) {
            check(row && row <= t.count(43), "invalid allocation MethodSpec");
            const auto target = t.get(43, row, 0);
            check(!(target & 1u) && target >> 1 && (target >> 1) <= t.count(6), "expected local allocation MethodDef");
            token = 0x06000000u | (target >> 1);
        }
        const bool view_scope = plan.projection() || (plan.appending_memory() && view_caller_role(caller));
        for (unsigned i = 0; i < Count; ++i) {
            const auto role = static_cast<Role>(i);
            const auto& callee = rule(role);
            if (!plan.bodies[i].fn.method) continue;
            if (plan.appending_memory()) {
                if ((role == ObjectGetType && view_scope) || (role == ViewGetType && !view_scope)) continue;
                if ((role == KeepAlive && caller == ViewGetType) || (role == ViewKeep && caller != ViewGetType)) continue;
                if ((role == AsPointer && caller == ExposedClass) || (role == AsAddress && caller != ExposedClass)) continue;
            }
            if (caller == SpanReplace && generic) {
                const auto inst = blob(core, 43, row, 1);
                const bool other_pair = inst == Bytes{10, 2, 30, 0, 5} || inst == Bytes{10, 2, 30, 0, 8} ||
                                        inst == Bytes{10, 2, 30, 0, 10};
                const bool other_single = inst == Bytes{10, 1, 5} || inst == Bytes{10, 1, 8} || inst == Bytes{10, 1, 10};
                if ((role == AsUShort || role == BitCastUShort) && inst != Bytes{10, 2, 30, 0, 7}) continue;
                if ((role == AsOther || role == BitCastOther) && !other_pair) continue;
                if (role == ReplaceValue && inst != Bytes{10, 1, 7}) continue;
                if (role == ReplaceValueOther && !other_single) continue;
            }
            if (callee.scope == EqualityComparerType) {
                if (ins.operand >> 24 != 10 || !row || row > t.count(10)) continue;
                const auto parent = t.get(10, row, 0);
                if ((parent & 7u) != 4 || !signature_matches(blob(core, 27, parent >> 3, 0),
                        {21, 18, EqualityComparerType, 1, 30, 0}) ||
                    t.string(t.get(10, row, 1)) != callee.name ||
                    !signature_matches(blob(core, 10, row, 2), callee.raw)) continue;
            } else if (callee.scope == ManagerType) {
                if (ins.operand >> 24 != 10 || !row || row > t.count(10)) continue;
                const auto parent = t.get(10, row, 0);
                if ((parent & 7u) != 4 || !signature_matches(blob(core, 27, parent >> 3, 0),
                        {21, 18, ManagerType, 1, 19, 0}) || t.string(t.get(10, row, 1)) != callee.name ||
                    !signature_matches(blob(core, 10, row, 2), callee.raw)) continue;
            } else if (callee.scope == ReadOnlyType || callee.scope == SpanType || callee.scope == CharMemoryType) {
                if (ins.operand >> 24 != 10 || !span_member(row, callee.scope, caller) ||
                    t.string(t.get(10, row, 1)) != callee.name ||
                    !signature_matches(blob(core, 10, row, 2), callee.raw)) continue;
            } else if (token != plan.bodies[i].fn.method->token) continue;
            if (generic && view_scope && !view_spec(role, blob(core, 43, row, 1))) continue;
            const bool virt = role == ViewGetType || role == VirtualEqual || role == ManagerSpan ||
                              role == VirtualHandle || role == VirtualValue || role == ObjectGetType ||
                              role == Subclass || role == RawString || role == StringLength || role == SeriesMove ||
                              role == ComparerEqualsSlot ||
                              (role == Length && (caller == AppendBuilder || caller == AppendBuilderSlice)) ||
                              ((role == Substring || role == ChunkCopy) && caller == AppendCore);
            const bool base = role == BaseNamed || role == BaseRange ||
                              role == ObjectCtor || role == SystemFaultCtor || role == FaultCtor || role == FaultInit;
            const auto opcode = virt ? 0x6fu : callee.name == ".ctor" && !base ? 0x73u : 0x28u;
            check(ins.op == opcode && generic == (callee.raw[0] == 16), "unexpected allocation call shape");
            if (view_scope) {
                check(view_call(caller, role), "inaccessible character view helper");
                return role;
            }
            if (generic && role != AsOther && role != BitCastOther && role != ReplaceValueOther)
                check(blob(core, 43, row, 1) == instantiation(caller, role), "wrong allocation instantiation");
            // Within this closed graph only these declaring contexts grant
            // access to private members, generic substitutions and byrefs.
            const bool allowed = cursor_call(caller, role) || text_call(caller, role) ||
                (caller == Append && role == WithExpansion) || (caller == WithExpansion && role == Expand) ||
                (caller == Expand && (role == Copy || role == Length || role == Min || role == Max ||
                    role == Message || role == Allocate || role == Range || role == Memory)) ||
                (caller == Copy && role == ObjectCtor) || (caller == Message && role == Resource) ||
                (caller == Allocate && (role == ContainsRefs || role == Worker)) ||
                (caller == Worker && (role == FromHandle || role == VirtualHandle || role == ToPointer ||
                                     role == Create || role == NewArray)) ||
                (caller == GetHandle && role == HandleCtor) || (caller == ToPointer && role == GetValue) ||
                (caller == Create && (role == AsPointer || role == StackCtor));
            check(allowed, "inaccessible allocation helper");
            if (role == ComparerEqualsSlot) return GenericComparerEquals;
            return role == VirtualHandle ? GetHandle : role == VirtualValue ? ValueImpl : role;
        }
        unsupported("unknown StringBuilder call");
    }

    Field field(Role role, const Instruction& ins) const {
        const auto token = ins.operand;
        if (plan.cursor()) return cursor_field(role, ins);
        if ((plan.projection() || (plan.appending_memory() && view_caller_role(role))) &&
            role != FromHandle && role != StringLength && role != RawString)
            return view_field(role, ins);
        if (token >> 24 == 10) return span_field(role, ins);
        check((ins.op == 0x7c) == (role == RawString || role == InternalSlice), "invalid character field address");
        const auto source = core.owners.find(token);
        check(token >> 24 == 4 && source != core.owners.end(), "expected local allocation field");
        const auto rid = token & mask;
        const auto name = t.string(t.get(4, rid, 1));
        const auto flags = t.get(4, rid, 0);
        const bool store = ins.op == 0x7d;
        if (source->second == owner(Builder) && rule(role).scope == Builder) {
            // builder_layout checked all field signatures and visibility.
            constexpr std::array<std::string_view, 5> names = {
                "m_ChunkChars", "m_ChunkPrevious", "m_ChunkLength", "m_ChunkOffset", "m_MaxCapacity"
            };
            const auto it = std::find(names.begin(), names.end(), name);
            check(it != names.end() && flags == 3, "invalid allocation field");
            const auto slot = static_cast<Field>(it - names.begin());
            check(store || role == Copy || (role == Expand && (slot == Maximum || slot == Offset || slot == Used)) ||
                  ((role == ChunkCopy || role == Snapshot || role == ReplaceCharRange) && slot != Maximum) ||
                  (role == Length && (slot == Used || slot == Offset)) ||
                  ((role == ExpandRef || role == ExpandRepeat || role == MaxCapacity) && slot == Maximum) ||
                  (role == Capacity && (slot == Chars || slot == Offset)) ||
                  (role == FindChunk && (slot == Previous || slot == Offset)) ||
                  (role == SetLength && slot != Maximum) ||
                  (role == MakeRoom) ||
                  ((role == MakeChunk || role == NextChunk) && (slot == Offset || slot == Used)) ||
                  (role == ReplaceChunk && (slot == Chars || slot == Used)) ||
                  (role == AppendCore && (slot == Maximum || slot == Chars || slot == Used)) ||
                  ((role == Repeat || role == ExpandRepeat) && (slot == Used || slot == Chars)) ||
                  ((role == Append || role == WithExpansion || role == AppendRef || role == ExpandRef) &&
                   (slot == Used || slot == Chars)),
                  "invalid builder field read");
            check(!store || role == Copy || role == MakeChunk ||
                  ((role == Expand || role == SetLength) && slot != Maximum) ||
                  (role == MakeRoom && (slot == Offset || slot == Used || slot == Previous)) ||
                  ((role == Repeat || role == ExpandRepeat || role == AppendCore) && slot == Used) ||
                  ((role == Append || role == WithExpansion || role == AppendRef || role == ExpandRef) &&
                   slot == Used), "invalid builder field store");
            return slot;
        }
        const auto sig = blob(core, 4, rid, 2);
        if (source->second == owner(RuntimeType) && name == "m_handle" && flags == 3 &&
            (role == GetValue || role == GetNative) && !store && sig == Bytes{6, 24}) return RawType;
        if ((plan.text() || plan.projection()) && source->second == owner(StringType) && !store) {
            if ((role == RawString || role == InternalSlice) && name == "_firstChar" &&
                flags == 0x81 && sig == Bytes{6, 3}) return FirstChar;
            if (role == StringLength && name == "_stringLength" && flags == 0xa1 && sig == Bytes{6, 8}) return StringCount;
        }
        if (plan.text() && source->second == owner(NativeHandleType) && name == "m_asTAddr" && flags == 0x21 &&
            sig == Bytes{6, 15, 1} && (store ? role == NativeCtor : role == IsDescriptor || role == AsTable))
            return RawAddress;
        if (role == ValueFlag && !store && source->second == owner(TableType) && name == "Flags" &&
            flags == 1 && sig == Bytes{6, 9}) return TableFlags;
        if (source->second == owner(TypeHandle) && name == "m_type" && flags == 3 &&
            (store ? role == HandleCtor : role == FromHandle || role == GetValue) &&
            signature_matches(sig, {6, 18, RuntimeType})) return TypeValue;
        if (source->second == owner(StackHandle) && name == "_ptr" && flags == 1 &&
            role == StackCtor && store && sig == Bytes{6, 15, 1}) return Address;
        unsupported("unexpected allocation field");
    }

    // String.Empty and EqualityComparer<T>.<Default>k__BackingField are
    // verified against their exact CoreLib TypeDef static readonly fields.
    Field static_field(Role role, uint32_t token) const {
        if (role == ComparerDefault) {
            check(token >> 24 == 10, "expected EqualityComparer default MemberRef");
            const auto row = token & mask;
            check(row && row <= t.count(10), "invalid EqualityComparer field MemberRef");
            const auto parent = t.get(10, row, 0);
            check((parent & 7u) == 4 && (parent >> 3) && (parent >> 3) <= t.count(27) &&
                  signature_matches(blob(core, 27, parent >> 3, 0), {21, 18, EqualityComparerType, 1, 19, 0}) &&
                  t.string(t.get(10, row, 1)) == "<Default>k__BackingField" &&
                  signature_matches(blob(core, 10, row, 2), {6, 21, 18, EqualityComparerType, 1, 19, 0}),
                  "invalid EqualityComparer default field reference");
            const auto rid = owner(EqualityComparerType) & mask;
            const auto end = rid == t.count(2) ? t.count(4) + 1 : t.get(2, rid + 1, 4);
            bool found = false;
            for (auto f = t.get(2, rid, 4); f < end; ++f) {
                if (t.string(t.get(4, f, 1)) != "<Default>k__BackingField") continue;
                check(!found && t.get(4, f, 0) == 0x31 &&
                      signature_matches(blob(core, 4, f, 2), {6, 21, 18, EqualityComparerType, 1, 19, 0}),
                      "invalid EqualityComparer default field definition");
                found = true;
            }
            check(found, "missing EqualityComparer default field");
            return ComparerField;
        }
        check(role == Snapshot && token >> 24 == 4, "unexpected builder static field");
        const auto rid = owner(StringType) & mask;
        const auto end = rid == t.count(2) ? t.count(4) + 1 : t.get(2, rid + 1, 4);
        bool found = false;
        for (auto row = t.get(2, rid, 4); row < end; ++row) {
            if (t.string(t.get(4, row, 1)) != "Empty") continue;
            check(!found && (token & mask) == row && t.get(4, row, 0) == 0x36 &&
                  blob(core, 4, row, 2) == Bytes{6, 14}, "invalid String.Empty");
            found = true;
        }
        check(found, "missing String.Empty");
        return EmptyString;
    }

    void bind(Role role) {
        auto& body = plan.bodies[role];
        auto& fn = body.fn;
        const auto& method = *fn.method;
        const auto header = core.pe.method_body(method.rva, t.offset(6, method.token & mask, 0),
                                                {t.count(1), t.count(2), t.count(27)});
        check(!header.has_sections && header.il.offset == method.il_offset &&
              header.il.size == method.il_size && method.il_size &&
              method.il_size <= (role == ArgumentName || role == ScalarFill ? 1024u : 512u) &&
              header.local_signature == method.local_signature && header.max_stack == method.max_stack &&
              method.max_stack <= 8, "invalid StringBuilder frame");
        local_signature(role, method);
        plan.bytes += method.il_size;
        decode(core, fn);
        if (role == ScalarFill) {
            // Both paths converge on the scalar loop for this backend.
            // Exclude the unreachable SIMD block only after proving both
            // predicates and their common successor. Branches back into
            // the excluded region are rejected during stack verification.
            const auto& code = fn.code;
            check(code.size() > 4 && code[0].op == 0x28 && call(role, code[0]) == ContainsRefs &&
                  code[1].op == 0x3a && code[2].op == 0x28 && call(role, code[2]) == Accelerated &&
                  code[3].op == 0x39 && code[1].target == code[3].target && code[3].target > 4 &&
                  code[3].target < code.size(), "invalid SpanHelpers.Fill capability guards");
        }
        if (role == ReplaceValue) {
            // Prove the Vector128.IsHardwareAccelerated false branch enters the
            // scalar loop directly and terminates at ret before the SIMD arms.
            const auto& code = fn.code;
            check(code.size() > 6 && code[0].op == 0x28 && call(role, code[0]) == Vector128Accel &&
                  code[1].op == 0x2c && code[1].target == 6 && code[5].op == 0x34 &&
                  code[5].target > 6 && code[5].target < code.size() &&
                  code[code[5].target - 1].op == 0x2a,
                  "invalid SpanHelpers.ReplaceValueType capability guard");
        }
        for (const auto& ins : fn.code) {
            check(!ins.tail &&
                  (!ins.constraint || (role == Guard && ins.op == 0x28) ||
                   (role == GenericComparerEquals && ins.op == 0x6f)) &&
                  !ins.alignment && !ins.is_volatile && !ins.read_only,
                  "unexpected allocation prefix");
            Edge edge;
            const auto idx = body.edges.size();
            if (role == ScalarFill && idx >= 4 && idx < fn.code[3].target) {
                body.edges.emplace_back();
                continue;
            }
            if (role == ReplaceValue && ((idx >= 2 && idx < 6) || idx >= fn.code[5].target)) {
                body.edges.emplace_back();
                continue;
            }
            if (ins.op == 0x28 || ins.op == 0x73 || ins.op == 0x6f) {
                edge.target = call(role, ins);
                if (edge.target == PrefixCopy) {
                    check(!plan.move, "ambiguous builder prefix copy");
                    plan.move = std::make_shared<LinkedTextMove>(core, method, ins,
                                                                 *plan.bodies[PrefixCopy].fn.method);
                    plan.bytes += plan.move->bytes();
                }
                if (edge.target == ByteMove) {
                    check(!plan.move, "ambiguous text move");
                    plan.move = std::make_shared<LinkedTextMove>(core, method, ins);
                    plan.bytes += plan.move->bytes();
                }
            } else if (ins.op == 0x7b || ins.op == 0x7c || ins.op == 0x7d) {
                edge.field = field(role, ins);
            } else if (ins.op == 0x7e) {
                edge.field = static_field(role, ins.operand);
            } else if (ins.op == 0x72) {
                check(role == SetLength || role == Repeat || role == ExpandRepeat ||
                      role == Expand || role == Message || role == ExpandRef || role == CountMessage ||
                      role == ThrowShort || role == ShortMessage || role == Line || role == LineText ||
                      role == Slice || role == AppendPart || role == NegativeMessage || role == IndexMessage ||
                      role == ChunkCopy || role == ArrayCopy || role == Substring || role == Snapshot ||
                      role == InvalidMessage || role == DefaultMessage ||
                      role == ArgumentName || role == RangeMessage ||
                      role == ReplaceCharRange || role == InsertChar || role == InsertText ||
                      role == InsertArray || role == InsertPart || role == InsertView ||
                      role == InsertSpanRepeat || role == MakeRoom || role == BoolText ||
                      role == AppendBuilderSlice || role == AppendCore || role == CapacityMessage ||
                      (role >= OffsetMessage && role <= LengthMessage),
                      "invalid append literal");
                edge.text = metadata::UserStringHeap(core.pe).read(ins.operand, method.il_offset + ins.il + 1, 1024);
            } else if ((plan.projection() || (plan.appending_memory() && view_caller_role(role))) &&
                       (ins.op == 0x74 || ins.op == 0x75 || ins.op == 0xd0)) {
                edge.type_handle = view_type(role, ins);
            } else if (ins.op == 0x71) {
                check((role == CursorCopy && ins.operand == owner(CursorType)) ||
                      (role == ReplaceValue && method_variable(ins.operand)), "invalid ldobj operand");
            } else if (ins.op == 0x8d && role == SeriesCtor) {
                check(ins.operand == owner(Builder), "invalid cursor array element");
            } else if (ins.op == 0x8f) {
                check((role == AppendPart || role == InsertPart) && ins.operand == owner(CharType),
                      "wrong borrowed array element");
            } else if (ins.op == 0x81) {
                check((role == ScalarFill || role == ReplaceValue) && method_variable(ins.operand),
                      "wrong closed element store");
            } else if (ins.op == 0x8c) {
                check((role == Negative && method_variable(ins.operand)) ||
                      (role == GenericComparerEquals && type_variable(ins.operand)), "wrong boxed value");
            } else if (ins.op == 0x8d || ins.op == 0xfe1c || ins.op == 0xd0 || ins.op == 0xfe15) {
                type_operand(role, ins);
                if (ins.op == 0xd0) {
                    // Represent the closed primitive with an aligned TypeDef
                    // identity. Array tokens are private to the GC worker.
                    const bool array = (ins.operand >> 24 == 27) &&
                                       blob(core, 27, ins.operand & mask, 0).front() == 29;
                    if (role == StringTypeHandle) edge.type_handle = (owner(StringType) & mask) << 2;
                    else if (role == Worker || array) edge.type_handle = ins.operand;
                    else edge.type_handle = (owner(role == ValueImpl ? ValueType : CharType) & mask) << 2;
                }
            }
            body.edges.push_back(std::move(edge));
        }
    }

    void build(const Method& entry) {
        check(linked_core_module(core), "expected StringBuilder.CoreLib");
        const auto raw = signature(core.image, entry);
        if (plan.root == InternalSlice) {
            check(entry.type == "System.String" && entry.name == rule(InternalSlice).name, "wrong string slice");
            plan.entry_signature.result = {Kind::String};
        } else if (plan.byte_allocation()) {
            check(entry.type == "System.GC" && entry.name == rule(Allocate).name, "wrong byte allocator");
            plan.entry_signature = {{Kind::ByteArray}, {{Kind::I32}, {Kind::I32}}, false};
        } else if (entry.name == "set_Length") {
            plan.root = SetLength;
            plan.entry_signature.result = {Kind::Void};
        } else if (entry.name == "Clear") {
            plan.root = ClearBuilder;
        } else if (entry.name == "get_Span" || entry.name == "get_Length") {
            plan.root = entry.name == "get_Span" ? ViewGetter : ViewLength;
            plan.entry_signature.result = {plan.root == ViewGetter ? Kind::ReadOnlyCharSpan : Kind::I32};
        } else if (entry.name == "Slice") {
            plan.root = entry.parameter_count == 1 ? ViewTail : ViewSlice;
            plan.entry_signature.result = {Kind::ReadOnlyCharMemory};
        } else if (entry.name == "GetChunks" || entry.name == "GetEnumerator") {
            plan.root = entry.name == "GetChunks" ? CursorCreate : CursorCopy;
            plan.entry_signature.result = {Kind::ChunkEnumerator};
        } else if (entry.name == "MoveNext") {
            plan.root = CursorMove;
            plan.entry_signature.result = {Kind::I32};
        } else if (entry.name == "get_Current") {
            plan.root = CursorCurrent;
            plan.entry_signature.result = {Kind::ReadOnlyCharMemory};
        } else if (entry.name == "CopyTo") {
            plan.root = entry.parameter_count == 4 ? ArrayCopy : ChunkCopy;
            plan.entry_signature.result = {Kind::Void};
        } else if (entry.name == "ToString") {
            plan.root = entry.parameter_count ? Substring : Snapshot;
            plan.entry_signature.result = {Kind::String};
        } else if (entry.name == "Replace") {
            plan.root = entry.parameter_count == 2 ? ReplaceChar : ReplaceCharRange;
        } else if (entry.name == "Insert") {
            size_t pos = 3;
            check(raw.size() > pos && raw[2] == 18, "expected builder result");
            metadata::accessor::compressed(metadata::ByteReader(raw), pos);
            check(pos + 1 < raw.size() && raw[pos] == 8, "expected Insert index");
            ++pos;
            if (raw[pos] == 3) plan.root = InsertChar;
            else if (raw[pos] == 14) plan.root = entry.parameter_count == 2 ? InsertText : InsertRepeat;
            else if (raw[pos] == 29) plan.root = entry.parameter_count == 2 ? InsertArray : InsertPart;
            else {
                check(raw[pos] == 21, "unsupported Insert signature");
                plan.root = InsertView;
            }
        } else {
            size_t pos = 3;
            check(raw.size() > pos && raw[2] == 18, "expected builder result");
            metadata::accessor::compressed(metadata::ByteReader(raw), pos);
            if (entry.name == "AppendLine") plan.root = entry.parameter_count ? LineText : Line;
            else if (pos < raw.size() && raw[pos] == 2) plan.root = AppendBool;
            else if (pos < raw.size() && raw[pos] == 18)
                plan.root = entry.parameter_count == 1 ? AppendBuilder : AppendBuilderSlice;
            else if (pos < raw.size() && raw[pos] == 29)
                plan.root = entry.parameter_count == 3 ? AppendPart : AppendArray;
            else if (pos < raw.size() && raw[pos] == 21) {
                size_t scan = pos + 2;
                check(scan < raw.size() && raw[pos + 1] == 17, "expected value generic");
                const auto coded = metadata::accessor::compressed(metadata::ByteReader(raw), scan);
                const auto rid = coded >> 2;
                check(!(coded & 3u) && rid && rid <= t.count(2), "expected local CoreLib generic");
                plan.root = t.string(t.get(2, rid, 1)) == "ReadOnlyMemory`1" ? AppendMemory : AppendView;
            } else if (entry.parameter_count == 2) plan.root = Repeat;
            else if (entry.parameter_count == 3) plan.root = Slice;
            else if (pos < raw.size() && raw[pos] == 14) plan.root = AppendText;
        }
        const auto& parameters = rule(plan.root).args;
        for (size_t i = 1; !plan.byte_allocation() && i < parameters.size(); ++i) {
            const auto param = parameters[i];
            plan.entry_signature.parameters.push_back({param == Text ? Kind::String :
                param == Ref ? Kind::Builder : param == MemoryValue ? Kind::ReadOnlyCharMemory :
                param == Vec ? Kind::CharArray : param == ReadSpan ? Kind::ReadOnlyCharSpan :
                param == WriteSpan ? Kind::CharSpan : Kind::I32});
        }
        types();
        if (plan.projection() || plan.appending_memory()) plan.string_type = (owner(StringType) & mask) << 2;
        for (unsigned i = 0; i < Count; ++i) {
            const auto role = static_cast<Role>(i);
            if (plan.uses(role)) find(role);
        }
        // The sealed receiver derives directly from Object. Verify both
        // ordinary declarations and reject any explicit remapping of the
        // ToString slot, including MethodImpl rows with a MemberRef.
        if (plan.root == Snapshot) {
            for (uint32_t row = 1; row <= t.count(25); ++row) {
                const auto type = t.get(25, row, 0);
                if (type != (owner(Builder) & mask) && type != (owner(ObjectType) & mask)) continue;
                for (uint32_t column = 1; column <= 2; ++column) {
                    const auto method = t.get(25, row, column);
                    const auto table = (method & 1u) ? 10u : 6u;
                    check((method >> 1) && (method >> 1) <= t.count(table) &&
                          t.string(t.get(table, method >> 1, table == 10 ? 1 : 3)) != rule(ObjectSlot).name,
                          "remapped StringBuilder.ToString slot");
                }
            }
        }
        check(plan.bodies[plan.root].fn.method == &entry, "wrong allocation graph target");
        if (plan.uses(StringLength)) {
            LinkedSignature sig;
            check(string_method_signature(core, *plan.bodies[StringLength].fn.method, sig), "invalid string layout");
        }
        const auto ordinary = [&](std::string_view name) {
            return name != rule(VirtualHandle).name &&
                   (!plan.text() || plan.root == InternalSlice || name != rule(VirtualValue).name);
        };
        // TypeInfo is the intermediate class between Type and RuntimeType.
        // An intervening override or a remapped slot cannot be elided.
        const auto info = owner(TypeInfo) & mask;
        const auto end = info == t.count(2) ? t.count(6) + 1 : t.get(2, info + 1, 5);
        for (auto row = t.get(2, info, 5); row < end; ++row)
            check(ordinary(t.string(t.get(6, row, 3))), "unexpected TypeInfo handle override");
        for (uint32_t row = 1; row <= t.count(25); ++row) {
            const auto type = t.get(25, row, 0);
            if (type != info && type != (owner(RuntimeType) & mask)) continue;
            const auto decl = t.get(25, row, 2);
            const auto table = (decl & 1u) ? 10u : 6u;
            check((decl >> 1) && (decl >> 1) <= t.count(table) &&
                  ordinary(t.string(t.get(table, decl >> 1, table == 10 ? 1 : 3))),
                  "remapped handle slot");
        }
        for (unsigned i = 0; i < Count; ++i) {
            const auto role = static_cast<Role>(i);
            if (plan.uses(role) && managed(role)) bind(role);
        }
        check(!plan.text() || plan.root == Repeat || plan.replacing() || plan.move, "missing text move graph");
    }
};
