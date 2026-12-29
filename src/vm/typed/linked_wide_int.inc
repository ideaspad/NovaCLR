// Included by linked_scalar.cpp. Validates and binds System.Int128 and
// System.UInt128 CoreLib IL graphs, including Knuth DivideSlow Span<uint>,
// ValueTuple<T,T> DivRem results, Math.ThrowMinMaxException, and HashCode.Combine.
namespace linked_wide_int {

using Name = std::string_view;

constexpr Type wide_tuple_address(uint8_t tag) {
    return {Kind::IntPairAddress, tag};
}

constexpr Type wide_value_address(Kind kind) {
    return kind == Kind::Int128Bits ? linked_int128_address : linked_uint128_address;
}

bool type_ref_is(const metadata::Tables& tables, uint32_t token, Name ns, Name name) {
    const auto rid = token & 0xffffffu;
    return (token >> 24) == 1 && rid && rid <= tables.count(1) &&
           tables.string(tables.get(1, rid, 2)) == ns &&
           tables.string(tables.get(1, rid, 1)) == name;
}

bool type_def_is(const Module& module, uint32_t token, Name ns, Name name) {
    const auto rid = token & 0xffffffu;
    const auto& t = module.tables;
    const auto it = module.classes.find(token);
    return (token >> 24) == 2 && rid && rid <= t.count(2) && it != module.classes.end() &&
           !it->second.enclosing && t.string(t.get(2, rid, 2)) == ns &&
           t.string(t.get(2, rid, 1)) == name;
}

bool wide_primitive_tag(uint8_t tag) {
    return (tag >= 3 && tag <= 13) || tag == 24 || tag == 25;
}

Type primitive_slot_type(uint8_t tag) {
    if (tag == 2 || (tag >= 3 && tag <= 9)) return {Kind::I32};
    if (tag == 10 || tag == 11) return {Kind::I64};
    if (tag == 12) return {Kind::F32};
    if (tag == 13) return {Kind::F64};
    if (tag == 24 || tag == 25) return {sizeof(void*) == 8 ? Kind::I64 : Kind::I32};
    return {};
}

bool excluded_name(Name name) {
    if (name.find('.') != Name::npos && name != ".ctor") return true;
    return name == "ToString" || name == "TryFormat" || name == "Parse" || name == "TryParse" ||
           name == "CreateChecked" || name == "CreateSaturating" || name == "CreateTruncating" ||
           name == "GetByteCount" || name == "GetShortestBitLength" ||
           name.rfind("TryRead", 0) == 0 || name.rfind("TryWrite", 0) == 0 ||
           name.rfind("Write", 0) == 0 || name.rfind("Read", 0) == 0 ||
           name.rfind("TryConvert", 0) == 0;
}

bool admitted_public_name(bool is_signed, Name name, uint8_t cc, uint8_t arity) {
    if (excluded_name(name)) return false;
    if (cc == 0x20) {
        if (name == ".ctor") return arity == 2;
        if (name == "GetHashCode") return arity == 0;
        if (name == "Equals" || name == "CompareTo") return arity == 1;
        return false;
    }
    if (cc != 0) return false;
    if (arity == 0) {
        return name == "get_Zero" || name == "get_One" || name == "get_MinValue" || name == "get_MaxValue" ||
               (is_signed && name == "get_NegativeOne");
    }
    if (arity == 1) {
        return name == "op_Implicit" || name == "op_Explicit" || name == "op_CheckedExplicit" ||
               name == "op_Increment" || name == "op_CheckedIncrement" ||
               name == "op_Decrement" || name == "op_CheckedDecrement" ||
               name == "op_UnaryNegation" || name == "op_CheckedUnaryNegation" ||
               name == "op_UnaryPlus" || name == "op_OnesComplement" ||
               name == "LeadingZeroCount" || name == "TrailingZeroCount" ||
               name == "PopCount" || name == "Log2" || name == "Sign" ||
               name == "IsPow2" || name == "IsEvenInteger" || name == "IsOddInteger" ||
               (is_signed && (name == "Abs" || name == "IsNegative" || name == "IsPositive"));
    }
    if (arity == 2) {
        return name == "op_Addition" || name == "op_CheckedAddition" ||
               name == "op_Subtraction" || name == "op_CheckedSubtraction" ||
               name == "op_Multiply" || name == "op_CheckedMultiply" ||
               name == "op_Division" || name == "op_CheckedDivision" ||
               name == "op_Modulus" || name == "op_BitwiseAnd" || name == "op_BitwiseOr" ||
               name == "op_ExclusiveOr" || name == "op_LeftShift" || name == "op_RightShift" ||
               name == "op_UnsignedRightShift" || name == "RotateLeft" || name == "RotateRight" ||
               name == "op_Equality" || name == "op_Inequality" ||
               name == "op_LessThan" || name == "op_LessThanOrEqual" ||
               name == "op_GreaterThan" || name == "op_GreaterThanOrEqual" ||
               name == "Min" || name == "Max" || name == "DivRem" ||
               (is_signed && (name == "CopySign" || name == "MinMagnitude" || name == "MaxMagnitude"));
    }
    if (arity == 3) return name == "Clamp" || name == "BigMul";
    return false;
}

bool read_valuetype_token(const Bytes& sig, size_t& pos, uint32_t& out) {
    if (pos >= sig.size() || sig[pos++] != 0x11 || pos >= sig.size()) return false;
    const auto coded = metadata::accessor::compressed(metadata::ByteReader(sig), pos);
    const auto rid = coded >> 2;
    if (!rid || rid > 0xffffffu || (coded & 3u) > 1) return false;
    out = ((coded & 1u) ? 0x01000000u : 0x02000000u) | rid;
    return true;
}

// Verify a caller MemberRef against the migrated Int128/UInt128 surface.
// Explicitly leaves Decimal and Half conversions untouched by inspecting TypeRefs.
bool candidate(const MemberIdentity& ref, const metadata::Tables* tables) {
    constexpr Name runtime =
        "System.Runtime, Version=10.0.0.0, Culture=neutral, PublicKeyToken=b03f5f7f11d50a3a, Flags=0";
    if (!tables || (ref.assembly != runtime && ref.assembly != linked_core_identity)) return false;
    const auto& sig = ref.signature;
    if (sig.size() < 3) return false;
    if (ref.type == "System.Math" && ref.name == "BigMul") {
        if (sig[0] != 0 || sig[1] != 2) return false;
        size_t pos = 2;
        uint32_t ret = 0;
        return read_valuetype_token(sig, pos, ret) && type_ref_is(*tables, ret, "System", "UInt128") &&
               pos + 2 == sig.size() && sig[pos] == 11 && sig[pos + 1] == 11;
    }
    const bool is_signed = ref.type == "System.Int128";
    if (!is_signed && ref.type != "System.UInt128") return false;
    const Name self_name = is_signed ? "Int128" : "UInt128";
    const Name other_name = is_signed ? "UInt128" : "Int128";
    const uint8_t cc = sig[0], arity = sig[1];
    if (!admitted_public_name(is_signed, ref.name, cc, arity)) return false;
    if (ref.name == ".ctor") return sig == Bytes{0x20, 2, 1, 11, 11};
    if (ref.name == "GetHashCode") return sig == Bytes{0x20, 0, 8};
    if (ref.name == "Equals" || ref.name == "CompareTo") {
        const uint8_t ret = ref.name == "Equals" ? 2 : 8;
        if (sig == Bytes{0x20, 1, ret, 0x1c}) return true;
        size_t pos = 3;
        uint32_t arg = 0;
        return sig[2] == ret && read_valuetype_token(sig, pos, arg) && pos == sig.size() &&
               type_ref_is(*tables, arg, "System", self_name);
    }
    size_t pos = 2;
    const auto expect_self = [&]() {
        uint32_t tok = 0;
        return read_valuetype_token(sig, pos, tok) && type_ref_is(*tables, tok, "System", self_name);
    };
    if (ref.name == "DivRem") {
        uint32_t vt = 0;
        if (pos >= sig.size() || sig[pos++] != 0x15 || !read_valuetype_token(sig, pos, vt) ||
            !type_ref_is(*tables, vt, "System", "ValueTuple`2") || pos >= sig.size() || sig[pos++] != 2)
            return false;
        return expect_self() && expect_self() && expect_self() && expect_self() && pos == sig.size();
    }
    if (ref.name == "BigMul") {
        if (!expect_self() || !expect_self() || !expect_self() || pos >= sig.size() || sig[pos++] != 0x10)
            return false;
        return expect_self() && pos == sig.size();
    }
    if (ref.name == "op_Implicit" || ref.name == "op_Explicit" || ref.name == "op_CheckedExplicit") {
        bool has_self = false;
        const auto check_slot = [&]() {
            if (pos >= sig.size()) return false;
            if (wide_primitive_tag(sig[pos])) { ++pos; return true; }
            uint32_t tok = 0;
            if (!read_valuetype_token(sig, pos, tok)) return false;
            if (type_ref_is(*tables, tok, "System", self_name)) { has_self = true; return true; }
            return type_ref_is(*tables, tok, "System", other_name);
        };
        return check_slot() && check_slot() && pos == sig.size() && has_self;
    }
    if (ref.name == "op_LeftShift" || ref.name == "op_RightShift" || ref.name == "op_UnsignedRightShift" ||
        ref.name == "RotateLeft" || ref.name == "RotateRight") {
        return expect_self() && expect_self() && pos + 1 == sig.size() && sig[pos] == 8;
    }
    if (ref.name == "Sign") {
        return sig[pos++] == 8 && expect_self() && pos == sig.size();
    }
    if (ref.name == "IsPow2" || ref.name == "IsEvenInteger" || ref.name == "IsOddInteger" ||
        ref.name == "IsNegative" || ref.name == "IsPositive") {
        return sig[pos++] == 2 && expect_self() && pos == sig.size();
    }
    if (ref.name == "op_Equality" || ref.name == "op_Inequality" || ref.name == "op_LessThan" ||
        ref.name == "op_LessThanOrEqual" || ref.name == "op_GreaterThan" || ref.name == "op_GreaterThanOrEqual") {
        return sig[pos++] == 2 && expect_self() && expect_self() && pos == sig.size();
    }
    // Constants (0), Unary (1), Binary (2), Clamp (3): all slots are self.
    for (uint8_t i = 0; i <= arity; ++i)
        if (!expect_self()) return false;
    return pos == sig.size();
}

bool valid_wide_layout(const Module& module, uint32_t owner, Kind expected, LinkedWideLayout& out) {
    try {
        out.layout(module, owner);
        return out.kind == expected;
    } catch (const ParseError&) {
        return false;
    }
}

bool valid_span_layout(const Module& module, uint32_t owner, bool writable,
                       uint32_t& ref_field, uint32_t& len_field) {
    const Name name = writable ? "Span`1" : "ReadOnlySpan`1";
    if (!type_def_is(module, owner, "System", name)) return false;
    const auto& cls = module.classes.at(owner);
    if (!cls.generic || !type_def_is(module, cls.base, "System", "ValueType")) return false;
    const auto& t = module.tables;
    const auto rid = owner & 0xffffffu;
    const auto end = rid == t.count(2) ? t.count(4) + 1 : t.get(2, rid + 1, 4);
    ref_field = len_field = 0;
    for (auto row = t.get(2, rid, 4); row < end; ++row) {
        const auto fl = t.get(4, row, 0);
        if (fl & 0x10u) continue;
        const auto fname = t.string(t.get(4, row, 1));
        const auto fsig = blob(module, 4, row, 2);
        if (fname == "_reference" && fsig == Bytes{6, 0x10, 0x13, 0} && !ref_field)
            ref_field = 0x04000000u | row;
        else if (fname == "_length" && fsig == Bytes{6, 8} && !len_field)
            len_field = 0x04000000u | row;
        else return false;
    }
    return ref_field && len_field;
}

bool valid_hash_seed_field(const Module& module, uint32_t owner, uint32_t token) {
    if (!type_def_is(module, owner, "System", "HashCode") || (token >> 24) != 4) return false;
    const auto row = token & 0xffffffu;
    const auto& t = module.tables;
    const auto it = module.owners.find(token);
    if (!row || row > t.count(4) || it == module.owners.end() || it->second != owner) return false;
    return t.get(4, row, 0) == 0x31u && t.string(t.get(4, row, 1)) == "s_seed" &&
           blob(module, 4, row, 2) == Bytes{6, 9};
}

// Project a CoreLib TypeNode in a wide-int method signature or local signature.
bool project_core_slot(const Module& module, const metadata::TypeNode& node, bool allow_byref_wide,
                       bool allow_span, bool allow_tuple, Type& type, uint8_t& tag) {
    using E = metadata::ElementType;
    if (node.kind == E::Void) { type = {}; tag = 1; return true; }
    if (node.kind == E::Boolean) { type = {Kind::I32}; tag = 2; return true; }
    if (node.kind == E::Object) { type = {Kind::Object}; tag = 0x1c; return true; }
    if (node.kind == E::String) { type = {Kind::String}; tag = 0x0e; return true; }
    const auto raw = static_cast<uint8_t>(node.kind);
    if (wide_primitive_tag(raw) && node.children.empty()) {
        type = primitive_slot_type(raw);
        tag = raw;
        return true;
    }
    if (node.kind == E::Pointer && allow_span && node.children.size() == 1 &&
        (node.children[0].kind == E::U4 || node.children[0].kind == E::Void)) {
        type = {Kind::StackPtr};
        tag = 0x0f;
        return true;
    }
    if (node.kind == E::ValueType && node.children.empty()) {
        LinkedWideLayout lay;
        if (type_def_is(module, node.type_token, "System", "Int128") &&
            valid_wide_layout(module, node.type_token, Kind::Int128Bits, lay)) {
            type = {Kind::Int128Bits};
            tag = 0x11;
            return true;
        }
        if (type_def_is(module, node.type_token, "System", "UInt128") &&
            valid_wide_layout(module, node.type_token, Kind::UInt128Bits, lay)) {
            type = {Kind::UInt128Bits};
            tag = 0x11;
            return true;
        }
        return false;
    }
    if (node.kind == E::ByRef && allow_byref_wide && node.children.size() == 1) {
        Type inner; uint8_t itag = 0;
        if (!project_core_slot(module, node.children[0], false, false, false, inner, itag)) return false;
        if (inner.kind == Kind::Int128Bits || inner.kind == Kind::UInt128Bits) {
            type = wide_value_address(inner.kind);
            tag = 0x10;
            return true;
        }
        return false;
    }
    if (node.kind == E::GenericInst && node.children.size() == 2 && allow_span &&
        node.children[0].kind == E::ValueType && node.children[1].kind == E::U4) {
        uint32_t rf = 0, lf = 0;
        if (valid_span_layout(module, node.children[0].type_token, true, rf, lf)) {
            type = linked_wide_int_span;
            tag = 0x15;
            return true;
        }
        if (valid_span_layout(module, node.children[0].type_token, false, rf, lf)) {
            type = linked_wide_ro_span;
            tag = 0x15;
            return true;
        }
        return false;
    }
    if (node.kind == E::GenericInst && node.children.size() == 3 && allow_tuple &&
        node.children[0].kind == E::ValueType &&
        type_def_is(module, node.children[0].type_token, "System", "ValueTuple`2")) {
        Type a, b; uint8_t ta = 0, tb = 0;
        if (!project_core_slot(module, node.children[1], false, false, false, a, ta) ||
            !project_core_slot(module, node.children[2], false, false, false, b, tb) ||
            a != b || !linked_wide_integer(a.kind)) return false;
        type = wide_members::pair(a.kind == Kind::Int128Bits);
        tag = 0x15;
        return true;
    }
    return false;
}

bool decode_wide_locals(const Module& module, const Method& method, bool allow_span,
                        bool hash_combine, std::vector<Type>& locals) {
    locals.clear();
    if (!method.local_count) return !method.local_signature;
    const auto rid = method.local_signature & 0xffffffu;
    const auto& t = module.tables;
    if ((method.local_signature >> 24) != 17 || !rid || rid > t.count(17)) return false;
    const auto range = t.blob(t.get(17, rid, 0));
    const auto nodes = metadata::decode_local_signature_tree(
        module.image.bytes.data() + range.offset, range.size, range.offset,
        {t.count(2), t.count(1), 0, hash_combine ? 2u : 0u});
    if (nodes.size() != method.local_count) return false;
    for (const auto& node : nodes) {
        if (hash_combine && node.kind == metadata::ElementType::MethodVar && node.variable < 2) {
            locals.push_back({Kind::I64});
            continue;
        }
        Type ty; uint8_t tag = 0;
        if (!project_core_slot(module, node, false, allow_span, false, ty, tag) ||
            ty.kind == Kind::Void || ty.kind == Kind::Object || ty.kind == Kind::String)
            return false;
        locals.push_back(ty);
    }
    return true;
}

bool check_out_param_flag(const Module& module, const Method& method, uint16_t seq) {
    const auto& t = module.tables;
    const auto row = method.token & 0xffffffu;
    const auto start = t.get(6, row, 5);
    const auto end = row == t.count(6) ? t.count(8) + 1 : t.get(6, row + 1, 5);
    for (auto p = start; p < end; ++p) {
        if (t.get(8, p, 1) == seq) return (t.get(8, p, 0) & 0x0003u) == 0x0002u;
    }
    return false;
}

bool wide_int_signature(const Module& module, const Method& method, bool internal,
                        LinkedSignature& result, Type& receiver, std::vector<Type>& locals) {
    if (!linked_core_module(module) || method.has_sections || !method.il_size) return false;
    const auto owner = module.owners.at(method.token);
    const auto& name = method.name;
    const auto& type = method.type;

    // 1. System.Math::BigMul(ulong, ulong) -> UInt128
    if (type == "System.Math" && name == "BigMul" && method.parameter_count == 2 && !method.calling_convention) {
        if (method.flags != 0x96 || method.impl_flags != 0x100 || method.local_count != 1) return false;
        const auto sig = metadata::read_method_signature(module.pe, module.tables, method.token);
        const auto& c = sig.signature.children;
        Type rt; uint8_t rtag = 0;
        if (sig.generic_arity || c.size() != 3 ||
            !project_core_slot(module, c[0], false, false, false, rt, rtag) ||
            rt != Type{Kind::UInt128Bits} ||
            c[1].kind != metadata::ElementType::U8 || c[2].kind != metadata::ElementType::U8) return false;
        if (!decode_wide_locals(module, method, false, false, locals) ||
            locals != std::vector<Type>{{Kind::I64}}) return false;
        result = {{{Kind::UInt128Bits}, {{Kind::I64}, {Kind::I64}}, false}, 0x11, {11, 11}};
        receiver = {};
        return true;
    }

    // 2. Internal throw helpers: Math.ThrowNegateTwosCompOverflow, ThrowHelper.Throw*
    if (internal && !method.calling_convention && !method.parameter_count && !method.local_count && !method.impl_flags) {
        if ((type == "System.Math" && name == "ThrowNegateTwosCompOverflow") ||
            (type == "System.ThrowHelper" &&
             (name == "ThrowOverflowException" || name == "ThrowDivideByZeroException" ||
              name == "ThrowArgumentOutOfRangeException" || name == "ThrowIndexOutOfRangeException"))) {
            if (method.flags != 0x93 || signature(module.image, method) != Bytes{0, 0, 1}) return false;
            result = {{{}, {}, false}, 1, {}};
            receiver = {};
            locals.clear();
            return true;
        }
    }

    // 3. System.HashCode internal helpers (.cctor, GenerateGlobalSeed, MixEmptyState, QueueRound, MixFinal)
    if (internal && type == "System.HashCode" && !method.calling_convention) {
        if (!type_def_is(module, owner, "System", "HashCode")) return false;
        const auto raw = signature(module.image, method);
        if (name == ".cctor" && method.flags == 0x1891 && !method.impl_flags && !method.local_count &&
            raw == Bytes{0, 0, 1}) {
            result = {{{}, {}, false}, 1, {}};
            receiver = {}; locals.clear(); return true;
        }
        if (name == "GenerateGlobalSeed" && method.flags == 0x91 && !method.impl_flags && method.local_count == 1 &&
            raw == Bytes{0, 0, 9}) {
            if (!decode_wide_locals(module, method, false, false, locals) ||
                locals != std::vector<Type>{{Kind::I32}}) return false;
            result = {{{Kind::I32}, {}, false}, 9, {}};
            receiver = {}; return true;
        }
        if (name == "MixEmptyState" && method.flags == 0x91 && !method.impl_flags && !method.local_count &&
            raw == Bytes{0, 0, 9}) {
            result = {{{Kind::I32}, {}, false}, 9, {}};
            receiver = {}; locals.clear(); return true;
        }
        if (name == "QueueRound" && method.flags == 0x91 && method.impl_flags == 0x100 && !method.local_count &&
            raw == Bytes{0, 2, 9, 9, 9}) {
            result = {{{Kind::I32}, {{Kind::I32}, {Kind::I32}}, false}, 9, {9, 9}};
            receiver = {}; locals.clear(); return true;
        }
        if (name == "MixFinal" && method.flags == 0x91 && method.impl_flags == 0x100 && !method.local_count &&
            raw == Bytes{0, 1, 9, 9}) {
            result = {{{Kind::I32}, {{Kind::I32}}, false}, 9, {9}};
            receiver = {}; locals.clear(); return true;
        }
        return false;
    }

    // 4. System.Int128 & System.UInt128 methods
    const bool is_signed = type == "System.Int128";
    if (!is_signed && type != "System.UInt128") return false;
    const Kind self_kind = is_signed ? Kind::Int128Bits : Kind::UInt128Bits;
    LinkedWideLayout lay;
    if (!valid_wide_layout(module, owner, self_kind, lay)) return false;

    const bool div_helper = !is_signed && internal &&
        (name == "<op_Division>g__DivideSlow|110_2" || name == "<op_Division>g__AddDivisor|110_0" ||
         name == "<op_Division>g__DivideGuessTooBig|110_1" || name == "<op_Division>g__SubtractDivisor|110_3");
    const bool internal_only = internal &&
        (name == "get_Lower" || name == "get_Upper" || name == "LeadingZeroCountAsInt32" ||
         (is_signed && name == "ToInt128") || (!is_signed && name == "ToUInt128") || div_helper);

    if (!internal_only && !admitted_public_name(is_signed, name, method.calling_convention,
                                                static_cast<uint8_t>(method.parameter_count)))
        return false;

    // Validate exact method attributes & impl flags
    const bool inst = method.calling_convention == 0x20;
    if (inst) {
        if (name == ".ctor") {
            if (method.flags != 0x1886 || method.impl_flags || method.local_count || method.parameter_count != 2 ||
                signature(module.image, method) != Bytes{0x20, 2, 1, 11, 11}) return false;
            result = {{{}, {{Kind::I64}, {Kind::I64}}, true}, 1, {11, 11}};
            receiver = wide_value_address(self_kind);
            locals.clear();
            return true;
        }
        if (name == "get_Lower" || name == "get_Upper") {
            if (!internal || method.flags != 0x0883 || method.impl_flags || method.local_count ||
                method.parameter_count || signature(module.image, method) != Bytes{0x20, 0, 11}) return false;
            result = {{{Kind::I64}, {}, true}, 11, {}};
            receiver = wide_value_address(self_kind);
            locals.clear();
            return true;
        }
        if (name == "GetHashCode") {
            if (method.flags != 0x00c6 || method.impl_flags || method.local_count ||
                method.parameter_count || signature(module.image, method) != Bytes{0x20, 0, 8}) return false;
            result = {{{Kind::I32}, {}, true}, 8, {}};
            receiver = wide_value_address(self_kind);
            locals.clear();
            return true;
        }
        if (name == "Equals" || name == "CompareTo") {
            const auto sig = metadata::read_method_signature(module.pe, module.tables, method.token);
            const auto& c = sig.signature.children;
            if (sig.generic_arity || c.size() != 2 || method.impl_flags) return false;
            const bool eq = name == "Equals";
            if (c[0].kind != (eq ? metadata::ElementType::Boolean : metadata::ElementType::I4)) return false;
            if (c[1].kind == metadata::ElementType::Object) {
                if (method.flags != (eq ? 0x00c6u : 0x01e6u)) return false;
                if (!decode_wide_locals(module, method, false, false, locals) ||
                    locals != std::vector<Type>{{self_kind}}) return false;
                result = {{{Kind::I32}, {{Kind::Object}}, true}, static_cast<uint8_t>(eq ? 2 : 8), {0x1c}};
                receiver = wide_value_address(self_kind);
                return true;
            }
            if (c[1].kind == metadata::ElementType::ValueType && c[1].type_token == owner &&
                method.flags == 0x01e6u && !method.local_count) {
                result = {{{Kind::I32}, {{self_kind}}, true}, static_cast<uint8_t>(eq ? 2 : 8), {0x11}};
                receiver = wide_value_address(self_kind);
                locals.clear();
                return true;
            }
            return false;
        }
        return false;
    }

    if (method.calling_convention != 0 || !linked_static_body(method)) return false;
    if (name == "LeadingZeroCountAsInt32" && (method.flags != 0x0091 || method.impl_flags != 0x100)) return false;
    if ((name == "ToInt128" || name == "ToUInt128" || div_helper) &&
        (method.flags != 0x0093 || method.impl_flags != 0)) return false;
    if (!internal_only && (method.flags & 7u) != 6u) return false;

    const auto sig = metadata::read_method_signature(module.pe, module.tables, method.token);
    const auto& c = sig.signature.children;
    if (sig.generic_arity || c.size() != 1u + method.parameter_count) return false;
    const bool big_mul = name == "BigMul";
    const bool div_rem = name == "DivRem";
    Type ret_type; uint8_t ret_tag = 0;
    if (!project_core_slot(module, c[0], false, false, div_rem, ret_type, ret_tag)) return false;
    std::vector<Type> params;
    Bytes ptags;
    uint32_t out_mask = 0;
    for (size_t i = 1; i < c.size(); ++i) {
        Type pt; uint8_t ptag = 0;
        const bool byref_ok = big_mul && i == 3;
        if (!project_core_slot(module, c[i], byref_ok, div_helper, false, pt, ptag)) return false;
        if (byref_ok) {
            if (pt != wide_value_address(self_kind) || !check_out_param_flag(module, method, 3)) return false;
            out_mask |= (1u << 2);
        }
        params.push_back(pt);
        ptags.push_back(ptag);
    }
    if (!decode_wide_locals(module, method, div_helper, false, locals)) return false;
    result = {{ret_type, std::move(params), false}, ret_tag, std::move(ptags), 0, out_mask};
    receiver = {};
    return true;
}

bool span_method_signature(const Module& module, const Method& method,
                           LinkedSignature& result, Type& receiver) {
    if (!linked_core_module(module) || method.has_sections || !method.il_size || method.local_count) return false;
    const auto owner = module.owners.at(method.token);
    const bool writable = method.type == "System.Span`1";
    if (!writable && method.type != "System.ReadOnlySpan`1") return false;
    uint32_t rf = 0, lf = 0;
    if (!valid_span_layout(module, owner, writable, rf, lf)) return false;
    const auto& name = method.name;
    const auto raw = signature(module.image, method);
    const Type self_addr = writable ? linked_wide_span_address : linked_wide_ro_span_address;
    const Type elem_ref = writable ? linked_wide_u4_ref : linked_wide_ro_u4_ref;
    if (writable && name == ".ctor" && method.flags == 0x1886 && method.impl_flags == 0x100 &&
        raw == Bytes{0x20, 2, 1, 0x0f, 1, 8}) {
        result = {{{}, {{Kind::StackPtr}, {Kind::I32}}, true}, 1, {0x0f, 8}};
        receiver = self_addr;
        return true;
    }
    if (name == ".ctor" && method.flags == 0x1883 && method.impl_flags == 0x100 &&
        raw == Bytes{0x20, 2, 1, 0x10, 0x13, 0, 8}) {
        result = {{{}, {elem_ref, {Kind::I32}}, true}, 1, {0x10, 8}};
        receiver = self_addr;
        return true;
    }
    if (name == "get_Length" && method.flags == 0x0886 && !method.impl_flags && raw == Bytes{0x20, 0, 8}) {
        result = {{{Kind::I32}, {}, true}, 8, {}};
        receiver = self_addr;
        return true;
    }
    if (name == "get_Item" && method.flags == 0x0886 && method.impl_flags == 0x100) {
        if (writable ? raw != Bytes{0x20, 1, 0x10, 0x13, 0, 8}
                     : (raw.size() < 7 || raw[0] != 0x20 || raw[1] != 1 || raw[2] != 0x1f ||
                        raw[raw.size() - 4] != 0x10 || raw[raw.size() - 3] != 0x13 ||
                        raw[raw.size() - 2] != 0 || raw[raw.size() - 1] != 8))
            return false;
        result = {{elem_ref, {{Kind::I32}}, true}, 0x10, {8}};
        receiver = self_addr;
        return true;
    }
    if (writable && name == "Clear" && method.flags == 0x0086 && method.impl_flags == 0x100 &&
        raw == Bytes{0x20, 0, 1}) {
        result = {{{}, {}, true}, 1, {}};
        receiver = self_addr;
        return true;
    }
    if (writable && name == "Slice" && method.flags == 0x0086 && method.impl_flags == 0x100 &&
        (method.parameter_count == 1 || method.parameter_count == 2)) {
        const auto sig = metadata::read_method_signature(module.pe, module.tables, method.token);
        const auto& c = sig.signature.children;
        if (sig.generic_arity || c.size() != 1u + method.parameter_count ||
            c[0].kind != metadata::ElementType::GenericInst || c[0].children.size() != 2 ||
            c[0].children[0].kind != metadata::ElementType::ValueType || c[0].children[0].type_token != owner ||
            c[0].children[1].kind != metadata::ElementType::Var || c[0].children[1].variable != 0 ||
            c[1].kind != metadata::ElementType::I4 ||
            (method.parameter_count == 2 && c[2].kind != metadata::ElementType::I4)) return false;
        result = {{linked_wide_int_span, std::vector<Type>(method.parameter_count, Type{Kind::I32}), true},
                  0x15, Bytes(method.parameter_count, 8)};
        receiver = self_addr;
        return true;
    }
    if (writable && name == "op_Implicit" && method.flags == 0x0896 && !method.impl_flags &&
        method.parameter_count == 1) {
        const auto sig = metadata::read_method_signature(module.pe, module.tables, method.token);
        const auto& c = sig.signature.children;
        uint32_t rf2 = 0, lf2 = 0;
        if (sig.generic_arity || c.size() != 2 ||
            c[0].kind != metadata::ElementType::GenericInst || c[0].children.size() != 2 ||
            c[0].children[0].kind != metadata::ElementType::ValueType ||
            !valid_span_layout(module, c[0].children[0].type_token, false, rf2, lf2) ||
            c[0].children[1].kind != metadata::ElementType::Var || c[0].children[1].variable != 0 ||
            c[1].kind != metadata::ElementType::GenericInst || c[1].children.size() != 2 ||
            c[1].children[0].kind != metadata::ElementType::ValueType || c[1].children[0].type_token != owner ||
            c[1].children[1].kind != metadata::ElementType::Var || c[1].children[1].variable != 0)
            return false;
        result = {{linked_wide_ro_span, {linked_wide_int_span}, false}, 0x15, {0x15}};
        receiver = {};
        return true;
    }
    return false;
}

bool tuple_ctor_signature(const Module& module, const Method& method, uint8_t tag,
                          LinkedSignature& result, Type& receiver) {
    if (!linked_core_module(module) || method.has_sections || !method.il_size || method.local_count ||
        method.type != "System.ValueTuple`2" || method.name != ".ctor" ||
        method.flags != 0x1886 || method.impl_flags || method.calling_convention != 0x20 ||
        method.parameter_count != 2 || (tag != linked_int128_tag && tag != linked_uint128_tag) ||
        signature(module.image, method) != Bytes{0x20, 2, 1, 0x13, 0, 0x13, 1})
        return false;
    const auto owner = module.owners.at(method.token);
    if (!type_def_is(module, owner, "System", "ValueTuple`2") || !module.classes.at(owner).generic)
        return false;
    const Kind k = tag == linked_int128_tag ? Kind::Int128Bits : Kind::UInt128Bits;
    result = {{{}, {{k}, {k}}, true}, 1, {0x11, 0x11}};
    receiver = wide_tuple_address(tag);
    return true;
}

bool min_max_signature(const Module& module, const Method& method, uint8_t tag, LinkedSignature& result) {
    if (!linked_core_module(module) || method.has_sections || !method.il_size || method.local_count ||
        method.type != "System.Math" || method.name != "ThrowMinMaxException" ||
        method.flags != 0x0093 || method.impl_flags || method.calling_convention != 0x10 ||
        method.parameter_count != 2 || (tag != linked_int128_tag && tag != linked_uint128_tag) ||
        signature(module.image, method) != Bytes{0x10, 1, 2, 1, 0x1e, 0, 0x1e, 0})
        return false;
    const Kind k = tag == linked_int128_tag ? Kind::Int128Bits : Kind::UInt128Bits;
    result = {{{}, {{k}, {k}}, false}, 1, {tag, tag}};
    return true;
}

bool hash_combine_signature(const Module& module, const Method& method,
                            LinkedSignature& result, std::vector<Type>& locals) {
    if (!linked_core_module(module) || method.has_sections || !method.il_size ||
        method.type != "System.HashCode" || method.name != "Combine" ||
        method.flags != 0x0096 || method.impl_flags || method.calling_convention != 0x10 ||
        method.parameter_count != 2 || method.local_count != 4 ||
        signature(module.image, method) != Bytes{0x10, 2, 2, 8, 0x1e, 0, 0x1e, 1})
        return false;
    if (!type_def_is(module, module.owners.at(method.token), "System", "HashCode")) return false;
    if (!decode_wide_locals(module, method, false, true, locals) ||
        locals != std::vector<Type>{{Kind::I32}, {Kind::I32}, {Kind::I64}, {Kind::I64}})
        return false;
    result = {{{Kind::I32}, {{Kind::I64}, {Kind::I64}}, false}, 8, {11, 11}};
    return true;
}

// Resolve CoreLib-internal MemberRef on Span<uint>/ReadOnlySpan<uint> or ValueTuple<Int128/UInt128>.
const Method* internal_member_ref(const LinkedFunction& body, uint32_t token,
                                  LinkedArguments& closed, bool& is_span) {
    const auto& module = *body.module;
    const auto& t = module.tables;
    const auto row = token & 0xffffffu;
    if ((token >> 24) != 10 || !row || row > t.count(10)) return nullptr;
    const auto parent = t.get(10, row, 0);
    if ((parent & 7u) != 4) return nullptr;
    const auto spec_rid = parent >> 3;
    if (!spec_rid || spec_rid > t.count(27)) return nullptr;
    const auto spec_blob = t.blob(t.get(27, spec_rid, 0));
    const auto type = metadata::decode_type_spec(
        module.image.bytes.data() + spec_blob.offset, spec_blob.size, spec_blob.offset,
        {t.count(2), t.count(1), body.wide_int_span() ? 1u : 0u, 0});
    if (type.kind != metadata::ElementType::GenericInst || type.children.size() < 2 ||
        type.children[0].kind != metadata::ElementType::ValueType) return nullptr;
    const auto def = type.children[0].type_token;
    if ((def >> 24) != 2) return nullptr;
    const auto mname = t.string(t.get(10, row, 1));
    const auto msig = blob(module, 10, row, 2);

    const auto find_method = [&](uint32_t type_tok) -> const Method* {
        const auto trid = type_tok & 0xffffffu;
        const auto start = t.get(2, trid, 5);
        const auto end = trid == t.count(2) ? t.count(6) + 1 : t.get(2, trid + 1, 5);
        for (auto m = start; m < end; ++m) {
            const auto& cand = definition(module.image, 0x06000000u | m);
            if (cand.name == mname && signature(module.image, cand) == msig) return &cand;
        }
        return nullptr;
    };

    // Case A: ValueTuple<Int128, Int128>::.ctor or ValueTuple<UInt128, UInt128>::.ctor
    if (type.children.size() == 3 && type_def_is(module, def, "System", "ValueTuple`2") &&
        mname == ".ctor" && msig == Bytes{0x20, 2, 1, 0x13, 0, 0x13, 1}) {
        Type a, b; uint8_t ta = 0, tb = 0;
        if (!project_core_slot(module, type.children[1], false, false, false, a, ta) ||
            !project_core_slot(module, type.children[2], false, false, false, b, tb) ||
            a != b || !linked_wide_integer(a.kind)) return nullptr;
        const uint8_t tag = a.kind == Kind::Int128Bits ? linked_int128_tag : linked_uint128_tag;
        closed = {{tag, tag}, {}};
        is_span = false;
        return find_method(def);
    }

    // Case B: Span<uint> / ReadOnlySpan<uint> in DivideSlow or Span<T> self-calls
    if (type.children.size() == 2 && (body.wide_int_div_slow() || body.wide_int_span())) {
        uint32_t rf = 0, lf = 0;
        const bool is_span_def = valid_span_layout(module, def, true, rf, lf);
        const bool is_ro_def = !is_span_def && valid_span_layout(module, def, false, rf, lf);
        if (!is_span_def && !is_ro_def) return nullptr;
        const bool ok_arg = body.wide_int_div_slow()
            ? type.children[1].kind == metadata::ElementType::U4
            : (type.children[1].kind == metadata::ElementType::Var && type.children[1].variable == 0);
        if (!ok_arg) return nullptr;
        closed = {{linked_wide_span_tag}, {}};
        is_span = true;
        return find_method(def);
    }
    return nullptr;
}

// Resolve wide-int CoreLib services (Unsafe.WriteUnaligned<uint>, Unsafe.Add<uint>,
// Unsafe.As<uint,byte>, SpanHelpers.ClearWithoutReferences, RuntimeHelpers.IsReferenceOrContainsReferences,
// Interop.GetRandomBytes).
bool wide_service(const LinkedFunction& body, const Method& method, uint32_t op,
                  const Bytes& args, LinkedEdge& edge) {
    if (op != 0x28) return false;
    const auto& module = *body.module;
    const auto raw = signature(module.image, method);
    if (body.wide_int_div_slow() && method.type == "System.Runtime.CompilerServices.Unsafe" &&
        method.name == "WriteUnaligned" && method.flags == 0x0096 && method.impl_flags == 0x0100 &&
        raw == Bytes{0x10, 1, 2, 1, 0x10, 5, 0x1e, 0} && args == Bytes{0x0a, 1, 9}) {
        edge.kind = LinkedKind::WriteUnalignedU4;
        edge.service = &method;
        edge.signature = {{}, {{Kind::StackPtr}, {Kind::I32}}, false};
        return true;
    }
    if (body.wide_int_span() && method.type == "System.Runtime.CompilerServices.RuntimeHelpers" &&
        method.name == "IsReferenceOrContainsReferences" && method.flags == 0x0096 && !method.impl_flags &&
        raw == Bytes{0x10, 1, 0, 2} && args == Bytes{0x0a, 1, 0x13, 0}) {
        edge.kind = LinkedKind::Capability;
        edge.service = &method;
        return true;
    }
    if (body.wide_int_span() && method.type == "System.Runtime.CompilerServices.Unsafe" &&
        method.name == "Add" && method.flags == 0x0096 && method.impl_flags == 0x0100 &&
        (raw == Bytes{0x10, 1, 2, 0x10, 0x1e, 0, 0x10, 0x1e, 0, 0x18} ||
         raw == Bytes{0x10, 1, 2, 0x10, 0x1e, 0, 0x10, 0x1e, 0, 0x19}) &&
        args == Bytes{0x0a, 1, 0x13, 0}) {
        const Type ref = body.receiver == linked_wide_span_address ? linked_wide_u4_ref : linked_wide_ro_u4_ref;
        const Type nuint{sizeof(void*) == 8 ? Kind::I64 : Kind::I32};
        edge.kind = LinkedKind::AddOffset;
        edge.service = &method;
        edge.signature = {ref, {ref, nuint}, false};
        return true;
    }
    if (body.wide_int_span() && method.type == "System.Runtime.CompilerServices.Unsafe" &&
        method.name == "As" && method.flags == 0x0096 && method.impl_flags == 0x0100 &&
        raw == Bytes{0x10, 2, 1, 0x10, 0x1e, 1, 0x10, 0x1e, 0} && args == Bytes{0x0a, 2, 0x13, 0, 5}) {
        edge.kind = LinkedKind::AsByteReference;
        edge.service = &method;
        edge.signature = {linked_wide_u4_ref, {linked_wide_u4_ref}, false};
        return true;
    }
    if (body.wide_int_span() && method.type == "System.SpanHelpers" &&
        method.name == "ClearWithoutReferences" && method.flags == 0x0096 && !method.impl_flags &&
        raw == Bytes{0, 2, 1, 0x10, 5, 0x19} && args.empty()) {
        const Type nuint{sizeof(void*) == 8 ? Kind::I64 : Kind::I32};
        edge.kind = LinkedKind::ClearU4Span;
        edge.service = &method;
        edge.signature = {{}, {linked_wide_u4_ref, nuint}, false};
        return true;
    }
    if (body.wide_int_hash_helper() && body.function.method->name == "GenerateGlobalSeed" &&
        method.type == "Interop" && method.name == "GetRandomBytes" &&
        method.flags == 0x0093 && !method.impl_flags &&
        raw == Bytes{0, 2, 1, 0x0f, 5, 8} && args.empty()) {
        edge.kind = LinkedKind::RandomBytes;
        edge.service = &method;
        edge.signature = {{}, {linked_u4_address, {Kind::I32}}, false};
        return true;
    }
    return false;
}

// Validate field / ldobj / stobj / initobj / box edges inside wide-int CoreLib bodies.
bool field_or_value_edge(const LinkedFunction& body, const Instruction& ins, LinkedEdge& edge) {
    const auto& module = *body.module;
    const auto owner = body.function.owner;
    const auto& t = module.tables;

    // 1. HashCode::s_seed (ldsfld in MixEmptyState, stsfld in .cctor)
    if (body.wide_int_hash_helper() && (ins.op == 0x7e || ins.op == 0x80)) {
        const bool store = ins.op == 0x80;
        if (store != (body.function.method->name == ".cctor") ||
            (!store && body.function.method->name != "MixEmptyState") ||
            !valid_hash_seed_field(module, owner, ins.operand))
            return false;
        edge.field = LinkedField::HashSeed;
        edge.kind = store ? LinkedKind::StoreField : LinkedKind::LoadField;
        edge.signature = store ? Signature{{}, {{Kind::I32}}, false} : Signature{{Kind::I32}, {}, false};
        return true;
    }

    // 2. HashCode::Combine<ulong, ulong>: initobj !!0/!!1, ldobj !!0/!!1, box !!0/!!1
    if (body.wide_int_hash_combine() && (ins.op == 0xfe15 || ins.op == 0x71 || ins.op == 0x8c)) {
        const auto row = ins.operand & 0xffffffu;
        if ((ins.operand >> 24) != 27 || !row || row > t.count(27)) return false;
        const auto b = blob(module, 27, row, 0);
        if (b != Bytes{0x1e, 0} && b != Bytes{0x1e, 1}) return false;
        if (ins.op == 0xfe15) {
            edge.kind = LinkedKind::InitializeValue;
            edge.signature = {{}, {{Kind::NativeAddress, 11}}, false};
        } else if (ins.op == 0x71) {
            edge.kind = LinkedKind::LoadValue;
            edge.signature = {{Kind::I64}, {{Kind::NativeAddress, 11}}, false};
        } else {
            edge.kind = LinkedKind::Box;
            edge.element = 11;
            edge.signature = {{Kind::Object}, {{Kind::I64}}, false};
        }
        return true;
    }

    // 3. Math::ThrowMinMaxException<Int128/UInt128>: box !!0
    if (body.wide_int_min_max() && ins.op == 0x8c) {
        const auto row = ins.operand & 0xffffffu;
        if ((ins.operand >> 24) != 27 || !row || row > t.count(27) ||
            blob(module, 27, row, 0) != Bytes{0x1e, 0}) return false;
        const uint8_t tag = body.slots.parameters[0];
        const Kind k = tag == linked_int128_tag ? Kind::Int128Bits : Kind::UInt128Bits;
        edge.kind = LinkedKind::WideBox;
        edge.element = tag;
        edge.signature = {{Kind::Object}, {{k}}, false};
        return true;
    }

    // 4. ValueTuple<Int128/UInt128, ...>::.ctor: stfld Item1 / Item2 (MemberRef on ValueTuple<!0, !1>)
    if (body.wide_int_tuple_ctor() && ins.op == 0x7d) {
        const auto row = ins.operand & 0xffffffu;
        if ((ins.operand >> 24) != 10 || !row || row > t.count(10)) return false;
        const auto parent = t.get(10, row, 0);
        if ((parent & 7u) != 4 || !(parent >> 3) || (parent >> 3) > t.count(27)) return false;
        const auto sblob = t.blob(t.get(27, parent >> 3, 0));
        const auto spec = metadata::decode_type_spec(
            module.image.bytes.data() + sblob.offset, sblob.size, sblob.offset,
            {t.count(2), t.count(1), 2u, 0});
        if (spec.kind != metadata::ElementType::GenericInst || spec.children.size() != 3 ||
            spec.children[0].kind != metadata::ElementType::ValueType ||
            spec.children[0].type_token != owner ||
            spec.children[1].kind != metadata::ElementType::Var || spec.children[1].variable != 0 ||
            spec.children[2].kind != metadata::ElementType::Var || spec.children[2].variable != 1)
            return false;
        const auto fname = t.string(t.get(10, row, 1));
        const auto fsig = blob(module, 10, row, 2);
        const uint8_t tag = body.arguments.declaring[0];
        const Kind k = tag == linked_int128_tag ? Kind::Int128Bits : Kind::UInt128Bits;
        if (fname == "Item1" && fsig == Bytes{6, 0x13, 0}) edge.field = LinkedField::TupleItem1;
        else if (fname == "Item2" && fsig == Bytes{6, 0x13, 1}) edge.field = LinkedField::TupleItem2;
        else return false;
        edge.kind = LinkedKind::StoreField;
        edge.signature = {{}, {body.receiver, {k}}, false};
        return true;
    }

    // 5. Span<uint> / ReadOnlySpan<uint>: ldfld/stfld _reference / _length
    if (body.wide_int_span() && (ins.op == 0x7b || ins.op == 0x7d)) {
        const bool store = ins.op == 0x7d;
        if (store != body.wide_int_span_ctor()) return false;
        const auto row = ins.operand & 0xffffffu;
        if ((ins.operand >> 24) != 10 || !row || row > t.count(10)) return false;
        const auto parent = t.get(10, row, 0);
        if ((parent & 7u) != 4 || !(parent >> 3) || (parent >> 3) > t.count(27)) return false;
        const auto sblob = t.blob(t.get(27, parent >> 3, 0));
        const auto spec = metadata::decode_type_spec(
            module.image.bytes.data() + sblob.offset, sblob.size, sblob.offset,
            {t.count(2), t.count(1), 1u, 0});
        if (spec.kind != metadata::ElementType::GenericInst || spec.children.size() != 2 ||
            spec.children[0].kind != metadata::ElementType::ValueType ||
            spec.children[0].type_token != owner ||
            spec.children[1].kind != metadata::ElementType::Var || spec.children[1].variable != 0)
            return false;
        const auto fname = t.string(t.get(10, row, 1));
        const auto fsig = blob(module, 10, row, 2);
        const bool writable = body.function.method->type == "System.Span`1";
        const Type ref_t = writable ? linked_wide_u4_ref : linked_wide_ro_u4_ref;
        const bool is_ref = fname == "_reference" && fsig == Bytes{6, 0x10, 0x13, 0};
        const bool is_len = fname == "_length" && fsig == Bytes{6, 8};
        if (!is_ref && !is_len) return false;
        edge.field = is_ref ? LinkedField::SpanReference : LinkedField::SpanLength;
        if (store) {
            const bool ptr_ctor = body.function.signature.parameters.front() == Type{Kind::StackPtr};
            edge.kind = LinkedKind::StoreField;
            edge.signature = {{}, {body.receiver, is_ref ? (ptr_ctor ? Type{Kind::StackPtr} : ref_t) : Type{Kind::I32}}, false};
        } else {
            const bool implicit_conv = !body.function.signature.instance && body.function.method->name == "op_Implicit";
            const Type recv = implicit_conv ? (is_ref ? linked_wide_span_address : linked_wide_int_span) : body.receiver;
            edge.kind = LinkedKind::LoadField;
            edge.signature = {is_ref ? ref_t : Type{Kind::I32}, {recv}, false};
        }
        return true;
    }

    // 6. System.Int128 / System.UInt128: _lower/_upper ldfld/stfld, ldobj, stobj, initobj
    if (!body.wide_int_owner_method()) return false;
    const Kind self_kind = body.function.method->type == "System.Int128" ? Kind::Int128Bits : Kind::UInt128Bits;
    LinkedWideLayout lay;
    if (!valid_wide_layout(module, owner, self_kind, lay)) return false;

    if (ins.op == 0x7b || ins.op == 0x7d) {
        const bool store = ins.op == 0x7d;
        if (store != body.wide_int_ctor()) return false;
        // A static method on Int128 can also read fields of UInt128 (or vice versa) if passed as a value.
        Kind field_kind = self_kind;
        LinkedWideLayout target_lay = lay;
        const auto fowner = module.owners.find(ins.operand);
        if (fowner == module.owners.end()) return false;
        if (fowner->second != owner) {
            if (store) return false;
            field_kind = self_kind == Kind::Int128Bits ? Kind::UInt128Bits : Kind::Int128Bits;
            if (!valid_wide_layout(module, fowner->second, field_kind, target_lay)) return false;
        }
        if (ins.operand != target_lay.low && ins.operand != target_lay.high) return false;
        edge.field = ins.operand == target_lay.low ? LinkedField::WideLower : LinkedField::WideUpper;
        if (store) {
            edge.kind = LinkedKind::StoreField;
            edge.signature = {{}, {body.receiver, {Kind::I64}}, false};
        } else {
            edge.kind = LinkedKind::LoadField;
            const Type recv = body.function.signature.instance ? body.receiver : Type{field_kind};
            edge.signature = {{Kind::I64}, {recv}, false};
        }
        return true;
    }
    if (ins.op == 0x71 && body.wide_int_typed_compare() && ins.operand == owner) {
        edge.kind = LinkedKind::LoadValue;
        edge.signature = {{self_kind}, {body.receiver}, false};
        return true;
    }
    if (ins.op == 0x81 && body.function.method->name == "BigMul" &&
        body.slots.out_parameters == (1u << 2) && ins.operand == owner) {
        edge.kind = LinkedKind::StoreValue;
        edge.signature = {{}, {wide_value_address(self_kind), {self_kind}}, false};
        return true;
    }
    if (ins.op == 0xfe15 && !body.function.signature.instance && ins.operand == owner &&
        (body.function.method->name == "get_Zero" || body.function.method->name == "Sign")) {
        edge.kind = LinkedKind::InitializeValue;
        edge.signature = {{}, {wide_value_address(self_kind)}, false};
        return true;
    }
    return false;
}

bool valid_body(const LinkedFunction& body) {
    if (!body.module || !body.function.method || !linked_core_module(*body.module)) return false;
    const auto& module = *body.module;
    const auto& method = *body.function.method;
    const auto& fn = body.function;
    LinkedSignature expected;
    Type recv{};
    std::vector<Type> locals;
    bool ok = false;
    if (body.wide_int_span()) {
        ok = span_method_signature(module, method, expected, recv);
    } else if (body.wide_int_tuple_ctor()) {
        ok = tuple_ctor_signature(module, method, body.arguments.declaring[0], expected, recv);
    } else if (body.wide_int_min_max()) {
        ok = min_max_signature(module, method, body.slots.parameters[0], expected);
    } else if (body.wide_int_hash_combine()) {
        ok = hash_combine_signature(module, method, expected, locals);
    } else {
        ok = wide_int_signature(module, method, true, expected, recv, locals);
    }
    return ok && recv == body.receiver && locals == fn.locals &&
           indirect::equal(expected.signature, fn.signature) &&
           indirect::equal(expected.signature, body.slots.signature) &&
           expected.result == body.slots.result && expected.parameters == body.slots.parameters &&
           expected.out_parameters == body.slots.out_parameters &&
           expected.readonly_parameters == body.slots.readonly_parameters;
}

const Method* uint64_hash_method(const Module& module) {
    const auto& t = module.tables;
    for (uint32_t row = 1; row <= t.count(2); ++row) {
        if (t.string(t.get(2, row, 1)) != "UInt64" || t.string(t.get(2, row, 2)) != "System") continue;
        const auto start = t.get(2, row, 5);
        const auto end = row == t.count(2) ? t.count(6) + 1 : t.get(2, row + 1, 5);
        for (auto m = start; m < end; ++m) {
            const auto& cand = definition(module.image, 0x06000000u | m);
            if (cand.name == "GetHashCode" && cand.flags == 0xc6 && !cand.impl_flags &&
                signature(module.image, cand) == Bytes{0x20, 0, 8})
                return &cand;
        }
    }
    return nullptr;
}

uint8_t min_max_wide_arg(const Module& module, const Bytes& args) {
    if (args.size() < 4 || args[0] != 0x0a || args[1] != 1 || args[2] != 0x11) return 0;
    size_t pos = 3;
    const auto coded = metadata::accessor::compressed(metadata::ByteReader(args), pos);
    if (pos != args.size() || (coded & 3u) || !(coded >> 2) || (coded >> 2) > 0xffffffu) return 0;
    const uint32_t tok = 0x02000000u | (coded >> 2);
    LinkedWideLayout lay;
    if (type_def_is(module, tok, "System", "Int128") && valid_wide_layout(module, tok, Kind::Int128Bits, lay))
        return linked_int128_tag;
    if (type_def_is(module, tok, "System", "UInt128") && valid_wide_layout(module, tok, Kind::UInt128Bits, lay))
        return linked_uint128_tag;
    return 0;
}

// Re-verify an outgoing call/newobj/callvirt edge from any wide-int family body.
bool valid_call_edge(const LinkedFunction& body, const Instruction& ins, const LinkedEdge& edge) {
    const auto& module = *body.module;
    if (!valid_body(body)) return false;
    // Constrained callvirt Object::GetHashCode -> UInt64::GetHashCode inside HashCode::Combine<ulong, ulong>
    if (body.wide_int_hash_combine() && ins.op == 0x6f && ins.constraint) {
        const auto row = ins.constraint & 0xffffffu;
        if ((ins.constraint >> 24) != 27 || !row || row > module.tables.count(27)) return false;
        const auto b = blob(module, 27, row, 0);
        if (b != Bytes{0x1e, 0} && b != Bytes{0x1e, 1}) return false;
        const auto* target = edge.target;
        return ins.operand >> 24 == 6 && definition(module.image, ins.operand).type == "System.Object" &&
               definition(module.image, ins.operand).name == "GetHashCode" &&
               edge.kind == LinkedKind::Call && !edge.service && !edge.exception && target &&
               target->module == &module && target->function.method->type == "System.UInt64" &&
               target->function.method->name == "GetHashCode" && valid_linked_internal(*target) &&
               indirect::equal(edge.signature, target->function.signature);
    }
    // MemberRef calls on Span<uint>/ReadOnlySpan<uint> or ValueTuple<Int128/UInt128>
    if ((ins.operand >> 24) == 10) {
        LinkedArguments closed;
        bool is_span = false;
        const auto* method = internal_member_ref(body, ins.operand, closed, is_span);
        const auto* target = edge.target;
        if (!method || !target || target->module != &module || target->function.method != method ||
            !(target->arguments == closed) || edge.service || edge.exception || !valid_body(*target))
            return false;
        if (ins.op == 0x73) {
            if (edge.kind != LinkedKind::ValueCtor || edge.signature.instance ||
                edge.signature.parameters != target->function.signature.parameters) return false;
            if (is_span) {
                const Type st = method->type == "System.Span`1" ? linked_wide_int_span : linked_wide_ro_span;
                return edge.signature.result == st;
            }
            return edge.signature.result == body.function.signature.result;
        }
        return ins.op == 0x28 && edge.kind == LinkedKind::Call &&
               indirect::equal(edge.signature, target->function.signature);
    }
    // MethodDef or MethodSpec
    uint32_t local = ins.operand;
    Bytes args;
    if ((local >> 24) == 43) {
        const auto row = local & 0xffffffu;
        if (!row || row > module.tables.count(43)) return false;
        args = blob(module, 43, row, 1);
        const auto coded = module.tables.get(43, row, 0);
        if ((coded & 1u) || args.empty() || (coded >> 1) > 0xffffffu) return false;
        local = 0x06000000u | (coded >> 1);
    }
    if ((local >> 24) != 6 || !(local & 0xffffffu) || (local & 0xffffffu) > module.image.methods.size())
        return false;
    const auto& method = definition(module.image, local);
    if (edge.service == &method) {
        LinkedEdge expected;
        if (wide_service(body, method, ins.op, args, expected))
            return !edge.target && !edge.exception && edge.kind == expected.kind &&
                   indirect::equal(edge.signature, expected.signature);
        return !edge.target &&
               service(expected, method, ins.op, signature(module.image, method), args, *body.function.method) &&
               edge.kind == expected.kind && edge.exception == expected.exception &&
               indirect::equal(edge.signature, expected.signature);
    }
    const auto* target = edge.target;
    if (!target || target->module != &module || target->function.method != &method ||
        edge.service || edge.exception) return false;
    if (ins.op == 0x73) {
        return edge.kind == LinkedKind::ValueCtor && target->wide_int_ctor() && valid_body(*target) &&
               !edge.signature.instance && edge.signature.result == Type{target->wide_int_kind()} &&
               edge.signature.parameters == target->function.signature.parameters;
    }
    if (ins.op != 0x28 || edge.kind != LinkedKind::Call) return false;
    if (!indirect::equal(edge.signature, target->function.signature)) return false;
    if (target->wide_int_call()) return valid_body(*target);
    if (valid_linked_internal(*target)) return true;
    LinkedSignature expected;
    return target->bindings && target->arguments.empty() && !target->borrow &&
           target->receiver == Type{} &&
           target->bindings->signature(module.image, method, 0, true, expected) &&
           indirect::equal(expected.signature, target->function.signature) &&
           indirect::equal(expected.signature, target->slots.signature) &&
           expected.result == target->slots.result && expected.parameters == target->slots.parameters &&
           expected.out_parameters == target->slots.out_parameters &&
           expected.readonly_parameters == target->slots.readonly_parameters;
}

bool span_ctor_instruction(const Instruction& ins, const LinkedFunction& body) {
    const auto op = ins.op;
    if (op == 0 || op == 0x2a || op == 0x7d || ((op >= 0x02 && op <= 0x05) && ins.operand <= 2)) return true;
    if (body.function.signature.parameters.front() == Type{Kind::StackPtr}) {
        return op == 0x16 || op == 0x28 || op == 0x2b || op == 0x2c || (op >= 0x2e && op <= 0x3a);
    }
    return false;
}

}  // namespace linked_wide_int
