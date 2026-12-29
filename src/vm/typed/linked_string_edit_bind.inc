// Resolve every CoreLib type, field, method, constrained slot, FieldRVA table,
// QCall import, and dead SIMD/packed guard by metadata identity before execution.
struct LinkedStringEdit::Program::Binder {
    Program& plan;
    const Module& core;
    const metadata::Tables& t;
    std::array<uint32_t, ScopeEnd - StringType> owners{};

    static void check(bool ok, const char* why) {
        if (!ok) unsupported(why);
    }

    uint32_t owner(Scope scope) const { return owners.at(scope - StringType); }

    bool signature_matches(const Bytes& bytes, const std::vector<uint16_t>& spec) const {
        size_t pos = 0;
        for (const auto item : spec) {
            if (pos >= bytes.size()) return false;
            if (item < StringType) {
                if (bytes[pos++] != item) return false;
            } else if (metadata::accessor::compressed(metadata::ByteReader(bytes), pos) !=
                       ((owner(static_cast<Scope>(item)) & mask) << 2)) {
                return false;
            }
        }
        return pos == bytes.size();
    }

    void span_layout(Scope scope) const {
        const auto token = owner(scope);
        check(core.classes.at(token).base == owner(ValueType), "invalid span base");
        const auto rid = token & mask;
        const auto end = rid == t.count(2) ? t.count(4) + 1 : t.get(2, rid + 1, 4);
        unsigned count = 0;
        for (auto f = t.get(2, rid, 4); f < end; ++f) {
            const auto flags = t.get(4, f, 0);
            if (flags & 0x10u) continue;
            const auto name = t.string(t.get(4, f, 1));
            const auto raw = blob(core, 4, f, 2);
            if (count == 0) check(flags == 0x23 && name == "_reference" && raw == Bytes{6, 16, 19, 0}, "invalid span ref");
            else if (count == 1) check(flags == 0x21 && name == "_length" && raw == Bytes{6, 8}, "invalid span length");
            else unsupported("unexpected span field");
            ++count;
        }
        check(count == 2, "incomplete span layout");
    }

    void types() {
        check(linked_core_module(core), "string edit requires CoreLib");
        struct TypeRule {
            std::string_view space, name;
            uint32_t attributes;
            bool generic;
            bool nested;
        };
        constexpr std::string_view comp = "System.Runtime.CompilerServices";
        constexpr std::string_view interop = "System.Runtime.InteropServices";
        constexpr std::string_view intrin = "System.Runtime.Intrinsics";
        constexpr std::string_view x86 = "System.Runtime.Intrinsics.X86";
        constexpr std::string_view generic_ns = "System.Collections.Generic";
        constexpr std::string_view buffers = "System.Buffers";
        constexpr std::array<TypeRule, ScopeEnd - StringType> specs = {{
            {"System", "String", 0x102101, false, false},
            {"System", "Object", 0x102001, false, false},
            {"System", "ValueType", 0x102081, false, false},
            {"System", "Char", 0x102109, false, false},
            {"System", "Int16", 0x102109, false, false},
            {"System", "UInt16", 0x102109, false, false},
            {"System", "Int32", 0x102109, false, false},
            {"System", "UInt32", 0x102109, false, false},
            {"System", "Byte", 0x102109, false, false},
            {"System", "Array", 0x102081, false, false},
            {"System", "Buffer", 0x100181, false, false},
            {"System", "SpanHelpers", 0x100180, false, false},
            {"System", "PackedSpanHelpers", 0x100180, false, false},
            {"System", "MemoryExtensions", 0x100181, false, false},
            {"System", "ReadOnlySpan`1", 0x100109, true, false},
            {"System", "Span`1", 0x100109, true, false},
            {interop, "MemoryMarshal", 0x100181, false, false},
            {comp, "Unsafe", 0x100181, false, false},
            {comp, "RuntimeHelpers", 0x100181, false, false},
            {comp, "TypeHandle", 0x100108, false, false},
            {comp, "MethodTable", 0x100110, false, false},
            {comp, "ObjectHandleOnStack", 0x100108, false, false},
            {"System", "Type", 0x100081, false, false},
            {"System.Reflection", "TypeInfo", 0x100081, false, false},
            {"System", "RuntimeType", 0x100100, false, false},
            {"System", "RuntimeTypeHandle", 0x100109, false, false},
            {"System", "GC", 0x100181, false, false},
            {"", "GC_ALLOC_FLAGS", 0x000105, false, true},
            {"System", "Math", 0x100181, false, false},
            {"System", "SR", 0x100180, false, false},
            {"System", "ThrowHelper", 0x100180, false, false},
            {"System", "ExceptionArgument", 0x000100, false, false},
            {"System", "Exception", 0x102001, false, false},
            {"System", "SystemException", 0x102001, false, false},
            {"System", "ArgumentException", 0x102001, false, false},
            {"System", "ArgumentNullException", 0x102001, false, false},
            {"System", "ArgumentOutOfRangeException", 0x102001, false, false},
            {"System", "OutOfMemoryException", 0x102001, false, false},
            {"System", "IndexOutOfRangeException", 0x102101, false, false},
            {"System", "ArrayTypeMismatchException", 0x102001, false, false},
            {generic_ns, "EqualityComparer`1", 0x102081, true, false},
            {generic_ns, "GenericEqualityComparer`1", 0x102101, true, false},
            {"System", "IEquatable`1", 0x1000A1, true, false},
            {generic_ns, "ValueListBuilder`1", 0x100108, true, false},
            {buffers, "ArrayPool`1", 0x100081, true, false},
            {buffers, "SharedArrayPool`1", 0x100100, true, false},
            {buffers, "SharedArrayPoolThreadLocalArray", 0x100108, false, false},
            {buffers, "SharedArrayPoolPartitions", 0x100100, false, false},
            {buffers, "ArrayPoolEventSource", 0x100100, false, false},
            {"", "BufferAllocatedReason", 0x000105, false, true},
            {"", "BufferDroppedReason", 0x000105, false, true},
            {buffers, "Utilities", 0x100180, false, false},
            {"System.Diagnostics.Tracing", "EventSource", 0x100001, false, false},
            {"System.Numerics", "BitOperations", 0x100181, false, false},
            {x86, "Lzcnt", 0x100081, false, false},
            {x86, "X86Base", 0x100081, false, false},
            {x86, "Sse2", 0x100081, false, false},
            {intrin, "Vector128", 0x100181, false, false},
            {intrin, "Vector256", 0x100181, false, false},
            {intrin, "Vector512", 0x100181, false, false},
            {"", "DontNegate`1", 0x10010D, true, true},
            {"", "INegator`1", 0x1000A5, true, true},
            {interop, "InAttribute", 0x100101, false, false},
            {"", "<PrivateImplementationDetails>", 0x100100, false, false},
        }};
        for (const auto& entry : core.classes) {
            const auto row = entry.first & mask;
            const auto name = t.string(t.get(2, row, 1));
            const auto space = t.string(t.get(2, row, 2));
            const auto& cls = entry.second;
            for (size_t i = 0; i < specs.size(); ++i) {
                const auto& spec = specs[i];
                if (name != spec.name || space != spec.space) continue;
                if (cls.generic != spec.generic || cls.attributes != spec.attributes ||
                    (!!cls.enclosing != spec.nested)) continue;
                check(!owners[i], "duplicate CoreLib string edit type");
                owners[i] = entry.first;
            }
        }
        for (size_t i = 0; i < specs.size(); ++i) check(owners[i] != 0, "missing CoreLib string edit type");

        // Verify sealed String layout (exact two instance fields + Empty).
        const auto str_tok = owner(StringType);
        check(core.classes.at(str_tok).base == owner(ObjectType), "invalid String base");
        const auto str_rid = str_tok & mask;
        const auto str_end = str_rid == t.count(2) ? t.count(4) + 1 : t.get(2, str_rid + 1, 4);
        unsigned str_fields = 0;
        bool has_empty = false;
        for (auto f = t.get(2, str_rid, 4); f < str_end; ++f) {
            const auto flags = t.get(4, f, 0);
            const auto fname = t.string(t.get(4, f, 1));
            const auto raw = blob(core, 4, f, 2);
            if (flags & 0x10u) {
                if (fname == "Empty") {
                    check(flags == 0x36 && raw == Bytes{6, 14}, "invalid String.Empty");
                    has_empty = true;
                }
                continue;
            }
            if (str_fields == 0) check(flags == 0xa1 && fname == "_stringLength" && raw == Bytes{6, 8}, "invalid String._stringLength");
            else if (str_fields == 1) check(flags == 0x81 && fname == "_firstChar" && raw == Bytes{6, 3}, "invalid String._firstChar");
            else unsupported("unexpected String field");
            ++str_fields;
        }
        check(str_fields == 2 && has_empty, "incomplete String layout");

        // Verify hierarchies and nested owners.
        check(core.classes.at(owner(RuntimeType)).base == owner(TypeInfoType) &&
              core.classes.at(owner(TypeInfoType)).base == owner(TypeClass) &&
              core.classes.at(owner(GcFlagsType)).enclosing == owner(GcType) &&
              core.classes.at(owner(DontNegateType)).enclosing == owner(SpanHelpersType) &&
              core.classes.at(owner(INegatorType)).enclosing == owner(SpanHelpersType) &&
              core.classes.at(owner(AllocReasonType)).enclosing == owner(PoolEventType) &&
              core.classes.at(owner(DropReasonType)).enclosing == owner(PoolEventType) &&
              core.classes.at(owner(PoolEventType)).base == owner(EventSourceType),
              "invalid CoreLib string edit hierarchy");

        span_layout(SpanType);
        span_layout(ReadOnlySpanType);

        // Verify ValueListBuilder<T> layout.
        const auto vlb_tok = owner(ValueListType);
        check(core.classes.at(vlb_tok).base == owner(ValueType), "invalid ValueListBuilder base");
        const auto vlb_rid = vlb_tok & mask;
        const auto vlb_end = vlb_rid == t.count(2) ? t.count(4) + 1 : t.get(2, vlb_rid + 1, 4);
        unsigned vlb_fields = 0;
        for (auto f = t.get(2, vlb_rid, 4); f < vlb_end; ++f) {
            const auto flags = t.get(4, f, 0);
            if (flags & 0x10u) continue;
            const auto fname = t.string(t.get(4, f, 1));
            const auto raw = blob(core, 4, f, 2);
            if (vlb_fields == 0) check(flags == 1 && fname == "_span" && signature_matches(raw, {6, 21, 17, SpanType, 1, 19, 0}), "invalid VLB._span");
            else if (vlb_fields == 1) check(flags == 1 && fname == "_arrayFromPool" && raw == Bytes{6, 29, 19, 0}, "invalid VLB._arrayFromPool");
            else if (vlb_fields == 2) check(flags == 1 && fname == "_pos" && raw == Bytes{6, 8}, "invalid VLB._pos");
            else unsupported("unexpected VLB field");
            ++vlb_fields;
        }
        check(vlb_fields == 3, "incomplete ValueListBuilder layout");

        // Verify SharedArrayPoolThreadLocalArray layout.
        const auto tls_tok = owner(TlsArrayType);
        check(core.classes.at(tls_tok).base == owner(ValueType), "invalid TlsArray base");
        const auto tls_rid = tls_tok & mask;
        const auto tls_end = tls_rid == t.count(2) ? t.count(4) + 1 : t.get(2, tls_rid + 1, 4);
        unsigned tls_fields = 0;
        for (auto f = t.get(2, tls_rid, 4); f < tls_end; ++f) {
            const auto flags = t.get(4, f, 0);
            if (flags & 0x10u) continue;
            const auto fname = t.string(t.get(4, f, 1));
            const auto raw = blob(core, 4, f, 2);
            if (tls_fields == 0) check(flags == 6 && fname == "Array" && signature_matches(raw, {6, 18, ArrayType}), "invalid TlsArray.Array");
            else if (tls_fields == 1) check(flags == 6 && fname == "MillisecondsTimeStamp" && raw == Bytes{6, 8}, "invalid TlsArray.Timestamp");
            else unsupported("unexpected TlsArray field");
            ++tls_fields;
        }
        check(tls_fields == 2, "incomplete TlsArray layout");

        // Verify DontNegate<T> implements INegator<T> via InterfaceImpl.
        bool negator_impl = false;
        for (uint32_t row = 1; row <= t.count(9); ++row) {
            if (t.get(9, row, 0) != (owner(DontNegateType) & mask)) continue;
            const auto iface = t.get(9, row, 1);
            if ((iface & 3u) != 2) continue;
            const auto ts_rid = iface >> 2;
            if (!ts_rid || ts_rid > t.count(27)) continue;
            if (signature_matches(blob(core, 27, ts_rid, 0), {21, 18, INegatorType, 1, 19, 0})) {
                negator_impl = true;
                break;
            }
        }
        check(negator_impl, "DontNegate must implement INegator");

        plan.string_type_token = owner(StringType);
        plan.value_type_token = owner(ValueType);
        plan.tls_array_type_token = owner(TlsArrayType);
    }

    void qcall(const Method& method) const {
        check(!method.rva && !method.il_size, "expected GC array import");
        uint32_t matches = 0;
        for (uint32_t row = 1; row <= t.count(28); ++row) {
            if (t.get(28, row, 1) != (((method.token & mask) << 1) | 1u)) continue;
            const auto mod = t.get(28, row, 3);
            check(t.get(28, row, 0) == 0x101 &&
                  t.string(t.get(28, row, 2)) == "GCInterface_AllocateNewArray" &&
                  mod && mod <= t.count(26) && t.string(t.get(26, mod, 0)) == "QCall",
                  "invalid GC array import");
            ++matches;
        }
        check(matches == 1, "missing or duplicate GC array import");
    }

    const Method& find(Role role) {
        auto& body = plan.bodies[role];
        if (body.fn.method) return *body.fn.method;
        const auto& spec = rule(role);
        const auto tok = owner(spec.scope);
        const auto rid = tok & mask;
        const auto end = rid == t.count(2) ? t.count(6) + 1 : t.get(2, rid + 1, 5);
        for (auto row = t.get(2, rid, 5); row < end; ++row) {
            const auto& m = definition(core.image, 0x06000000u | row);
            if (m.name != spec.name || !signature_matches(signature(core.image, m), spec.raw)) continue;
            check(!body.fn.method && m.token == (0x06000000u | row) && core.owners.at(m.token) == tok &&
                  m.flags == spec.flags && m.impl_flags == spec.impl &&
                  m.calling_convention == spec.raw[0] &&
                  m.parameter_count == spec.raw[spec.raw[0] == 16 ? 2 : 1],
                  "invalid CoreLib string edit method");
            body.fn.method = &m;
            body.fn.origin = &core.image;
            body.fn.owner = tok;
        }
        check(body.fn.method != nullptr, "missing CoreLib string edit method");
        const auto& m = *body.fn.method;
        if (role == FastAllocateNative) {
            check(!m.rva && !m.il_size, "expected internal string allocator");
        } else if (role == GcAllocNewArray) {
            qcall(m);
        } else if (is_zero_intrinsic(role)) {
            check(!m.local_signature && !m.local_count && !m.has_sections && m.il_size == 6,
                  "invalid hardware capability intrinsic");
            decode(core, body.fn);
            check(body.fn.code.size() == 2 && body.fn.code[0].op == 0x28 &&
                  body.fn.code[0].operand == m.token && body.fn.code[1].op == 0x2a,
                  "expected recursive hardware capability intrinsic");
        } else if (role == SpanHelpersMove) {
            if (!plan.move) {
                plan.move = std::make_unique<LinkedByteMove>(core, m);
                plan.bytes += plan.move->bytes();
            }
        } else if (role == SpanSequenceEqual) {
            if (!plan.equal) {
                plan.equal = std::make_unique<LinkedSpanOrder>(core, m, LinkedSpanOrder::ByteEquality{});
                plan.bytes += plan.equal->bytes();
            }
        }
        return m;
    }

    bool method_var(uint32_t token, uint8_t index) const {
        return token >> 24 == 27 && (token & mask) && (token & mask) <= t.count(27) &&
               blob(core, 27, token & mask, 0) == Bytes{30, index};
    }

    bool type_var(uint32_t token, uint8_t index) const {
        return token >> 24 == 27 && (token & mask) && (token & mask) <= t.count(27) &&
               blob(core, 27, token & mask, 0) == Bytes{19, index};
    }

    bool match_generic_member(uint32_t row, Scope scope, const std::vector<uint16_t>& type_args,
                              std::string_view name, const std::vector<uint16_t>& sig) const {
        if (!row || row > t.count(10)) return false;
        const auto parent = t.get(10, row, 0);
        if ((parent & 7u) != 4) return false;
        const auto ts = parent >> 3;
        if (!ts || ts > t.count(27)) return false;
        const bool is_class = scope == EqualityComparerType || scope == GenericComparerType ||
                              scope == ArrayPoolType || scope == SharedPoolType;
        std::vector<uint16_t> spec{21, static_cast<uint16_t>(is_class ? 18 : 17), scope, 1};
        spec.insert(spec.end(), type_args.begin(), type_args.end());
        return signature_matches(blob(core, 27, ts, 0), spec) &&
               t.string(t.get(10, row, 1)) == name &&
               signature_matches(blob(core, 10, row, 2), sig);
    }

    Role resolve_constrained(Role caller, const Instruction& ins) {
        check(ins.operand >> 24 == 10, "expected MemberRef for constrained call");
        const auto row = ins.operand & mask;
        check(row && row <= t.count(10), "invalid constrained MemberRef");
        const auto parent = t.get(10, row, 0);
        check((parent & 7u) == 4 && (parent >> 3) && (parent >> 3) <= t.count(27),
              "expected TypeSpec parent on constrained call");
        if (caller == ThrowIfNegativeInt) {
            check(ins.op == 0x28 && method_var(ins.constraint, 0), "invalid ThrowIfNegative constraint");
            metadata::TypeNode i4;
            i4.kind = metadata::ElementType::I4;
            auto slot = metadata::close_method_spec(core.pe, t, ins.operand, {}, {i4});
            const auto& m = definition(core.image, slot.method_token);
            check(slot.origin.mvid == core.image.mvid && m.type == "System.Numerics.INumberBase`1" &&
                  m.name == "IsNegative" && slot.arguments.empty() &&
                  slot.declaring_arguments.size() == 1 && slot.declaring_arguments[0].kind == i4.kind,
                  "invalid INumberBase.IsNegative slot");
            slot.target_mvid = core.image.mvid;
            slot.target_assembly = core.image.assembly_identity;
            const auto target = static_interface_target(core, slot, i4.kind);
            const auto& expected = find(IntIsNegative);
            check(target.method == &expected && target.arguments.empty(), "wrong Int32.IsNegative target");
            return IntIsNegative;
        }
        if (caller == ThrowIfGreaterInt || caller == ThrowIfGreaterUInt) {
            check(ins.op == 0x6f && method_var(ins.constraint, 0), "invalid ThrowIfGreaterThan constraint");
            const bool is_uint = caller == ThrowIfGreaterUInt;
            metadata::TypeNode elem;
            elem.kind = is_uint ? metadata::ElementType::U4 : metadata::ElementType::I4;
            auto slot = metadata::close_method_spec(core.pe, t, ins.operand, {}, {elem});
            const auto& m = definition(core.image, slot.method_token);
            check(slot.origin.mvid == core.image.mvid && m.type == "System.IComparable`1" &&
                  m.name == "CompareTo" && slot.arguments.empty() &&
                  slot.declaring_arguments.size() == 1 && slot.declaring_arguments[0].kind == elem.kind,
                  "invalid IComparable.CompareTo slot");
            const Role target_role = is_uint ? UIntCompareTo : IntCompareTo;
            const auto& expected = find(target_role);
            check(expected.name == "CompareTo" && expected.parameter_count == 1, "invalid CompareTo target");
            return target_role;
        }
        if (caller == GenericComparerEquals) {
            check(ins.op == 0x6f && type_var(ins.constraint, 0), "invalid GenericComparer constraint");
            const auto raw = blob(core, 27, parent >> 3, 0);
            check(signature_matches(raw, {21, 18, IEquatableType, 1, 19, 0}) &&
                  t.string(t.get(10, row, 1)) == "Equals" &&
                  blob(core, 10, row, 2) == Bytes{0x20, 1, 2, 19, 0},
                  "invalid IEquatable<T>.Equals call");
            (void)find(UInt16Equals);
            return UInt16Equals;
        }
        if (caller == SpanNonPackedVal) {
            check(ins.op == 0x28, "expected static constrained call in NonPackedIndexOfValueType");
            if (method_var(ins.constraint, 0)) {
                metadata::TypeNode i2;
                i2.kind = metadata::ElementType::I2;
                auto slot = metadata::close_method_spec(core.pe, t, ins.operand, {}, {i2});
                const auto& m = definition(core.image, slot.method_token);
                check(slot.origin.mvid == core.image.mvid && m.type == "System.Numerics.IEqualityOperators`3" &&
                      m.name == "op_Equality" && slot.arguments.empty() &&
                      slot.declaring_arguments.size() == 3 &&
                      slot.declaring_arguments[0].kind == i2.kind &&
                      slot.declaring_arguments[1].kind == i2.kind &&
                      slot.declaring_arguments[2].kind == metadata::ElementType::Boolean,
                      "invalid IEqualityOperators.op_Equality slot");
                const auto& expected = find(Int16Eq);
                bool mapped = false;
                for (uint32_t r = 1; r <= t.count(25); ++r) {
                    if (t.get(25, r, 0) != (owner(Int16Type) & mask)) continue;
                    const auto mb = t.get(25, r, 1);
                    const auto md = t.get(25, r, 2);
                    if ((mb & 1u) || (mb >> 1) != (expected.token & mask) || !(md & 1u)) continue;
                    const auto dr = md >> 1;
                    if (!dr || dr > t.count(10)) continue;
                    const auto dp = t.get(10, dr, 0);
                    if ((dp & 7u) != 4 || !(dp >> 3) || (dp >> 3) > t.count(27)) continue;
                    const auto dts = blob(core, 27, dp >> 3, 0);
                    size_t dpos = 2;
                    if (dts.size() >= 8 && dts[0] == 21 && dts[1] == 18 &&
                        metadata::accessor::compressed(metadata::ByteReader(dts), dpos) ==
                            ((slot.declaring_type & mask) << 2) &&
                        dpos + 4 == dts.size() && dts[dpos] == 3 && dts[dpos + 1] == 6 &&
                        dts[dpos + 2] == 6 && dts[dpos + 3] == 2 &&
                        t.string(t.get(10, dr, 1)) == "op_Equality" &&
                        blob(core, 10, dr, 2) == Bytes{0, 2, 19, 2, 19, 0, 19, 1}) {
                        mapped = true;
                        break;
                    }
                }
                check(mapped, "wrong Int16.op_Equality MethodImpl");
                return Int16Eq;
            }
            if (method_var(ins.constraint, 1)) {
                const auto raw = blob(core, 27, parent >> 3, 0);
                check(signature_matches(raw, {21, 18, INegatorType, 1, 30, 0}) &&
                      t.string(t.get(10, row, 1)) == "NegateIfNeeded" &&
                      blob(core, 10, row, 2) == Bytes{0, 1, 2, 2},
                      "invalid INegator.NegateIfNeeded call");
                (void)find(DontNegateBool);
                return DontNegateBool;
            }
        }
        unsupported("unsupported constrained call in string edit");
    }

    Role resolve_call(Role caller, const Instruction& ins) {
        if (ins.constraint) return resolve_constrained(caller, ins);
        const auto op = ins.op;
        const auto operand = ins.operand;
        const auto row = operand & mask;

        // Generic type MemberRefs (Span<T>, ReadOnlySpan<T>, ValueListBuilder<T>,
        // EqualityComparer<T>, ArrayPool<T>, SharedArrayPool<T>).
        if (operand >> 24 == 10) {
            struct GenericRef {
                Role role;
                Scope scope;
                std::vector<uint16_t> targs;
                uint32_t opcode;
            };
            const auto try_ref = [&](Role target, Scope scope, const std::vector<uint16_t>& targs,
                                     uint32_t expected_op) -> bool {
                const auto& r = rule(target);
                return op == expected_op && match_generic_member(row, scope, targs, r.name, r.raw);
            };
            if (caller == ReplaceString) {
                if (try_ref(SpanIntPtrCtor, SpanType, {8}, 0x73)) return SpanIntPtrCtor;
                if (try_ref(VlbCtor, ValueListType, {8}, 0x28)) return VlbCtor;
                if (try_ref(VlbAppend, ValueListType, {8}, 0x28)) return VlbAppend;
                if (try_ref(VlbLength, ValueListType, {8}, 0x28)) return VlbLength;
                if (try_ref(VlbAsSpan, ValueListType, {8}, 0x28)) return VlbAsSpan;
                if (try_ref(VlbDispose, ValueListType, {8}, 0x28)) return VlbDispose;
            } else if (caller == ReplaceHelper) {
                if (try_ref(RoIntLength, ReadOnlySpanType, {8}, 0x28)) return RoIntLength;
                if (try_ref(RoIntItem, ReadOnlySpanType, {8}, 0x28)) return RoIntItem;
                if (try_ref(SpanCharRefCtor, SpanType, {3}, 0x73)) return SpanCharRefCtor;
                if (try_ref(SpanCharSlice1, SpanType, {3}, 0x28)) return SpanCharSlice1;
                if (try_ref(RoCharCopyTo, ReadOnlySpanType, {3}, 0x28)) return RoCharCopyTo;
            } else if (caller == StringCopySpan) {
                if (try_ref(SpanCharLength, SpanType, {3}, 0x28)) return SpanCharLength;
            } else if (caller == MemExtAsSpan2 || caller == MemExtAsSpan3) {
                if (try_ref(RoCharRefCtor, ReadOnlySpanType, {3}, 0x73)) return RoCharRefCtor;
            } else if (caller == ReplaceValueU16) {
                if (try_ref(ComparerDefault, EqualityComparerType, {30, 0}, 0x28)) return ComparerDefault;
                if (try_ref(ComparerEqualsSlot, EqualityComparerType, {30, 0}, 0x6f)) {
                    (void)find(ComparerEqualsSlot);
                    return GenericComparerEquals;
                }
            } else if (caller == VlbAppend) {
                if (try_ref(SpanIntLength, SpanType, {19, 0}, 0x28)) return SpanIntLength;
                if (try_ref(SpanIntItem, SpanType, {19, 0}, 0x28)) return SpanIntItem;
                if (try_ref(VlbAddResize, ValueListType, {19, 0}, 0x28)) return VlbAddResize;
            } else if (caller == VlbAddResize) {
                if (try_ref(VlbGrow, ValueListType, {19, 0}, 0x28)) return VlbGrow;
                if (try_ref(SpanIntItem, SpanType, {19, 0}, 0x28)) return SpanIntItem;
            } else if (caller == VlbGrow) {
                if (try_ref(SpanIntLength, SpanType, {19, 0}, 0x28)) return SpanIntLength;
                if (try_ref(PoolShared, ArrayPoolType, {19, 0}, 0x28)) return PoolShared;
                if (try_ref(PoolRentSlot, ArrayPoolType, {19, 0}, 0x6f)) {
                    (void)find(PoolRentSlot);
                    return SharedRent;
                }
                if (try_ref(SpanIntFromArr, SpanType, {19, 0}, 0x28)) return SpanIntFromArr;
                if (try_ref(SpanIntCopyTo, SpanType, {19, 0}, 0x28)) return SpanIntCopyTo;
                if (try_ref(PoolReturnRef, ArrayPoolType, {19, 0}, 0x6f)) return PoolReturnRef;
                if (try_ref(PoolReturnSlot, ArrayPoolType, {19, 0}, 0x6f)) {
                    (void)find(PoolReturnSlot);
                    return SharedReturn;
                }
            } else if (caller == VlbAsSpan) {
                if (try_ref(SpanIntSlice2, SpanType, {19, 0}, 0x28)) return SpanIntSlice2;
                if (try_ref(SpanIntToRo, SpanType, {19, 0}, 0x28)) return SpanIntToRo;
            } else if (caller == VlbDispose) {
                if (try_ref(PoolShared, ArrayPoolType, {19, 0}, 0x28)) return PoolShared;
                if (try_ref(PoolReturnRef, ArrayPoolType, {19, 0}, 0x6f)) return PoolReturnRef;
                if (try_ref(PoolReturnSlot, ArrayPoolType, {19, 0}, 0x6f)) {
                    (void)find(PoolReturnSlot);
                    return SharedReturn;
                }
            } else if (caller == SpanIntFromArr) {
                if (try_ref(SpanIntArrCtor, SpanType, {19, 0}, 0x73)) return SpanIntArrCtor;
            } else if (caller == SpanIntToRo) {
                if (try_ref(RoIntRefCtor, ReadOnlySpanType, {19, 0}, 0x73)) return RoIntRefCtor;
            } else if (caller == SpanIntSlice2) {
                if (try_ref(SpanIntRefCtor, SpanType, {19, 0}, 0x73)) return SpanIntRefCtor;
            } else if (caller == SpanCharSlice1) {
                if (try_ref(SpanCharRefCtor, SpanType, {19, 0}, 0x73)) return SpanCharRefCtor;
            } else if (caller == SpanIntCopyTo) {
                if (try_ref(SpanIntLength, SpanType, {19, 0}, 0x28)) return SpanIntLength;
            } else if (caller == RoCharCopyTo) {
                if (try_ref(SpanCharLength, SpanType, {19, 0}, 0x28)) return SpanCharLength;
            } else if (caller == Log2Fallback) {
                if (try_ref(RoByteItem, ReadOnlySpanType, {5}, 0x28)) return RoByteItem;
            } else if (caller == Log2DeBruijn) {
                if (try_ref(RoBytePtrCtor, ReadOnlySpanType, {5}, 0x73)) return RoBytePtrCtor;
            } else if (caller == SharedRent) {
                if (try_ref(SharedGetId, SharedPoolType, {19, 0}, 0x28)) return SharedGetId;
            } else if (caller == SharedReturn) {
                if (try_ref(SharedInitTls, SharedPoolType, {19, 0}, 0x28)) return SharedInitTls;
                if (try_ref(SharedCreatePart, SharedPoolType, {19, 0}, 0x28)) return SharedCreatePart;
                if (try_ref(SharedGetId, SharedPoolType, {19, 0}, 0x28)) return SharedGetId;
            }
            unsupported("unsupported generic MemberRef call in string edit");
        }

        // MethodSpec (0x2B) generic method calls.
        if (operand >> 24 == 43) {
            check(row && row <= t.count(43) && op == 0x28, "invalid MethodSpec call in string edit");
            const auto coded = t.get(43, row, 0);
            check(!(coded & 1u) && (coded >> 1) && (coded >> 1) <= t.count(6), "expected local MethodDef in MethodSpec");
            const auto def_tok = 0x06000000u | (coded >> 1);
            const auto inst = blob(core, 43, row, 1);
            const auto try_spec = [&](Role target, const std::vector<uint16_t>& expected_inst) -> bool {
                return find(target).token == def_tok && signature_matches(inst, expected_inst);
            };
            if (caller == CopyTo) {
                if (try_spec(ThrowIfNegativeInt, {10, 1, 8})) return ThrowIfNegativeInt;
                if (try_spec(ThrowIfGreaterInt, {10, 1, 8})) return ThrowIfGreaterInt;
                if (try_spec(ArrayDataChar, {10, 1, 3})) return ArrayDataChar;
                if (try_spec(UnsafeAddCharInt, {10, 1, 3})) return UnsafeAddCharInt;
                if (try_spec(BufferMoveChar, {10, 1, 3})) return BufferMoveChar;
            } else if (caller == Insert) {
                if (try_spec(ThrowIfGreaterUInt, {10, 1, 9})) return ThrowIfGreaterUInt;
                if (try_spec(UnsafeAddCharInt, {10, 1, 3})) return UnsafeAddCharInt;
                if (try_spec(BufferMoveChar, {10, 1, 3})) return BufferMoveChar;
            } else if (caller == ReplaceChar) {
                if (try_spec(BufferMoveChar, {10, 1, 3})) return BufferMoveChar;
                if (try_spec(UnsafeAddU16Nuint, {10, 1, 7})) return UnsafeAddU16Nuint;
                if (try_spec(ReplaceValueU16, {10, 1, 7})) return ReplaceValueU16;
            } else if (caller == ReplaceString) {
                if (try_spec(UnsafeAddCharInt, {10, 1, 3})) return UnsafeAddCharInt;
            } else if (caller == StringChars) {
                if (try_spec(UnsafeAddCharNint, {10, 1, 3})) return UnsafeAddCharNint;
            } else if (caller == StringRawU16) {
                if (try_spec(UnsafeAsCharU16, {10, 2, 3, 7})) return UnsafeAsCharU16;
            } else if (caller == StringCopySpan) {
                if (try_spec(BufferMoveChar, {10, 1, 3})) return BufferMoveChar;
            } else if (caller == FastAllocate) {
                if (try_spec(TypeHandleOf, {10, 1, 14})) return TypeHandleOf;
            } else if (caller == BufferMoveChar) {
                if (try_spec(ContainsRefs, {10, 1, 30, 0})) return ContainsRefs;
                if (try_spec(UnsafeAsCharByte, {10, 2, 30, 0, 5})) return UnsafeAsCharByte;
            } else if (caller == BufferMoveInt) {
                if (try_spec(ContainsRefs, {10, 1, 30, 0})) return ContainsRefs;
                if (try_spec(UnsafeAsIntByte, {10, 2, 30, 0, 5})) return UnsafeAsIntByte;
            } else if (caller == ThrowIfNegativeInt) {
                if (try_spec(ThrowNegativeInt, {10, 1, 30, 0})) return ThrowNegativeInt;
            } else if (caller == ThrowIfGreaterInt) {
                if (try_spec(ThrowGreaterInt, {10, 1, 30, 0})) return ThrowGreaterInt;
            } else if (caller == ThrowIfGreaterUInt) {
                if (try_spec(ThrowGreaterUInt, {10, 1, 30, 0})) return ThrowGreaterUInt;
            } else if (caller == SpanIndexOfChar) {
                if (try_spec(UnsafeAsCharShort, {10, 2, 3, 6})) return UnsafeAsCharShort;
                if (try_spec(SpanIndexOfVal1, {10, 1, 6})) return SpanIndexOfVal1;
            } else if (caller == SpanNonPackedIndexOfChar) {
                if (try_spec(UnsafeAsCharShort, {10, 2, 3, 6})) return UnsafeAsCharShort;
                if (try_spec(SpanNonPackedVal, {10, 2, 6, 21, 17, DontNegateType, 1, 6})) return SpanNonPackedVal;
            } else if (caller == SpanIndexOfVal1) {
                if (try_spec(SpanIndexOfVal2, {10, 2, 30, 0, 21, 17, DontNegateType, 1, 30, 0}))
                    return SpanIndexOfVal2;
            } else if (caller == SpanIndexOfVal2) {
                if (try_spec(SpanNonPackedVal, {10, 2, 30, 0, 30, 1})) return SpanNonPackedVal;
            } else if (caller == SpanNonPackedVal) {
                if (try_spec(UnsafeAddShortNuint, {10, 1, 30, 0})) return UnsafeAddShortNuint;
            } else if (caller == ReplaceValueU16) {
                if (try_spec(UnsafeAddU16Nuint, {10, 1, 30, 0})) return UnsafeAddU16Nuint;
            } else if (caller == SpanIndexOfChars) {
                if (try_spec(UnsafeAddCharInt, {10, 1, 3})) return UnsafeAddCharInt;
                if (try_spec(UnsafeAddCharNint, {10, 1, 3})) return UnsafeAddCharNint;
                if (try_spec(UnsafeAsCharByte, {10, 2, 3, 5})) return UnsafeAsCharByte;
            } else if (caller == MemExtAsSpan2 || caller == MemExtAsSpan3) {
                if (try_spec(UnsafeAddCharNint, {10, 1, 3})) return UnsafeAddCharNint;
            } else if (caller == SpanIntPtrCtor || caller == RoBytePtrCtor ||
                       caller == VlbGrow || caller == VlbDispose) {
                if (try_spec(ContainsRefs, {10, 1, 19, 0})) return ContainsRefs;
            } else if (caller == SpanIntArrCtor) {
                if (try_spec(ArrayDataInt, {10, 1, 19, 0})) return ArrayDataInt;
            } else if (caller == SpanIntItem || caller == SpanIntSlice2 || caller == RoIntItem) {
                if (try_spec(UnsafeAddIntNint, {10, 1, 19, 0})) return UnsafeAddIntNint;
            } else if (caller == RoByteItem) {
                if (try_spec(UnsafeAddByteNint, {10, 1, 19, 0})) return UnsafeAddByteNint;
            } else if (caller == SpanCharSlice1) {
                if (try_spec(UnsafeAddCharNint, {10, 1, 19, 0})) return UnsafeAddCharNint;
            } else if (caller == SpanIntCopyTo) {
                if (try_spec(BufferMoveInt, {10, 1, 19, 0})) return BufferMoveInt;
            } else if (caller == RoCharCopyTo) {
                if (try_spec(BufferMoveChar, {10, 1, 19, 0})) return BufferMoveChar;
            } else if (caller == SharedRent) {
                if (try_spec(UnsafeAsObjIntArray, {10, 1, 29, 19, 0})) return UnsafeAsObjIntArray;
                if (try_spec(ThrowIfNegativeInt, {10, 1, 8})) return ThrowIfNegativeInt;
                if (try_spec(GcAllocUninit, {10, 1, 19, 0})) return GcAllocUninit;
                if (try_spec(ArrayEmpty, {10, 1, 19, 0})) return ArrayEmpty;
            } else if (caller == GcAllocUninit) {
                if (try_spec(ContainsRefs, {10, 1, 30, 0})) return ContainsRefs;
                if (try_spec(GcAllocWorker, {10, 1, 30, 0})) return GcAllocWorker;
            } else if (caller == GcAllocWorker) {
                if (try_spec(StackHandleCreate, {10, 1, 29, 30, 0})) return StackHandleCreate;
            } else if (caller == StackHandleCreate) {
                if (try_spec(UnsafeAsPtr, {10, 1, 30, 0})) return UnsafeAsPtr;
            }
            unsupported("unsupported MethodSpec call in string edit");
        }

        // Direct MethodDef (0x06) calls.
        check(operand >> 24 == 6, "expected local MethodDef in string edit");
        const auto match_def = [&](Role target, uint32_t expected_op, Role dispatch = Count) -> Role {
            if (op == expected_op && find(target).token == operand)
                return dispatch == Count ? target : dispatch;
            return Count;
        };
        const auto try_list = [&](std::initializer_list<std::tuple<Role, uint32_t, Role>> items) -> Role {
            for (const auto& item : items) {
                const auto hit = match_def(std::get<0>(item), std::get<1>(item), std::get<2>(item));
                if (hit != Count) return hit;
            }
            unsupported("unsupported MethodDef call in string edit");
        };

        switch (caller) {
        case CopyTo:
            return try_list({{ThrowIfNull, 0x28, Count}, {StringLength, 0x28, Count}});
        case Insert:
            return try_list({{ThrowIfNull, 0x28, Count}, {StringLength, 0x28, Count},
                             {StringLength, 0x6f, Count}, {FastAllocate, 0x28, Count}});
        case ReplaceChar:
            return try_list({{StringIndexOfChar, 0x28, Count}, {StringLength, 0x28, Count},
                             {FastAllocate, 0x28, Count}, {StringRawU16, 0x28, Count},
                             {StringRawU16, 0x6f, Count}, {Vec512Accel, 0x28, Count},
                             {Vec256Accel, 0x28, Count}, {Vec128Accel, 0x28, Count}});
        case ReplaceString:
            return try_list({{ThrowIfNullOrEmpty, 0x28, Count}, {StringLength, 0x28, Count},
                             {StringLength, 0x6f, Count}, {StringChars, 0x6f, Count},
                             {ReplaceChar, 0x28, Count}, {PackedSupported, 0x28, Count},
                             {SpanNonPackedIndexOfChar, 0x28, Count}, {SpanIndexOfChars, 0x28, Count},
                             {ReplaceHelper, 0x28, Count}});
        case ReplaceHelper:
            return try_list({{StringLength, 0x28, Count}, {StringLength, 0x6f, Count},
                             {ThrowOomTooLong, 0x28, Count}, {FastAllocate, 0x28, Count},
                             {MemExtAsSpan3, 0x28, Count}, {MemExtAsSpan2, 0x28, Count},
                             {StringCopySpan, 0x6f, Count}});
        case StringChars:
            return try_list({{ThrowIndexRange, 0x28, Count}});
        case StringEmptyTest:
            return try_list({{StringLength, 0x6f, Count}});
        case StringCopySpan:
            return try_list({{StringLength, 0x28, Count}, {ThrowDestShort, 0x28, Count}});
        case StringIndexOfChar:
            return try_list({{StringLength, 0x28, Count}, {SpanIndexOfChar, 0x28, Count}});
        case FastAllocate:
            return try_list({{TypeHandleAsTable, 0x28, Count}, {FastAllocateNative, 0x28, Count}});
        case TypeHandleOf:
            return try_list({{FromHandle, 0x28, Count}, {VirtualTypeHandle, 0x6f, RuntimeTypeHandleGet},
                             {RuntimeHandleToPtr, 0x28, Count}, {TypeHandleCtor, 0x73, Count}});
        case RuntimeTypeHandleGet:
            return try_list({{RuntimeHandleCtor, 0x73, Count}});
        case RuntimeHandleToPtr:
            return try_list({{RuntimeHandleValue, 0x28, Count}});
        case BufferMoveChar: case BufferMoveInt:
            return try_list({{SpanHelpersMove, 0x28, Count}, {BulkMoveBarrier, 0x28, Count}});
        case ThrowIfNull:
            return try_list({{ThrowNull, 0x28, Count}});
        case ThrowNull:
            return try_list({{NullCtor, 0x73, Count}});
        case ThrowIfNullOrEmpty:
            return try_list({{StringEmptyTest, 0x28, Count}, {ThrowNullOrEmpty, 0x28, Count}});
        case ThrowNullOrEmpty:
            return try_list({{ThrowIfNull, 0x28, Count}, {SrEmptyString, 0x28, Count}, {ArgCtor, 0x73, Count}});
        case ThrowNegativeInt:
            return try_list({{SrMustNonNeg, 0x28, Count}, {SrFormat3, 0x28, Count}, {RangeActualCtor, 0x73, Count}});
        case ThrowGreaterInt: case ThrowGreaterUInt:
            return try_list({{SrMustLessEq, 0x28, Count}, {SrFormat4, 0x28, Count}, {RangeActualCtor, 0x73, Count}});
        case ThrowOomTooLong:
            return try_list({{SrStringTooLong, 0x28, Count}, {OomCtor, 0x73, Count}});
        case ThrowDestShort:
            return try_list({{SrDestTooShort, 0x28, Count}, {ArgCtor, 0x73, Count}});
        case ThrowIndexRange:
            return try_list({{IndexCtor, 0x73, Count}});
        case ThrowRangeDefault:
            return try_list({{RangeDefaultCtor, 0x73, Count}});
        case ThrowRangeArg:
            return try_list({{GetArgName, 0x28, Count}, {RangeNamedCtor, 0x73, Count}});
        case SrEmptyString: case SrMustNonNeg: case SrMustLessEq:
        case SrStringTooLong: case SrDestTooShort: case SrNotFromPool:
            return try_list({{SrGetResource, 0x28, Count}});
        case PackedSupported:
            return try_list({{Sse2Supported, 0x28, Count}});
        case SpanIndexOfVal2:
            return try_list({{PackedSupported, 0x28, Count}});
        case SpanNonPackedVal: case ReplaceValueU16:
            return try_list({{Vec128Accel, 0x28, Count}});
        case SpanIndexOfChars:
            return try_list({{SpanIndexOfChar, 0x28, Count}, {Vec128Accel, 0x28, Count},
                             {SpanNonPackedIndexOfChar, 0x28, Count}, {SpanSequenceEqual, 0x28, Count}});
        case MemExtAsSpan2: case MemExtAsSpan3:
            return try_list({{ThrowRangeArg, 0x28, Count}, {StringLength, 0x6f, Count},
                             {StringRaw, 0x6f, Count}});
        case SpanIntPtrCtor: case RoBytePtrCtor:
            return try_list({{FromHandle, 0x28, Count}, {ThrowPtrType, 0x28, Count},
                             {ThrowRangeDefault, 0x28, Count}});
        case SpanIntArrCtor:
            return try_list({{FromHandle, 0x28, Count}, {TypeIsValue, 0x28, Count},
                             {ObjGetType, 0x6f, Count}, {TypeNeq, 0x28, Count},
                             {ThrowMismatch, 0x28, Count}});
        case SpanIntItem: case RoIntItem: case RoByteItem:
            return try_list({{ThrowIndexRange, 0x28, Count}});
        case SpanIntCopyTo: case RoCharCopyTo:
            return try_list({{ThrowDestShort, 0x28, Count}});
        case SpanIntSlice2: case SpanCharSlice1:
            return try_list({{ThrowRangeDefault, 0x28, Count}});
        case VlbGrow:
            return try_list({{MathMax, 0x28, Count}});
        case SharedRent:
            return try_list({{SelectBucket, 0x28, Count}, {EventIsEnabled, 0x6f, Count},
                             {ObjHashCode, 0x6f, Count}, {EvRented, 0x6f, Count},
                             {EvAllocated, 0x6f, Count}, {PartTryPop, 0x6f, Count},
                             {MaxBucketSize, 0x28, Count}});
        case SharedReturn:
            return try_list({{ThrowNullArg, 0x28, Count}, {SelectBucket, 0x28, Count},
                             {ArrayClear, 0x28, Count}, {MaxBucketSize, 0x28, Count},
                             {SrNotFromPool, 0x28, Count}, {ArgCtor, 0x73, Count},
                             {TlsSlotCtor, 0x73, Count}, {PartTryPush, 0x6f, Count},
                             {EventIsEnabled, 0x6f, Count}, {ObjHashCode, 0x6f, Count},
                             {EvReturned, 0x6f, Count}, {EvDropped, 0x6f, Count}});
        case SelectBucket:
            return try_list({{Log2, 0x28, Count}});
        case Log2:
            return try_list({{LzcntSupported, 0x28, Count}, {X86BaseSupported, 0x28, Count},
                             {Log2Fallback, 0x28, Count}});
        case Log2Fallback:
            return try_list({{Log2DeBruijn, 0x28, Count}});
        case GcAllocWorker:
            return try_list({{FromHandle, 0x28, Count}, {VirtualTypeHandle, 0x6f, RuntimeTypeHandleGet},
                             {RuntimeHandleToPtr, 0x28, Count}, {GcAllocNewArray, 0x28, Count}});
        case StackHandleCreate:
            return try_list({{StackHandleCtor, 0x73, Count}});
        case TypeIsValue:
            return try_list({{TypeIsValueImpl, 0x6f, RuntimeIsValueImpl}});
        case RuntimeIsValueImpl:
            return try_list({{RuntimeNativeHandle, 0x28, Count}, {TypeHandleIsDesc, 0x28, Count},
                             {FromHandle, 0x28, Count}, {TypeSubclass, 0x6f, Count},
                             {TypeHandleAsTable, 0x28, Count}, {MethodTableIsValue, 0x28, Count},
                             {GcKeepAlive, 0x28, Count}});
        case RuntimeNativeHandle:
            return try_list({{TypeHandleCtor, 0x73, Count}});
        default:
            unsupported("unexpected call site in string edit");
        }
    }

    Field resolve_field(Role caller, const Instruction& ins) {
        const auto op = ins.op;
        const auto tok = ins.operand;
        const auto row = tok & mask;

        if (tok >> 24 == 10) {
            check(row && row <= t.count(10), "invalid field MemberRef");
            const auto name = t.string(t.get(10, row, 1));
            const auto sig = blob(core, 10, row, 2);
            const auto parent = t.get(10, row, 0);
            check((parent & 7u) == 4 && (parent >> 3) && (parent >> 3) <= t.count(27), "expected generic field parent");
            const auto ts = blob(core, 27, parent >> 3, 0);
            const auto is_span = [&](Scope s, const std::vector<uint16_t>& ta) {
                std::vector<uint16_t> sp{21, 17, s, 1};
                sp.insert(sp.end(), ta.begin(), ta.end());
                return signature_matches(ts, sp);
            };
            const auto is_cls = [&](Scope s, const std::vector<uint16_t>& ta) {
                std::vector<uint16_t> sp{21, 18, s, 1};
                sp.insert(sp.end(), ta.begin(), ta.end());
                return signature_matches(ts, sp);
            };
            if (is_span(SpanType, {19, 0}) || is_span(SpanType, {3})) {
                if (name == "_reference" && sig == Bytes{6, 16, 19, 0}) return SpanRefField;
                if (name == "_length" && sig == Bytes{6, 8}) return SpanLenField;
            }
            if (is_span(ReadOnlySpanType, {19, 0})) {
                if (name == "_reference" && sig == Bytes{6, 16, 19, 0}) return RoSpanRefField;
                if (name == "_length" && sig == Bytes{6, 8}) return RoSpanLenField;
            }
            if (is_span(ValueListType, {19, 0})) {
                if (name == "_span" && signature_matches(sig, {6, 21, 17, SpanType, 1, 19, 0})) return VlbSpanField;
                if (name == "_arrayFromPool" && sig == Bytes{6, 29, 19, 0}) return VlbPoolField;
                if (name == "_pos" && sig == Bytes{6, 8}) return VlbPosField;
            }
            if (caller == ComparerDefault && op == 0x7e && is_cls(EqualityComparerType, {19, 0}) &&
                name == "<Default>k__BackingField" &&
                signature_matches(sig, {6, 21, 18, EqualityComparerType, 1, 19, 0}))
                return ComparerDefaultField;
            if (caller == PoolShared && op == 0x7e && is_cls(ArrayPoolType, {19, 0}) &&
                name == "s_shared" &&
                signature_matches(sig, {6, 21, 18, SharedPoolType, 1, 19, 0}))
                return PoolSharedField;
            if ((caller == SharedRent || caller == SharedReturn) && is_cls(SharedPoolType, {19, 0})) {
                if (op == 0x7e && name == "t_tlsBuckets" && signature_matches(sig, {6, 29, 17, TlsArrayType}))
                    return SharedTlsField;
                if (op == 0x7b && name == "_buckets" && signature_matches(sig, {6, 29, 18, PartitionsType}))
                    return SharedBucketsField;
            }
            unsupported("unsupported generic field in string edit");
        }

        check(tok >> 24 == 4 && row && row <= t.count(4), "expected local FieldDef in string edit");
        const auto found = core.owners.find(tok);
        check(found != core.owners.end(), "unowned FieldDef in string edit");
        const auto fld_owner = found->second;
        const auto name = t.string(t.get(4, row, 1));
        const auto flags = t.get(4, row, 0);
        const auto sig = blob(core, 4, row, 2);

        if (fld_owner == owner(StringType)) {
            if (op == 0x7b && name == "_stringLength" && flags == 0xa1 && sig == Bytes{6, 8})
                return StringLengthField;
            if (op == 0x7c && name == "_firstChar" && flags == 0x81 && sig == Bytes{6, 3})
                return StringFirstChar;
            if (op == 0x7e && name == "Empty" && flags == 0x36 && sig == Bytes{6, 14})
                return StringEmpty;
        } else if (fld_owner == owner(RuntimeTypeHandleType)) {
            if ((op == 0x7b || op == 0x7d) && name == "m_type" && flags == 3 &&
                signature_matches(sig, {6, 18, RuntimeType}))
                return RuntimeHandleTypeField;
        } else if (fld_owner == owner(RuntimeType)) {
            if (op == 0x7b && name == "m_handle" && flags == 3 && sig == Bytes{6, 24})
                return RuntimeTypeHandleField;
        } else if (fld_owner == owner(TypeHandleType)) {
            if ((op == 0x7b || op == 0x7d) && name == "m_asTAddr" && flags == 0x21 && sig == Bytes{6, 15, 1})
                return TypeHandleAddrField;
        } else if (fld_owner == owner(MethodTableType)) {
            if (op == 0x7b && name == "Flags" && flags == 1 && sig == Bytes{6, 9})
                return MethodTableFlagsField;
        } else if (fld_owner == owner(StackHandleType)) {
            if (op == 0x7d && name == "_ptr" && flags == 1 && sig == Bytes{6, 15, 1})
                return StackHandlePtrField;
        } else if (fld_owner == owner(TlsArrayType)) {
            if ((op == 0x7b || op == 0x7d) && name == "Array" && flags == 6 &&
                signature_matches(sig, {6, 18, ArrayType}))
                return TlsSlotArrayField;
            if (op == 0x7d && name == "MillisecondsTimeStamp" && flags == 6 && sig == Bytes{6, 8})
                return TlsSlotStampField;
        } else if (fld_owner == owner(PoolEventType)) {
            if (op == 0x7e && name == "Log" && flags == 0x33 && signature_matches(sig, {6, 18, PoolEventType}))
                return EventLogField;
        } else if (fld_owner == owner(EventSourceType)) {
            if (op == 0x7b && name == "m_eventSourceEnabled" && flags == 1 && sig == Bytes{6, 2})
                return EventEnabledField;
        } else if (caller == Log2DeBruijn && op == 0x7f && fld_owner == owner(PrivateImplType) &&
                   (flags & 0x110u) == 0x110u) {
            if (plan.log2_debruijn.empty()) {
                plan.log2_debruijn = metadata::read_core_byte_data(core.pe, t, tok, 32);
                plan.bytes += plan.log2_debruijn.size();
            }
            return Log2DeBruijnField;
        }
        unsupported("unsupported FieldDef in string edit");
    }

    bool is_provably_zero_call(Role callee) const {
        return is_zero_intrinsic(callee) || callee == PackedSupported || callee == ContainsRefs;
    }

    void prepare(Role role) {
        if (plan.active[role]) return;
        plan.active[role] = 1;
        const auto& m = find(role);
        if (!managed(role)) return;

        auto& body = plan.bodies[role];
        check(!m.has_sections && m.il_size && m.il_size <= 4096 && m.max_stack <= 16 &&
              m.local_count <= 40 && m.parameter_count <= 5, "unsupported CoreLib string edit body");
        decode(core, body.fn);
        plan.bytes += m.il_size;
        const auto& code = body.fn.code;
        body.edges.resize(code.size());
        body.reachable.assign(code.size(), 0);

        // Verify PackedSpanHelpers.get_PackedIndexOfIsSupported is exactly `call Sse2.get_IsSupported; ret`.
        if (role == PackedSupported) {
            check(code.size() == 2 && code[0].op == 0x28 && code[1].op == 0x2a,
                  "invalid PackedIndexOfIsSupported body");
        }

        // First collect all branch targets so we know no external branch jumps
        // straight onto a dead-arm guard instruction.
        std::vector<uint8_t> jumped(code.size(), 0);
        for (size_t i = 0; i < code.size(); ++i) {
            const auto op = code[i].op;
            if (op == 0x45) {
                for (const auto tgt : code[i].targets) {
                    check(tgt < code.size(), "invalid switch target");
                    jumped[tgt] = 1;
                }
            } else if ((op >= 0x2b && op <= 0x44)) {
                check(code[i].target < code.size(), "invalid branch target");
                jumped[code[i].target] = 1;
            }
        }

        // BFS from PC 0, pruning only statically proven zero-intrinsic /
        // IsReferenceOrContainsReferences dead branches.
        std::vector<size_t> worklist;
        const auto mark = [&](size_t pc) {
            check(pc < code.size(), "invalid string edit PC");
            if (!body.reachable[pc]) {
                body.reachable[pc] = 1;
                worklist.push_back(pc);
            }
        };
        mark(0);

        std::vector<Role> children;
        while (!worklist.empty()) {
            const auto pc = worklist.back();
            worklist.pop_back();
            const auto& ins = code[pc];
            auto& edge = body.edges[pc];
            const auto op = ins.op;

            if (op == 0x28 || op == 0x6f || op == 0x73) {
                const auto callee = resolve_call(role, ins);
                edge.target = callee;
                children.push_back(callee);
                if (is_provably_zero_call(callee) && pc + 1 < code.size() && !jumped[pc + 1]) {
                    const auto next_op = code[pc + 1].op;
                    if (next_op == 0x2c || next_op == 0x39) {
                        // brfalse after constant 0 ALWAYS jumps to target.
                        body.reachable[pc + 1] = 1;
                        mark(code[pc + 1].target);
                        continue;
                    }
                    if (next_op == 0x2d || next_op == 0x3a) {
                        // brtrue after constant 0 ALWAYS falls through to pc + 2.
                        body.reachable[pc + 1] = 1;
                        mark(pc + 2);
                        continue;
                    }
                }
                mark(pc + 1);
                continue;
            }
            if (op == 0x7b || op == 0x7c || op == 0x7d || op == 0x7e || op == 0x7f) {
                edge.field = resolve_field(role, ins);
                mark(pc + 1);
                continue;
            }
            if (op == 0x72) {
                edge.literal = metadata::UserStringHeap(core.pe).read_with_control_flags(
                    ins.operand, m.il_offset + ins.il + 1, 256);
                plan.bytes += edge.literal.size() * 2;
                mark(pc + 1);
                continue;
            }
            if (op == 0x2a || op == 0x7a) continue;
            if (op == 0x2b || op == 0x38) {
                mark(ins.target);
                continue;
            }
            if (op == 0x45) {
                for (const auto tgt : ins.targets) mark(tgt);
                mark(pc + 1);
                continue;
            }
            if (op >= 0x2c && op <= 0x44) {
                mark(ins.target);
                mark(pc + 1);
                continue;
            }
            mark(pc + 1);
        }

        // Validate every reachable type/token operand.
        for (size_t pc = 0; pc < code.size(); ++pc) {
            if (!body.reachable[pc]) continue;
            const auto& ins = code[pc];
            const auto op = ins.op;
            if (op == 0xd0) {
                // ldtoken
                const auto tok = ins.operand;
                if (role == TypeHandleOf) {
                    check(method_var(tok, 0), "expected !!0 token in TypeHandleOf");
                    body.edges[pc].token = plan.string_type_token;
                } else if (role == GcAllocWorker) {
                    check(tok >> 24 == 27 && (tok & mask) && (tok & mask) <= t.count(27) &&
                          blob(core, 27, tok & mask, 0) == Bytes{29, 30, 0},
                          "expected !!0[] token in AllocateNewArrayWorker");
                    body.edges[pc].token = 12;
                } else if (role == SpanIntArrCtor) {
                    if (type_var(tok, 0)) body.edges[pc].token = 4;  // Int32
                    else {
                        check(tok >> 24 == 27 && (tok & mask) && (tok & mask) <= t.count(27) &&
                              blob(core, 27, tok & mask, 0) == Bytes{29, 19, 0},
                              "expected !0[] token in Span(T[])");
                        body.edges[pc].token = 12;
                    }
                } else if (role == RuntimeIsValueImpl) {
                    check(tok == plan.value_type_token, "expected System.ValueType token");
                    body.edges[pc].token = 16;
                } else {
                    unsupported("unexpected ldtoken in string edit");
                }
            } else if (op == 0x8c) {
                // box
                if (role == ThrowNegativeInt || role == ThrowGreaterInt || role == ThrowGreaterUInt)
                    check(method_var(ins.operand, 0), "expected !!0 box in throw helper");
                else if (role == GenericComparerEquals)
                    check(type_var(ins.operand, 0), "expected !0 box in GenericEqualityComparer");
                else unsupported("unexpected box in string edit");
            } else if (op == 0x71 || op == 0x81) {
                // ldobj / stobj
                if (role == SpanNonPackedVal || role == ReplaceValueU16)
                    check(method_var(ins.operand, 0), "expected !!0 ldobj/stobj");
                else if (role == VlbAppend || role == VlbAddResize)
                    check(type_var(ins.operand, 0), "expected !0 stobj in ValueListBuilder");
                else if (role == SharedReturn)
                    check(ins.operand == plan.tls_array_type_token, "expected TlsArray stobj");
                else unsupported("unexpected ldobj/stobj in string edit");
            } else if (op == 0x8d) {
                // newarr
                check(role == GcAllocUninit && method_var(ins.operand, 0), "unexpected newarr in string edit");
            } else if (op == 0x8f) {
                // ldelema
                check((role == SharedRent || role == SharedReturn) &&
                      ins.operand == plan.tls_array_type_token, "unexpected ldelema in string edit");
            } else if (op == 0xfe1c) {
                // sizeof
                check((role == BufferMoveChar || role == BufferMoveInt || role == GcAllocUninit) &&
                      method_var(ins.operand, 0), "unexpected sizeof in string edit");
            } else if (op == 0xfe15) {
                // initobj
                const auto tok = ins.operand;
                check(tok >> 24 == 27 && (tok & mask) && (tok & mask) <= t.count(27), "expected TypeSpec in initobj");
                const auto raw = blob(core, 27, tok & mask, 0);
                if (role == MemExtAsSpan2 || role == MemExtAsSpan3)
                    check(signature_matches(raw, {21, 17, ReadOnlySpanType, 1, 3}), "expected ReadOnlySpan<char> initobj");
                else if (role == SpanIntArrCtor)
                    check(signature_matches(raw, {21, 17, SpanType, 1, 19, 0}), "expected Span<!0> initobj");
                else unsupported("unexpected initobj in string edit");
            }
        }

        for (const auto child : children) prepare(child);
    }

    void build(uint32_t declaration) {
        types();
        for (const auto candidate : {CopyTo, Insert, ReplaceChar, ReplaceString}) {
            if (find(candidate).token == declaration) {
                plan.root = candidate;
                break;
            }
        }
        check(plan.root != Count, "invalid string edit root declaration");
        prepare(plan.root);
    }
};
