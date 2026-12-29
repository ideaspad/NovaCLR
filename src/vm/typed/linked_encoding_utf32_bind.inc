// Included inside namespace novaclr::vm::typed::encoding_utf32_il.
// Discovers and verifies the exact .NET 10 System.Private.CoreLib Encoding
// UTF-32 (UTF32Encoding) and Encoding.GetEncoding(int/string) call graph
// strictly from metadata (never hardcoded RIDs).

namespace {

using Element = metadata::ElementType;

void append_compressed(std::vector<uint8_t>& out, uint32_t value) {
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

void append_td(std::vector<uint8_t>& out, uint8_t tag, uint32_t td) {
    out.push_back(tag);
    append_compressed(out, (td & mask) << 2);
}

void append_span(std::vector<uint8_t>& out, uint32_t span_td, uint8_t elem_tag) {
    out.push_back(0x15);
    append_td(out, 0x11, span_td);
    out.push_back(1);
    out.push_back(elem_tag);
}

std::string full_type_name(const metadata::Tables& t, const std::map<uint32_t, Class>& classes,
                           uint32_t token) {
    const auto row = token & mask;
    const auto name = std::string(t.string(t.get(2, row, 1)));
    const auto it = classes.find(token);
    if (it != classes.end() && it->second.enclosing)
        return full_type_name(t, classes, it->second.enclosing) + "+" + name;
    const auto ns = t.string(t.get(2, row, 2));
    return ns.empty() ? name : std::string(ns) + "." + name;
}

bool sig_equals(const Module& core, const Method& m, const std::vector<uint8_t>& expected) {
    if (m.signature_size != expected.size()) return false;
    return std::equal(expected.begin(), expected.end(), core.image.bytes.data() + m.signature_offset);
}

bool blob_equals(const Module& core, metadata::FileRange blob, const std::vector<uint8_t>& expected) {
    if (blob.size != expected.size()) return false;
    return std::equal(expected.begin(), expected.end(), core.image.bytes.data() + blob.offset);
}

const metadata::TypeNode& strip_modifiers(const metadata::TypeNode& node) {
    const auto* cur = &node;
    while (cur->kind == Element::Pinned || cur->kind == Element::RequiredModifier ||
           cur->kind == Element::OptionalModifier) {
        require(!cur->children.empty(), "malformed modified type node");
        cur = &cur->children.back();
    }
    return *cur;
}

uint8_t span_element_size(const metadata::TypeNode& arg, bool& copy_from_caller) {
    const auto& n = strip_modifiers(arg);
    if (n.kind == Element::U1 || n.kind == Element::I1) return 1;
    if (n.kind == Element::Char || n.kind == Element::U2 || n.kind == Element::I2) return 2;
    if (n.kind == Element::I4 || n.kind == Element::U4) return 4;
    if ((n.kind == Element::Var || n.kind == Element::MethodVar) && n.variable == 0) {
        copy_from_caller = true;
        return 0;
    }
    return 0;
}

uint32_t find_unique_row(const metadata::Tables& t, size_t table, size_t col, uint32_t key) {
    uint32_t found = 0;
    for (uint32_t row = 1; row <= t.count(table); ++row) {
        if (t.get(table, row, col) == key) {
            require(!found, "duplicate CoreLib metadata row");
            found = row;
        }
    }
    return found;
}

// Reads a verified CoreLib RVA static typed-array field (Pack=elem_size,
// aligned RVA, fieldless sealed explicit-layout ValueType extending ValueType).
std::vector<uint8_t> read_core_typed_rva(const Module& core, uint32_t field_token,
                                         uint32_t type_valuetype, uint32_t elem_size) {
    require(elem_size == 2u || elem_size == 4u, "unsupported typed RVA width");
    const auto& t = core.tables;
    require((field_token >> 24) == 0x04u, "invalid typed RVA field token");
    const auto rid = field_token & mask;
    require(rid && rid <= t.count(4), "typed RVA field RID out of range");
    const auto attrs = t.get(4, rid, 0);
    require((attrs & 0x0130u) == 0x0130u && !(attrs & 0x8000u), "invalid typed RVA field attributes");
    const auto sig = t.blob(t.get(4, rid, 2));
    require(sig.size >= 2 && core.image.bytes[sig.offset] == 0x06u, "invalid typed RVA field signature");
    const auto node = metadata::decode_type_spec(
        core.image.bytes.data() + sig.offset + 1, sig.size - 1, sig.offset + 1,
        {t.count(2), t.count(1), 0, 0});
    require(node.kind == Element::ValueType && (node.type_token >> 24) == 0x02u,
            "invalid typed RVA storage type");
    const auto type_rid = node.type_token & mask;
    require(type_rid && type_rid <= t.count(2), "invalid typed RVA type RID");
    const auto flags = t.get(2, type_rid, 0);
    require((flags & 0x18u) == 0x10u && (flags & 0x1a0u) == 0x100u, "invalid typed RVA layout flags");
    const auto cls = core.classes.find(node.type_token);
    require(cls != core.classes.end() && cls->second.base == type_valuetype, "invalid typed RVA base");
    const auto field_end = type_rid < t.count(2) ? t.get(2, type_rid + 1, 4) : t.count(4) + 1;
    require(t.get(2, type_rid, 4) == field_end, "typed RVA storage type has fields");
    for (uint32_t row = 1; row <= t.count(42); ++row) {
        require(t.get(42, row, 2) != (type_rid << 1), "open typed RVA storage type");
    }
    const auto layout_row = find_unique_row(t, 15, 2, type_rid);
    require(layout_row != 0, "missing typed RVA ClassLayout");
    const auto pack = t.get(15, layout_row, 0);
    const auto size = t.get(15, layout_row, 1);
    require(pack == elem_size && size > 0 && size <= 65536u && (size % elem_size) == 0,
            "invalid typed RVA layout");
    const auto rva_row = find_unique_row(t, 29, 1, rid);
    require(rva_row != 0, "missing typed RVA row");
    const auto rva = t.get(29, rva_row, 0);
    require(rva != 0 && (rva % elem_size) == 0, "invalid typed RVA alignment");
    for (uint32_t row = 1; row <= t.count(29); ++row) {
        if (row == rva_row) continue;
        const auto other = t.get(29, row, 0);
        require(other != rva && (other < rva || other - rva >= size), "overlapping typed RVA");
    }
    const auto mapped = core.pe.map_payload_rva(rva, t.offset(29, rva_row, 0), "invalid typed FieldRVA");
    require(size <= mapped.size, "truncated typed RVA data");
    return std::vector<uint8_t>(core.image.bytes.data() + mapped.offset,
                                core.image.bytes.data() + mapped.offset + size);
}

bool allowed_managed_owner(std::string_view name) {
    static constexpr std::string_view allowed[] = {
        "System.Text.Encoding",
        "System.Text.UTF32Encoding",
        "System.Text.EncodingTable",
        "System.Text.EncodingProvider",
        "System.Text.EncoderFallback",
        "System.Text.DecoderFallback",
        "System.Text.EncoderReplacementFallback",
        "System.Text.DecoderReplacementFallback",
        "System.Text.EncoderExceptionFallback",
        "System.Text.DecoderExceptionFallback",
        "System.Text.EncoderFallbackBuffer",
        "System.Text.DecoderFallbackBuffer",
        "System.Text.EncoderReplacementFallbackBuffer",
        "System.Text.DecoderReplacementFallbackBuffer",
        "System.Text.EncoderExceptionFallbackBuffer",
        "System.Text.DecoderExceptionFallbackBuffer",
        "System.Text.EncoderFallbackException",
        "System.Text.DecoderFallbackException",
        "System.Text.StringBuilder",
        "System.Text.StringBuilder+AppendInterpolatedStringHandler",
        "System.NotSupportedException",
        "System.Exception",
        "System.Globalization.CultureInfo",
        "System.String",
        "System.Char",
        "System.Math",
        "System.Int32",
        "System.SR",
        "System.ThrowHelper",
        "System.ArgumentNullException",
        "System.ArgumentOutOfRangeException",
        "System.Numerics.BitOperations",
        "System.Buffers.Binary.BinaryPrimitives",
        "System.Buffer",
        "System.Array",
        "System.ReadOnlySpan`1",
        "System.Span`1",
        "System.MemoryExtensions",
        "System.SpanHelpers",
        "System.Runtime.InteropServices.MemoryMarshal",
        "System.Runtime.CompilerServices.TypeHandle",
        "System.RuntimeTypeHandle",
        "System.RuntimeType",
        "System.Type",
    };
    for (const auto item : allowed) {
        if (name == item) return true;
    }
    return false;
}

bool is_dead_owner(std::string_view owner, std::string_view method) {
    if (owner.rfind("System.Runtime.Intrinsics.", 0) == 0) return true;
    if (owner == "System.Numerics.Vector" || owner == "System.Numerics.Vector`1") return true;
    if (owner == "System.Text.EncoderNLS" || owner == "System.Text.DecoderNLS" ||
        owner == "System.Text.Encoder" || owner == "System.Text.Decoder" ||
        owner == "System.Text.UTF32Encoding+UTF32Decoder" || owner == "System.NotImplemented") return true;
    if (owner == "System.Text.EncodingProvider" && method == "GetEncoding") return true;
    if (owner == "System.Text.Encoding" && (method == "get_UTF7" || method == "get_EncodingName")) return true;
    if (owner == "System.ThrowHelper" &&
        (method == "ThrowUnreachableException" || method == "ThrowInvalidTypeWithPointersNotSupported" ||
         method == "ThrowArrayTypeMismatchException" || method == "ThrowOutOfMemoryException_StringTooLong"))
        return true;
    if ((owner == "System.Text.EncoderFallbackBuffer" && method == "ThrowLastCharRecursive") ||
        (owner == "System.Text.DecoderFallbackBuffer" && method == "ThrowLastBytesRecursive")) return true;
    if (owner == "System.Buffer" && method == "BulkMoveWithWriteBarrier") return true;
    if (owner == "System.String" && method == "ThrowOutOfMemoryException") return true;
    return false;
}

bool is_always_false_intrinsic(std::string_view owner, std::string_view method) {
    if (method == "get_IsHardwareAccelerated" &&
        (owner == "System.Numerics.Vector" ||
         owner == "System.Runtime.Intrinsics.Vector128" ||
         owner == "System.Runtime.Intrinsics.Vector256" ||
         owner == "System.Runtime.Intrinsics.Vector512")) return true;
    if (method == "get_IsSupported" &&
        (owner == "System.Runtime.Intrinsics.X86.Sse2" ||
         owner == "System.Runtime.Intrinsics.X86.Sse2+X64" ||
         owner == "System.Runtime.Intrinsics.X86.Sse41" ||
         owner == "System.Runtime.Intrinsics.X86.Sse41+X64" ||
         owner == "System.Runtime.Intrinsics.X86.Avx2" ||
         owner == "System.Runtime.Intrinsics.X86.Avx512F" ||
         owner == "System.Runtime.Intrinsics.X86.Bmi1" ||
         owner == "System.Runtime.Intrinsics.X86.Bmi1+X64" ||
         owner == "System.Runtime.Intrinsics.X86.Popcnt" ||
         owner == "System.Runtime.Intrinsics.X86.X86Base" ||
         owner == "System.Runtime.Intrinsics.Arm.AdvSimd" ||
         owner == "System.Runtime.Intrinsics.Arm.AdvSimd+Arm64")) return true;
    return false;
}

bool is_simd_type_name(std::string_view name) {
    return name.rfind("System.Runtime.Intrinsics.", 0) == 0 ||
           name == "System.Numerics.Vector" || name == "System.Numerics.Vector`1";
}

bool allowed_opcode(uint32_t op) {
    switch (op) {
    case 0x00:  // nop
    case 0x02: case 0x03: case 0x04: case 0x05:  // ldarg.0..3
    case 0x06: case 0x07: case 0x08: case 0x09:  // ldloc.0..3
    case 0x0a: case 0x0b: case 0x0c: case 0x0d:  // stloc.0..3
    case 0x0e: case 0x0f: case 0x10:  // ldarg.s, ldarga.s, starg.s
    case 0x11: case 0x12: case 0x13:  // ldloc.s, ldloca.s, stloc.s
    case 0x14:  // ldnull
    case 0x15: case 0x16: case 0x17: case 0x18: case 0x19:
    case 0x1a: case 0x1b: case 0x1c: case 0x1d: case 0x1e:
    case 0x1f: case 0x20: case 0x21:  // ldc.i4*, ldc.i8
    case 0x25: case 0x26:  // dup, pop
    case 0x28: case 0x2a:  // call, ret
    case 0x2b: case 0x2c: case 0x2d: case 0x2e: case 0x2f:
    case 0x30: case 0x31: case 0x32: case 0x33: case 0x34:
    case 0x35: case 0x36: case 0x37:  // br*.s
    case 0x38: case 0x39: case 0x3a: case 0x3b: case 0x3c:
    case 0x3d: case 0x3e: case 0x3f: case 0x40: case 0x41:
    case 0x42: case 0x43: case 0x44:  // br*
    case 0x45:  // switch
    case 0x46: case 0x47: case 0x48: case 0x49: case 0x4a:
    case 0x4b: case 0x4c: case 0x4d:  // ldind.*
    case 0x51: case 0x52: case 0x53: case 0x54: case 0x55: case 0xdf:  // stind.*
    case 0x58: case 0x59: case 0x5a: case 0x5b: case 0x5c:  // add, sub, mul, div, div.un
    case 0x5d: case 0x5e:  // rem, rem.un
    case 0x5f: case 0x60: case 0x61: case 0x62: case 0x63: case 0x64:  // and, or, xor, shl, shr, shr.un
    case 0x65: case 0x66:  // neg, not
    case 0x67: case 0x68: case 0x69: case 0x6a:
    case 0x6d: case 0x6e: case 0xd1: case 0xd2: case 0xd3: case 0xe0:  // conv.*
    case 0x6f: case 0x71: case 0x72: case 0x73: case 0x74: case 0x75: case 0x7a:  // callvirt..throw
    case 0x7b: case 0x7c: case 0x7d: case 0x7e: case 0x7f:  // ldfld..ldsflda
    case 0x81: case 0x8c: case 0x8d: case 0x8e: case 0x8f:  // stobj..ldelema
    case 0x91: case 0x9a: case 0x9c: case 0xa5:  // ldelem.u1, ldelem.ref, stelem.i1, unbox.any
    case 0xd0:  // ldtoken
    case 0xfe01: case 0xfe02: case 0xfe03: case 0xfe04: case 0xfe05:  // ceq..clt.un
    case 0xfe09: case 0xfe0a: case 0xfe0b: case 0xfe0c: case 0xfe0d: case 0xfe0e:  // ldarg..stloc wide
    case 0xfe0f: case 0xfe15: case 0xfe1c:  // localloc, initobj, sizeof
        return true;
    default:
        return false;
    }
}

}  // namespace

Program::Program(const Module& source) : core(source) {
    require(linked_core_module(core), "utf32 encoding requires System.Private.CoreLib");
    const auto& t = core.tables;
    const metadata::MethodSignatureReader reader(core.pe, t);

    std::unordered_map<std::string, uint32_t> by_name;
    std::unordered_map<uint32_t, std::string> token_names;
    for (const auto& entry : core.classes) {
        const auto name = full_type_name(t, core.classes, entry.first);
        token_names.emplace(entry.first, name);
        by_name.emplace(name, entry.first);
    }
    const auto need_type = [&](const char* name) -> uint32_t {
        const auto it = by_name.find(name);
        require(it != by_name.end(), "missing utf32 encoding core type");
        return it->second;
    };
    const auto check_base = [&](uint32_t child, uint32_t parent) {
        const auto it = core.classes.find(child);
        require(it != core.classes.end() && it->second.base == parent, "invalid utf32 encoding type hierarchy");
    };

    const auto type_object = need_type("System.Object");
    const auto type_valuetype = need_type("System.ValueType");
    const auto type_exception = need_type("System.Exception");
    const auto type_sys_ex = need_type("System.SystemException");
    const auto type_arg_ex = need_type("System.ArgumentException");
    type_encoding = need_type("System.Text.Encoding");
    type_utf32 = need_type("System.Text.UTF32Encoding");
    type_utf32_decoder = need_type("System.Text.UTF32Encoding+UTF32Decoder");
    const auto type_utf8 = need_type("System.Text.UTF8Encoding");
    const auto type_utf8_sealed = need_type("System.Text.UTF8Encoding+UTF8EncodingSealed");
    const auto type_ascii = need_type("System.Text.ASCIIEncoding");
    const auto type_ascii_sealed = need_type("System.Text.ASCIIEncoding+ASCIIEncodingSealed");
    const auto type_unicode = need_type("System.Text.UnicodeEncoding");
    const auto type_latin1 = need_type("System.Text.Latin1Encoding");
    const auto type_latin1_sealed = need_type("System.Text.Latin1Encoding+Latin1EncodingSealed");
    const auto type_enc_table = need_type("System.Text.EncodingTable");
    const auto type_enc_provider = need_type("System.Text.EncodingProvider");
    const auto type_enc_fb = need_type("System.Text.EncoderFallback");
    const auto type_dec_fb = need_type("System.Text.DecoderFallback");
    type_enc_repl_fb = need_type("System.Text.EncoderReplacementFallback");
    type_dec_repl_fb = need_type("System.Text.DecoderReplacementFallback");
    type_enc_exc_fb = need_type("System.Text.EncoderExceptionFallback");
    type_dec_exc_fb = need_type("System.Text.DecoderExceptionFallback");
    const auto type_enc_buf = need_type("System.Text.EncoderFallbackBuffer");
    const auto type_dec_buf = need_type("System.Text.DecoderFallbackBuffer");
    type_enc_repl_buf = need_type("System.Text.EncoderReplacementFallbackBuffer");
    type_dec_repl_buf = need_type("System.Text.DecoderReplacementFallbackBuffer");
    type_enc_exc_buf = need_type("System.Text.EncoderExceptionFallbackBuffer");
    type_dec_exc_buf = need_type("System.Text.DecoderExceptionFallbackBuffer");
    type_enc_fb_ex = need_type("System.Text.EncoderFallbackException");
    type_dec_fb_ex = need_type("System.Text.DecoderFallbackException");
    type_not_supported_ex = need_type("System.NotSupportedException");
    type_sb = need_type("System.Text.StringBuilder");
    type_sb_handler = need_type("System.Text.StringBuilder+AppendInterpolatedStringHandler");
    const auto type_culture = need_type("System.Globalization.CultureInfo");
    const auto type_text_info = need_type("System.Globalization.TextInfo");
    const auto type_hashtable = need_type("System.Collections.Hashtable");
    const auto type_format_provider = need_type("System.IFormatProvider");
    type_string = need_type("System.String");
    type_byte = need_type("System.Byte");
    type_char = need_type("System.Char");
    type_int32 = need_type("System.Int32");
    type_uint16 = need_type("System.UInt16");
    type_ro_span = need_type("System.ReadOnlySpan`1");
    type_span = need_type("System.Span`1");
    type_sr = need_type("System.SR");
    type_runtime_type = need_type("System.RuntimeType");
    type_type = need_type("System.Type");
    type_runtime_handle = need_type("System.RuntimeTypeHandle");
    type_type_handle = need_type("System.Runtime.CompilerServices.TypeHandle");
    type_field_handle = need_type("System.RuntimeFieldHandle");
    type_method_table = need_type("System.Runtime.CompilerServices.MethodTable");
    const auto type_intptr = need_type("System.IntPtr");
    const auto type_bit_conv = need_type("System.BitConverter");
    const auto type_inumber = need_type("System.Numerics.INumberBase`1");
    const auto type_icomparable = need_type("System.IComparable`1");
    const auto type_empty_arr = need_type("System.Array+EmptyArray`1");
    const auto type_span_helpers = need_type("System.SpanHelpers");
    const auto type_enc_nls = need_type("System.Text.EncoderNLS");
    const auto type_dec_nls = need_type("System.Text.DecoderNLS");

    check_base(type_encoding, type_object);
    check_base(type_utf32, type_encoding);
    check_base(type_enc_repl_fb, type_enc_fb);
    check_base(type_dec_repl_fb, type_dec_fb);
    check_base(type_enc_exc_fb, type_enc_fb);
    check_base(type_dec_exc_fb, type_dec_fb);
    check_base(type_enc_repl_buf, type_enc_buf);
    check_base(type_dec_repl_buf, type_dec_buf);
    check_base(type_enc_exc_buf, type_enc_buf);
    check_base(type_dec_exc_buf, type_dec_buf);
    check_base(type_enc_fb_ex, type_arg_ex);
    check_base(type_dec_fb_ex, type_arg_ex);
    check_base(type_not_supported_ex, type_sys_ex);
    check_base(type_sb_handler, type_valuetype);
    check_base(type_ro_span, type_valuetype);
    check_base(type_span, type_valuetype);
    check_base(type_string, type_object);
    require(core.classes.at(type_string).sealed, "String must be sealed");

    std::unordered_map<uint32_t, FieldKind> field_map;
    const auto bind_field = [&](uint32_t owner, std::string_view name, const std::vector<uint8_t>& sig,
                                FieldKind kind) {
        const auto row = owner & mask;
        const auto first = t.get(2, row, 4);
        const auto end = row == t.count(2) ? t.count(4) + 1 : t.get(2, row + 1, 4);
        uint32_t found = 0;
        for (uint32_t f = first; f < end; ++f) {
            if (t.string(t.get(4, f, 1)) != name) continue;
            if (!sig.empty() && !blob_equals(core, t.blob(t.get(4, f, 2)), sig)) continue;
            require(!found, "ambiguous utf32 encoding field");
            found = 0x04000000u | f;
        }
        require(found != 0, "missing utf32 encoding field");
        field_map.emplace(found, kind);
    };
    const auto td_field = [&](uint8_t tag, uint32_t td) {
        std::vector<uint8_t> out{6};
        append_td(out, tag, td);
        return out;
    };

    bind_field(type_string, "Empty", {6, 0x0e}, FieldKind::StringEmpty);
    bind_field(type_string, "_stringLength", {6, 8}, FieldKind::StringLength);
    bind_field(type_string, "_firstChar", {6, 3}, FieldKind::StringFirstChar);
    bind_field(type_bit_conv, "IsLittleEndian", {6, 2}, FieldKind::BitConverterLittleEndian);
    bind_field(type_encoding, "s_defaultEncoding", td_field(0x12, type_utf8_sealed), FieldKind::EncodingDefault);
    bind_field(type_ascii, "s_default", td_field(0x12, type_ascii_sealed), FieldKind::AsciiDefault);
    bind_field(type_latin1, "s_default", td_field(0x12, type_latin1_sealed), FieldKind::Latin1Default);
    bind_field(type_utf8, "s_default", td_field(0x12, type_utf8_sealed), FieldKind::Utf8Default);
    bind_field(type_unicode, "s_littleEndianDefault", td_field(0x12, type_unicode),
               FieldKind::UnicodeLittleDefault);
    bind_field(type_unicode, "s_bigEndianDefault", td_field(0x12, type_unicode),
               FieldKind::UnicodeBigDefault);
    bind_field(type_utf32, "s_default", td_field(0x12, type_utf32), FieldKind::Utf32Default);
    bind_field(type_utf32, "s_bigEndianDefault", td_field(0x12, type_utf32), FieldKind::Utf32BigDefault);
    bind_field(type_utf32, "_bigEndian", {6, 2}, FieldKind::Utf32BigEndian);
    bind_field(type_utf32, "_emitUTF32ByteOrderMark", {6, 2}, FieldKind::Utf32EmitBom);
    bind_field(type_utf32, "_isThrowException", {6, 2}, FieldKind::Utf32IsThrowException);
    bind_field(type_encoding, "_codePage", {6, 8}, FieldKind::EncodingCodePage);
    bind_field(type_encoding, "encoderFallback", td_field(0x12, type_enc_fb), FieldKind::EncodingEncFallback);
    bind_field(type_encoding, "decoderFallback", td_field(0x12, type_dec_fb), FieldKind::EncodingDecFallback);
    bind_field(type_enc_exc_fb, "s_default", td_field(0x12, type_enc_exc_fb), FieldKind::EncExcDefault);
    bind_field(type_dec_exc_fb, "s_default", td_field(0x12, type_dec_exc_fb), FieldKind::DecExcDefault);
    bind_field(type_enc_repl_fb, "_strDefault", {6, 0x0e}, FieldKind::EncReplDefaultStr);
    bind_field(type_dec_repl_fb, "_strDefault", {6, 0x0e}, FieldKind::DecReplDefaultStr);
    bind_field(type_enc_repl_buf, "_strDefault", {6, 0x0e}, FieldKind::EncBufDefaultStr);
    bind_field(type_enc_repl_buf, "_fallbackCount", {6, 8}, FieldKind::EncBufCount);
    bind_field(type_enc_repl_buf, "_fallbackIndex", {6, 8}, FieldKind::EncBufIndex);
    bind_field(type_dec_repl_buf, "_strDefault", {6, 0x0e}, FieldKind::DecBufDefaultStr);
    bind_field(type_dec_repl_buf, "_fallbackCount", {6, 8}, FieldKind::DecBufCount);
    bind_field(type_dec_repl_buf, "_fallbackIndex", {6, 8}, FieldKind::DecBufIndex);
    bind_field(type_enc_buf, "charStart", {6, 0x0f, 3}, FieldKind::EncBaseCharStart);
    bind_field(type_enc_buf, "charEnd", {6, 0x0f, 3}, FieldKind::EncBaseCharEnd);
    bind_field(type_enc_buf, "encoder", td_field(0x12, type_enc_nls), FieldKind::EncBaseEncoder);
    bind_field(type_enc_buf, "setEncoder", {6, 2}, FieldKind::EncBaseSetEncoder);
    bind_field(type_enc_buf, "bUsedEncoder", {6, 2}, FieldKind::EncBaseUsedEncoder);
    bind_field(type_enc_buf, "bFallingBack", {6, 2}, FieldKind::EncBaseFallingBack);
    bind_field(type_enc_buf, "iRecursionCount", {6, 8}, FieldKind::EncBaseRecursion);
    bind_field(type_enc_buf, "encoding", td_field(0x12, type_encoding), FieldKind::EncBaseEncoding);
    bind_field(type_enc_buf, "originalCharCount", {6, 8}, FieldKind::EncBaseOrigCount);
    bind_field(type_dec_buf, "byteStart", {6, 0x0f, 5}, FieldKind::DecBaseByteStart);
    bind_field(type_dec_buf, "charEnd", {6, 0x0f, 3}, FieldKind::DecBaseCharEnd);
    bind_field(type_dec_buf, "_encoding", td_field(0x12, type_encoding), FieldKind::DecBaseEncoding);
    bind_field(type_dec_buf, "_decoder", td_field(0x12, type_dec_nls), FieldKind::DecBaseDecoder);
    bind_field(type_dec_buf, "_originalByteCount", {6, 8}, FieldKind::DecBaseOrigCount);
    bind_field(type_enc_fb_ex, "_charUnknown", {6, 3}, FieldKind::EncFbExCharUnknown);
    bind_field(type_enc_fb_ex, "_charUnknownHigh", {6, 3}, FieldKind::EncFbExCharHigh);
    bind_field(type_enc_fb_ex, "_charUnknownLow", {6, 3}, FieldKind::EncFbExCharLow);
    bind_field(type_enc_fb_ex, "_index", {6, 8}, FieldKind::EncFbExIndex);
    bind_field(type_dec_fb_ex, "_bytesUnknown", {6, 0x1d, 5}, FieldKind::DecFbExBytesUnknown);
    bind_field(type_dec_fb_ex, "_index", {6, 8}, FieldKind::DecFbExIndex);
    bind_field(type_exception, "_HResult", {6, 8}, FieldKind::ExceptionHResult);
    bind_field(type_sb_handler, "_stringBuilder", td_field(0x12, type_sb), FieldKind::SbHandlerBuilder);
    bind_field(type_sb_handler, "_provider", td_field(0x12, type_format_provider), FieldKind::SbHandlerProvider);
    bind_field(type_sb_handler, "_hasCustomFormatter", {6, 2}, FieldKind::SbHandlerHasCustom);
    bind_field(type_enc_table, "s_nameToCodePage", td_field(0x12, type_hashtable),
               FieldKind::EncodingTableNameCache);
    bind_field(type_enc_provider, "s_providers", {}, FieldKind::EncodingProviderList);
    bind_field(type_culture, "s_InvariantCultureInfo", td_field(0x12, type_culture),
               FieldKind::CultureInvariant);
    bind_field(type_text_info, "Invariant", td_field(0x12, type_text_info), FieldKind::TextInfoInvariant);
    bind_field(type_runtime_handle, "m_type", td_field(0x12, type_runtime_type), FieldKind::RuntimeHandleType);
    bind_field(type_runtime_type, "m_handle", {6, 0x18}, FieldKind::RuntimeTypeHandle);
    bind_field(type_type_handle, "m_asTAddr", {6, 0x0f, 1}, FieldKind::TypeHandleAddr);
    bind_field(type_intptr, "Zero", {6, 0x18}, FieldKind::IntPtrZero);
    bind_field(type_enc_nls, "_charLeftOver", {6, 3}, FieldKind::DeadField);
    bind_field(type_enc_nls, "_throwOnOverflow", {6, 2}, FieldKind::DeadField);
    bind_field(type_enc_nls, "_charsUsed", {6, 8}, FieldKind::DeadField);
    bind_field(type_dec_nls, "_throwOnOverflow", {6, 2}, FieldKind::DeadField);
    bind_field(type_dec_nls, "_bytesUsed", {6, 8}, FieldKind::DeadField);
    bind_field(type_utf32_decoder, "iChar", {6, 8}, FieldKind::DeadField);
    bind_field(type_utf32_decoder, "readByteCount", {6, 8}, FieldKind::DeadField);

    const auto type_methods = [&](uint32_t owner) -> std::pair<uint32_t, uint32_t> {
        const auto row = owner & mask;
        const auto first = t.get(2, row, 5);
        const auto end = row == t.count(2) ? t.count(6) + 1 : t.get(2, row + 1, 5);
        return {first, end};
    };
    const auto find_method = [&](uint32_t owner, std::string_view name,
                                 const std::vector<uint8_t>& sig) -> uint32_t {
        const auto [first, end] = type_methods(owner);
        uint32_t found = 0;
        for (uint32_t i = first; i < end; ++i) {
            const auto& m = core.image.methods.at(i - 1);
            if (m.name != name || !sig_equals(core, m, sig)) continue;
            require(!found, "ambiguous utf32 encoding method");
            found = m.token;
        }
        require(found != 0, "missing utf32 encoding method");
        return found;
    };

    const auto memmove_token = find_method(type_span_helpers, "Memmove",
                                           {0, 3, 1, 0x10, 5, 0x10, 5, 0x19});
    const auto& memmove_method = core.image.methods.at((memmove_token & mask) - 1);
    byte_move = std::make_unique<LinkedByteMove>(core, memmove_method);
    bytes += byte_move->bytes();
    service_methods.emplace(memmove_token, &memmove_method);

    const auto int_is_neg = find_method(type_int32, "IsNegative", {0, 1, 2, 8});
    const auto int_compare = find_method(type_int32, "CompareTo", {0x20, 1, 8, 8});
    const auto inum_is_neg = find_method(type_inumber, "IsNegative", {0, 1, 2, 0x13, 0});
    const auto icomp_compare = find_method(type_icomparable, "CompareTo", {0x20, 1, 8, 0x13, 0});

    const auto map_overrides = [&](RuntimeClass rc, uint32_t base_type, uint32_t derived_type) {
        const auto [bf, be] = type_methods(base_type);
        const auto [df, de] = type_methods(derived_type);
        for (uint32_t b = bf; b < be; ++b) {
            const auto& bm = core.image.methods.at(b - 1);
            if (!(bm.flags & 0x40u)) continue;
            const auto* bsig = core.image.bytes.data() + bm.signature_offset;
            for (uint32_t d = df; d < de; ++d) {
                const auto& dm = core.image.methods.at(d - 1);
                if (!(dm.flags & 0x40u) || (dm.flags & 0x100u)) continue;
                if (dm.name != bm.name || dm.signature_size != bm.signature_size) continue;
                if (!std::equal(bsig, bsig + bm.signature_size,
                                core.image.bytes.data() + dm.signature_offset)) continue;
                vtable[{rc, bm.token}] = dm.token;
                break;
            }
        }
    };
    map_overrides(RuntimeClass::Utf32Encoding, type_encoding, type_utf32);
    map_overrides(RuntimeClass::EncReplFallback, type_enc_fb, type_enc_repl_fb);
    map_overrides(RuntimeClass::DecReplFallback, type_dec_fb, type_dec_repl_fb);
    map_overrides(RuntimeClass::EncExcFallback, type_enc_fb, type_enc_exc_fb);
    map_overrides(RuntimeClass::DecExcFallback, type_dec_fb, type_dec_exc_fb);
    map_overrides(RuntimeClass::EncReplBuffer, type_enc_buf, type_enc_repl_buf);
    map_overrides(RuntimeClass::DecReplBuffer, type_dec_buf, type_dec_repl_buf);
    map_overrides(RuntimeClass::EncExcBuffer, type_enc_buf, type_enc_exc_buf);
    map_overrides(RuntimeClass::DecExcBuffer, type_dec_buf, type_dec_exc_buf);
    map_overrides(RuntimeClass::RuntimeType, type_type, type_runtime_type);

    std::vector<uint8_t> sig_get_enc{0, 0};
    append_td(sig_get_enc, 0x12, type_encoding);
    std::vector<uint8_t> sig_get_enc_int{0, 1};
    append_td(sig_get_enc_int, 0x12, type_encoding);
    sig_get_enc_int.push_back(8);
    std::vector<uint8_t> sig_get_enc_str{0, 1};
    append_td(sig_get_enc_str, 0x12, type_encoding);
    sig_get_enc_str.push_back(0x0e);
    std::vector<uint8_t> sig_get_pre_span{0x20, 0};
    append_span(sig_get_pre_span, type_ro_span, 5);
    std::vector<uint8_t> sig_ro_char{0x20, 1, 8};
    append_span(sig_ro_char, type_ro_span, 3);
    std::vector<uint8_t> sig_ro_byte{0x20, 1, 8};
    append_span(sig_ro_byte, type_ro_span, 5);
    std::vector<uint8_t> sig_get_str_span{0x20, 1, 0x0e};
    append_span(sig_get_str_span, type_ro_span, 5);
    std::vector<uint8_t> sig_bytes_span{0x20, 2, 8};
    append_span(sig_bytes_span, type_ro_span, 3);
    append_span(sig_bytes_span, type_span, 5);
    std::vector<uint8_t> sig_try_bytes{0x20, 3, 2};
    append_span(sig_try_bytes, type_ro_span, 3);
    append_span(sig_try_bytes, type_span, 5);
    sig_try_bytes.push_back(0x10);
    sig_try_bytes.push_back(8);
    std::vector<uint8_t> sig_chars_span{0x20, 2, 8};
    append_span(sig_chars_span, type_ro_span, 5);
    append_span(sig_chars_span, type_span, 3);
    std::vector<uint8_t> sig_try_chars{0x20, 3, 2};
    append_span(sig_try_chars, type_ro_span, 5);
    append_span(sig_try_chars, type_span, 3);
    sig_try_chars.push_back(0x10);
    sig_try_chars.push_back(8);

    std::vector<uint32_t> queue;
    std::unordered_set<uint32_t> queued;
    const auto enqueue = [&](uint32_t tok) {
        if (!tok) return;
        const auto& m = core.image.methods.at((tok & mask) - 1);
        if (!m.rva || !m.il_size) {
            service_methods.emplace(tok, &m);
            return;
        }
        if (queued.insert(tok).second) queue.push_back(tok);
    };
    const auto enqueue_virtuals = [&](uint32_t slot) {
        for (uint8_t i = 0; i < static_cast<uint8_t>(RuntimeClass::Count); ++i) {
            const auto it = vtable.find({static_cast<RuntimeClass>(i), slot});
            if (it != vtable.end()) enqueue(it->second);
        }
    };
    const auto add_root = [&](std::string_view name, const std::vector<uint8_t>& sig) {
        const auto tok = find_method(type_encoding, name, sig);
        roots.insert(tok);
        enqueue(tok);
        enqueue_virtuals(tok);
        if (const auto it = vtable.find({RuntimeClass::Utf32Encoding, tok}); it != vtable.end())
            roots.insert(it->second);
    };

    add_root("get_UTF32", sig_get_enc);
    add_root("GetEncoding", sig_get_enc_int);
    add_root("GetEncoding", sig_get_enc_str);
    add_root("GetPreamble", {0x20, 0, 0x1d, 5});
    add_root("get_Preamble", sig_get_pre_span);
    add_root("GetByteCount", {0x20, 1, 8, 0x1d, 3});
    add_root("GetByteCount", {0x20, 1, 8, 0x0e});
    add_root("GetByteCount", {0x20, 3, 8, 0x1d, 3, 8, 8});
    add_root("GetByteCount", {0x20, 3, 8, 0x0e, 8, 8});
    add_root("GetByteCount", sig_ro_char);
    add_root("GetBytes", {0x20, 1, 0x1d, 5, 0x1d, 3});
    add_root("GetBytes", {0x20, 3, 0x1d, 5, 0x1d, 3, 8, 8});
    add_root("GetBytes", {0x20, 5, 8, 0x1d, 3, 8, 8, 0x1d, 5, 8});
    add_root("GetBytes", {0x20, 1, 0x1d, 5, 0x0e});
    add_root("GetBytes", {0x20, 3, 0x1d, 5, 0x0e, 8, 8});
    add_root("GetBytes", {0x20, 5, 8, 0x0e, 8, 8, 0x1d, 5, 8});
    add_root("GetBytes", sig_bytes_span);
    add_root("TryGetBytes", sig_try_bytes);
    add_root("GetCharCount", {0x20, 1, 8, 0x1d, 5});
    add_root("GetCharCount", {0x20, 3, 8, 0x1d, 5, 8, 8});
    add_root("GetCharCount", sig_ro_byte);
    add_root("GetChars", {0x20, 1, 0x1d, 3, 0x1d, 5});
    add_root("GetChars", {0x20, 3, 0x1d, 3, 0x1d, 5, 8, 8});
    add_root("GetChars", {0x20, 5, 8, 0x1d, 5, 8, 8, 0x1d, 3, 8});
    add_root("GetChars", sig_chars_span);
    add_root("TryGetChars", sig_try_chars);
    add_root("GetString", {0x20, 1, 0x0e, 0x1d, 5});
    add_root("GetString", {0x20, 3, 0x0e, 0x1d, 5, 8, 8});
    add_root("GetString", sig_get_str_span);

    std::vector<uint8_t> sig_str_fmt1{0, 3, 0x0e};
    append_td(sig_str_fmt1, 0x12, type_format_provider);
    sig_str_fmt1.push_back(0x0e);
    sig_str_fmt1.push_back(0x1c);

    std::vector<uint8_t> sig_sb_append_str{0x20, 1};
    append_td(sig_sb_append_str, 0x12, type_sb);
    sig_sb_append_str.push_back(0x0e);

    const auto classify_service = [&](uint32_t tok, uint32_t owner_td, const Method& m) -> ServiceKind {
        const auto& owner = token_names.at(owner_td);
        if (is_always_false_intrinsic(owner, m.name)) return ServiceKind::AlwaysFalseIntrinsic;
        if (is_dead_owner(owner, m.name)) return ServiceKind::DeadBranch;
        if (tok == memmove_token) return ServiceKind::SpanHelpersMemmove;
        if (owner == "System.LocalAppContextSwitches" && m.name == "get_EnableUnsafeUTF7Encoding" &&
            sig_equals(core, m, {0, 0, 2})) return ServiceKind::EnableUnsafeUtf7;
        if (owner == "System.Collections.Hashtable") {
            if (m.name == "get_Item" && sig_equals(core, m, {0x20, 1, 0x1c, 0x1c}))
                return ServiceKind::NameCacheGet;
            if (m.name == "set_Item" && sig_equals(core, m, {0x20, 2, 1, 0x1c, 0x1c}))
                return ServiceKind::NameCacheSet;
        }
        if (owner == "System.Globalization.TextInfo" && m.name == "ToLower" &&
            sig_equals(core, m, {0x20, 1, 0x0e, 0x0e})) return ServiceKind::TextInfoToLower;
        if (owner == "System.Text.StringBuilder") {
            if (m.name == ".ctor" && sig_equals(core, m, {0x20, 1, 1, 8})) return ServiceKind::SbCtor1;
            if (m.name == "Append" && sig_equals(core, m, sig_sb_append_str))
                return ServiceKind::SbAppendString;
        }
        if (owner == "System.String") {
            if (m.name == "FastAllocateString" && !m.rva && m.impl_flags == 0x1000 &&
                m.parameter_count == 2) return ServiceKind::FastAllocateString;
            if (m.name == "get_Chars" && !m.rva && m.impl_flags == 0x1000 &&
                sig_equals(core, m, {0x20, 1, 3, 8})) return ServiceKind::StringGetChars;
            if (m.name == "get_Length" && !m.rva && m.impl_flags == 0x1000 &&
                sig_equals(core, m, {0x20, 0, 8})) return ServiceKind::StringGetLength;
            if (m.name == "Format" && sig_equals(core, m, sig_str_fmt1))
                return ServiceKind::StringFormat1;
            if (m.name == ".ctor" && !m.rva && m.impl_flags == 0x1000) {
                std::vector<uint8_t> s_span{0x20, 1, 1};
                append_span(s_span, type_ro_span, 3);
                if (sig_equals(core, m, s_span)) return ServiceKind::StringCtorSpan;
                if (sig_equals(core, m, {0x20, 1, 1, 0x1d, 3})) return ServiceKind::StringCtorChars;
            }
        }
        if (owner == "System.SR") {
            if (m.name == "GetResourceString" && sig_equals(core, m, {0, 1, 0x0e, 0x0e}))
                return ServiceKind::SrGetResourceString;
            if (m.name == "Format" && sig_equals(core, m, {0, 2, 0x0e, 0x0e, 0x1c}))
                return ServiceKind::SrFormat1;
            if (m.name == "Format" && sig_equals(core, m, {0, 3, 0x0e, 0x0e, 0x1c, 0x1c}))
                return ServiceKind::SrFormat2;
            if (m.name == "Format" && sig_equals(core, m, {0, 4, 0x0e, 0x0e, 0x1c, 0x1c, 0x1c}))
                return ServiceKind::SrFormat3;
        }
        if (owner == "System.ArgumentException" && m.name == ".ctor") {
            if (sig_equals(core, m, {0x20, 1, 1, 0x0e})) return ServiceKind::ArgCtor1;
            if (sig_equals(core, m, {0x20, 2, 1, 0x0e, 0x0e})) return ServiceKind::ArgCtor2;
        }
        if (owner == "System.SystemException" && m.name == ".ctor" &&
            sig_equals(core, m, {0x20, 1, 1, 0x0e})) return ServiceKind::SystemExceptionCtor1;
        if (owner == "System.ArgumentNullException" && m.name == ".ctor") {
            if (sig_equals(core, m, {0x20, 1, 1, 0x0e})) return ServiceKind::ArgNullCtor1;
            if (sig_equals(core, m, {0x20, 2, 1, 0x0e, 0x0e})) return ServiceKind::ArgNullCtor2;
        }
        if (owner == "System.ArgumentOutOfRangeException" && m.name == ".ctor") {
            if (sig_equals(core, m, {0x20, 0, 1})) return ServiceKind::ArgRangeCtor0;
            if (sig_equals(core, m, {0x20, 1, 1, 0x0e})) return ServiceKind::ArgRangeCtor1;
            if (sig_equals(core, m, {0x20, 2, 1, 0x0e, 0x0e})) return ServiceKind::ArgRangeCtor2;
            if (sig_equals(core, m, {0x20, 3, 1, 0x0e, 0x1c, 0x0e})) return ServiceKind::ArgRangeCtor3;
        }
        if (owner == "System.IndexOutOfRangeException" && m.name == ".ctor" &&
            sig_equals(core, m, {0x20, 0, 1})) return ServiceKind::IndexRangeCtor0;
        if (owner == "System.Object") {
            if (m.name == ".ctor" && sig_equals(core, m, {0x20, 0, 1})) return ServiceKind::ObjectCtor;
            if (m.name == "GetType" && m.parameter_count == 0) return ServiceKind::ObjectGetType;
        }
        if (owner == "System.Type") {
            if (m.name == "GetTypeFromHandle" && m.parameter_count == 1) return ServiceKind::TypeFromHandle;
            if (m.name == "get_IsValueType" && m.parameter_count == 0) return ServiceKind::TypeIsValueType;
            if (m.name == "op_Inequality" && m.parameter_count == 2) return ServiceKind::TypeInequality;
        }
        return ServiceKind::None;
    };

    const auto classify_local = [&](const metadata::TypeNode& raw, VK& vk, uint8_t& elem, bool& wr) {
        const auto& n = strip_modifiers(raw);
        elem = 0;
        wr = false;
        switch (n.kind) {
        case Element::Boolean: case Element::Char: case Element::I1: case Element::U1:
        case Element::I2: case Element::U2: case Element::I4: case Element::U4:
            vk = VK::I32;
            return;
        case Element::I8: case Element::U8:
            vk = VK::I64;
            return;
        case Element::NativeInt: case Element::NativeUInt:
            vk = VK::NInt;
            return;
        case Element::Pointer: case Element::ByRef:
            vk = VK::Ptr;
            return;
        case Element::String: case Element::Object: case Element::Class: case Element::SzArray:
            vk = VK::Obj;
            return;
        case Element::ValueType:
            if (n.type_token == type_runtime_handle || n.type_token == type_type_handle ||
                n.type_token == type_field_handle || n.type_token == type_sb_handler) {
                vk = VK::Obj;
            } else {
                vk = VK::I32;
            }
            return;
        case Element::GenericInst: {
            require(!n.children.empty(), "invalid generic local");
            const auto head = n.children.front().type_token;
            if (head == type_ro_span || head == type_span) {
                vk = VK::Span;
                wr = head == type_span;
                bool inherit = false;
                elem = n.children.size() == 2 ? span_element_size(n.children[1], inherit) : 0;
                return;
            }
            const auto it = token_names.find(head);
            require(it != token_names.end() && is_simd_type_name(it->second),
                    "unsupported generic local in utf32 encoding IL");
            vk = VK::Obj;
            return;
        }
        default:
            require(false, "unsupported local type in utf32 encoding IL");
        }
    };

    const metadata::UserStringHeap user_strings(core.pe);
    for (size_t qi = 0; qi < queue.size(); ++qi) {
        const auto tok = queue[qi];
        require(queue.size() <= 1024, "utf32 encoding closure size limit");
        const auto& m = core.image.methods.at((tok & mask) - 1);
        const auto owner_td = core.owners.at(tok);
        const auto& owner_name = token_names.at(owner_td);
        require(allowed_managed_owner(owner_name), "disallowed utf32 encoding IL owner");
        if (owner_name == "System.SR") {
            require(m.name.rfind("get_", 0) == 0 && sig_equals(core, m, {0, 0, 0x0e}),
                    "invalid SR getter in utf32 encoding IL");
        }
        require(m.rva && m.il_size, "missing utf32 encoding method body");

        Body body{};
        body.function.method = &m;
        body.function.origin = &core.image;
        body.function.owner = owner_td;
        decode(core, body.function);
        require(!body.function.code.empty(), "empty utf32 encoding method body");
        require(body.function.handlers.empty(), "unexpected exception handler in utf32 encoding IL");
        bytes += m.il_size;
        body.owner_type = owner_td;
        body.is_instance = (m.calling_convention & 0x20u) != 0;
        body.total_args = m.parameter_count + (body.is_instance ? 1u : 0u);
        body.is_create_string = owner_td == type_string && m.name == "CreateStringFromEncoding";
        body.is_string_concat = owner_td == type_string && m.name == "Concat";

        const auto scope = reader.method_scope(tok);
        const auto sig_tree = reader.read(tok, scope);
        require(!sig_tree.signature.children.empty(), "empty utf32 encoding method signature");
        body.returns_value = sig_tree.signature.children.front().kind != Element::Void;

        if (m.local_signature) {
            require((m.local_signature >> 24) == 0x11u, "invalid local signature token");
            const auto blob = t.blob(t.get(17, m.local_signature & mask, 0));
            const metadata::SignatureContext sctx{t.count(2), t.count(1), scope.type_arity, scope.method_arity};
            const auto locals = metadata::decode_local_signature_tree(
                core.image.bytes.data() + blob.offset, blob.size, blob.offset, sctx);
            body.local_count = static_cast<uint32_t>(locals.size());
            body.local_kinds.resize(locals.size());
            body.local_elem_sizes.resize(locals.size());
            body.local_span_writable.resize(locals.size());
            for (size_t li = 0; li < locals.size(); ++li) {
                VK vk = VK::Void;
                uint8_t es = 0;
                bool wr = false;
                classify_local(locals[li], vk, es, wr);
                body.local_kinds[li] = vk;
                body.local_elem_sizes[li] = es;
                body.local_span_writable[li] = wr;
            }
        }

        const auto& code = body.function.code;
        body.steps.resize(code.size());
        for (size_t pc = 0; pc < code.size(); ++pc) {
            const auto& ins = code[pc];
            auto& step = body.steps[pc];
            const auto op = ins.op;
            require(allowed_opcode(op), "unsupported opcode in utf32 encoding IL");
            require(!ins.tail, "unexpected tail call in utf32 encoding IL");

            if (op == 0x02 || op == 0x03 || op == 0x04 || op == 0x05 ||
                op == 0x0e || op == 0x0f || op == 0x10 ||
                op == 0xfe09 || op == 0xfe0a || op == 0xfe0b) {
                require(ins.operand < body.total_args, "invalid argument index in utf32 encoding IL");
            } else if (op == 0x06 || op == 0x07 || op == 0x08 || op == 0x09 ||
                       op == 0x0a || op == 0x0b || op == 0x0c || op == 0x0d ||
                       op == 0x11 || op == 0x12 || op == 0x13 ||
                       op == 0xfe0c || op == 0xfe0d || op == 0xfe0e) {
                require(ins.operand < body.local_count, "invalid local index in utf32 encoding IL");
            } else if (op >= 0x2b && op <= 0x44) {
                require(ins.target < code.size(), "invalid branch target in utf32 encoding IL");
            } else if (op == 0x45) {
                for (const auto target : ins.targets)
                    require(target < code.size(), "invalid switch target in utf32 encoding IL");
            } else if (op == 0x72) {
                step.literal = user_strings.read_with_control_flags(ins.operand, m.il_offset + ins.il, 4096);
            } else if (op == 0x7b || op == 0x7c || op == 0x7d || op == 0x7e || op == 0x7f) {
                const auto tbl = ins.operand >> 24;
                if (tbl == 0x04u) {
                    const auto fi = field_map.find(ins.operand);
                    if (fi != field_map.end()) {
                        step.field = fi->second;
                    } else if (op == 0x7f && owner_name == "System.Numerics.BitOperations" &&
                               m.name == "get_TrailingZeroCountDeBruijn") {
                        step.rva_index = static_cast<uint32_t>(rva_blobs.size());
                        rva_blobs.push_back(metadata::read_core_byte_data(core.pe, t, ins.operand, 32));
                        step.field = FieldKind::RvaBytes;
                    } else if (op == 0x7f && owner_td == type_utf32 && m.name == "get_Preamble") {
                        step.rva_index = static_cast<uint32_t>(rva_blobs.size());
                        rva_blobs.push_back(metadata::read_core_byte_data(core.pe, t, ins.operand, 4));
                        step.field = FieldKind::RvaBytes;
                    } else {
                        require(false, "unsupported field in utf32 encoding IL");
                    }
                } else if (tbl == 0x0au) {
                    const auto rid = ins.operand & mask;
                    const auto parent = t.get(10, rid, 0);
                    require((parent & 7u) == 4u, "unsupported field MemberRef parent in utf32 encoding IL");
                    const auto spec = metadata::read_type_spec(core.pe, t, 0x1b000000u | (parent >> 3), scope);
                    const auto& sn = strip_modifiers(spec.type);
                    require(sn.kind == Element::GenericInst && !sn.children.empty(),
                            "invalid field MemberRef TypeSpec");
                    const auto head = sn.children.front().type_token;
                    const auto fname = t.string(t.get(10, rid, 1));
                    if (head == type_ro_span || head == type_span) {
                        if (fname == "_reference") step.field = FieldKind::SpanRef;
                        else if (fname == "_length") step.field = FieldKind::SpanLen;
                        else require(false, "unsupported Span field in utf32 encoding IL");
                    } else if (head == type_empty_arr && fname == "Value" && op == 0x7e) {
                        step.field = FieldKind::EmptyArrayValue;
                    } else {
                        require(false, "unsupported generic field in utf32 encoding IL");
                    }
                } else {
                    require(false, "invalid field token in utf32 encoding IL");
                }
            } else if (op == 0x71 || op == 0x74 || op == 0x75 || op == 0x81 || op == 0x8c ||
                       op == 0x8d || op == 0x8f || op == 0xa5 || op == 0xd0 || op == 0xfe15 || op == 0xfe1c) {
                const auto tbl = ins.operand >> 24;
                step.type_token = ins.operand;
                if (tbl == 0x04u && op == 0xd0 && owner_td == type_enc_table) {
                    if (m.name == "get_EncodingNameIndices") {
                        step.rva_index = static_cast<uint32_t>(rva_blobs.size());
                        rva_blobs.push_back(read_core_typed_rva(core, ins.operand, type_valuetype, 4));
                        step.type_op = TypeOpKind::FieldRvaToken;
                    } else if (m.name == "get_CodePagesByName") {
                        step.rva_index = static_cast<uint32_t>(rva_blobs.size());
                        rva_blobs.push_back(read_core_typed_rva(core, ins.operand, type_valuetype, 2));
                        step.type_op = TypeOpKind::FieldRvaToken;
                    } else {
                        require(false, "unsupported EncodingTable RVA field in utf32 encoding IL");
                    }
                } else if (tbl == 0x02u) {
                    if (ins.operand == type_byte) step.type_op = TypeOpKind::Byte;
                    else if (ins.operand == type_char) step.type_op = TypeOpKind::Char;
                    else if (ins.operand == type_int32) step.type_op = TypeOpKind::Int32;
                    else if (ins.operand == type_uint16) step.type_op = TypeOpKind::UInt16;
                    else if (ins.operand == type_string) step.type_op = TypeOpKind::String;
                    else if (ins.operand == type_utf32) step.type_op = TypeOpKind::Utf32Encoding;
                    else if (ins.operand == type_utf32_decoder) step.type_op = TypeOpKind::Utf32Decoder;
                    else if (ins.operand == type_enc_repl_fb) step.type_op = TypeOpKind::EncReplFallback;
                    else if (ins.operand == type_dec_repl_fb) step.type_op = TypeOpKind::DecReplFallback;
                    else if (ins.operand == type_enc_exc_fb) step.type_op = TypeOpKind::EncExcFallback;
                    else if (ins.operand == type_dec_exc_fb) step.type_op = TypeOpKind::DecExcFallback;
                    else require(false, "unsupported type token in utf32 encoding IL");
                } else if (tbl == 0x1bu) {
                    const auto spec = metadata::read_type_spec(core.pe, t, ins.operand, scope);
                    const auto& sn = strip_modifiers(spec.type);
                    if (sn.kind == Element::Var || sn.kind == Element::MethodVar) {
                        require(sn.variable == 0, "unsupported generic type variable in utf32 encoding IL");
                        step.type_op = TypeOpKind::GenericElem;
                    } else if (sn.kind == Element::GenericInst && sn.children.size() == 2 &&
                               (sn.children[0].type_token == type_span ||
                                sn.children[0].type_token == type_ro_span)) {
                        const bool wr = sn.children[0].type_token == type_span;
                        bool inherit = false;
                        const auto es = span_element_size(sn.children[1], inherit);
                        if (inherit || es == 1) step.type_op = wr ? TypeOpKind::SpanByte : TypeOpKind::RoSpanByte;
                        else if (es == 2) step.type_op = wr ? TypeOpKind::SpanChar : TypeOpKind::RoSpanChar;
                        else if (es == 4 && !wr) step.type_op = TypeOpKind::RoSpanInt;
                        else require(false, "unsupported Span type op in utf32 encoding IL");
                    } else if (sn.kind == Element::GenericInst && !sn.children.empty() &&
                               token_names.count(sn.children[0].type_token) &&
                               is_simd_type_name(token_names.at(sn.children[0].type_token))) {
                        step.type_op = TypeOpKind::DeadType;
                    } else if (sn.kind == Element::SzArray && !sn.children.empty() &&
                               sn.children[0].kind == Element::Var && sn.children[0].variable == 0) {
                        step.type_op = TypeOpKind::DeadType;
                    } else {
                        require(false, "unsupported TypeSpec op in utf32 encoding IL");
                    }
                } else {
                    require(false, "invalid type token table in utf32 encoding IL");
                }
            } else if (op == 0x28 || op == 0x6f || op == 0x73) {
                const auto tbl = ins.operand >> 24;
                step.call.constructor = op == 0x73;
                step.call.virtual_dispatch = op == 0x6f;
                if (ins.constraint) {
                    require(tbl == 0x0au && owner_name == "System.ArgumentOutOfRangeException",
                            "unexpected constrained call in utf32 encoding IL");
                    const auto rid = ins.operand & mask;
                    const auto parent = t.get(10, rid, 0);
                    require((parent & 7u) == 4u, "invalid constrained MemberRef parent");
                    const auto spec = metadata::read_type_spec(core.pe, t, 0x1b000000u | (parent >> 3), scope);
                    const auto& sn = strip_modifiers(spec.type);
                    const auto mname = t.string(t.get(10, rid, 1));
                    require(sn.kind == Element::GenericInst && sn.children.size() == 2 &&
                            sn.children[1].kind == Element::MethodVar && sn.children[1].variable == 0,
                            "invalid constrained interface shape");
                    metadata::TypeNode i4;
                    i4.kind = Element::I4;
                    auto closed = metadata::close_method_spec(core.pe, t, ins.operand, {}, {i4});
                    if (sn.children[0].type_token == type_inumber && mname == "IsNegative" && op == 0x28) {
                        require(closed.method_token == inum_is_neg, "wrong INumberBase.IsNegative slot");
                        closed.target_mvid = core.image.mvid;
                        closed.target_assembly = core.image.assembly_identity;
                        const auto target = static_interface_target(core, closed, Element::I4);
                        require(target.image == &core.image && target.method->token == int_is_neg,
                                "wrong Int32.IsNegative target");
                        step.call.method_token = int_is_neg;
                        step.call.virtual_dispatch = false;
                        enqueue(int_is_neg);
                    } else if (sn.children[0].type_token == type_icomparable && mname == "CompareTo" && op == 0x6f) {
                        require(closed.method_token == icomp_compare, "wrong IComparable.CompareTo slot");
                        step.call.method_token = int_compare;
                        step.call.virtual_dispatch = false;
                        enqueue(int_compare);
                    } else {
                        require(false, "unsupported constrained utf32 encoding call");
                    }
                } else if (tbl == 0x06u) {
                    const auto target_tok = ins.operand;
                    const auto& cm = core.image.methods.at((target_tok & mask) - 1);
                    const auto cowner = core.owners.at(target_tok);
                    step.call.method_token = target_tok;
                    // Only the null EncoderNLS/DecoderNLS overloads are reachable from Encoding.
                    // The pending encoder-buffer error path calls GetType().ToString().
                    const bool stateful_error = owner_td == type_utf32 && m.name == "GetByteCount" &&
                        op == 0x6f && cowner == type_object && cm.name == "ToString" &&
                        sig_equals(core, cm, {0x20, 0, 0x0e});
                    const auto svc = stateful_error ? ServiceKind::DeadBranch :
                                     classify_service(target_tok, cowner, cm);
                    if (svc != ServiceKind::None) {
                        step.call.service = svc;
                        service_methods.emplace(target_tok, &cm);
                    } else if (op == 0x6f && ((cowner == type_type && cm.name == "get_TypeHandle") ||
                               (cowner == type_encoding && vtable.count({RuntimeClass::Utf32Encoding, target_tok})))) {
                        // Keep the declared slot for its call signature. Virtual dispatch
                        // always selects the override on this graph's UTF32Encoding receiver.
                        service_methods.emplace(target_tok, &cm);
                        enqueue_virtuals(target_tok);
                    } else {
                        enqueue(target_tok);
                        if (op == 0x6f) enqueue_virtuals(target_tok);
                    }
                } else if (tbl == 0x0au) {
                    const auto rid = ins.operand & mask;
                    const auto parent = t.get(10, rid, 0);
                    require((parent & 7u) == 4u, "unsupported MemberRef call parent in utf32 encoding IL");
                    const auto spec = metadata::read_type_spec(core.pe, t, 0x1b000000u | (parent >> 3), scope);
                    const auto& sn = strip_modifiers(spec.type);
                    require(sn.kind == Element::GenericInst && !sn.children.empty(),
                            "invalid MemberRef TypeSpec call");
                    const auto head = sn.children.front().type_token;
                    const auto& head_name = token_names.at(head);
                    if (is_simd_type_name(head_name)) {
                        step.call.service = ServiceKind::DeadBranch;
                    } else if (head == type_ro_span || head == type_span) {
                        require(sn.children.size() == 2, "invalid Span generic args");
                        bool inherit = false;
                        const auto es = span_element_size(sn.children[1], inherit);
                        require(es == 1 || es == 2 || es == 4 || inherit,
                                "unsupported Span element in utf32 encoding IL");
                        const auto mname = t.string(t.get(10, rid, 1));
                        const auto msig = t.blob(t.get(10, rid, 2));
                        const std::vector<uint8_t> sig_bytes(
                            core.image.bytes.data() + msig.offset,
                            core.image.bytes.data() + msig.offset + msig.size);
                        const auto target_tok = find_method(head, mname, sig_bytes);
                        step.call.method_token = target_tok;
                        step.call.elem_size = es;
                        step.call.copy_elem_from_caller = inherit;
                        step.call.span_writable = head == type_span;
                        step.call.virtual_dispatch = false;
                        enqueue(target_tok);
                    } else {
                        require(false, "unsupported generic MemberRef call in utf32 encoding IL");
                    }
                } else if (tbl == 0x2bu) {
                    const auto mspec = metadata::read_method_spec(core.pe, t, ins.operand, scope);
                    require((mspec.method_token >> 24) == 0x06u, "non-MethodDef MethodSpec in utf32 encoding IL");
                    const auto base_tok = mspec.method_token;
                    const auto& bm = core.image.methods.at((base_tok & mask) - 1);
                    const auto bowner_td = core.owners.at(base_tok);
                    const auto& bowner = token_names.at(bowner_td);
                    step.call.method_token = base_tok;
                    step.call.virtual_dispatch = false;
                    if (is_simd_type_name(bowner) ||
                        (bowner == "System.Runtime.CompilerServices.Unsafe" && bm.name == "SkipInit")) {
                        step.call.service = ServiceKind::DeadBranch;
                        service_methods.emplace(base_tok, &bm);
                    } else if (bowner == "System.SpanHelpers" && bm.name == "SequenceEqual" &&
                               mspec.arguments.size() == 1) {
                        step.call.service = ServiceKind::DeadBranch;
                        service_methods.emplace(base_tok, &bm);
                    } else if (bowner_td == type_sb_handler && bm.name == "AppendFormatted" &&
                               mspec.arguments.size() == 1) {
                        const auto& a0 = strip_modifiers(mspec.arguments[0]);
                        require(a0.kind == Element::U1 && sig_equals(core, bm, {0x30, 1, 2, 1, 0x1e, 0, 0x0e}),
                                "unsupported SbHandler AppendFormatted signature");
                        step.call.service = ServiceKind::SbHandlerAppendFormattedByte;
                        service_methods.emplace(base_tok, &bm);
                    } else if (bowner == "System.MemoryExtensions" && bm.name == "SequenceEqual" &&
                               mspec.arguments.size() == 1) {
                        bool inh = false;
                        const auto es = span_element_size(mspec.arguments[0], inh);
                        require(es == 2, "unsupported MemoryExtensions.SequenceEqual element");
                        step.call.elem_size = es;
                        enqueue(base_tok);
                    } else if (bowner == "System.Runtime.CompilerServices.Unsafe") {
                        service_methods.emplace(base_tok, &bm);
                        const auto& a0 = strip_modifiers(mspec.arguments.at(0));
                        const bool simd_arg = a0.kind == Element::GenericInst && !a0.children.empty() &&
                                              token_names.count(a0.children[0].type_token) &&
                                              is_simd_type_name(token_names.at(a0.children[0].type_token));
                        if (simd_arg && (bm.name == "Read" || bm.name == "ReadUnaligned" ||
                                         bm.name == "WriteUnaligned")) {
                            step.call.service = ServiceKind::DeadBranch;
                        } else if (bm.name == "ReadUnaligned" && mspec.arguments.size() == 1) {
                            const bool ptr_f = sig_equals(core, bm, {0x10, 1, 1, 0x1e, 0, 0x0f, 1});
                            const bool ref_f = sig_equals(core, bm, {0x10, 1, 1, 0x1e, 0, 0x10, 5});
                            require(ptr_f || ref_f, "invalid ReadUnaligned signature");
                            step.call.service = ServiceKind::UnsafeReadUnaligned;
                            if (a0.kind == Element::U2 || a0.kind == Element::Char) step.call.elem_size = 2;
                            else if (a0.kind == Element::U4 || a0.kind == Element::I4) step.call.elem_size = 4;
                            else if (a0.kind == Element::U8 || a0.kind == Element::I8) step.call.elem_size = 8;
                            else if (a0.kind == Element::NativeUInt || a0.kind == Element::NativeInt)
                                step.call.elem_size = 9;
                            else require(false, "unsupported ReadUnaligned width");
                        } else if (bm.name == "WriteUnaligned" && mspec.arguments.size() == 1) {
                            const bool ptr_form = sig_equals(core, bm, {0x10, 1, 2, 1, 0x0f, 1, 0x1e, 0});
                            const bool ref_form = sig_equals(core, bm, {0x10, 1, 2, 1, 0x10, 5, 0x1e, 0});
                            require(ptr_form || ref_form, "invalid WriteUnaligned signature");
                            step.call.service = ptr_form ? ServiceKind::UnsafeWriteUnalignedPtr
                                                         : ServiceKind::UnsafeWriteUnalignedRef;
                            if (a0.kind == Element::U2) step.call.elem_size = 2;
                            else if (a0.kind == Element::U4) step.call.elem_size = 4;
                            else if (a0.kind == Element::U8) step.call.elem_size = 8;
                            else require(false, "unsupported WriteUnaligned width");
                        } else if (bm.name == "AsPointer" && mspec.arguments.size() == 1) {
                            require(sig_equals(core, bm, {0x10, 1, 1, 0x0f, 1, 0x10, 0x1e, 0}),
                                    "invalid AsPointer signature");
                            bool inh = false;
                            const auto es = span_element_size(a0, inh);
                            require(es == 1 || es == 2 || es == 4, "unsupported AsPointer element");
                            step.call.service = ServiceKind::UnsafeAsPointer;
                            step.call.elem_size = es;
                        } else if (bm.name == "AreSame" && mspec.arguments.size() == 1) {
                            require(sig_equals(core, bm, {0x10, 1, 2, 2, 0x10, 0x1e, 0, 0x10, 0x1e, 0}),
                                    "invalid AreSame signature");
                            bool inh = false;
                            const auto es = span_element_size(a0, inh);
                            require(es == 1 || es == 2 || es == 4 || inh, "unsupported AreSame element");
                            step.call.service = ServiceKind::UnsafeAreSame;
                        } else if (bm.name == "ByteOffset" && mspec.arguments.size() == 1) {
                            require(sig_equals(core, bm, {0x10, 1, 2, 0x18, 0x10, 0x1e, 0, 0x10, 0x1e, 0}),
                                    "invalid ByteOffset signature");
                            bool inh = false;
                            const auto es = span_element_size(a0, inh);
                            require(es == 1 || es == 2 || es == 4, "unsupported ByteOffset element");
                            step.call.service = ServiceKind::UnsafeByteOffset;
                            step.call.elem_size = es;
                        } else if (bm.name == "Add" && mspec.arguments.size() == 1) {
                            const bool nu = sig_equals(core, bm, {0x10, 1, 2, 0x10, 0x1e, 0, 0x10, 0x1e, 0, 0x19}) ||
                                            sig_equals(core, bm, {0x10, 1, 2, 0x10, 0x1e, 0, 0x10, 0x1e, 0, 0x18});
                            const bool i4 = sig_equals(core, bm, {0x10, 1, 2, 0x10, 0x1e, 0, 0x10, 0x1e, 0, 8});
                            require(nu || i4, "invalid Unsafe.Add signature");
                            bool inh = false;
                            const auto es = span_element_size(a0, inh);
                            require(es == 1 || es == 2 || es == 4 || inh, "unsupported Unsafe.Add element");
                            step.call.service = nu ? ServiceKind::UnsafeAddNuint : ServiceKind::UnsafeAddInt;
                            step.call.elem_size = es;
                            step.call.copy_elem_from_caller = inh;
                        } else if (bm.name == "AddByteOffset" && mspec.arguments.size() == 1) {
                            require(sig_equals(core, bm, {0x10, 1, 2, 0x10, 0x1e, 0, 0x10, 0x1e, 0, 0x18}) ||
                                    sig_equals(core, bm, {0x10, 1, 2, 0x10, 0x1e, 0, 0x10, 0x1e, 0, 0x19}),
                                    "invalid Unsafe.AddByteOffset signature");
                            bool inh = false;
                            const auto es = span_element_size(a0, inh);
                            require(es == 1 || es == 2 || es == 4 || inh, "unsupported AddByteOffset element");
                            step.call.service = ServiceKind::UnsafeAddByteOffset;
                            step.call.elem_size = es;
                        } else if (bm.name == "As" && mspec.arguments.size() == 2) {
                            require(sig_equals(core, bm, {0x10, 2, 1, 0x10, 0x1e, 1, 0x10, 0x1e, 0}),
                                    "invalid Unsafe.As signature");
                            const auto& a1 = strip_modifiers(mspec.arguments[1]);
                            require(a1.kind == Element::U1, "unsupported Unsafe.As target");
                            step.call.service = ServiceKind::UnsafeAs;
                        } else if (bm.name == "AsRef" && mspec.arguments.size() == 1) {
                            const bool pf = sig_equals(core, bm, {0x10, 1, 1, 0x10, 0x1e, 0, 0x0f, 1});
                            const bool rf = !pf && bm.parameter_count == 1;
                            require(pf || rf, "invalid Unsafe.AsRef signature");
                            step.call.service = pf ? ServiceKind::UnsafeAsRefPtr : ServiceKind::UnsafeAsRefIn;
                        } else {
                            require(false, "unsupported Unsafe MethodSpec in utf32 encoding IL");
                        }
                    } else if (bowner == "System.Runtime.InteropServices.MemoryMarshal") {
                        require(mspec.arguments.size() == 1, "invalid MemoryMarshal arity");
                        bool inh = false;
                        const auto es = span_element_size(mspec.arguments[0], inh);
                        require(es == 1 || es == 2 || es == 4 || inh, "unsupported MemoryMarshal element");
                        if (bm.name == "GetArrayDataReference") {
                            step.call.service = ServiceKind::MarshalArrayDataRef;
                            step.call.elem_size = es;
                            step.call.copy_elem_from_caller = inh;
                            service_methods.emplace(base_tok, &bm);
                        } else if (bm.name == "GetReference" || bm.name == "GetNonNullPinnableReference") {
                            step.call.elem_size = es;
                            step.call.copy_elem_from_caller = inh;
                            enqueue(base_tok);
                        } else {
                            require(false, "unsupported MemoryMarshal MethodSpec");
                        }
                    } else if (bowner == "System.Runtime.CompilerServices.RuntimeHelpers") {
                        require(mspec.arguments.size() == 1, "invalid RuntimeHelpers arity");
                        bool inh = false;
                        const auto es = span_element_size(mspec.arguments[0], inh);
                        require(es == 1 || es == 2 || es == 4 || inh, "unsupported RuntimeHelpers element");
                        if (bm.name == "IsReferenceOrContainsReferences") {
                            step.call.service = ServiceKind::RuntimeHelpersIsRef;
                            service_methods.emplace(base_tok, &bm);
                        } else if (bm.name == "IsBitwiseEquatable") {
                            step.call.service = ServiceKind::RuntimeHelpersIsBitwise;
                            service_methods.emplace(base_tok, &bm);
                        } else if (bm.name == "CreateSpan") {
                            require(es == 2 || es == 4, "unsupported RuntimeHelpers.CreateSpan element");
                            step.call.service = ServiceKind::RuntimeHelpersCreateSpan;
                            step.call.elem_size = es;
                            service_methods.emplace(base_tok, &bm);
                        } else {
                            require(false, "unsupported RuntimeHelpers MethodSpec");
                        }
                    } else if (bowner == "System.Buffer" && bm.name == "Memmove" && mspec.arguments.size() == 1) {
                        bool inh = false;
                        const auto es = span_element_size(mspec.arguments[0], inh);
                        require(es == 1 || es == 2 || es == 4 || inh, "unsupported Buffer.Memmove element");
                        step.call.elem_size = es;
                        step.call.copy_elem_from_caller = inh;
                        enqueue(base_tok);
                    } else if (bowner == "System.Array" && bm.name == "Empty" && mspec.arguments.size() == 1) {
                        bool inh = false;
                        const auto es = span_element_size(mspec.arguments[0], inh);
                        require(es == 1 || es == 2 || inh, "unsupported Array.Empty element");
                        step.call.elem_size = es;
                        step.call.copy_elem_from_caller = inh;
                        enqueue(base_tok);
                    } else if (bowner == "System.ArgumentOutOfRangeException" &&
                               (bm.name == "ThrowIfNegative" || bm.name == "ThrowIfGreaterThan" ||
                                bm.name == "ThrowNegative" || bm.name == "ThrowGreater") &&
                               mspec.arguments.size() == 1) {
                        const auto& a0 = strip_modifiers(mspec.arguments[0]);
                        require(a0.kind == Element::I4 || (a0.kind == Element::MethodVar && a0.variable == 0),
                                "unsupported ArgumentOutOfRangeException type argument");
                        metadata::TypeNode i4;
                        i4.kind = Element::I4;
                        metadata::validate_generic_method_constraints(core.pe, t, base_tok, {}, {i4});
                        enqueue(base_tok);
                    } else if (bowner == "System.Runtime.CompilerServices.TypeHandle" &&
                               bm.name == "TypeHandleOf" && mspec.arguments.size() == 1) {
                        const auto& a0 = strip_modifiers(mspec.arguments[0]);
                        require(a0.kind == Element::String, "unsupported TypeHandleOf type argument");
                        enqueue(base_tok);
                    } else {
                        require(false, "unsupported MethodSpec in utf32 encoding IL");
                    }
                } else {
                    require(false, "unsupported call token table in utf32 encoding IL");
                }
            }
        }
        bodies.emplace(tok, std::move(body));
    }
}
