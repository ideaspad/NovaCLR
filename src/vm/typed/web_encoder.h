#ifndef NOVACLR_VM_TYPED_WEB_ENCODER_H
#define NOVACLR_VM_TYPED_WEB_ENCODER_H

#include "vm/typed/rune.h"

#include <bitset>

namespace novaclr::vm::typed::web_encoder {

enum Family : uint32_t { Base, Html, JavaScript, Url, Settings };
constexpr std::string_view names[] = {
    "TextEncoder", "HtmlEncoder", "JavaScriptEncoder", "UrlEncoder", "TextEncoderSettings"
};

inline Type identity(const Module& module, uint32_t row) {
    for (uint32_t i = 0; i <= Settings; ++i) {
        if (assembly_type_ref(module, row, names[i], "System.Text.Encodings.Web", unicode_range_identity))
            return {Kind::WebEncoder, i};
    }
    return {};
}

inline bool unicode_range(const Module& module, uint32_t token) {
    return (token >> 24) == 1 && assembly_type_ref(module, token & 0xffffffu,
        "UnicodeRange", "System.Text.Unicode", unicode_range_identity);
}

enum class Op : uint32_t {
    Construct, Default, Relaxed, Create, Allow, Forbid, Clear, Points, Maximum, WillEncode,
    Encode, EncodeUtf8, FindUtf8, EmptyRanges
};

// A zero-argument params call lowers to Array.Empty<UnicodeRange>().
inline bool empty_ranges(const Module& module, uint32_t element, uint32_t token, Call& result) {
    if (!unicode_range(module, element)) return false;
    const auto row = token & 0xffffffu;
    const auto& tables = module.tables;
    if ((token >> 24) != 10 || !row || row > tables.count(10)) return false;
    const auto owner = tables.get(10, row, 0);
    if ((owner & 7u) != 1 || !runtime_type(module, owner >> 3, "Array") ||
        tables.string(tables.get(10, row, 1)) != "Empty" ||
        !Shape(module, tables.blob(tables.get(10, row, 2))).end({0x10, 1, 0, 0x1d, 0x1e, 0}))
        return false;
    result = {{{Kind::UnicodeRangeArray}, {}, false}, {}, token, Builtin::WebCodec,
              static_cast<uint32_t>(Op::EmptyRanges)};
    return true;
}

inline bool argument(Shape& shape, char key, Type& result) {
    switch (key) {
    case 'V': result = {}; return shape.take({1});
    case 'B': result = {Kind::I32}; return shape.take({2});
    case 'C': result = {Kind::I32}; return shape.take({3});
    case 'I': result = {Kind::I32}; return shape.take({8});
    case 'T': result = {Kind::String}; return shape.take({14});
    case 'A': result = {Kind::CharArray}; return shape.take({29, 3});
    case '&': result = {Kind::ByRef}; return shape.take({16, 8});
    case 'W':
        result = {Kind::IoRecord, 9};
        return shape.take({18}) && shape.runtime("TextWriter", "System.IO");
    case 'P':
        result = {Kind::I32};
        return shape.take({17}) && shape.runtime("OperationStatus", "System.Buffers");
    case 'F':
        result = {Kind::IntEnumerable};
        return shape.take({21, 18}) && shape.runtime("IEnumerable`1", "System.Collections.Generic") &&
               shape.take({1, 8});
    case 'X': case 'Y': case 'x': case 'y': {
        const bool text = key == 'X' || key == 'Y';
        const bool input = key == 'X' || key == 'x';
        result = text ? Type{input ? Kind::ReadOnlyCharSpan : Kind::CharSpan} :
                        Type{input ? Kind::ReadOnlyByteSpan : Kind::ByteSpan};
        return shape.take({21, 17}) && shape.runtime(input ? "ReadOnlySpan`1" : "Span`1") &&
               shape.take({1, static_cast<uint8_t>(text ? 3 : 5)});
    }
    case 'R': case 'L': {
        uint32_t token;
        result = {key == 'R' ? Kind::UnicodeRange : Kind::UnicodeRangeArray};
        if (key == 'L' && !shape.take({29})) return false;
        return shape.take({18}) && shape.type_ref(token) && unicode_range(shape.module(), token);
    }
    default: break;
    }
    constexpr std::string_view kinds = "EHJUS";
    const auto index = kinds.find(key);
    if (index == kinds.npos) return false;
    uint32_t token;
    result = {Kind::WebEncoder, static_cast<uint32_t>(index)};
    return shape.take({18}) && shape.type_ref(token) &&
           identity(shape.module(), token & 0xffffffu) == result;
}

inline bool bind(const BindingRequest& request, Call& result) {
    if (request.instantiated || request.method_arity || (request.parent & 7u) != 1) return false;
    const auto type = identity(request.module, request.parent >> 3);
    if (type.kind != Kind::WebEncoder) return false;
    const auto name = request.name;
    const bool instance = type.token == Base || type.token == Settings;
    const auto accept = [&](Op op, std::string_view code) {
        auto shape = request.shape;
        Signature sig{{}, {}, instance};
        if (!shape.take({static_cast<uint8_t>(instance ? 32 : 0), static_cast<uint8_t>(code.size() - 1)}) ||
            !argument(shape, code.front(), sig.result)) return false;
        for (const auto key : code.substr(1)) {
            Type param;
            if (!argument(shape, key, param)) return false;
            sig.parameters.push_back(param);
        }
        if (!shape.end()) return false;
        result = {std::move(sig), instance ? type : Type{}, request.token, Builtin::WebCodec,
                  static_cast<uint32_t>(op)};
        return true;
    };
    if (!instance) {
        if (name == "get_Default") return accept(Op::Default, type.token == Html ? "H" :
                                                  type.token == Url ? "U" : "J");
        if (name == "get_UnsafeRelaxedJsonEscaping" && type.token == JavaScript)
            return accept(Op::Relaxed, "J");
        if (name != "Create") return false;
        if (type.token == Html) return accept(Op::Create, "HS") || accept(Op::Create, "HL");
        if (type.token == Url) return accept(Op::Create, "US") || accept(Op::Create, "UL");
        return accept(Op::Create, "JS") || accept(Op::Create, "JL");
    }
    if (type.token == Settings) {
        if (name == ".ctor")
            return accept(Op::Construct, "V") || accept(Op::Construct, "VS") || accept(Op::Construct, "VL");
        if (name == "Clear") return accept(Op::Clear, "V");
        if (name == "GetAllowedCodePoints") return accept(Op::Points, "F");
        if (name == "AllowCodePoints") return accept(Op::Allow, "VF");
        const bool allow = name.substr(0, 5) == "Allow";
        if (!allow && name.substr(0, 6) != "Forbid") return false;
        const auto suffix = name.substr(allow ? 5 : 6);
        const auto op = allow ? Op::Allow : Op::Forbid;
        if (suffix == "Character") return accept(op, "VC");
        if (suffix == "Characters") return accept(op, "VA");
        if (suffix == "Range") return accept(op, "VR");
        if (suffix == "Ranges") return accept(op, "VL");
        return false;
    }
    if (name == "get_MaxOutputCharactersPerInputCharacter") return accept(Op::Maximum, "I");
    if (name == "WillEncode") return accept(Op::WillEncode, "BI");
    if (name == "FindFirstCharacterToEncodeUtf8") return accept(Op::FindUtf8, "Ix");
    if (name == "EncodeUtf8") return accept(Op::EncodeUtf8, "Pxy&&B");
    if (name == "Encode")
        return accept(Op::Encode, "TT") || accept(Op::Encode, "VWT") ||
               accept(Op::Encode, "VWAII") || accept(Op::Encode, "VWTII") ||
               accept(Op::Encode, "PXY&&B");
    return false;
}


struct Policy {
    uint32_t family;
    bool relaxed;
    std::bitset<65536> allowed;

    bool escapes(uint32_t scalar) const {
        if (scalar >= allowed.size() || !allowed[scalar]) return true;
        if (scalar >= 128) {
            // Global block list: separators, controls, private-use and unassigned code points.
            // U+0020 is handled separately below. BOM is disallowed even though it is Cf.
            const auto category = char_value(CharOp::GetUnicodeCategory, static_cast<int32_t>(scalar));
            return (category >= 11 && category <= 14) || category == 16 || category == 17 ||
                   category == 29 || scalar == 0xfeff || (family == Url && scalar >= 0xfff9);
        }
        if (scalar < 32 || scalar == 127) return true;
        if (family == Url) {
            return !(scalar >= '0' && scalar <= '9') && !(scalar >= 'a' && scalar <= 'z') &&
                   !(scalar >= 'A' && scalar <= 'Z') &&
                   std::string_view("!$()*,-.;@_~").find(static_cast<char>(scalar)) == std::string_view::npos;
        }
        if (scalar == '"') return true;
        if (family == JavaScript && (scalar == '\\' || (!relaxed && scalar == 96))) return true;
        return !relaxed && std::string_view("&'+<>").find(static_cast<char>(scalar)) != std::string_view::npos;
    }

    void escape(uint32_t scalar, std::u16string& out) const {
        constexpr auto digit = u"0123456789ABCDEF";
        if (family == Html) {
            switch (scalar) {
            case '"': out += u"&quot;"; return;
            case '&': out += u"&amp;"; return;
            case '<': out += u"&lt;"; return;
            case '>': out += u"&gt;"; return;
            default: break;
            }
            out += u"&#x";
            int shift = 20;
            while (shift && !(scalar >> shift)) shift -= 4;
            for (; shift >= 0; shift -= 4) out.push_back(digit[(scalar >> shift) & 15]);
            out.push_back(';');
            return;
        }
        if (family == Url) {
            uint8_t encoded[4]{};
            const auto n = codec_encode(CodecFormat::Utf8, scalar, encoded);
            for (uint32_t i = 0; i < n; ++i) {
                out.push_back('%');
                out.push_back(digit[encoded[i] >> 4]);
                out.push_back(digit[encoded[i] & 15]);
            }
            return;
        }
        switch (scalar) {
        case '\b': out += u"\\b"; return;
        case '\t': out += u"\\t"; return;
        case '\n': out += u"\\n"; return;
        case '\f': out += u"\\f"; return;
        case '\r': out += u"\\r"; return;
        case '\\': out += u"\\\\"; return;
        case '"': if (relaxed) { out += u"\\\""; return; } break;
        default: break;
        }
        const auto unit = [&](uint32_t x) {
            out += u"\\u";
            for (int shift = 12; shift >= 0; shift -= 4) out.push_back(digit[(x >> shift) & 15]);
        };
        if (scalar < 65536) unit(scalar);
        else {
            unit(0xd800 + ((scalar - 0x10000) >> 10));
            unit(0xdc00 + (scalar & 1023));
        }
    }
};

inline CodecScalar decode(std::u16string_view text, bool final) {
    const uint32_t high = text.front();
    if (high - 0xd800u >= 2048) return {high, 1, false};
    if (high < 0xdc00) {
        if (text.size() == 1 && !final) return {};
        if (text.size() > 1 && text[1] - 0xdc00u < 1024)
            return {0x10000u + ((high - 0xd800) << 10) + text[1] - 0xdc00, 2, false};
    }
    return {0xfffd, 1, true};
}

} // namespace novaclr::vm::typed::web_encoder
#endif
