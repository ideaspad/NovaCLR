// Included inside namespace novaclr::vm by managed_calls.cpp.
// Structurally binds and validates original .NET 10.0.14 CoreLib IL for
// System.HashCode and all reachable CoreLib GetHashCode/Marvin/Enum/Nullable
// callees. Zero hardcoded metadata RIDs; exact CoreLib & System.Runtime
// SHA-256 verification via Index::require_runtime_provider.

namespace typed {
namespace hash_code_detail {

constexpr uint32_t hc_rid_mask = 0x00ffffffu;
constexpr std::string_view hc_runtime_id =
    "System.Runtime, Version=10.0.0.0, Culture=neutral, PublicKeyToken=b03f5f7f11d50a3a, Flags=0";
constexpr std::string_view hc_core_id =
    "System.Private.CoreLib, Version=10.0.0.0, Culture=neutral, PublicKeyToken=7cec85d7bea7798e, Flags=0";

[[noreturn]] void hc_fail(int32_t status, const char* reason) {
    throw metadata::ParseError{status, 0, reason};
}

void hc_require(bool ok, const char* reason, int32_t status = 4) {
    if (!ok) hc_fail(status, reason);
}

bool hc_blob_eq(const Module& mod, metadata::FileRange range, std::initializer_list<uint8_t> bytes) {
    if (range.size != bytes.size()) return false;
    const auto* p = mod.image.bytes.data() + range.offset;
    size_t i = 0;
    for (uint8_t b : bytes) {
        if (p[i++] != b) return false;
    }
    return true;
}

bool hc_sig_eq(const std::vector<uint8_t>& sig, std::initializer_list<uint8_t> bytes) {
    if (sig.size() != bytes.size()) return false;
    size_t i = 0;
    for (uint8_t b : bytes) {
        if (sig[i++] != b) return false;
    }
    return true;
}

bool hc_runtime_or_core_ref(const Module& mod, uint32_t token, std::string_view ns, std::string_view name) {
    if ((token >> 24) != 1) return false;
    const uint32_t row = token & hc_rid_mask;
    if (!row || row > mod.tables.count(1)) return false;
    if (mod.tables.string(mod.tables.get(1, row, 1)) != name ||
        mod.tables.string(mod.tables.get(1, row, 2)) != ns) return false;
    const uint32_t scope = mod.tables.get(1, row, 0);
    if ((scope & 3u) != 2u) return false;
    const auto asm_id = metadata::read_assembly_ref(mod.pe, mod.tables, scope >> 2);
    return asm_id == hc_runtime_id || asm_id == hc_core_id;
}

std::string hc_core_type_name(const Module& mod, uint32_t rid) {
    const auto& t = mod.tables;
    std::string name(t.string(t.get(2, rid, 1)));
    const auto ns = t.string(t.get(2, rid, 2));
    // Check NestedClass table (41) for enclosing type.
    for (uint32_t row = 1; row <= t.count(41); ++row) {
        if (t.get(41, row, 0) == rid) {
            return hc_core_type_name(mod, t.get(41, row, 1)) + "+" + name;
        }
    }
    if (!ns.empty()) return std::string(ns) + "." + name;
    return name;
}

uint32_t hc_find_core_type(const Module& core, std::string_view full_name) {
    const auto& t = core.tables;
    const auto dot = full_name.rfind('.');
    const auto plus = full_name.rfind('+');
    const bool nested = plus != std::string_view::npos;
    const auto leaf = nested ? full_name.substr(plus + 1)
                             : (dot == std::string_view::npos ? full_name : full_name.substr(dot + 1));
    const auto ns = nested ? std::string_view{}
                           : (dot == std::string_view::npos ? std::string_view{} : full_name.substr(0, dot));
    uint32_t found = 0;
    for (uint32_t rid = 1; rid <= t.count(2); ++rid) {
        if (t.string(t.get(2, rid, 1)) != leaf) continue;
        if (!nested && t.string(t.get(2, rid, 2)) != ns) continue;
        if (hc_core_type_name(core, rid) != full_name) continue;
        hc_require(!found, "duplicate CoreLib type for HashCode");
        found = 0x02000000u | rid;
    }
    hc_require(found != 0, "missing CoreLib type for HashCode");
    return found;
}

uint32_t hc_find_core_field(const Module& core, uint32_t owner_type, std::string_view name,
                            std::initializer_list<uint8_t> sig) {
    const auto& t = core.tables;
    const uint32_t rid = owner_type & hc_rid_mask;
    const uint32_t begin = t.get(2, rid, 4);
    const uint32_t end = rid == t.count(2) ? t.count(4) + 1 : t.get(2, rid + 1, 4);
    uint32_t found = 0;
    for (uint32_t f = begin; f < end; ++f) {
        if (t.string(t.get(4, f, 1)) != name) continue;
        if (!hc_blob_eq(core, t.blob(t.get(4, f, 2)), sig)) continue;
        hc_require(!found, "duplicate CoreLib field for HashCode");
        found = 0x04000000u | f;
    }
    hc_require(found != 0, "missing CoreLib field for HashCode");
    return found;
}

uint32_t hc_find_core_method(const Module& core, uint32_t owner_type, std::string_view name,
                             uint16_t flags, uint16_t impl, const std::vector<uint8_t>& sig) {
    const auto& t = core.tables;
    const uint32_t rid = owner_type & hc_rid_mask;
    const uint32_t begin = t.get(2, rid, 5);
    const uint32_t end = rid == t.count(2) ? t.count(6) + 1 : t.get(2, rid + 1, 5);
    uint32_t found = 0;
    for (uint32_t m = begin; m < end; ++m) {
        if (t.string(t.get(6, m, 3)) != name) continue;
        if (t.get(6, m, 2) != flags || t.get(6, m, 1) != impl) continue;
        const auto range = t.blob(t.get(6, m, 4));
        if (range.size != sig.size()) continue;
        const auto* p = core.image.bytes.data() + range.offset;
        if (!std::equal(sig.begin(), sig.end(), p)) continue;
        hc_require(!found, "duplicate CoreLib method for HashCode");
        found = 0x06000000u | m;
    }
    hc_require(found != 0, "missing CoreLib method for HashCode");
    return found;
}

uint32_t hc_find_core_method_by_name(const Module& core, uint32_t owner_type, std::string_view name) {
    const auto& t = core.tables;
    const uint32_t rid = owner_type & hc_rid_mask;
    const uint32_t begin = t.get(2, rid, 5);
    const uint32_t end = rid == t.count(2) ? t.count(6) + 1 : t.get(2, rid + 1, 5);
    uint32_t found = 0;
    for (uint32_t m = begin; m < end; ++m) {
        if (t.string(t.get(6, m, 3)) != name) continue;
        hc_require(!found, "duplicate CoreLib method match for HashCode");
        found = 0x06000000u | m;
    }
    hc_require(found != 0, "missing CoreLib method match for HashCode");
    return found;
}

void hc_encode_compressed(std::vector<uint8_t>& out, uint32_t value) {
    if (value < 0x80u) {
        out.push_back(static_cast<uint8_t>(value));
    } else if (value < 0x4000u) {
        out.push_back(static_cast<uint8_t>(0x80u | (value >> 8)));
        out.push_back(static_cast<uint8_t>(value & 0xffu));
    } else {
        out.push_back(static_cast<uint8_t>(0xc0u | (value >> 24)));
        out.push_back(static_cast<uint8_t>((value >> 16) & 0xffu));
        out.push_back(static_cast<uint8_t>((value >> 8) & 0xffu));
        out.push_back(static_cast<uint8_t>(value & 0xffu));
    }
}

void hc_encode_typedef(std::vector<uint8_t>& out, uint32_t type_def) {
    hc_encode_compressed(out, (type_def & hc_rid_mask) << 2);
}

uint32_t hc_read_compressed(const uint8_t*& p, const uint8_t* end) {
    hc_require(p < end, "truncated compressed integer");
    const uint8_t b0 = *p++;
    if ((b0 & 0x80u) == 0) return b0;
    if ((b0 & 0xc0u) == 0x80u) {
        hc_require(p < end, "truncated 2-byte compressed integer");
        return (static_cast<uint32_t>(b0 & 0x3fu) << 8) | *p++;
    }
    hc_require((b0 & 0xe0u) == 0xc0u && end - p >= 3, "truncated 4-byte compressed integer");
    const uint32_t v = (static_cast<uint32_t>(b0 & 0x1fu) << 24) |
                       (static_cast<uint32_t>(p[0]) << 16) |
                       (static_cast<uint32_t>(p[1]) << 8) | p[2];
    p += 3;
    return v;
}

uint32_t hc_read_type_token(const uint8_t*& p, const uint8_t* end) {
    const uint32_t coded = hc_read_compressed(p, end);
    const uint32_t rid = coded >> 2;
    switch (coded & 3u) {
    case 0: return 0x02000000u | rid;
    case 1: return 0x01000000u | rid;
    case 2: return 0x1b000000u | rid;
    default: hc_fail(4, "invalid TypeDefOrRef coded token");
    }
}

bool hc_is_enum(const Module& caller, uint32_t type_def, uint8_t& cor_element) {
    if ((type_def >> 24) != 2) return false;
    const uint32_t rid = type_def & hc_rid_mask;
    if (!rid || rid > caller.tables.count(2)) return false;
    const uint32_t base = caller.tables.get(2, rid, 3);
    if ((base & 3u) != 1u) return false;
    if (!hc_runtime_or_core_ref(caller, 0x01000000u | (base >> 2), "System", "Enum")) return false;
    const uint32_t begin = caller.tables.get(2, rid, 4);
    const uint32_t end = rid == caller.tables.count(2) ? caller.tables.count(4) + 1 : caller.tables.get(2, rid + 1, 4);
    uint8_t found = 0;
    for (uint32_t f = begin; f < end; ++f) {
        const uint32_t flags = caller.tables.get(4, f, 0);
        if (flags & 0x10u) continue; // skip static literal fields
        const auto blob = caller.tables.blob(caller.tables.get(4, f, 2));
        if (blob.size != 2 || caller.image.bytes[blob.offset] != 0x06u) return false;
        const uint8_t elem = caller.image.bytes[blob.offset + 1];
        if (elem < 4 || elem > 11) return false;
        if (found) return false;
        found = elem;
    }
    if (!found) return false;
    cor_element = found;
    return true;
}

uint32_t hc_find_user_get_hash_code(const Module& caller, uint32_t owner_type, bool walk_base) {
    uint32_t current = owner_type;
    for (uint32_t depth = 0; depth < 32 && (current >> 24) == 2; ++depth) {
        const uint32_t rid = current & hc_rid_mask;
        const uint32_t begin = caller.tables.get(2, rid, 5);
        const uint32_t end = rid == caller.tables.count(2)
            ? caller.tables.count(6) + 1 : caller.tables.get(2, rid + 1, 5);
        for (uint32_t m = begin; m < end; ++m) {
            if (caller.tables.string(caller.tables.get(6, m, 3)) != "GetHashCode") continue;
            const uint16_t flags = static_cast<uint16_t>(caller.tables.get(6, m, 2));
            const uint16_t impl = static_cast<uint16_t>(caller.tables.get(6, m, 1));
            // Virtual, reuse-slot (not NewSlot 0x100), not static, not abstract, ordinary IL.
            if ((flags & 0x0550u) != 0x0040u || (impl & 3u) != 0u) continue;
            if (!hc_blob_eq(caller, caller.tables.blob(caller.tables.get(6, m, 4)), {0x20, 0, 8})) continue;
            const uint32_t tok = 0x06000000u | m;
            if (m <= caller.image.methods.size() && caller.image.methods[m - 1].il_size > 0) return tok;
        }
        if (!walk_base) break;
        const auto it = caller.classes.find(current);
        if (it == caller.classes.end() || !it->second.base) break;
        current = it->second.base;
    }
    return 0;
}

bool hc_classify_prim(metadata::ElementType kind, LinkedHashCode::ArgKind& out_kind,
                      Type& out_stack, uint8_t& out_cor) {
    using E = metadata::ElementType;
    using A = LinkedHashCode::ArgKind;
    constexpr Kind native_kind = sizeof(void*) == 4 ? Kind::I32 : Kind::I64;
    switch (kind) {
    case E::Boolean:    out_kind = A::PrimBool;  out_stack = {Kind::I32}; out_cor = 2; return true;
    case E::Char:       out_kind = A::PrimChar;  out_stack = {Kind::I32}; out_cor = 3; return true;
    case E::I1:         out_kind = A::PrimI8;    out_stack = {Kind::I32}; out_cor = 4; return true;
    case E::U1:         out_kind = A::PrimU8;    out_stack = {Kind::I32}; out_cor = 5; return true;
    case E::I2:         out_kind = A::PrimI16;   out_stack = {Kind::I32}; out_cor = 6; return true;
    case E::U2:         out_kind = A::PrimU16;   out_stack = {Kind::I32}; out_cor = 7; return true;
    case E::I4:         out_kind = A::PrimI32;   out_stack = {Kind::I32}; out_cor = 8; return true;
    case E::U4:         out_kind = A::PrimU32;   out_stack = {Kind::I32}; out_cor = 9; return true;
    case E::I8:         out_kind = A::PrimI64;   out_stack = {Kind::I64}; out_cor = 10; return true;
    case E::U8:         out_kind = A::PrimU64;   out_stack = {Kind::I64}; out_cor = 11; return true;
    case E::R4:         out_kind = A::PrimF32;   out_stack = {Kind::F32}; out_cor = 12; return true;
    case E::R8:         out_kind = A::PrimF64;   out_stack = {Kind::F64}; out_cor = 13; return true;
    case E::NativeInt:  out_kind = A::PrimNInt;  out_stack = {native_kind}; out_cor = 24; return true;
    case E::NativeUInt: out_kind = A::PrimNUInt; out_stack = {native_kind}; out_cor = 25; return true;
    default: return false;
    }
}

bool hc_classify_arg(const Module& caller, const metadata::TypeNode& node, const Function& scope,
                     LinkedHashCode::ArgSpec& spec, std::vector<uint32_t>& callbacks,
                     bool& dynamic_overrides, bool allow_nullable) {
    using E = metadata::ElementType;
    using A = LinkedHashCode::ArgKind;

    // Resolve generic caller type variables (Var / MethodVar) if present.
    if (node.kind == E::Var || node.kind == E::MethodVar) {
        const auto& vars = node.kind == E::Var ? scope.declaring_arguments : scope.method_arguments;
        if (node.variable >= vars.size()) return false;
        const Type resolved = vars[node.variable];
        if (resolved == Type{Kind::I32}) { spec.kind = A::PrimI32; spec.stack_type = {Kind::I32}; spec.cor_element = 8; return true; }
        if (resolved == Type{Kind::I64}) { spec.kind = A::PrimI64; spec.stack_type = {Kind::I64}; spec.cor_element = 10; return true; }
        if (resolved == Type{Kind::F32}) { spec.kind = A::PrimF32; spec.stack_type = {Kind::F32}; spec.cor_element = 12; return true; }
        if (resolved == Type{Kind::F64}) { spec.kind = A::PrimF64; spec.stack_type = {Kind::F64}; spec.cor_element = 13; return true; }
        if (resolved == Type{Kind::String}) { spec.kind = A::String; spec.stack_type = {Kind::String}; return true; }
        if (resolved == Type{Kind::Object}) { spec.kind = A::Object; spec.stack_type = {Kind::Object}; dynamic_overrides = true; return true; }
        if (resolved.kind == Kind::Struct && (resolved.token >> 24) == 2) {
            const uint32_t cb = hc_find_user_get_hash_code(caller, resolved.token, false);
            if (!cb) hc_fail(5, "unsupported HashCode struct without GetHashCode override");
            spec.kind = A::UserStruct;
            spec.stack_type = resolved;
            spec.owner_token = resolved.token;
            spec.callback = cb;
            callbacks.push_back(cb);
            return true;
        }
        return false;
    }

    if (hc_classify_prim(node.kind, spec.kind, spec.stack_type, spec.cor_element)) return true;

    if (node.kind == E::String) {
        spec.kind = A::String;
        spec.stack_type = {Kind::String};
        return true;
    }
    if (node.kind == E::Object) {
        spec.kind = A::Object;
        spec.stack_type = {Kind::Object};
        dynamic_overrides = true;
        return true;
    }
    if (node.kind == E::SzArray) {
        if (node.children.size() != 1) return false;
        const auto& elem = node.children[0];
        spec.kind = A::Array;
        switch (elem.kind) {
        case E::I4:      spec.stack_type = {Kind::Array}; return true;
        case E::U1:      spec.stack_type = {Kind::ByteArray}; return true;
        case E::Boolean: spec.stack_type = {Kind::BooleanArray}; return true;
        case E::I1:      spec.stack_type = {Kind::I8Array}; return true;
        case E::I2:      spec.stack_type = {Kind::I16Array}; return true;
        case E::U2:      spec.stack_type = {Kind::U16Array}; return true;
        case E::U4:      spec.stack_type = {Kind::U32Array}; return true;
        case E::Char:    spec.stack_type = {Kind::CharArray}; return true;
        case E::I8:      spec.stack_type = {Kind::LongArray}; return true;
        case E::U8:      spec.stack_type = {Kind::ULongArray}; return true;
        case E::R4:      spec.stack_type = {Kind::SingleArray}; return true;
        case E::R8:      spec.stack_type = {Kind::DoubleArray}; return true;
        case E::String:  spec.stack_type = {Kind::StringArray}; return true;
        case E::Object:  spec.stack_type = {Kind::ObjectArray}; return true;
        case E::Class:
            if ((elem.type_token >> 24) == 2 && caller.classes.count(elem.type_token)) {
                spec.stack_type = {Kind::ObjectArray, elem.type_token};
                return true;
            }
            return false;
        case E::ValueType:
            if ((elem.type_token >> 24) == 2 && caller.classes.count(elem.type_token) &&
                caller.classes.at(elem.type_token).value_type) {
                spec.stack_type = {Kind::StructArray, elem.type_token};
                return true;
            }
            return false;
        default: return false;
        }
    }
    if (node.kind == E::ValueType) {
        if (hc_runtime_or_core_ref(caller, node.type_token, "System", "HashCode")) {
            spec.kind = A::HashCode;
            spec.stack_type = {Kind::HashCode};
            return true;
        }
        if ((node.type_token >> 24) == 2) {
            uint8_t enum_cor = 0;
            if (hc_is_enum(caller, node.type_token, enum_cor)) {
                spec.kind = A::Enum;
                spec.cor_element = enum_cor;
                spec.owner_token = node.type_token;
                spec.stack_type = {enum_cor >= 10 ? Kind::I64 : Kind::I32};
                return true;
            }
            const auto cls = caller.classes.find(node.type_token);
            if (cls == caller.classes.end() || !cls->second.value_type || cls->second.generic) return false;
            const uint32_t cb = hc_find_user_get_hash_code(caller, node.type_token, false);
            if (!cb) hc_fail(5, "unsupported HashCode struct without GetHashCode override");
            spec.kind = A::UserStruct;
            spec.stack_type = {Kind::Struct, node.type_token};
            spec.owner_token = node.type_token;
            spec.callback = cb;
            callbacks.push_back(cb);
            return true;
        }
        return false;
    }
    if (node.kind == E::Class) {
        if ((node.type_token >> 24) == 2) {
            const auto cls = caller.classes.find(node.type_token);
            if (cls == caller.classes.end() || cls->second.value_type || cls->second.generic ||
                cls->second.is_interface || cls->second.delegate) return false;
            const uint32_t cb = hc_find_user_get_hash_code(caller, node.type_token, true);
            spec.kind = A::UserClass;
            spec.stack_type = {Kind::Object, node.type_token};
            spec.owner_token = node.type_token;
            spec.callback = cb;
            if (cb) callbacks.push_back(cb);
            if (!cls->second.sealed) dynamic_overrides = true;
            return true;
        }
        return false;
    }
    if (allow_nullable && node.kind == E::GenericInst && node.children.size() == 2 &&
        node.children[0].kind == E::ValueType &&
        hc_runtime_or_core_ref(caller, node.children[0].type_token, "System", "Nullable`1")) {
        LinkedHashCode::ArgSpec inner;
        if (!hc_classify_arg(caller, node.children[1], scope, inner, callbacks, dynamic_overrides, false))
            return false;
        if (!inner.value_type() || inner.kind == A::HashCode) return false;
        spec.kind = A::Nullable;
        spec.inner_kind = inner.kind;
        spec.inner_cor_element = inner.cor_element;
        spec.inner_owner_token = inner.owner_token;
        spec.inner_callback = inner.callback;
        if (inner.kind == A::PrimI32) {
            spec.stack_type = {Kind::NullableInt};
        } else if (inner.kind == A::PrimBool) {
            spec.stack_type = {Kind::NullableBool};
        } else if (inner.kind == A::Enum) {
            spec.stack_type = {Kind::NullableNumeric, inner.owner_token};
        } else if (inner.kind == A::UserStruct) {
            spec.stack_type = {Kind::NullableStruct, inner.owner_token};
        } else {
            spec.stack_type = {Kind::NullableNumeric, inner.cor_element};
        }
        return true;
    }
    return false;
}

void hc_verify_bcrypt_import(const Module& core, const Method& method) {
    const auto& t = core.tables;
    hc_require(!method.rva && !method.il_size, "invalid BCryptGenRandom import body");
    bool found = false;
    for (uint32_t row = 1; row <= t.count(28); ++row) {
        if (t.get(28, row, 1) != (((method.token & hc_rid_mask) << 1) | 1u)) continue;
        const uint32_t mod = t.get(28, row, 3);
        hc_require(!found && mod && mod <= t.count(26) && t.get(28, row, 0) == 0x101u &&
                   t.string(t.get(28, row, 2)) == "BCryptGenRandom" &&
                   t.string(t.get(26, mod, 0)) == "BCrypt.dll",
                   "invalid BCryptGenRandom platform binding");
        found = true;
    }
    hc_require(found, "missing BCryptGenRandom platform binding");
}

std::u16string hc_read_us_literal(const Module& core, uint32_t token) {
    hc_require((token >> 24) == 0x70u, "expected UserString token");
    const metadata::UserStringHeap strings(core.pe);
    return strings.read_with_control_flags(token, 0, 1024);
}

uint8_t hc_decode_mvar_spec(const Module& core, uint32_t type_spec) {
    hc_require((type_spec >> 24) == 27u, "expected TypeSpec for generic parameter");
    const uint32_t rid = type_spec & hc_rid_mask;
    hc_require(rid && rid <= core.tables.count(27), "TypeSpec out of range");
    const auto blob = core.tables.blob(core.tables.get(27, rid, 0));
    hc_require(blob.size == 2, "expected 2-byte generic variable TypeSpec");
    const uint8_t tag = core.image.bytes[blob.offset];
    const uint8_t idx = core.image.bytes[blob.offset + 1];
    hc_require((tag == 0x1eu || tag == 0x13u) && idx < 8u, "invalid generic variable index");
    return idx;
}

uint32_t hc_resolve_member_in_core(const Module& core, uint32_t token, bool is_field,
                                   uint32_t span_type, uint32_t nullable_type) {
    const auto& t = core.tables;
    hc_require((token >> 24) == 10u, "expected CoreLib MemberRef");
    const uint32_t rid = token & hc_rid_mask;
    hc_require(rid && rid <= t.count(10), "CoreLib MemberRef out of range");
    const uint32_t parent = t.get(10, rid, 0);
    hc_require((parent & 7u) == 4u, "expected TypeSpec parent on CoreLib MemberRef");
    const uint32_t spec_rid = parent >> 3;
    hc_require(spec_rid && spec_rid <= t.count(27), "CoreLib TypeSpec out of range");
    const auto spec_blob = t.blob(t.get(27, spec_rid, 0));
    const uint8_t* p = core.image.bytes.data() + spec_blob.offset;
    const uint8_t* end = p + spec_blob.size;
    hc_require(end - p >= 4 && p[0] == 0x15u && p[1] == 0x11u, "expected GenericInst ValueType");
    p += 2;
    const uint32_t owner_tok = hc_read_type_token(p, end);
    hc_require(owner_tok == span_type || owner_tok == nullable_type,
               "unexpected CoreLib generic MemberRef owner");
    const uint32_t owner_rid = owner_tok & hc_rid_mask;
    const auto name = t.string(t.get(10, rid, 1));
    const auto sig = t.blob(t.get(10, rid, 2));
    const uint32_t table = is_field ? 4u : 6u;
    const uint32_t col = is_field ? 4u : 5u;
    const uint32_t begin = t.get(2, owner_rid, col);
    const uint32_t end_row = owner_rid == t.count(2) ? t.count(table) + 1 : t.get(2, owner_rid + 1, col);
    uint32_t found = 0;
    for (uint32_t r = begin; r < end_row; ++r) {
        if (t.string(t.get(table, r, is_field ? 1u : 3u)) != name) continue;
        const auto def_sig = t.blob(t.get(table, r, is_field ? 2u : 4u));
        if (def_sig.size != sig.size) continue;
        const uint8_t* a = core.image.bytes.data() + sig.offset;
        const uint8_t* b = core.image.bytes.data() + def_sig.offset;
        if (!std::equal(a, a + sig.size, b)) continue;
        hc_require(!found, "ambiguous CoreLib generic member");
        found = (table << 24) | r;
    }
    hc_require(found != 0, "missing CoreLib generic member");
    return found;
}

}  // namespace hash_code_detail

bool LinkedHashCode::candidate(const Module& caller, uint32_t token, const Function& scope,
                               uint32_t constraint, Call& out, Op& op,
                               std::vector<ArgSpec>& args, std::vector<uint32_t>& callbacks,
                               bool& dynamic_overrides) {
    using namespace hash_code_detail;
    args.clear();
    callbacks.clear();
    dynamic_overrides = false;

    if (constraint) {
        if (!hc_runtime_or_core_ref(caller, constraint, "System", "HashCode")) return false;
        if ((token >> 24) != 10u) return false;
        metadata::MemberIdentity ref;
        if (metadata::read_member_identity(caller.pe, caller.tables, token, ref)) return false;
        if (ref.type != "System.Object" || (ref.assembly != hc_runtime_id && ref.assembly != hc_core_id))
            return false;
        if (ref.name == "GetHashCode" && hc_sig_eq(ref.signature, {0x20, 0, 8})) {
            op = Op::GetHashCode;
            out.owner = {Kind::HashCode};
            out.method = token;
            out.builtin = Builtin::LinkedHashCode;
            out.id = static_cast<uint32_t>(op);
            out.signature = {{Kind::I32}, {}, true};
            return true;
        }
        if (ref.name == "Equals" && hc_sig_eq(ref.signature, {0x20, 1, 2, 0x1c})) {
            op = Op::Equals;
            out.owner = {Kind::HashCode};
            out.method = token;
            out.builtin = Builtin::LinkedHashCode;
            out.id = static_cast<uint32_t>(op);
            out.signature = {{Kind::I32}, {{Kind::Object}}, true};
            return true;
        }
        return false;
    }

    if ((token >> 24) == 10u) {
        metadata::MemberIdentity ref;
        if (metadata::read_member_identity(caller.pe, caller.tables, token, ref)) return false;
        if (ref.type != "System.HashCode" || (ref.assembly != hc_runtime_id && ref.assembly != hc_core_id))
            return false;
        if (ref.name == "ToHashCode" && hc_sig_eq(ref.signature, {0x20, 0, 8})) {
            op = Op::ToHashCode;
            out.owner = {Kind::HashCode};
            out.method = token;
            out.builtin = Builtin::LinkedHashCode;
            out.id = static_cast<uint32_t>(op);
            out.signature = {{Kind::I32}, {}, true};
            return true;
        }
        if (ref.name == "GetHashCode" && hc_sig_eq(ref.signature, {0x20, 0, 8})) {
            op = Op::GetHashCode;
            out.owner = {Kind::HashCode};
            out.method = token;
            out.builtin = Builtin::LinkedHashCode;
            out.id = static_cast<uint32_t>(op);
            out.signature = {{Kind::I32}, {}, true};
            return true;
        }
        if (ref.name == "Equals" && hc_sig_eq(ref.signature, {0x20, 1, 2, 0x1c})) {
            op = Op::Equals;
            out.owner = {Kind::HashCode};
            out.method = token;
            out.builtin = Builtin::LinkedHashCode;
            out.id = static_cast<uint32_t>(op);
            out.signature = {{Kind::I32}, {{Kind::Object}}, true};
            return true;
        }
        if (ref.name == "AddBytes" && ref.signature.size() >= 7 &&
            ref.signature[0] == 0x20u && ref.signature[1] == 1u && ref.signature[2] == 1u &&
            ref.signature[3] == 0x15u && ref.signature[4] == 0x11u) {
            const uint8_t* p = ref.signature.data() + 5;
            const uint8_t* end = ref.signature.data() + ref.signature.size();
            const uint32_t span_tok = hc_read_type_token(p, end);
            if (hc_runtime_or_core_ref(caller, span_tok, "System", "ReadOnlySpan`1") &&
                end - p == 2 && p[0] == 1u && p[1] == 5u) {
                op = Op::AddBytes;
                out.owner = {Kind::HashCode};
                out.method = token;
                out.builtin = Builtin::LinkedHashCode;
                out.id = static_cast<uint32_t>(op);
                out.signature = {{Kind::Void}, {{Kind::ReadOnlyByteSpan}}, true};
                return true;
            }
        }
        return false;
    }

    if ((token >> 24) == 43u) {
        const auto spec = metadata::read_method_spec(caller.pe, caller.tables, token,
            {static_cast<uint32_t>(scope.declaring_arguments.size()),
             static_cast<uint32_t>(scope.method_arguments.size())});
        if ((spec.method_token >> 24) != 10u) return false;
        metadata::MemberIdentity ref;
        if (metadata::read_member_identity(caller.pe, caller.tables, spec.method_token, ref)) return false;
        if (ref.type != "System.HashCode" || (ref.assembly != hc_runtime_id && ref.assembly != hc_core_id))
            return false;
        const size_t arity = spec.arguments.size();
        if (ref.name == "Add" && arity == 1 && hc_sig_eq(ref.signature, {0x30, 1, 1, 1, 0x1e, 0})) {
            op = Op::Add;
            out.owner = {Kind::HashCode};
            out.signature.instance = true;
            out.signature.result = {Kind::Void};
        } else if (ref.name == "Combine" && arity >= 1 && arity <= 8) {
            std::vector<uint8_t> expected{0x10, static_cast<uint8_t>(arity), static_cast<uint8_t>(arity), 0x08};
            for (size_t i = 0; i < arity; ++i) {
                expected.push_back(0x1e);
                expected.push_back(static_cast<uint8_t>(i));
            }
            if (ref.signature != expected) return false;
            op = Op::Combine;
            out.owner = {};
            out.signature.instance = false;
            out.signature.result = {Kind::I32};
        } else {
            return false;
        }
        out.method = token;
        out.builtin = Builtin::LinkedHashCode;
        out.id = static_cast<uint32_t>(op);
        out.signature.parameters.clear();
        for (const auto& arg_node : spec.arguments) {
            ArgSpec classified;
            if (!hc_classify_arg(caller, arg_node, scope, classified, callbacks, dynamic_overrides, true))
                hc_fail(5, "unsupported HashCode generic argument type");
            out.signature.parameters.push_back(classified.stack_type);
            args.push_back(classified);
        }
        return true;
    }
    return false;
}

bool LinkedHashCode::matches(const Call& other) const {
    return other.builtin == Builtin::LinkedHashCode &&
           other.method == binding_.method &&
           other.id == binding_.id &&
           other.owner == binding_.owner &&
           other.signature.instance == binding_.signature.instance &&
           other.signature.result == binding_.signature.result &&
           other.signature.parameters == binding_.signature.parameters;
}

uint32_t LinkedHashCode::prim_hash_token(ArgKind kind) const {
    const size_t idx = static_cast<size_t>(kind);
    return idx < prim_hash_tokens_.size() ? prim_hash_tokens_[idx] : 0u;
}

LinkedHashCode::LinkedHashCode(const Module& core, const Module&, const Call& binding,
                               Op op, uint32_t entry_token, std::vector<ArgSpec> args,
                               std::vector<uint32_t> callbacks, bool dynamic_overrides)
    : core_(core), binding_(binding), op_(op), entry_token_(entry_token),
      args_(std::move(args)), callbacks_(std::move(callbacks)),
      dynamic_overrides_(dynamic_overrides) {
    using namespace hash_code_detail;

    // 1. Structurally locate every CoreLib TypeDef.
    hash_code_type_ = hc_find_core_type(core, "System.HashCode");
    marvin_type_ = hc_find_core_type(core, "System.Marvin");
    const uint32_t obj_type = hc_find_core_type(core, "System.Object");
    const uint32_t str_type = hc_find_core_type(core, "System.String");
    const uint32_t enum_type = hc_find_core_type(core, "System.Enum");
    const uint32_t nullable_type = hc_find_core_type(core, "System.Nullable`1");
    const uint32_t span_type = hc_find_core_type(core, "System.ReadOnlySpan`1");
    const uint32_t bitops_type = hc_find_core_type(core, "System.Numerics.BitOperations");
    const uint32_t bitconv_type = hc_find_core_type(core, "System.BitConverter");
    const uint32_t interop_type = hc_find_core_type(core, "Interop");
    const uint32_t bcrypt_type = hc_find_core_type(core, "Interop+BCrypt");
    const uint32_t sr_type = hc_find_core_type(core, "System.SR");
    const uint32_t nse_type = hc_find_core_type(core, "System.NotSupportedException");
    const uint32_t marshal_type = hc_find_core_type(core, "System.Runtime.InteropServices.MemoryMarshal");
    const uint32_t unsafe_type = hc_find_core_type(core, "System.Runtime.CompilerServices.Unsafe");
    const uint32_t helpers_type = hc_find_core_type(core, "System.Runtime.CompilerServices.RuntimeHelpers");
    const uint32_t intptr_type = hc_find_core_type(core, "System.IntPtr");
    const uint32_t single_type = hc_find_core_type(core, "System.Single");
    const uint32_t double_type = hc_find_core_type(core, "System.Double");
    const uint32_t cor_elem_type = hc_find_core_type(core, "System.Reflection.CorElementType");
    const uint32_t ntstatus_type = hc_find_core_type(core, "Interop+BCrypt+NTSTATUS");

    // 2. Structurally locate every CoreLib FieldDef.
    std::map<uint32_t, FieldOp> field_map;
    seed_field_ = hc_find_core_field(core, hash_code_type_, "s_seed", {0x06, 0x09});
    field_map[seed_field_] = FieldOp::HashSeed;
    field_map[hc_find_core_field(core, hash_code_type_, "_v1", {0x06, 0x09})] = FieldOp::HashV1;
    field_map[hc_find_core_field(core, hash_code_type_, "_v2", {0x06, 0x09})] = FieldOp::HashV2;
    field_map[hc_find_core_field(core, hash_code_type_, "_v3", {0x06, 0x09})] = FieldOp::HashV3;
    field_map[hc_find_core_field(core, hash_code_type_, "_v4", {0x06, 0x09})] = FieldOp::HashV4;
    field_map[hc_find_core_field(core, hash_code_type_, "_queue1", {0x06, 0x09})] = FieldOp::HashQ1;
    field_map[hc_find_core_field(core, hash_code_type_, "_queue2", {0x06, 0x09})] = FieldOp::HashQ2;
    field_map[hc_find_core_field(core, hash_code_type_, "_queue3", {0x06, 0x09})] = FieldOp::HashQ3;
    field_map[hc_find_core_field(core, hash_code_type_, "_length", {0x06, 0x09})] = FieldOp::HashLength;
    field_map[hc_find_core_field(core, span_type, "_reference", {0x06, 0x10, 0x13, 0x00})] = FieldOp::SpanRef;
    field_map[hc_find_core_field(core, span_type, "_length", {0x06, 0x08})] = FieldOp::SpanLength;
    field_map[hc_find_core_field(core, str_type, "_firstChar", {0x06, 0x03})] = FieldOp::StringFirstChar;
    field_map[hc_find_core_field(core, str_type, "_stringLength", {0x06, 0x08})] = FieldOp::StringLength;
    marvin_seed_field_ = hc_find_core_field(core, marvin_type_, "<DefaultSeed>k__BackingField", {0x06, 0x0b});
    field_map[marvin_seed_field_] = FieldOp::MarvinSeed;
    field_map[hc_find_core_field(core, bitconv_type, "IsLittleEndian", {0x06, 0x02})] = FieldOp::BitConverterLittleEndian;
    field_map[hc_find_core_field(core, intptr_type, "Zero", {0x06, 0x18})] = FieldOp::IntPtrZero;
    field_map[hc_find_core_field(core, nullable_type, "hasValue", {0x06, 0x02})] = FieldOp::NullableHasValue;
    field_map[hc_find_core_field(core, nullable_type, "value", {0x06, 0x13, 0x00})] = FieldOp::NullableValue;

    // 3. Structurally locate every CoreLib MethodDef & Service.
    std::vector<uint32_t> il_queue;
    auto register_il = [&](uint32_t tok, uint32_t params, bool ret) {
        auto& entry = methods_[tok];
        if (entry.kind != CoreKind::None) return;
        entry.kind = CoreKind::IL;
        entry.param_count = params;
        entry.has_return = ret;
        il_queue.push_back(tok);
    };
    auto register_service = [&](uint32_t tok, ServiceOp svc, uint32_t params, bool ret) {
        auto& entry = methods_[tok];
        entry.kind = CoreKind::Service;
        entry.service = svc;
        entry.param_count = params;
        entry.has_return = ret;
        const uint32_t rid = tok & hc_rid_mask;
        hc_require(rid && rid <= core.image.methods.size(), "CoreLib service RID out of range");
        entry.fn.method = &core.image.methods[rid - 1];
        entry.fn.owner = core.owners.at(tok);
    };

    // System.HashCode methods
    hash_cctor_ = hc_find_core_method(core, hash_code_type_, ".cctor", 0x1891, 0x0, {0, 0, 1});
    const uint32_t gen_seed = hc_find_core_method(core, hash_code_type_, "GenerateGlobalSeed", 0x91, 0x0, {0, 0, 9});
    const uint32_t init_tok = hc_find_core_method(core, hash_code_type_, "Initialize", 0x91, 0x100,
                                                  {0, 4, 1, 0x10, 9, 0x10, 9, 0x10, 9, 0x10, 9});
    const uint32_t round_tok = hc_find_core_method(core, hash_code_type_, "Round", 0x91, 0x100, {0, 2, 9, 9, 9});
    const uint32_t qround_tok = hc_find_core_method(core, hash_code_type_, "QueueRound", 0x91, 0x100, {0, 2, 9, 9, 9});
    const uint32_t mix_state_tok = hc_find_core_method(core, hash_code_type_, "MixState", 0x91, 0x100, {0, 4, 9, 9, 9, 9, 9});
    const uint32_t mix_empty_tok = hc_find_core_method(core, hash_code_type_, "MixEmptyState", 0x91, 0x0, {0, 0, 9});
    const uint32_t mix_final_tok = hc_find_core_method(core, hash_code_type_, "MixFinal", 0x91, 0x100, {0, 1, 9, 9});
    const uint32_t add_int_tok = hc_find_core_method(core, hash_code_type_, "Add", 0x81, 0x0, {0x20, 1, 1, 8});
    hash_get_hash_token_ = hc_find_core_method(core, hash_code_type_, "GetHashCode", 0xC6, 0x0, {0x20, 0, 8});
    const uint32_t equals_tok = hc_find_core_method(core, hash_code_type_, "Equals", 0xC6, 0x0, {0x20, 1, 2, 0x1c});
    const uint32_t rotl_tok = hc_find_core_method(core, bitops_type, "RotateLeft", 0x96, 0x100, {0, 2, 9, 9, 8});
    const uint32_t get_rand_tok = hc_find_core_method(core, interop_type, "GetRandomBytes", 0x93, 0x0, {0, 2, 1, 0x0f, 5, 8});

    std::vector<uint8_t> bcrypt_sig{0, 4, 0x11};
    hc_encode_typedef(bcrypt_sig, ntstatus_type);
    bcrypt_sig.insert(bcrypt_sig.end(), {0x18, 0x0f, 5, 8, 8});
    const uint32_t bcrypt_tok = hc_find_core_method(core, bcrypt_type, "BCryptGenRandom", 0x2093, 0x80, bcrypt_sig);
    hc_verify_bcrypt_import(core, core.image.methods.at((bcrypt_tok & hc_rid_mask) - 1));

    const uint32_t sr_hash_tok = hc_find_core_method(core, sr_type, "get_HashCode_HashCodeNotSupported", 0x893, 0x0, {0, 0, 0x0e});
    const uint32_t sr_eq_tok = hc_find_core_method(core, sr_type, "get_HashCode_EqualityNotSupported", 0x893, 0x0, {0, 0, 0x0e});
    const uint32_t sr_get_tok = hc_find_core_method(core, sr_type, "GetResourceString", 0x93, 0x0, {0, 1, 0x0e, 0x0e});
    const uint32_t nse_ctor_tok = hc_find_core_method(core, nse_type, ".ctor", 0x1886, 0x0, {0x20, 1, 1, 0x0e});
    // Also permit OutOfMemoryException/InvalidOperationException ctors referenced by dead branches in GetRandomBytes.
    const uint32_t oom_type = hc_find_core_type(core, "System.OutOfMemoryException");
    const uint32_t ioe_type = hc_find_core_type(core, "System.InvalidOperationException");
    const uint32_t oom_ctor_tok = hc_find_core_method(core, oom_type, ".ctor", 0x1886, 0x0, {0x20, 0, 1});
    const uint32_t ioe_ctor_tok = hc_find_core_method(core, ioe_type, ".ctor", 0x1886, 0x0, {0x20, 0, 1});
    const uint32_t enum_unknown_tok = hc_find_core_method_by_name(core, enum_type, "CreateUnknownEnumTypeException");

    // Register core HashCode IL methods + services.
    register_il(hash_cctor_, 0, false);
    register_il(gen_seed, 0, true);
    register_il(init_tok, 4, false);
    register_il(round_tok, 2, true);
    register_il(qround_tok, 2, true);
    register_il(mix_state_tok, 4, true);
    register_il(mix_empty_tok, 0, true);
    register_il(mix_final_tok, 1, true);
    register_il(add_int_tok, 2, false);
    register_il(hash_get_hash_token_, 1, true);
    register_il(equals_tok, 2, true);
    register_il(rotl_tok, 2, true);
    register_il(get_rand_tok, 2, false);
    register_service(bcrypt_tok, ServiceOp::BCryptGenRandom, 4, true);
    register_il(sr_hash_tok, 0, true);
    register_il(sr_eq_tok, 0, true);
    register_service(sr_get_tok, ServiceOp::ResourceString, 1, true);

    // Entry method itself
    uint32_t entry_params = 0;
    bool entry_ret = false;
    if (op_ == Op::Add) {
        entry_params = 2; entry_ret = false;
    } else if (op_ == Op::AddBytes) {
        entry_params = 2; entry_ret = false;
    } else if (op_ == Op::ToHashCode) {
        entry_params = 1; entry_ret = true;
    } else if (op_ == Op::Combine) {
        entry_params = static_cast<uint32_t>(args_.size()); entry_ret = true;
    } else if (op_ == Op::GetHashCode) {
        entry_params = 1; entry_ret = true;
    } else if (op_ == Op::Equals) {
        entry_params = 2; entry_ret = true;
    }
    register_il(entry_token_, entry_params, entry_ret);

    // Unsafe services
    const uint32_t unsafe_add_i4 = hc_find_core_method(core, unsafe_type, "Add", 0x96, 0x100,
        {0x10, 1, 2, 0x10, 0x1e, 0, 0x10, 0x1e, 0, 0x08});
    const uint32_t unsafe_add_bo_i = hc_find_core_method(core, unsafe_type, "AddByteOffset", 0x96, 0x100,
        {0x10, 1, 2, 0x10, 0x1e, 0, 0x10, 0x1e, 0, 0x18});
    const uint32_t unsafe_add_bo_u = hc_find_core_method(core, unsafe_type, "AddByteOffset", 0x96, 0x100,
        {0x10, 1, 2, 0x10, 0x1e, 0, 0x10, 0x1e, 0, 0x19});
    const uint32_t unsafe_bo = hc_find_core_method(core, unsafe_type, "ByteOffset", 0x96, 0x100,
        {0x10, 1, 2, 0x18, 0x10, 0x1e, 0, 0x10, 0x1e, 0});
    const uint32_t unsafe_sub_i = hc_find_core_method(core, unsafe_type, "Subtract", 0x96, 0x100,
        {0x10, 1, 2, 0x10, 0x1e, 0, 0x10, 0x1e, 0, 0x18});
    const uint32_t unsafe_read_u = hc_find_core_method(core, unsafe_type, "ReadUnaligned", 0x96, 0x100,
        {0x10, 1, 1, 0x1e, 0, 0x10, 0x05});
    const uint32_t unsafe_lt = hc_find_core_method(core, unsafe_type, "IsAddressLessThan", 0x96, 0x100,
        {0x10, 1, 2, 0x02, 0x10, 0x1e, 0, 0x10, 0x1e, 0});
    const uint32_t unsafe_as = hc_find_core_method(core, unsafe_type, "As", 0x96, 0x100,
        {0x10, 2, 1, 0x10, 0x1e, 1, 0x10, 0x1e, 0});
    const uint32_t unsafe_bitcast = hc_find_core_method(core, unsafe_type, "BitCast", 0x96, 0x100,
        {0x10, 2, 1, 0x1e, 1, 0x1e, 0});

    register_service(unsafe_add_i4, ServiceOp::UnsafeAddI4, 2, true);
    register_service(unsafe_add_bo_i, ServiceOp::UnsafeAddByteOffsetI, 2, true);
    register_service(unsafe_add_bo_u, ServiceOp::UnsafeAddByteOffsetU, 2, true);
    register_service(unsafe_bo, ServiceOp::UnsafeByteOffset, 2, true);
    register_service(unsafe_sub_i, ServiceOp::UnsafeSubtractI, 2, true);
    register_service(unsafe_read_u, ServiceOp::UnsafeReadUnalignedU4, 1, true);
    register_service(unsafe_lt, ServiceOp::UnsafeIsAddressLessThan, 2, true);
    register_service(unsafe_as, ServiceOp::UnsafeAs, 1, true);
    register_service(unsafe_bitcast, ServiceOp::UnsafeBitCastF32ToU32, 1, true);

    // AddBytes span helpers
    if (op_ == Op::AddBytes) {
        std::vector<uint8_t> get_ref_sig{0x10, 1, 1, 0x10, 0x1e, 0, 0x15, 0x11};
        hc_encode_typedef(get_ref_sig, span_type);
        get_ref_sig.insert(get_ref_sig.end(), {1, 0x1e, 0});
        const uint32_t get_ref_tok = hc_find_core_method(core, marshal_type, "GetReference", 0x96, 0x0, get_ref_sig);
        const uint32_t span_len_tok = hc_find_core_method(core, span_type, "get_Length", 0x886, 0x0, {0x20, 0, 8});
        register_il(get_ref_tok, 1, true);
        register_il(span_len_tok, 1, true);
    }

    // Object::GetHashCode + RuntimeHelpers::GetHashCode
    object_hash_token_ = hc_find_core_method(core, obj_type, "GetHashCode", 0x1C6, 0x0, {0x20, 0, 8});
    const uint32_t rh_hash_tok = hc_find_core_method(core, helpers_type, "GetHashCode", 0x96, 0x0, {0, 1, 8, 0x1c});
    register_il(object_hash_token_, 1, true);
    register_service(rh_hash_tok, ServiceOp::RuntimeHelpersGetHashCode, 1, true);

    // Determine which GetHashCode callees are needed based on args_ (or all if dynamic_overrides_).
    bool need_string = dynamic_overrides_;
    bool need_enum = dynamic_overrides_;
    bool need_nullable = false;
    std::array<bool, 14> need_prim{};
    if (dynamic_overrides_) need_prim.fill(true);

    auto mark_kind = [&](ArgKind k) {
        if (static_cast<size_t>(k) < 14) {
            need_prim[static_cast<size_t>(k)] = true;
            if (k == ArgKind::PrimNInt) need_prim[static_cast<size_t>(ArgKind::PrimI64)] = true;
            if (k == ArgKind::PrimNUInt) need_prim[static_cast<size_t>(ArgKind::PrimU64)] = true;
        } else if (k == ArgKind::String) {
            need_string = true;
        } else if (k == ArgKind::Enum) {
            need_enum = true;
            need_prim.fill(true); // Enum::GetHashCode switches across all primitives
        }
    };
    for (const auto& a : args_) {
        if (a.kind == ArgKind::Nullable) {
            need_nullable = true;
            mark_kind(a.inner_kind);
        } else {
            mark_kind(a.kind);
        }
    }

    // Bind primitive GetHashCode methods
    static constexpr const char* prim_names[14] = {
        "System.Boolean", "System.Char", "System.SByte", "System.Byte",
        "System.Int16", "System.UInt16", "System.Int32", "System.UInt32",
        "System.Int64", "System.UInt64", "System.Single", "System.Double",
        "System.IntPtr", "System.UIntPtr",
    };
    for (size_t i = 0; i < 14; ++i) {
        if (!need_prim[i]) continue;
        const uint32_t pt = hc_find_core_type(core, prim_names[i]);
        const uint16_t impl = (i == static_cast<size_t>(ArgKind::PrimF32) ||
                               i == static_cast<size_t>(ArgKind::PrimF64)) ? 0x100u : 0x0u;
        const uint32_t tok = hc_find_core_method(core, pt, "GetHashCode", 0xC6, impl, {0x20, 0, 8});
        prim_hash_tokens_[i] = tok;
        register_il(tok, 1, true);
        if (i == static_cast<size_t>(ArgKind::PrimF32)) {
            register_il(hc_find_core_method(core, bitconv_type, "SingleToUInt32Bits", 0x96, 0x0, {0, 1, 9, 0x0c}), 1, true);
            register_il(hc_find_core_method(core, single_type, "IsNaNOrZero", 0x93, 0x100, {0, 1, 2, 0x0c}), 1, true);
        } else if (i == static_cast<size_t>(ArgKind::PrimF64)) {
            register_il(hc_find_core_method(core, bitconv_type, "DoubleToUInt64Bits", 0x96, 0x0, {0, 1, 0x0b, 0x0d}), 1, true);
            register_il(hc_find_core_method(core, double_type, "IsNaNOrZero", 0x93, 0x100, {0, 1, 2, 0x0d}), 1, true);
        }
    }

    // Bind String::GetHashCode + Marvin
    if (need_string) {
        string_hash_token_ = hc_find_core_method(core, str_type, "GetHashCode", 0xC6, 0x100, {0x20, 0, 8});
        marvin_cctor_ = hc_find_core_method(core, marvin_type_, ".cctor", 0x1891, 0x0, {0, 0, 1});
        const uint32_t m_def = hc_find_core_method(core, marvin_type_, "get_DefaultSeed", 0x896, 0x0, {0, 0, 0x0b});
        const uint32_t m_gen = hc_find_core_method(core, marvin_type_, "GenerateSeed", 0x91, 0x0, {0, 0, 0x0b});
        const uint32_t m_cmp = hc_find_core_method(core, marvin_type_, "ComputeHash32", 0x96, 0x0, {0, 4, 8, 0x10, 5, 9, 9, 9});
        const uint32_t m_blk = hc_find_core_method(core, marvin_type_, "Block", 0x91, 0x100, {0, 2, 1, 0x10, 9, 0x10, 9});
        register_il(string_hash_token_, 1, true);
        register_il(marvin_cctor_, 0, false);
        register_il(m_def, 0, true);
        register_il(m_gen, 0, true);
        register_il(m_cmp, 4, true);
        register_il(m_blk, 2, false);
    }

    // Bind Enum::GetHashCode + services
    if (need_enum) {
        enum_hash_token_ = hc_find_core_method(core, enum_type, "GetHashCode", 0xC6, 0x0, {0x20, 0, 8});
        const uint32_t raw_tok = hc_find_core_method(core, helpers_type, "GetRawData", 0x93, 0x0, {0, 1, 0x10, 5, 0x1c});
        std::vector<uint8_t> cor_sig{0x20, 0, 0x11};
        hc_encode_typedef(cor_sig, cor_elem_type);
        const uint32_t cor_tok = hc_find_core_method(core, enum_type, "InternalGetCorElementType", 0x81, 0x100, cor_sig);
        register_il(enum_hash_token_, 1, true);
        register_service(raw_tok, ServiceOp::RuntimeHelpersGetRawData, 1, true);
        register_service(cor_tok, ServiceOp::EnumGetCorElementType, 1, true);
    }

    // Bind Nullable`1::GetHashCode
    if (need_nullable) {
        nullable_hash_token_ = hc_find_core_method(core, nullable_type, "GetHashCode", 0xC6, 0x0, {0x20, 0, 8});
        register_il(nullable_hash_token_, 1, true);
    }

    // 4. Decode and structurally verify EVERY registered CoreLib IL body.
    for (size_t qi = 0; qi < il_queue.size(); ++qi) {
        const uint32_t tok = il_queue[qi];
        auto& body = methods_.at(tok);
        const uint32_t rid = tok & hc_rid_mask;
        hc_require(rid && rid <= core.image.methods.size(), "CoreLib IL method RID out of range");
        const auto& method = core.image.methods[rid - 1];
        hc_require(method.il_size > 0 && !method.has_sections, "expected plain CoreLib IL body");
        body.fn.method = &method;
        body.fn.owner = core.owners.at(tok);
        decode(core, body.fn);
        bytes_ += method.il_size;
        const size_t n = body.fn.code.size();
        body.site_target.assign(n, 0u);
        body.site_field.assign(n, FieldOp::None);
        body.site_service.assign(n, ServiceOp::None);
        body.site_generic.assign(n, 0xffu);

        for (size_t pc = 0; pc < n; ++pc) {
            const auto& ins = body.fn.code[pc];
            switch (ins.op) {
            case 0x00: // nop
            case 0x02: case 0x03: case 0x04: case 0x05: case 0x0e: // ldarg*
            case 0x0f: // ldarga.s
            case 0x10: // starg.s
            case 0x06: case 0x07: case 0x08: case 0x09: case 0x11: // ldloc*
            case 0x0a: case 0x0b: case 0x0c: case 0x0d: case 0x13: // stloc*
            case 0x12: // ldloca.s
            case 0x14: // ldnull
            case 0x15: case 0x16: case 0x17: case 0x18: case 0x19: case 0x1a: case 0x1b: case 0x1c:
            case 0x1d: case 0x1e: case 0x1f: case 0x20: case 0x21: // ldc.i4 / ldc.i8
            case 0x25: case 0x26: // dup / pop
            case 0x2a: // ret
            case 0x2b: case 0x2c: case 0x2d: case 0x2e: case 0x2f: case 0x30: case 0x31: case 0x32:
            case 0x33: case 0x34: case 0x35: case 0x36: case 0x37: // short branches
            case 0x38: case 0x39: case 0x3a: case 0x3b: case 0x3c: case 0x3d: case 0x3e: case 0x3f:
            case 0x40: case 0x41: case 0x42: case 0x43: case 0x44: // long branches
            case 0x45: // switch
            case 0x46: case 0x47: case 0x48: case 0x49: case 0x4a: case 0x4b: case 0x4c: case 0x4d:
            case 0x4e: case 0x4f: // ldind.*
            case 0x54: // stind.i4
            case 0x58: case 0x59: case 0x5a: case 0x5b: case 0x5c: case 0x5d: case 0x5e:
            case 0x5f: case 0x60: case 0x61: case 0x62: case 0x63: case 0x64: case 0x66: // arithmetic/bitwise
            case 0x69: case 0x6a: case 0x6d: case 0x6e: case 0xd3: case 0xe0: // conv.*
            case 0xfe01: case 0xfe02: case 0xfe03: case 0xfe04: case 0xfe05: // ceq/cgt/cgt.un/clt/clt.un
            case 0x7a: // throw
                break;

            case 0x71: case 0x8c: case 0xfe15: { // ldobj / box / initobj on !!k
                body.site_generic[pc] = hc_decode_mvar_spec(core, ins.operand);
                break;
            }
            case 0x72: { // ldstr
                literals_.emplace(ins.operand, hc_read_us_literal(core, ins.operand));
                break;
            }
            case 0x7b: case 0x7c: case 0x7d: case 0x7e: case 0x80: { // field ops
                uint32_t ftok = ins.operand;
                if ((ftok >> 24) == 10u) {
                    ftok = hc_resolve_member_in_core(core, ftok, true, span_type, nullable_type);
                }
                const auto fit = field_map.find(ftok);
                hc_require(fit != field_map.end(), "unexpected CoreLib field in HashCode IL");
                body.site_field[pc] = fit->second;
                break;
            }
            case 0x73: { // newobj
                hc_require(ins.operand == nse_ctor_tok || ins.operand == oom_ctor_tok ||
                           ins.operand == ioe_ctor_tok,
                           "unexpected CoreLib constructor in HashCode IL");
                body.site_target[pc] = ins.operand;
                break;
            }
            case 0x6f: { // constrained. !!k / !0 callvirt Object::GetHashCode
                hc_require(ins.constraint != 0 && ins.operand == object_hash_token_,
                           "unexpected callvirt in HashCode IL");
                body.site_generic[pc] = hc_decode_mvar_spec(core, ins.constraint);
                body.site_target[pc] = object_hash_token_;
                break;
            }
            case 0x28: { // call
                uint32_t ctok = ins.operand;
                ServiceOp svc_override = ServiceOp::None;
                if ((ctok >> 24) == 43u) {
                    const uint32_t mrid = ctok & hc_rid_mask;
                    hc_require(mrid && mrid <= core.tables.count(43), "CoreLib MethodSpec out of range");
                    const uint32_t coded = core.tables.get(43, mrid, 0);
                    hc_require((coded & 1u) == 0u, "expected MethodDef base on CoreLib MethodSpec");
                    ctok = 0x06000000u | (coded >> 1);
                    const auto inst = core.tables.blob(core.tables.get(43, mrid, 1));
                    if (ctok == unsafe_read_u) {
                        if (hc_blob_eq(core, inst, {0x0a, 1, 0x08})) svc_override = ServiceOp::UnsafeReadUnalignedI4;
                        else if (hc_blob_eq(core, inst, {0x0a, 1, 0x09})) svc_override = ServiceOp::UnsafeReadUnalignedU4;
                        else if (hc_blob_eq(core, inst, {0x0a, 1, 0x07})) svc_override = ServiceOp::UnsafeReadUnalignedU2;
                        else hc_fail(4, "unexpected Unsafe.ReadUnaligned instantiation in HashCode IL");
                    } else if (ctok == unsafe_bitcast) {
                        if (hc_blob_eq(core, inst, {0x0a, 2, 0x0c, 0x09})) svc_override = ServiceOp::UnsafeBitCastF32ToU32;
                        else if (hc_blob_eq(core, inst, {0x0a, 2, 0x0d, 0x0b})) svc_override = ServiceOp::UnsafeBitCastF64ToU64;
                        else hc_fail(4, "unexpected Unsafe.BitCast instantiation in HashCode IL");
                    }
                } else if ((ctok >> 24) == 10u) {
                    ctok = hc_resolve_member_in_core(core, ctok, false, span_type, nullable_type);
                }
                if (ctok == enum_unknown_tok) {
                    // Dead error branch in Enum::GetHashCode.
                    body.site_target[pc] = ctok;
                    break;
                }
                const auto mit = methods_.find(ctok);
                hc_require(mit != methods_.end(), "unexpected CoreLib call target in HashCode IL");
                body.site_target[pc] = ctok;
                body.site_service[pc] = svc_override != ServiceOp::None ? svc_override : mit->second.service;
                break;
            }
            default:
                hc_fail(4, "unsupported CoreLib opcode in HashCode IL");
            }
        }
    }
}

}  // namespace typed

const typed::LinkedHashCode* ManagedCalls::hash_code(
    const Image& caller, uint32_t token, const typed::Function& scope, uint32_t constraint) const {
    if (!index_ || scope.origin || !scope.method) return nullptr;
    const auto row = scope.method->token & 0xffffffu;
    if (!row || row > caller.methods.size() || scope.method != &caller.methods[row - 1]) return nullptr;
    const auto found = index_->hash_code_calls.find({&caller, token, nullable_scope(scope, constraint)});
    return found == index_->hash_code_calls.end() ? nullptr : found->second.get();
}

const typed::LinkedHashCode* ManagedCalls::bind_hash_code(
    const typed::Module& source, uint32_t token, const typed::Function& scope, uint32_t constraint) {
    if (const auto* cached = hash_code(source.image, token, scope, constraint)) return cached;
    typed::Call binding;
    typed::LinkedHashCode::Op op = typed::LinkedHashCode::Op::ToHashCode;
    std::vector<typed::LinkedHashCode::ArgSpec> args;
    std::vector<uint32_t> callbacks;
    bool dynamic_overrides = false;
    if (!typed::LinkedHashCode::candidate(source, token, scope, constraint, binding, op,
                                          args, callbacks, dynamic_overrides))
        return nullptr;

    // Require registered CoreLib and System.Runtime with exact SHA-256 & identity.
    if (std::none_of(images_.begin(), images_.end(), [](const Image* image) {
        return image->assembly_name == "System.Private.CoreLib";
    })) throw ParseError{5, 0, "missing CoreLib for System.HashCode"};
    if (!index_) index_ = std::make_unique<Index>(images_);
    const auto& from = *index_->by_image.at(&source.image);

    uint32_t member_tok = token;
    if ((token >> 24) == 43u) {
        const auto spec = metadata::read_method_spec(from.pe, from.tables, token,
            {static_cast<uint32_t>(scope.declaring_arguments.size()),
             static_cast<uint32_t>(scope.method_arguments.size())});
        member_tok = spec.method_token;
    }
    MemberIdentity ref;
    if (metadata::read_member_identity(from.pe, from.tables, member_tok, ref))
        throw ParseError{4, 0, "invalid System.HashCode member reference"};
    if (constraint) {
        // Also validate the System.HashCode TypeRef resolves through System.Runtime/CoreLib.
        const uint32_t c_rid = constraint & 0xffffffu;
        const uint32_t c_scope = from.tables.get(1, c_rid, 0);
        if ((c_scope & 3u) != 2u) throw ParseError{4, 0, "invalid System.HashCode constraint scope"};
        const auto c_asm = metadata::read_assembly_ref(from.pe, from.tables, c_scope >> 2);
        if (c_asm != runtime_identity && c_asm != core_identity)
            throw ParseError{4, 0, "invalid System.HashCode constraint assembly"};
        const auto resolved_hc = index_->catalog.resolve(c_asm, "System.HashCode");
        const auto& core_mod = *index_->modules.at(resolved_hc.module);
        index_->require_runtime_provider(core_mod, ref);
        // If constraint used System.Runtime while Object used CoreLib (or vice versa), verify System.Runtime too.
        if (c_asm == runtime_identity && ref.assembly != runtime_identity) {
            MemberIdentity rt_ref = ref;
            rt_ref.assembly = std::string(runtime_identity);
            index_->require_runtime_provider(core_mod, rt_ref);
        }
        const auto& view = core_mod.view();
        const uint32_t hc_type = typed::hash_code_detail::hc_find_core_type(view, "System.HashCode");
        const uint32_t entry_tok = op == typed::LinkedHashCode::Op::GetHashCode
            ? typed::hash_code_detail::hc_find_core_method(view, hc_type, "GetHashCode", 0xC6, 0x0, {0x20, 0, 8})
            : typed::hash_code_detail::hc_find_core_method(view, hc_type, "Equals", 0xC6, 0x0, {0x20, 1, 2, 0x1c});
        auto graph = std::make_unique<typed::LinkedHashCode>(
            view, source, binding, op, entry_tok, std::move(args), std::move(callbacks), dynamic_overrides);
        Index::ArraySite key{&source.image, token, nullable_scope(scope, constraint)};
        return index_->hash_code_calls.emplace(std::move(key), std::move(graph)).first->second.get();
    }

    const auto resolved_hc = index_->catalog.resolve(ref.assembly, "System.HashCode");
    const auto& core_mod = *index_->modules.at(resolved_hc.module);
    index_->require_runtime_provider(core_mod, ref);
    const auto& view = core_mod.view();
    const uint32_t hc_type = typed::hash_code_detail::hc_find_core_type(view, "System.HashCode");
    uint32_t entry_tok = 0;
    switch (op) {
    case typed::LinkedHashCode::Op::Add:
        entry_tok = typed::hash_code_detail::hc_find_core_method(view, hc_type, "Add", 0x86, 0x0, {0x30, 1, 1, 1, 0x1e, 0});
        break;
    case typed::LinkedHashCode::Op::AddBytes: {
        const uint32_t span_type = typed::hash_code_detail::hc_find_core_type(view, "System.ReadOnlySpan`1");
        std::vector<uint8_t> sig{0x20, 1, 1, 0x15, 0x11};
        typed::hash_code_detail::hc_encode_typedef(sig, span_type);
        sig.insert(sig.end(), {1, 5});
        entry_tok = typed::hash_code_detail::hc_find_core_method(view, hc_type, "AddBytes", 0x86, 0x0, sig);
        break;
    }
    case typed::LinkedHashCode::Op::ToHashCode:
        entry_tok = typed::hash_code_detail::hc_find_core_method(view, hc_type, "ToHashCode", 0x86, 0x0, {0x20, 0, 8});
        break;
    case typed::LinkedHashCode::Op::GetHashCode:
        entry_tok = typed::hash_code_detail::hc_find_core_method(view, hc_type, "GetHashCode", 0xC6, 0x0, {0x20, 0, 8});
        break;
    case typed::LinkedHashCode::Op::Equals:
        entry_tok = typed::hash_code_detail::hc_find_core_method(view, hc_type, "Equals", 0xC6, 0x0, {0x20, 1, 2, 0x1c});
        break;
    case typed::LinkedHashCode::Op::Combine: {
        const uint8_t arity = static_cast<uint8_t>(args.size());
        std::vector<uint8_t> sig{0x10, arity, arity, 0x08};
        for (uint8_t i = 0; i < arity; ++i) {
            sig.push_back(0x1e);
            sig.push_back(i);
        }
        entry_tok = typed::hash_code_detail::hc_find_core_method(view, hc_type, "Combine", 0x96, 0x0, sig);
        break;
    }
    }
    auto graph = std::make_unique<typed::LinkedHashCode>(
        view, source, binding, op, entry_tok, std::move(args), std::move(callbacks), dynamic_overrides);
    Index::ArraySite key{&source.image, token, nullable_scope(scope, constraint)};
    return index_->hash_code_calls.emplace(std::move(key), std::move(graph)).first->second.get();
}
