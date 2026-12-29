// Included by managed_calls.cpp after set_interface_bind.inc.
namespace {
namespace hash_set_binding {

using HS = typed::LinkedHashSet;
using Pattern = std::vector<uint32_t>;
constexpr uint32_t mask = 0x00ffffffu;
constexpr std::string_view collections_identity =
    "System.Collections, Version=10.0.0.0, Culture=neutral, PublicKeyToken=b03f5f7f11d50a3a, Flags=0";

void require(bool ok, const char* reason) {
    if (!ok) throw ParseError{5, 0, reason};
}

struct Binder {
    const Module& core;
    const metadata::Tables& tables;
    HS& graph;

    uint32_t hs = 0, entry = 0, iter = 0;
    uint32_t object = 0, value_type = 0, integer = 0, str = 0, array = 0;
    uint32_t type = 0, handle = 0, runtime_type = 0, native = 0, mtable = 0, gc = 0;
    uint32_t helpers = 0, bit_helper = 0, unsafe = 0, rt_helpers = 0, bit_ops = 0, math = 0;
    uint32_t eq_cmp = 0, gen_eq = 0, ieq_cmp = 0, iequatable = 0, icoll = 0, ienum = 0, ienumerator = 0;
    uint32_t non_gen_enum = 0, disposable = 0;
    uint32_t span = 0, ro_span = 0, vt2 = 0, in_attr = 0;
    uint32_t str_cmp = 0, non_rand = 0, internal_str = 0, rand_cmp = 0;
    uint32_t throw_helper = 0, sr = 0, exc_arg = 0, exc_res = 0;
    uint32_t arg_null_exc = 0, arg_oor_exc = 0, arg_exc = 0, invalid_op_exc = 0;
    uint32_t rt_field_handle = 0, priv_impl = 0;
    uint32_t icomparable = 0, inumber_base = 0;

    std::map<uint32_t, HS::Target> by_def{};

    bool match_blob(metadata::FileRange blob, const Pattern& expected) const {
        size_t pos = blob.offset;
        const size_t end = blob.offset + blob.size;
        const auto& bytes = core.image.bytes;
        if (end > bytes.size()) return false;
        for (const auto item : expected) {
            if (pos >= end) return false;
            if (item >= 0x02000000u) {
                const uint8_t b0 = bytes[pos++];
                uint32_t encoded = 0;
                if ((b0 & 0x80u) == 0) {
                    encoded = b0;
                } else if ((b0 & 0xc0u) == 0x80u) {
                    if (pos >= end) return false;
                    encoded = ((b0 & 0x3fu) << 8) | bytes[pos++];
                } else if ((b0 & 0xe0u) == 0xc0u) {
                    if (pos + 3 > end) return false;
                    encoded = ((b0 & 0x1fu) << 24) | (uint32_t{bytes[pos]} << 16) |
                              (uint32_t{bytes[pos + 1]} << 8) | bytes[pos + 2];
                    pos += 3;
                } else {
                    return false;
                }
                if ((encoded & 3u) != 0 || (0x02000000u | (encoded >> 2)) != item) return false;
            } else {
                if (bytes[pos++] != static_cast<uint8_t>(item)) return false;
            }
        }
        return pos == end;
    }

    bool match_spec(uint32_t rid, const Pattern& expected) const {
        return rid && rid <= tables.count(27) && match_blob(tables.blob(tables.get(27, rid, 0)), expected);
    }

    Pattern hs_type() const { return {0x15, 0x12, hs, 1, 0x13, 0}; }
    Pattern entry_type() const { return {0x15, 0x11, entry, 1, 0x13, 0}; }
    Pattern entry_array_type() const { return {0x1d, 0x15, 0x11, entry, 1, 0x13, 0}; }
    Pattern iter_type() const { return {0x15, 0x11, iter, 1, 0x13, 0}; }
    Pattern ieq_type() const { return {0x15, 0x12, ieq_cmp, 1, 0x13, 0}; }
    Pattern ieq_str_type() const { return {0x15, 0x12, ieq_cmp, 1, 0x0e}; }
    Pattern eq_type() const { return {0x15, 0x12, eq_cmp, 1, 0x13, 0}; }
    Pattern eq_str_type() const { return {0x15, 0x12, eq_cmp, 1, 0x0e}; }
    Pattern ienum_type() const { return {0x15, 0x12, ienum, 1, 0x13, 0}; }
    Pattern icoll_type() const { return {0x15, 0x12, icoll, 1, 0x13, 0}; }
    Pattern ienumerator_type() const { return {0x15, 0x12, ienumerator, 1, 0x13, 0}; }
    Pattern iequatable_type() const { return {0x15, 0x12, iequatable, 1, 0x13, 0}; }
    Pattern span_int_type() const { return {0x15, 0x11, span, 1, 8}; }
    Pattern ro_span_int_type() const { return {0x15, 0x11, ro_span, 1, 8}; }
    Pattern vt2_int_type() const { return {0x15, 0x11, vt2, 2, 8, 8}; }

    static Pattern concat(std::initializer_list<Pattern> parts) {
        Pattern out;
        for (const auto& p : parts) out.insert(out.end(), p.begin(), p.end());
        return out;
    }

    uint32_t find_field(uint32_t owner, std::string_view name, const Pattern& sig, uint32_t flags) const {
        const auto row = owner & mask;
        const auto end = row == tables.count(2) ? tables.count(4) + 1 : tables.get(2, row + 1, 4);
        uint32_t found = 0;
        for (auto i = tables.get(2, row, 4); i < end; ++i) {
            if (tables.string(tables.get(4, i, 1)) != name) continue;
            require(!found && tables.get(4, i, 0) == flags && match_blob(tables.blob(tables.get(4, i, 2)), sig),
                    "invalid HashSet CoreLib field");
            found = 0x04000000u | i;
        }
        require(found != 0, "missing HashSet CoreLib field");
        return found;
    }

    const Method& find_method(uint32_t owner, std::string_view name, const Pattern& sig,
                              uint16_t flags, uint16_t impl = 0) const {
        const auto row = owner & mask;
        const auto end = row == tables.count(2) ? tables.count(6) + 1 : tables.get(2, row + 1, 5);
        const Method* found = nullptr;
        for (auto i = tables.get(2, row, 5); i < end; ++i) {
            if (tables.string(tables.get(6, i, 3)) != name) continue;
            if (!match_blob(tables.blob(tables.get(6, i, 4)), sig)) continue;
            const auto& m = core.image.methods.at(i - 1);
            require(!found && m.token == (0x06000000u | i) && m.flags == flags &&
                    (m.impl_flags == impl || (impl == 0 && (m.impl_flags & ~0x0108u) == 0)) &&
                    core.view().owners.at(m.token) == owner,
                    "invalid or ambiguous HashSet CoreLib method");
            found = &m;
        }
        require(found != nullptr, "missing HashSet CoreLib method");
        return *found;
    }

    void reg(HS::Target id, const Method& m, uint32_t params, bool returns, bool ctor = false) {
        auto& body = graph.bodies[id];
        require(!body.fn.method, "duplicate HashSet target registration");
        body.fn.owner = core.view().owners.at(m.token);
        body.fn.origin = &core.image;
        body.fn.method = &m;
        body.param_count = params;
        body.returns = returns;
        body.is_ctor = ctor;
        by_def.emplace(m.token, id);
    }

    void reg_svc(HS::Target id, const Method& m, uint32_t params, bool returns, bool ctor = false) {
        require(id >= HS::FirstService, "expected HashSet service slot");
        reg(id, m, params, returns, ctor);
    }

    uint32_t resolve_member_in(uint32_t owner, std::string_view name, metadata::FileRange sig, bool is_field) const {
        const auto row = owner & mask;
        const auto tbl = is_field ? 4u : 6u;
        const auto col = is_field ? 4u : 5u;
        const auto end = row == tables.count(2) ? tables.count(tbl) + 1 : tables.get(2, row + 1, col);
        const auto* bytes = core.image.bytes.data();
        uint32_t found = 0;
        for (auto i = tables.get(2, row, col); i < end; ++i) {
            if (tables.string(tables.get(tbl, i, is_field ? 1 : 3)) != name) continue;
            const auto def = tables.blob(tables.get(tbl, i, is_field ? 2 : 4));
            if (def.size != sig.size ||
                !std::equal(bytes + sig.offset, bytes + sig.offset + sig.size, bytes + def.offset))
                continue;
            require(!found, "ambiguous HashSet MemberRef target");
            found = (tbl << 24) | i;
        }
        require(found != 0, "missing HashSet MemberRef target");
        return found;
    }

    HS::TypeTag classify_type(uint32_t token) const {
        if (token == integer) return HS::TagInt32;
        if (token == str) return HS::TagString;
        if (token == value_type) return HS::TagValueType;
        if (token == runtime_type) return HS::TagRuntimeType;
        if (token == non_rand) return HS::TagNonRandComparer;
        if (token == internal_str) return HS::TagInternalStringComparer;
        if ((token >> 24) != 27) return HS::TagNone;
        const auto rid = token & mask;
        if (match_spec(rid, {0x13, 0}) || match_spec(rid, {0x1e, 0})) return HS::TagT;
        if (match_spec(rid, hs_type())) return HS::TagHashSet;
        if (match_spec(rid, entry_type())) return HS::TagEntry;
        if (match_spec(rid, entry_array_type())) return HS::TagEntryArray;
        if (match_spec(rid, {0x1d, 8})) return HS::TagIntArray;
        if (match_spec(rid, icoll_type())) return HS::TagICollection;
        if (match_spec(rid, ieq_type()) || match_spec(rid, ieq_str_type())) return HS::TagIEqualityComparer;
        if (match_spec(rid, iter_type())) return HS::TagEnumerator;
        return HS::TagNone;
    }

    HS::Field resolve_field_op(uint32_t token, bool is_static) const {
        uint32_t def = token;
        if ((token >> 24) == 10) {
            const auto rid = token & mask;
            require(rid && rid <= tables.count(10), "invalid HashSet field MemberRef");
            const auto parent = tables.get(10, rid, 0);
            require((parent & 7u) == 4 && (parent >> 3) && (parent >> 3) <= tables.count(27),
                    "invalid HashSet field TypeSpec");
            const auto spec_rid = parent >> 3;
            uint32_t owner = 0;
            if (match_spec(spec_rid, hs_type())) owner = hs;
            else if (match_spec(spec_rid, entry_type())) owner = entry;
            else if (match_spec(spec_rid, iter_type())) owner = iter;
            else if (match_spec(spec_rid, vt2_int_type())) owner = vt2;
            else if (match_spec(spec_rid, eq_type()) || match_spec(spec_rid, eq_str_type())) owner = eq_cmp;
            require(owner != 0, "unsupported HashSet field owner TypeSpec");
            def = resolve_member_in(owner, tables.string(tables.get(10, rid, 1)),
                                    tables.blob(tables.get(10, rid, 2)), true);
        }
        require((def >> 24) == 4 && (def & mask) && (def & mask) <= tables.count(4), "invalid HashSet FieldDef");
        const auto owner = core.view().owners.at(def);
        const auto name = tables.string(tables.get(4, def & mask, 1));
        const auto attr = tables.get(4, def & mask, 0);
        require(((attr & 0x10u) != 0) == is_static, "HashSet static/instance field mismatch");
        if (owner == hs) {
            if (name == "_buckets") return HS::Buckets;
            if (name == "_entries") return HS::Entries;
            if (name == "_fastModMultiplier") return HS::FastModMultiplier;
            if (name == "_count") return HS::SetCount;
            if (name == "_freeList") return HS::FreeList;
            if (name == "_freeCount") return HS::FreeCount;
            if (name == "_version") return HS::SetVersion;
            if (name == "_comparer") return HS::ComparerField;
        } else if (owner == entry) {
            if (name == "HashCode") return HS::EntryHash;
            if (name == "Next") return HS::EntryNext;
            if (name == "Value") return HS::EntryValue;
        } else if (owner == iter) {
            if (name == "_hashSet") return HS::EnumSet;
            if (name == "_version") return HS::EnumVersion;
            if (name == "_index") return HS::EnumIndex;
            if (name == "_current") return HS::EnumCurrentField;
        } else if (owner == bit_helper && name == "_span") {
            return HS::BitSpan;
        } else if (owner == vt2) {
            if (name == "Item1") return HS::TupleItem1;
            if (name == "Item2") return HS::TupleItem2;
        } else if (owner == eq_cmp && name == "<Default>k__BackingField") {
            return HS::EqDefaultField;
        } else if (owner == non_rand) {
            if (name == "WrappedAroundDefaultComparer") return HS::NonRandWrappedDefault;
            if (name == "WrappedAroundStringComparerOrdinal") return HS::NonRandWrappedOrdinal;
            if (name == "WrappedAroundStringComparerOrdinalIgnoreCase") return HS::NonRandWrappedOrdinalIgnoreCase;
            if (name == "_underlyingComparer") return HS::NonRandUnderlyingField;
        } else if (owner == str && name == "_firstChar") {
            return HS::StringFirstChar;
        } else if (owner == handle && name == "m_type") {
            return HS::RuntimeClass;
        } else if (owner == runtime_type && name == "m_handle") {
            return HS::NativeHandle;
        } else if (owner == native && name == "m_asTAddr") {
            return HS::HandleAddress;
        } else if (owner == mtable && name == "Flags") {
            return HS::MethodTableFlags;
        }
        throw ParseError{5, 0, "unsupported HashSet field access"};
    }

    std::pair<HS::Target, uint8_t> resolve_call_op(HS::Target caller, const typed::Instruction& ins) const {
        uint32_t token = ins.operand;
        uint8_t flags = ins.constraint ? 1u : 0u;
        if ((token >> 24) == 43) {
            const auto rid = token & mask;
            require(rid && rid <= tables.count(43), "invalid HashSet MethodSpec");
            const auto raw = tables.get(43, rid, 0);
            require((raw & 1u) == 0, "unsupported HashSet MemberRef MethodSpec");
            const auto def = 0x06000000u | (raw >> 1);
            const auto spec_blob = tables.blob(tables.get(43, rid, 1));
            const auto found = by_def.find(def);
            require(found != by_def.end(), "unbound HashSet MethodSpec target");
            const auto target = found->second;
            if (target == HS::UnsafeNullRef) {
                require(match_blob(spec_blob, {0x0a, 1, 8}), "wrong Unsafe.NullRef<int> instantiation");
            } else if (target == HS::SvcUnsafeAsRef) {
                require(match_blob(spec_blob, {0x0a, 1, 0x1e, 0}), "wrong Unsafe.AsRef instantiation");
            } else if (target == HS::SvcCreateSpan) {
                require(match_blob(spec_blob, {0x0a, 1, 8}), "wrong CreateSpan<int> instantiation");
            } else if (target == HS::SvcIsRefOrContainsRef) {
                require(match_blob(spec_blob, {0x0a, 1, 0x13, 0}), "wrong IsReferenceOrContainsReferences<T>");
            } else if (target == HS::ThrowIfNegative || target == HS::ThrowIfLessThan) {
                require(match_blob(spec_blob, {0x0a, 1, 8}), "wrong ArgumentOutOfRangeException<int> guard");
            } else if (target == HS::ThrowNegative || target == HS::ThrowLess) {
                require(match_blob(spec_blob, {0x0a, 1, 0x1e, 0}), "wrong ArgumentOutOfRangeException<T> throw");
            } else {
                throw ParseError{5, 0, "unexpected HashSet MethodSpec target"};
            }
            return {target, flags};
        }
        if ((token >> 24) == 10) {
            const auto rid = token & mask;
            require(rid && rid <= tables.count(10), "invalid HashSet call MemberRef");
            const auto parent = tables.get(10, rid, 0);
            require((parent & 7u) == 4 && (parent >> 3) && (parent >> 3) <= tables.count(27),
                    "invalid HashSet call TypeSpec");
            const auto spec_rid = parent >> 3;
            const auto name = tables.string(tables.get(10, rid, 1));
            const auto sig = tables.blob(tables.get(10, rid, 2));
            if (match_spec(spec_rid, hs_type())) {
                const auto def = resolve_member_in(hs, name, sig, false);
                const auto it = by_def.find(def);
                require(it != by_def.end(), "unbound HashSet self call");
                return {it->second, flags};
            }
            if (match_spec(spec_rid, iter_type())) {
                const auto def = resolve_member_in(iter, name, sig, false);
                const auto it = by_def.find(def);
                require(it != by_def.end(), "unbound HashSet Enumerator call");
                return {it->second, flags};
            }
            if (match_spec(spec_rid, eq_type()) || match_spec(spec_rid, eq_str_type())) {
                if (match_spec(spec_rid, eq_str_type())) flags |= 2u;
                if (name == "get_Default") return {HS::EqDefault, flags};
                if (name == "Equals") return {HS::GenericEqEquals, flags};
                throw ParseError{5, 0, "unsupported EqualityComparer<T> call"};
            }
            if (match_spec(spec_rid, ieq_type())) {
                if (name == "Equals") return {HS::NonRandEquals, flags};
                if (name == "GetHashCode") return {HS::NonRandGetHashCode, flags};
                throw ParseError{5, 0, "unsupported IEqualityComparer<T> call"};
            }
            if (match_spec(spec_rid, iequatable_type()) && name == "Equals" && ins.constraint) {
                return {HS::IntEquals, flags};
            }
            if (match_spec(spec_rid, icoll_type()) && name == "get_Count") {
                return {HS::SvcSeqCount, flags};
            }
            if (match_spec(spec_rid, ienum_type()) && name == "GetEnumerator") {
                return {HS::SvcSeqGetEnumerator, flags};
            }
            if (match_spec(spec_rid, ienumerator_type()) && name == "get_Current") {
                return {HS::SvcSeqCurrent, flags};
            }
            if (match_spec(spec_rid, span_int_type())) {
                if (name == ".ctor") return {HS::SvcSpanCtor, flags};
                if (name == "op_Implicit") {
                    if (match_blob(sig, concat({{0, 1}, {0x15, 0x11, span, 1, 0x13, 0}, {0x1d, 0x13, 0}})))
                        return {HS::SvcSpanImplicitArray, flags};
                    if (match_blob(sig, concat({{0, 1}, {0x15, 0x11, ro_span, 1, 0x13, 0},
                                                {0x15, 0x11, span, 1, 0x13, 0}})))
                        return {HS::SvcSpanToRo, flags};
                }
                if (name == "Slice") return {HS::SvcSpanSlice, flags};
                if (name == "Clear") return {HS::SvcSpanClear, flags};
                if (name == "get_Length") return {HS::SvcSpanLength, flags};
                if (name == "get_Item") return {HS::SvcSpanItem, flags};
                throw ParseError{5, 0, "unsupported Span<int> call in HashSet"};
            }
            if (match_spec(spec_rid, ro_span_int_type())) {
                if (name == "get_Length") return {HS::SvcRoSpanLength, flags};
                if (name == "get_Item") return {HS::SvcRoSpanItem, flags};
                throw ParseError{5, 0, "unsupported ReadOnlySpan<int> call in HashSet"};
            }
            if (match_spec(spec_rid, vt2_int_type()) && name == ".ctor") {
                return {HS::SvcTupleCtor, flags};
            }
            if (ins.constraint && match_spec(spec_rid, {0x15, 0x12, inumber_base, 1, 0x1e, 0}) &&
                name == "IsNegative") {
                return {HS::IntIsNegative, flags};
            }
            if (ins.constraint && match_spec(spec_rid, {0x15, 0x12, icomparable, 1, 0x1e, 0}) &&
                name == "CompareTo") {
                return {HS::IntCompareTo, flags};
            }
            throw ParseError{5, 0, "unsupported HashSet MemberRef call"};
        }
        require((token >> 24) == 6, "expected HashSet MethodDef call");
        // Constrained virtual calls on !0 or HashSet<T>.Enumerator
        if (ins.constraint) {
            const auto tag = classify_type(ins.constraint);
            const auto& m = core.image.methods.at((token & mask) - 1);
            if (tag == HS::TagT && m.type == "System.Object" && m.name == "GetHashCode")
                return {HS::IntGetHashCode, flags};
            if (tag == HS::TagEnumerator && m.type == "System.IDisposable" && m.name == "Dispose")
                return {HS::EnumDispose, flags};
            throw ParseError{5, 0, "unsupported HashSet constrained MethodDef call"};
        }
        // Interface virtual calls to NonRandomizedStringEqualityComparer / RuntimeType / IEnumerator / IDisposable
        const auto& m = core.image.methods.at((token & mask) - 1);
        if (m.type == "System.Type" && m.name == "IsValueTypeImpl")
            return {HS::RuntimeTypeIsValueTypeImpl, flags};
        if (m.type == "System.Collections.Generic.IInternalStringEqualityComparer" &&
            m.name == "GetUnderlyingEqualityComparer" && (m.flags & 0x400u) != 0)
            return {HS::NonRandUnderlying, flags};
        if (m.type == "System.Collections.IEnumerator" && m.name == "MoveNext")
            return {HS::SvcSeqMoveNext, flags};
        if (m.type == "System.IDisposable" && m.name == "Dispose")
            return {HS::SvcSeqDispose, flags};
        // Verified unreachable guards / unrelated switch arms -> SvcUnavailable
        if (m.type == "System.Type" && (m.name == "IsSubclassOf" || m.name == "Equals"))
            return {HS::SvcUnavailable, flags};
        if (m.type == "System.Collections.Generic.NonRandomizedStringEqualityComparer" &&
            m.name == "GetRandomizedEqualityComparer")
            return {HS::SvcUnavailable, flags};
        if (caller == HS::GetResString && m.type == "System.SR" && m.name != "get_Arg_ArrayPlusOffTooSmall")
            return {HS::SvcUnavailable, flags};
        const auto it = by_def.find(token);
        require(it != by_def.end(), "unbound HashSet MethodDef call");
        return {it->second, flags};
    }

    void decode_and_verify(HS::Target id, bool allow_eh = false) {
        auto& body = graph.bodies[id];
        const auto& m = *body.fn.method;
        const size_t max_il = (id == HS::GetArgName || id == HS::GetResString) ? 2048u : 600u;
        require(!m.has_sections || allow_eh, "unexpected HashSet EH section");
        require(m.rva && m.il_size && m.il_size <= max_il && m.max_stack <= 8, "invalid HashSet IL bounds");
        if (body.fn.owner == hs || body.fn.owner == entry || body.fn.owner == iter ||
            body.fn.owner == eq_cmp || body.fn.owner == gen_eq) {
            body.fn.declaring_arguments = {{typed::Kind::I32}};
        }
        typed::decode(core.view(), body.fn);
        if (m.has_sections) typed::decode_handlers(core.view(), body.fn);
        require(!body.fn.code.empty(), "empty HashSet IL body");
        for (const auto& h : body.fn.handlers) {
            require(!h.catch_type && h.filter == UINT32_MAX && !h.fault && h.begin < h.end &&
                    h.end <= h.handler && h.handler < h.handler_end &&
                    h.handler_end <= body.fn.code.size(),
                    "unsupported HashSet exception handler");
        }
        body.sites.resize(body.fn.code.size());
        for (size_t pc = 0; pc < body.fn.code.size(); ++pc) {
            const auto& ins = body.fn.code[pc];
            auto& site = body.sites[pc];
            require(!ins.is_volatile && !ins.alignment && !ins.tail && !ins.read_only,
                    "unsupported HashSet instruction prefix");
            if (ins.constraint) {
                require(ins.op == 0x6f || ins.op == 0x28, "invalid HashSet constrained prefix");
            }
            switch (ins.op) {
            case 0x00: // nop
            case 0x02: case 0x03: case 0x04: case 0x05: case 0x0e: // ldarg
            case 0x0f: // ldarga.s
            case 0x10: // starg.s
            case 0x06: case 0x07: case 0x08: case 0x09: case 0x11: // ldloc
            case 0x0a: case 0x0b: case 0x0c: case 0x0d: case 0x13: // stloc
            case 0x12: // ldloca.s
            case 0x14: case 0x15: case 0x16: case 0x17: case 0x18: case 0x19:
            case 0x1a: case 0x1b: case 0x1c: case 0x1d: case 0x1e: case 0x1f: case 0x20: // ldc
            case 0x25: case 0x26: // dup, pop
            case 0x2a: // ret
            case 0x4a: case 0x4b: case 0x54: // ldind.i4, ldind.u4, stind.i4
            case 0x58: case 0x59: case 0x5a: case 0x5b: case 0x5c: case 0x5d: case 0x5e: // add..rem.un
            case 0x5f: case 0x60: case 0x61: case 0x62: case 0x63: case 0x64: // bitwise/shift
            case 0x69: case 0x6a: case 0x6c: case 0x6d: case 0x6e: case 0xd3: case 0xe0: // conv.*
            case 0x7a: // throw
            case 0x8e: // ldlen
            case 0xdc: // endfinally
            case 0xfe01: case 0xfe02: case 0xfe03: case 0xfe04: case 0xfe05: // ceq..clt.un
            case 0xfe0f: // localloc
                break;
            case 0x2b: case 0x2c: case 0x2d: case 0x2e: case 0x2f: case 0x30: case 0x31:
            case 0x32: case 0x33: case 0x34: case 0x35: case 0x36: case 0x37:
            case 0x38: case 0x39: case 0x3a: case 0x3b: case 0x3c: case 0x3d: case 0x3e:
            case 0x3f: case 0x40: case 0x41: case 0x42: case 0x43: case 0x44:
            case 0xdd: case 0xde: // leave / leave.s
                require(ins.target < body.fn.code.size(), "invalid HashSet branch target");
                break;
            case 0x45: // switch
                for (const auto tgt : ins.targets)
                    require(tgt < body.fn.code.size(), "invalid HashSet switch target");
                break;
            case 0x28: case 0x6f: case 0x73: {
                const auto resolved = resolve_call_op(id, ins);
                site.call = resolved.first;
                site.flags = resolved.second;
                break;
            }
            case 0x7b: case 0x7c: case 0x7d: case 0x7e:
                site.field = resolve_field_op(ins.operand, ins.op == 0x7e);
                break;
            case 0x72: {
                auto text = metadata::UserStringHeap(core.pe).read(ins.operand, m.il_offset + ins.il + 1, 256);
                graph.literal_units += text.size();
                body.literals.emplace(pc, std::move(text));
                break;
            }
            case 0x74: case 0x75: case 0x81: case 0x8c: case 0x8d: case 0x8f:
            case 0xa3: case 0xa4: case 0xfe15: {
                site.type = classify_type(ins.operand);
                require(site.type != HS::TagNone, "unsupported HashSet type operand");
                break;
            }
            case 0xd0: {
                if (id == HS::GetPrimes) {
                    require((ins.operand >> 24) == 4 && core.view().owners.at(ins.operand) == priv_impl,
                            "invalid HashHelpers.Primes field token");
                    const auto raw = metadata::read_core_byte_data(core.pe, tables, ins.operand, 288);
                    require(raw.size() == 288, "invalid HashHelpers.Primes extent");
                    graph.primes.resize(72);
                    for (size_t i = 0; i < 72; ++i) {
                        const uint32_t v = static_cast<uint32_t>(raw[i * 4]) |
                                           (static_cast<uint32_t>(raw[i * 4 + 1]) << 8) |
                                           (static_cast<uint32_t>(raw[i * 4 + 2]) << 16) |
                                           (static_cast<uint32_t>(raw[i * 4 + 3]) << 24);
                        graph.primes[i] = interp::signed_bits(v);
                        require(graph.primes[i] >= 3, "invalid prime table entry");
                    }
                    site.field = HS::PrimesData;
                } else {
                    site.type = classify_type(ins.operand);
                    require(site.type == HS::TagT || site.type == HS::TagString || site.type == HS::TagValueType,
                            "unsupported HashSet ldtoken operand");
                }
                break;
            }
            default:
                throw ParseError{5, 0, "unsupported HashSet CoreLib IL opcode"};
            }
        }
        graph.bytes += m.il_size;
    }

    void bind_all() {
        // Verify exact HashSet<T>, Entry, and Enumerator layouts in CoreLib.
        find_field(hs, "_buckets", {6, 0x1d, 8}, 1);
        find_field(hs, "_entries", concat({{6}, entry_array_type()}), 1);
        find_field(hs, "_fastModMultiplier", {6, 0x0b}, 1);
        find_field(hs, "_count", {6, 8}, 1);
        find_field(hs, "_freeList", {6, 8}, 1);
        find_field(hs, "_freeCount", {6, 8}, 1);
        find_field(hs, "_version", {6, 8}, 1);
        find_field(hs, "_comparer", concat({{6}, ieq_type()}), 1);

        find_field(entry, "HashCode", {6, 8}, 6);
        find_field(entry, "Next", {6, 8}, 6);
        find_field(entry, "Value", {6, 0x13, 0}, 6);

        find_field(iter, "_hashSet", concat({{6}, hs_type()}), 0x21);
        find_field(iter, "_version", {6, 8}, 0x21);
        find_field(iter, "_index", {6, 8}, 1);
        find_field(iter, "_current", {6, 0x13, 0}, 1);

        find_field(bit_helper, "_span", concat({{6}, span_int_type()}), 0x21);
        find_field(eq_cmp, "<Default>k__BackingField", concat({{6}, eq_type()}), 0x31);
        find_field(non_rand, "WrappedAroundDefaultComparer", {6, 0x12, non_rand}, 0x31);
        find_field(non_rand, "WrappedAroundStringComparerOrdinal", {6, 0x12, non_rand}, 0x31);
        find_field(non_rand, "WrappedAroundStringComparerOrdinalIgnoreCase", {6, 0x12, non_rand}, 0x31);
        find_field(non_rand, "_underlyingComparer", concat({{6}, ieq_str_type()}), 0x21);
        find_field(str, "_firstChar", {6, 3}, 0x81);
        find_field(handle, "m_type", {6, 0x12, runtime_type}, 3);
        find_field(runtime_type, "m_handle", {6, 0x18}, 3);
        find_field(native, "m_asTAddr", {6, 0x0f, 1}, 0x21);
        find_field(mtable, "Flags", {6, 9}, 1);

        // Register all HashSet<T> methods
        const Pattern t_arr{0x1d, 0x13, 0};
        const Pattern hs_ctor_empty{0x20, 0, 1};
        reg(HS::Ctor, find_method(hs, ".ctor", hs_ctor_empty, 0x1886), 1, false, true);
        reg(HS::CtorComparer, find_method(hs, ".ctor", concat({{0x20, 1, 1}, ieq_type()}), 0x1886), 2, false, true);
        reg(HS::CtorCapacity, find_method(hs, ".ctor", {0x20, 1, 1, 8}, 0x1886), 2, false, true);
        reg(HS::CtorSource, find_method(hs, ".ctor", concat({{0x20, 1, 1}, ienum_type()}), 0x1886), 2, false, true);
        reg(HS::CtorSourceComparer,
            find_method(hs, ".ctor", concat({{0x20, 2, 1}, ienum_type(), ieq_type()}), 0x1886), 3, false, true);
        reg(HS::CtorCapacityComparer,
            find_method(hs, ".ctor", concat({{0x20, 2, 1, 8}, ieq_type()}), 0x1886), 3, false, true);
        reg(HS::ConstructFrom, find_method(hs, "ConstructFrom", concat({{0x20, 1, 1}, hs_type()}), 0x81), 2, false);
        reg(HS::ICollectionAdd,
            find_method(hs, "System.Collections.Generic.ICollection<T>.Add", {0x20, 1, 1, 0x13, 0}, 0x1e1), 2, false);
        reg(HS::Clear, find_method(hs, "Clear", {0x20, 0, 1}, 0x1e6), 1, false);
        reg(HS::Contains, find_method(hs, "Contains", {0x20, 1, 2, 0x13, 0}, 0x1e6), 2, true);
        reg(HS::FindItemIndex, find_method(hs, "FindItemIndex", {0x20, 1, 8, 0x13, 0}, 0x81), 2, true);
        reg(HS::GetBucketRef, find_method(hs, "GetBucketRef", {0x20, 1, 0x10, 8, 8}, 0x81, 0x100), 2, true);
        reg(HS::Remove, find_method(hs, "Remove", {0x20, 1, 2, 0x13, 0}, 0x1e6), 2, true);
        reg(HS::Count, find_method(hs, "get_Count", {0x20, 0, 8}, 0x9e6), 1, true);
        reg(HS::Capacity, find_method(hs, "get_Capacity", {0x20, 0, 8}, 0x886), 1, true);
        reg(HS::ICollectionIsReadOnly,
            find_method(hs, "System.Collections.Generic.ICollection<T>.get_IsReadOnly", {0x20, 0, 2}, 0x9e1), 1, true);
        reg(HS::GetEnumerator, find_method(hs, "GetEnumerator", concat({{0x20, 0}, iter_type()}), 0x86), 1, true);
        reg(HS::Add, find_method(hs, "Add", {0x20, 1, 2, 0x13, 0}, 0x1e6), 2, true);
        reg(HS::TryGetValue, find_method(hs, "TryGetValue", {0x20, 2, 2, 0x13, 0, 0x10, 0x13, 0}, 0x86), 3, true);
        reg(HS::UnionWith, find_method(hs, "UnionWith", concat({{0x20, 1, 1}, ienum_type()}), 0x1e6), 2, false);
        reg(HS::IntersectWith, find_method(hs, "IntersectWith", concat({{0x20, 1, 1}, ienum_type()}), 0x1e6), 2, false);
        reg(HS::ExceptWith, find_method(hs, "ExceptWith", concat({{0x20, 1, 1}, ienum_type()}), 0x1e6), 2, false);
        reg(HS::SymmetricExceptWith,
            find_method(hs, "SymmetricExceptWith", concat({{0x20, 1, 1}, ienum_type()}), 0x1e6), 2, false);
        reg(HS::IsSubsetOf, find_method(hs, "IsSubsetOf", concat({{0x20, 1, 2}, ienum_type()}), 0x1e6), 2, true);
        reg(HS::IsProperSubsetOf,
            find_method(hs, "IsProperSubsetOf", concat({{0x20, 1, 2}, ienum_type()}), 0x1e6), 2, true);
        reg(HS::IsSupersetOf, find_method(hs, "IsSupersetOf", concat({{0x20, 1, 2}, ienum_type()}), 0x1e6), 2, true);
        reg(HS::IsProperSupersetOf,
            find_method(hs, "IsProperSupersetOf", concat({{0x20, 1, 2}, ienum_type()}), 0x1e6), 2, true);
        reg(HS::Overlaps, find_method(hs, "Overlaps", concat({{0x20, 1, 2}, ienum_type()}), 0x1e6), 2, true);
        reg(HS::SetEquals, find_method(hs, "SetEquals", concat({{0x20, 1, 2}, ienum_type()}), 0x1e6), 2, true);
        reg(HS::CopyToArray, find_method(hs, "CopyTo", concat({{0x20, 1, 1}, t_arr}), 0x86), 2, false);
        reg(HS::CopyToIndex, find_method(hs, "CopyTo", concat({{0x20, 2, 1}, t_arr, {8}}), 0x1e6), 3, false);
        reg(HS::CopyToCount, find_method(hs, "CopyTo", concat({{0x20, 3, 1}, t_arr, {8, 8}}), 0x86), 4, false);
        reg(HS::Comparer, find_method(hs, "get_Comparer", concat({{0x20, 0}, ieq_type()}), 0x886), 1, true);
        reg(HS::EffectiveComparer,
            find_method(hs, "get_EffectiveComparer", concat({{0x20, 0}, ieq_type()}), 0x883), 1, true);
        reg(HS::EnsureCapacity, find_method(hs, "EnsureCapacity", {0x20, 1, 8, 8}, 0x86), 2, true);
        reg(HS::ResizeDefault, find_method(hs, "Resize", {0x20, 0, 1}, 0x81), 1, false);
        reg(HS::ResizeExplicit, find_method(hs, "Resize", {0x20, 2, 1, 8, 2}, 0x81), 3, false);
        reg(HS::TrimExcess, find_method(hs, "TrimExcess", {0x20, 0, 1}, 0x86), 1, false);
        reg(HS::TrimExcessCapacity, find_method(hs, "TrimExcess", {0x20, 1, 1, 8}, 0x86), 2, false);
        reg(HS::Initialize, find_method(hs, "Initialize", {0x20, 1, 8, 8}, 0x81), 2, true);
        reg(HS::AddIfNotPresent, find_method(hs, "AddIfNotPresent", {0x20, 2, 2, 0x13, 0, 0x10, 8}, 0x81), 3, true);
        reg(HS::IsSubsetSameComparer,
            find_method(hs, "IsSubsetOfHashSetWithSameComparer", concat({{0x20, 1, 2}, hs_type()}), 0x83), 2, true);
        reg(HS::IntersectSameComparer,
            find_method(hs, "IntersectWithHashSetWithSameComparer", concat({{0x20, 1, 1}, hs_type()}), 0x81), 2, false);
        reg(HS::IntersectEnumerable,
            find_method(hs, "IntersectWithEnumerable", concat({{0x20, 1, 1}, ienum_type()}), 0x81), 2, false);
        reg(HS::SymmetricUnique,
            find_method(hs, "SymmetricExceptWithUniqueHashSet", concat({{0x20, 1, 1}, hs_type()}), 0x81), 2, false);
        reg(HS::SymmetricEnumerable,
            find_method(hs, "SymmetricExceptWithEnumerable", concat({{0x20, 1, 1}, ienum_type()}), 0x81), 2, false);
        reg(HS::CheckUniqueAndUnfound,
            find_method(hs, "CheckUniqueAndUnfoundElements",
                        concat({{0x20, 2}, vt2_int_type(), ienum_type(), {2}}), 0x81), 3, true);
        reg(HS::ComparersEqual,
            find_method(hs, "EqualityComparersAreEqual", concat({{0, 2, 2}, hs_type(), hs_type()}), 0x93), 2, true);
        reg(HS::EffectiveComparersEqual,
            find_method(hs, "EffectiveEqualityComparersAreEqual",
                        concat({{0, 2, 2}, hs_type(), hs_type()}), 0x93), 2, true);

        // HashSet<T>.Enumerator
        reg(HS::EnumCtor, find_method(iter, ".ctor", concat({{0x20, 1, 1}, hs_type()}), 0x1883), 2, false, true);
        reg(HS::EnumMoveNext, find_method(iter, "MoveNext", {0x20, 0, 2}, 0x1e6), 1, true);
        reg(HS::EnumCurrent, find_method(iter, "get_Current", {0x20, 0, 0x13, 0}, 0x9e6), 1, true);
        reg(HS::EnumDispose, find_method(iter, "Dispose", {0x20, 0, 1}, 0x1e6), 1, false);

        // HashHelpers
        reg(HS::GetPrimes, find_method(helpers, "get_Primes", concat({{0, 0}, ro_span_int_type()}), 0x893), 0, true);
        reg(HS::IsPrime, find_method(helpers, "IsPrime", {0, 1, 2, 8}, 0x96), 1, true);
        reg(HS::GetPrime, find_method(helpers, "GetPrime", {0, 1, 8, 8}, 0x96), 1, true);
        reg(HS::ExpandPrime, find_method(helpers, "ExpandPrime", {0, 1, 8, 8}, 0x96), 1, true);
        reg(HS::GetFastModMultiplier, find_method(helpers, "GetFastModMultiplier", {0, 1, 0x0b, 9}, 0x96), 1, true);
        reg(HS::FastMod, find_method(helpers, "FastMod", {0, 3, 9, 9, 9, 0x0b}, 0x96, 0x100), 3, true);

        // BitHelper
        reg(HS::BitHelperCtor,
            find_method(bit_helper, ".ctor", concat({{0x20, 2, 1}, span_int_type(), {2}}), 0x1883), 3, false, true);
        reg(HS::BitHelperMarkBit, find_method(bit_helper, "MarkBit", {0x20, 1, 1, 8}, 0x83), 2, false);
        reg(HS::BitHelperIsMarked, find_method(bit_helper, "IsMarked", {0x20, 1, 2, 8}, 0x83), 2, true);
        reg(HS::BitHelperToIntArrayLength, find_method(bit_helper, "ToIntArrayLength", {0, 1, 8, 8}, 0x93), 1, true);

        // CoreLib Object / Type / Equality / Int32 / String / BitOperations
        reg(HS::ObjectCtor, find_method(object, ".ctor", {0x20, 0, 1}, 0x1886), 1, false, true);
        reg(HS::ObjectEquals, find_method(object, "Equals", {0x20, 1, 2, 0x1c}, 0x1c6), 2, true);
        reg(HS::TypeFromHandle,
            find_method(type, "GetTypeFromHandle", {0, 1, 0x12, type, 0x11, handle}, 0x96), 1, true);
        reg(HS::TypeIsValueType, find_method(type, "get_IsValueType", {0x20, 0, 2}, 0x886), 1, true);
        reg(HS::TypeOpEquality,
            find_method(type, "op_Equality", {0, 2, 2, 0x12, type, 0x12, type}, 0x896), 2, true);
        reg(HS::RuntimeTypeIsValueTypeImpl, find_method(runtime_type, "IsValueTypeImpl", {0x20, 0, 2}, 0xc4), 1, true);
        reg(HS::GetNativeTypeHandle,
            find_method(runtime_type, "GetNativeTypeHandle", {0x20, 0, 0x11, native}, 0x83), 1, true);
        reg(HS::TypeHandleCtor, find_method(native, ".ctor", {0x20, 1, 1, 0x0f, 1}, 0x1886, 0x100), 2, false, true);
        reg(HS::TypeHandleIsTypeDesc, find_method(native, "get_IsTypeDesc", {0x20, 0, 2}, 0x886, 0x100), 1, true);
        reg(HS::TypeHandleAsMethodTable,
            find_method(native, "AsMethodTable", {0x20, 0, 0x0f, 0x11, mtable}, 0x86, 0x100), 1, true);
        reg(HS::MethodTableIsValueType, find_method(mtable, "get_IsValueType", {0x20, 0, 2}, 0x886), 1, true);
        reg(HS::GCKeepAlive, find_method(gc, "KeepAlive", {0, 1, 1, 0x1c}, 0x96, 8), 1, false);
        reg(HS::UnsafeNullRef, find_method(unsafe, "NullRef", {0x10, 1, 0, 0x10, 0x1e, 0}, 0x96, 0x100), 0, true);
        reg(HS::EqDefault, find_method(eq_cmp, "get_Default", concat({{0, 0}, eq_type()}), 0x896), 0, true);
        reg(HS::GenericEqEquals,
            find_method(gen_eq, "Equals", {0x20, 2, 2, 0x13, 0, 0x13, 0}, 0xc6, 0x100), 3, true);
        reg(HS::IntEquals, find_method(integer, "Equals", {0x20, 1, 2, 8}, 0x1e6), 2, true);
        reg(HS::IntGetHashCode, find_method(integer, "GetHashCode", {0x20, 0, 8}, 0xc6), 1, true);
        reg(HS::IntIsNegative, find_method(integer, "IsNegative", {0, 1, 2, 8}, 0x96), 1, true);
        reg(HS::IntCompareTo, find_method(integer, "CompareTo", {0x20, 1, 8, 8}, 0x1e6), 2, true);
        reg(HS::NonRandGetStringComparer,
            find_method(non_rand, "GetStringComparer", concat({{0, 1}, ieq_str_type(), {0x1c}}), 0x96), 1, true);
        reg(HS::NonRandEquals, find_method(non_rand, "Equals", {0x20, 2, 2, 0x0e, 0x0e}, 0x1c6), 3, true);
        reg(HS::NonRandGetHashCode, find_method(non_rand, "GetHashCode", {0x20, 1, 8, 0x0e}, 0x1c6), 2, true);
        reg(HS::NonRandUnderlying,
            find_method(non_rand, "GetUnderlyingEqualityComparer", concat({{0x20, 0}, ieq_str_type()}), 0x1c6),
            1, true);
        reg(HS::InternalStrUnderlying,
            find_method(internal_str, "GetUnderlyingEqualityComparer",
                        concat({{0, 1}, ieq_str_type(), ieq_str_type()}), 0x93), 1, true);
        reg(HS::StringGetNonRandHash, find_method(str, "GetNonRandomizedHashCode", {0x20, 0, 8}, 0x83), 1, true);
        reg(HS::BitOpsRotateLeft, find_method(bit_ops, "RotateLeft", {0, 2, 9, 9, 8}, 0x96, 0x100), 2, true);

        // ThrowHelper / ArgumentOutOfRangeException / SR (real IL)
        reg(HS::ThrowArgNull,
            find_method(throw_helper, "ThrowArgumentNullException", {0, 1, 1, 0x11, exc_arg}, 0x93), 1, false);
        reg(HS::ThrowArgOutOfRange,
            find_method(throw_helper, "ThrowArgumentOutOfRangeException", {0, 1, 1, 0x11, exc_arg}, 0x93), 1, false);
        reg(HS::ThrowArg,
            find_method(throw_helper, "ThrowArgumentException", {0, 1, 1, 0x11, exc_res}, 0x93), 1, false);
        reg(HS::GetArg,
            find_method(throw_helper, "GetArgumentException", {0, 1, 0x12, arg_exc, 0x11, exc_res}, 0x91), 1, true);
        reg(HS::ThrowConcurrent,
            find_method(throw_helper, "ThrowInvalidOperationException_ConcurrentOperationsNotSupported",
                        {0, 0, 1}, 0x93), 0, false);
        reg(HS::ThrowEnumVersion,
            find_method(throw_helper, "ThrowInvalidOperationException_InvalidOperation_EnumFailedVersion",
                        {0, 0, 1}, 0x93), 0, false);
        reg(HS::GetArgName,
            find_method(throw_helper, "GetArgumentName", {0, 1, 0x0e, 0x11, exc_arg}, 0x91), 1, true);
        reg(HS::GetResString,
            find_method(throw_helper, "GetResourceString", {0, 1, 0x0e, 0x11, exc_res}, 0x91), 1, true);
        reg(HS::ThrowIfNegative,
            find_method(arg_oor_exc, "ThrowIfNegative", {0x10, 1, 2, 1, 0x1e, 0, 0x0e}, 0x96), 2, false);
        reg(HS::ThrowNegative,
            find_method(arg_oor_exc, "ThrowNegative", {0x10, 1, 2, 1, 0x1e, 0, 0x0e}, 0x91), 2, false);
        reg(HS::ThrowIfLessThan,
            find_method(arg_oor_exc, "ThrowIfLessThan", {0x10, 1, 3, 1, 0x1e, 0, 0x1e, 0, 0x0e}, 0x96), 3, false);
        reg(HS::ThrowLess,
            find_method(arg_oor_exc, "ThrowLess", {0x10, 1, 3, 1, 0x1e, 0, 0x1e, 0, 0x0e}, 0x91), 3, false);
        reg(HS::SrHTCapacityOverflow, find_method(sr, "get_Arg_HTCapacityOverflow", {0, 0, 0x0e}, 0x893), 0, true);
        reg(HS::SrConcurrent,
            find_method(sr, "get_InvalidOperation_ConcurrentOperationsNotSupported", {0, 0, 0x0e}, 0x893), 0, true);
        reg(HS::SrEnumVersion,
            find_method(sr, "get_InvalidOperation_EnumFailedVersion", {0, 0, 0x0e}, 0x893), 0, true);
        reg(HS::SrMustBeNonNegative,
            find_method(sr, "get_ArgumentOutOfRange_Generic_MustBeNonNegative", {0, 0, 0x0e}, 0x893), 0, true);
        reg(HS::SrMustBeGreaterOrEqual,
            find_method(sr, "get_ArgumentOutOfRange_Generic_MustBeGreaterOrEqual", {0, 0, 0x0e}, 0x893), 0, true);
        reg(HS::SrArrayPlusOffTooSmall,
            find_method(sr, "get_Arg_ArrayPlusOffTooSmall", {0, 0, 0x0e}, 0x893), 0, true);

        // Register audited VM / runtime service boundaries (never mislabeled as IL)
        reg_svc(HS::SvcUnsafeAsRef,
                find_method(unsafe, "AsRef", {0x10, 1, 1, 0x10, 0x1e, 0, 0x0f, 1}, 0x96, 0x100), 1, true);
        reg_svc(HS::SvcCreateSpan,
                find_method(rt_helpers, "CreateSpan",
                            {0x10, 1, 1, 0x15, 0x11, ro_span, 1, 0x1e, 0, 0x11, rt_field_handle}, 0x96), 1, true);
        reg_svc(HS::SvcIsRefOrContainsRef,
                find_method(rt_helpers, "IsReferenceOrContainsReferences", {0x10, 1, 0, 2}, 0x96), 0, true);
        reg_svc(HS::SvcArrayClearAll, find_method(array, "Clear", {0, 1, 1, 0x12, array}, 0x96), 1, false);
        reg_svc(HS::SvcArrayClearRange, find_method(array, "Clear", {0, 3, 1, 0x12, array, 8, 8}, 0x96), 3, false);
        reg_svc(HS::SvcArrayCopy,
                find_method(array, "Copy", {0, 3, 1, 0x12, array, 0x12, array, 8}, 0x96), 3, false);
        reg_svc(HS::SvcArrayClone, find_method(array, "Clone", {0x20, 0, 0x1c}, 0x1e6), 1, true);
        reg_svc(HS::SvcStringEquals, find_method(str, "Equals", {0, 2, 2, 0x0e, 0x0e}, 0x96), 2, true);
        reg_svc(HS::SvcStringLength, find_method(str, "get_Length", {0x20, 0, 8}, 0x886), 1, true);
        reg_svc(HS::SvcStringComparerOrdinal,
                find_method(str_cmp, "get_Ordinal", {0, 0, 0x12, str_cmp}, 0x896), 0, true);
        reg_svc(HS::SvcStringComparerOrdinalIgnoreCase,
                find_method(str_cmp, "get_OrdinalIgnoreCase", {0, 0, 0x12, str_cmp}, 0x896), 0, true);
        reg_svc(HS::SvcSpanCtor, find_method(span, ".ctor", {0x20, 2, 1, 0x0f, 1, 8}, 0x1886), 3, false, true);
        reg_svc(HS::SvcSpanImplicitArray,
                find_method(span, "op_Implicit",
                            {0, 1, 0x15, 0x11, span, 1, 0x13, 0, 0x1d, 0x13, 0}, 0x896), 1, true);
        reg_svc(HS::SvcSpanSlice,
                find_method(span, "Slice", {0x20, 2, 0x15, 0x11, span, 1, 0x13, 0, 8, 8}, 0x86), 3, true);
        reg_svc(HS::SvcSpanClear, find_method(span, "Clear", {0x20, 0, 1}, 0x86), 1, false);
        reg_svc(HS::SvcSpanLength, find_method(span, "get_Length", {0x20, 0, 8}, 0x886), 1, true);
        reg_svc(HS::SvcSpanItem, find_method(span, "get_Item", {0x20, 1, 0x10, 0x13, 0, 8}, 0x886, 0x100), 2, true);
        reg_svc(HS::SvcSpanToRo,
                find_method(span, "op_Implicit",
                            {0, 1, 0x15, 0x11, ro_span, 1, 0x13, 0, 0x15, 0x11, span, 1, 0x13, 0}, 0x896), 1, true);
        reg_svc(HS::SvcRoSpanLength, find_method(ro_span, "get_Length", {0x20, 0, 8}, 0x886), 1, true);
        reg_svc(HS::SvcRoSpanItem,
                find_method(ro_span, "get_Item", {0x20, 1, 0x1f, in_attr, 0x10, 0x13, 0, 8}, 0x886, 0x100), 2, true);
        reg_svc(HS::SvcTupleCtor, find_method(vt2, ".ctor", {0x20, 2, 1, 0x13, 0, 0x13, 1}, 0x1886), 3, false, true);
        reg_svc(HS::SvcSrGetResourceString, find_method(sr, "GetResourceString", {0, 1, 0x0e, 0x0e}, 0x93), 1, true);
        reg_svc(HS::SvcSrFormat2, find_method(sr, "Format", {0, 3, 0x0e, 0x0e, 0x1c, 0x1c}, 0x93), 3, true);
        reg_svc(HS::SvcSrFormat3, find_method(sr, "Format", {0, 4, 0x0e, 0x0e, 0x1c, 0x1c, 0x1c}, 0x93), 4, true);
        reg_svc(HS::SvcNewArgNull, find_method(arg_null_exc, ".ctor", {0x20, 1, 1, 0x0e}, 0x1886), 2, false, true);
        reg_svc(HS::SvcNewArgOutOfRange1,
                find_method(arg_oor_exc, ".ctor", {0x20, 1, 1, 0x0e}, 0x1886), 2, false, true);
        reg_svc(HS::SvcNewArgOutOfRange3,
                find_method(arg_oor_exc, ".ctor", {0x20, 3, 1, 0x0e, 0x1c, 0x0e}, 0x1886), 4, false, true);
        reg_svc(HS::SvcNewArg, find_method(arg_exc, ".ctor", {0x20, 1, 1, 0x0e}, 0x1886), 2, false, true);
        reg_svc(HS::SvcNewInvalidOp, find_method(invalid_op_exc, ".ctor", {0x20, 1, 1, 0x0e}, 0x1886), 2, false, true);
        reg_svc(HS::SvcMathSqrt, find_method(math, "Sqrt", {0, 1, 0x0d, 0x0d}, 0x96, 0x1000), 1, true);
        reg_svc(HS::SvcSeqGetEnumerator,
                find_method(ienum, "GetEnumerator", concat({{0x20, 0}, ienumerator_type()}), 0x5c6), 1, true);
        reg_svc(HS::SvcSeqMoveNext, find_method(non_gen_enum, "MoveNext", {0x20, 0, 2}, 0x5c6), 1, true);
        reg_svc(HS::SvcSeqCurrent, find_method(ienumerator, "get_Current", {0x20, 0, 0x13, 0}, 0xdc6), 1, true);
        reg_svc(HS::SvcSeqDispose, find_method(disposable, "Dispose", {0x20, 0, 1}, 0x5c6), 1, false);
        reg_svc(HS::SvcSeqCount, find_method(icoll, "get_Count", {0x20, 0, 8}, 0xdc6), 1, true);

        // Decode and structurally verify every IL body in the closed graph.
        for (uint8_t i = 0; i < HS::FirstService; ++i) {
            const auto id = static_cast<HS::Target>(i);
            const bool eh = id == HS::UnionWith || id == HS::ExceptWith || id == HS::IsSupersetOf ||
                            id == HS::Overlaps || id == HS::IsSubsetSameComparer ||
                            id == HS::IntersectEnumerable || id == HS::SymmetricUnique ||
                            id == HS::SymmetricEnumerable || id == HS::CheckUniqueAndUnfound;
            decode_and_verify(id, eh);
        }
        require(graph.primes.size() == 72, "missing HashHelpers.Primes data");
    }
};

}  // namespace hash_set_binding
}  // namespace

const typed::LinkedHashSet* ManagedCalls::hash_set() const {
    return index_ ? index_->hash_set.get() : nullptr;
}

const typed::LinkedHashSet* ManagedCalls::bind_hash_set(const typed::Module& source, bool required) {
    const auto has = [&](std::string_view name) {
        return std::any_of(images_.begin(), images_.end(), [&](const Image* img) {
            return img->assembly_name == name;
        });
    };
    const bool has_coll = has("System.Collections");
    const bool has_core = has("System.Private.CoreLib");
    if (!has_coll) {
        if (required) throw ParseError{5, 0, "HashSet requires System.Collections.dll"};
        return nullptr;
    }
    if (!has_core) throw ParseError{5, 0, "HashSet requires System.Private.CoreLib.dll"};
    if (!index_) index_ = std::make_unique<Index>(images_);
    auto& index = *index_;
    if (!index.by_image.count(&source.image)) throw ParseError{4, 0, "unregistered HashSet caller"};
    if (index.hash_set) return index.hash_set.get();

    // Verify exact System.Collections facade identity and forwarding to CoreLib.
    const auto facade_mod = std::find_if(index.modules.begin(), index.modules.end(), [](const auto& mod) {
        return mod->image.assembly_name == "System.Collections";
    });
    if (facade_mod == index.modules.end() || (*facade_mod)->identity != hash_set_binding::collections_identity ||
        (*facade_mod)->module_init)
        throw ParseError{4, 0, "invalid System.Collections facade identity"};

    const auto forwarded = index.catalog.resolve(hash_set_binding::collections_identity,
                                                 "System.Collections.Generic.HashSet`1");
    const auto& core = *index.modules.at(forwarded.module);
    if (core.module_init || core.identity != core_identity || !typed::linked_core_module(core.view()))
        throw ParseError{4, 0, "invalid HashSet CoreLib module"};

    const auto resolve = [&](std::string_view name) {
        const auto td = index.catalog.resolve(core_identity, name);
        if (td.module != forwarded.module) throw ParseError{4, 0, "wrong HashSet CoreLib type origin"};
        return 0x02000000u | td.type_rid;
    };
    const auto& t = core.tables;
    const auto nested = [&](uint32_t owner, std::string_view name, uint32_t flags, uint32_t base) {
        uint32_t rid = 0;
        for (uint32_t i = 1; i <= t.count(41); ++i) {
            if (t.get(41, i, 1) != (owner & 0xffffffu)) continue;
            const auto child = t.get(41, i, 0);
            if (t.string(t.get(2, child, 1)) != name) continue;
            if (rid || !t.string(t.get(2, child, 2)).empty() || t.get(2, child, 0) != flags ||
                t.get(2, child, 3) != ((base & 0xffffffu) << 2))
                throw ParseError{4, 0, "invalid HashSet nested type"};
            rid = child;
        }
        if (!rid) throw ParseError{4, 0, "missing HashSet nested type"};
        return 0x02000000u | rid;
    };
    const auto extends = [&](uint32_t child, uint32_t parent) {
        return t.get(2, child & 0xffffffu, 3) == ((parent & 0xffffffu) << 2);
    };

    const auto hs = 0x02000000u | forwarded.type_rid;
    const auto object = resolve("System.Object");
    const auto value_type = resolve("System.ValueType");
    const auto integer = resolve("System.Int32");
    const auto str = resolve("System.String");
    const auto type = resolve("System.Type");
    const auto info = resolve("System.Reflection.TypeInfo");
    const auto runtime_type = resolve("System.RuntimeType");
    const auto native = resolve("System.Runtime.CompilerServices.TypeHandle");
    const auto mtable = resolve("System.Runtime.CompilerServices.MethodTable");
    const auto entry = nested(hs, "Entry", 0x10010b, value_type);
    const auto iter = nested(hs, "Enumerator", 0x10010a, value_type);

    if (core.view().classes.at(hs).attributes != 0x102001u || !extends(hs, object) ||
        !extends(integer, value_type) || !extends(str, object) ||
        !extends(runtime_type, info) || !extends(info, type) ||
        !extends(native, value_type) || !extends(mtable, value_type) ||
        core.view().classes.at(native).attributes != 0x100108u ||
        core.view().classes.at(mtable).attributes != 0x100110u)
        throw ParseError{4, 0, "invalid HashSet type hierarchy"};

    for (auto owner : {hs, entry, iter}) {
        if (core.signatures().type_arity(owner) != 1) throw ParseError{4, 0, "invalid HashSet arity"};
        metadata::TypeNode i4_arg;
        i4_arg.kind = metadata::ElementType::I4;
        metadata::validate_generic_constraints(core.pe, core.tables, owner, {i4_arg});
        metadata::TypeNode str_arg;
        str_arg.kind = metadata::ElementType::String;
        metadata::validate_generic_constraints(core.pe, core.tables, owner, {str_arg});
    }

    auto graph = std::make_unique<typed::LinkedHashSet>();
    graph->module = &core.view();
    graph->integer_type = integer;
    graph->string_type = str;
    graph->value_type = value_type;
    graph->runtime_type = runtime_type;

    hash_set_binding::Binder b{core, core.tables, *graph};
    b.hs = hs;
    b.entry = entry;
    b.iter = iter;
    b.object = object;
    b.value_type = value_type;
    b.integer = integer;
    b.str = str;
    b.array = resolve("System.Array");
    b.type = type;
    b.handle = resolve("System.RuntimeTypeHandle");
    b.runtime_type = runtime_type;
    b.native = native;
    b.mtable = mtable;
    b.gc = resolve("System.GC");
    b.helpers = resolve("System.Collections.HashHelpers");
    b.bit_helper = resolve("System.Collections.Generic.BitHelper");
    b.unsafe = resolve("System.Runtime.CompilerServices.Unsafe");
    b.rt_helpers = resolve("System.Runtime.CompilerServices.RuntimeHelpers");
    b.bit_ops = resolve("System.Numerics.BitOperations");
    b.math = resolve("System.Math");
    b.eq_cmp = resolve("System.Collections.Generic.EqualityComparer`1");
    b.gen_eq = resolve("System.Collections.Generic.GenericEqualityComparer`1");
    b.ieq_cmp = resolve("System.Collections.Generic.IEqualityComparer`1");
    b.iequatable = resolve("System.IEquatable`1");
    b.icoll = resolve("System.Collections.Generic.ICollection`1");
    b.ienum = resolve("System.Collections.Generic.IEnumerable`1");
    b.ienumerator = resolve("System.Collections.Generic.IEnumerator`1");
    b.non_gen_enum = resolve("System.Collections.IEnumerator");
    b.disposable = resolve("System.IDisposable");
    b.span = resolve("System.Span`1");
    b.ro_span = resolve("System.ReadOnlySpan`1");
    b.vt2 = resolve("System.ValueTuple`2");
    b.in_attr = resolve("System.Runtime.InteropServices.InAttribute");
    b.str_cmp = resolve("System.StringComparer");
    b.non_rand = resolve("System.Collections.Generic.NonRandomizedStringEqualityComparer");
    b.internal_str = resolve("System.Collections.Generic.IInternalStringEqualityComparer");
    b.rand_cmp = resolve("System.Collections.Generic.RandomizedStringEqualityComparer");
    b.throw_helper = resolve("System.ThrowHelper");
    b.sr = resolve("System.SR");
    b.exc_arg = resolve("System.ExceptionArgument");
    b.exc_res = resolve("System.ExceptionResource");
    b.arg_null_exc = resolve("System.ArgumentNullException");
    b.arg_oor_exc = resolve("System.ArgumentOutOfRangeException");
    b.arg_exc = resolve("System.ArgumentException");
    b.invalid_op_exc = resolve("System.InvalidOperationException");
    b.rt_field_handle = resolve("System.RuntimeFieldHandle");
    b.priv_impl = resolve("<PrivateImplementationDetails>");
    b.icomparable = resolve("System.IComparable`1");
    b.inumber_base = resolve("System.Numerics.INumberBase`1");

    b.bind_all();
    index.hash_set = std::move(graph);
    return index.hash_set.get();
}
