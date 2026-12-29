#include "vm/typed/rune.h"
#include "bcl/net10/encoding/utf16.h"
#include "vm/typed/binary.h"
#include "vm/typed/char_span.h"
#include "vm/typed/strings.h"

#include <algorithm>
#include <cstring>

namespace novaclr::vm::typed {
namespace {

// Preserve the operation IDs in existing audit traces. Managed methods
// leave gaps in this list and have no native registrations.
enum class Op : uint32_t {
    ToString = 20,
    Lower = 27, Upper
};

// Keep the original signature tags until after the full MemberRef has matched.
enum Tag : uint8_t {
    Void = 1, Boolean = 2, Character = 3, Int = 8, UInt = 9, String = 14,
    Rune, Status = 18, OutInt, ByteSource, ByteTarget, CharSource, CharTarget,
    Culture, Object = 0x1c, Byte = 5, Range = 0x21, Encoding, ByteArray, CharArray, Normalization
};

enum class TextOp : uint32_t {
    ValidByte, ValidChar, Valid, Equal, EqualFold, Trim, TrimStart, TrimEnd,
    Copy, Lower, Upper, LowerSelf, UpperSelf, ValidUtf8, From16, To16
};

struct Member {
    std::string_view name;
    Op op;
    bool instance;
    Tag result;
    Tag args[3];
    constexpr uint8_t arity() const {
        return args[2] ? 3 : args[1] ? 2 : args[0] ? 1 : 0;
    }
};

constexpr Member members[] = {
    {"ToString", Op::ToString, true, String, {}},
    {"ToLower", Op::Lower, false, Rune, {Rune, Culture}},
    {"ToUpper", Op::Upper, false, Rune, {Rune, Culture}}
};

bool match(Shape& shape, Tag tag) {
    if (tag == Encoding) return shape.take({0x12}) && shape.runtime("Encoding", "System.Text");
    if (tag == ByteArray) return shape.take({0x1d, 5});
    if (tag == CharArray) return shape.take({0x1d, 3});
    if (tag == Normalization) return shape.take({0x11}) && shape.runtime("NormalizationForm", "System.Text");
    if (tag == Range) return shape.take({0x11}) && shape.runtime("Range");
    if (tag == Rune) {
        return shape.take({0x11}) && shape.runtime("Rune", "System.Text");
    }
    if (tag == Culture) {
        return shape.take({0x12}) && shape.runtime("CultureInfo", "System.Globalization");
    }
    if (tag == Status) {
        return shape.take({0x11}) && shape.runtime("OperationStatus", "System.Buffers");
    }
    if (tag == OutInt) return shape.take({0x10, 8});
    if (tag == CharSource || tag == ByteSource || tag == ByteTarget || tag == CharTarget) {
        const uint8_t element = tag == CharSource || tag == CharTarget ? 3 : 5;
        return shape.take({0x15, 0x11}) &&
               shape.runtime((tag == ByteTarget || tag == CharTarget) ? "Span`1" : "ReadOnlySpan`1") &&
               shape.take({1, element});
    }
    return shape.take({static_cast<uint8_t>(tag)});
}

Type type_of(Tag tag) {
    switch (tag) {
    case Encoding: return {Kind::Encoding};
    case ByteArray: return {Kind::ByteArray};
    case CharArray: return {Kind::CharArray};
    case Range: return {Kind::RangeValue};
    case Void: return {};
    case Culture: return {Kind::InvariantCulture};
    case Object: return {Kind::Object};
    case String: return {Kind::String};
    case Rune: return {Kind::Rune};
    case OutInt: return {Kind::ByRef};
    case CharSource: return {Kind::ReadOnlyCharSpan};
    case CharTarget: return {Kind::CharSpan};
    case ByteSource: return {Kind::ReadOnlyByteSpan};
    case ByteTarget: return {Kind::ByteSpan};
    default: return {Kind::I32};
    }
}

enum class EncodingOp : uint32_t {
    Default = encoding_base, Utf8, Unicode, BigEndian, Ascii, Latin1, Utf32, Get, Convert,
    NewUtf8, NewUnicode, NewAscii, NewUtf32, CodePage, Web, Body, Header, Name, WindowsPage,
    ReadOnly, SingleByte, Browser, BrowserSave, Mail, MailSave, Normalized, Preamble,
    MaxBytes, MaxChars, ByteCount, Bytes, TryBytes, CharCount, Chars, TryChars, String
};

struct EncodingMember {
    std::string_view name;
    EncodingOp op;
    Tag result;
    std::initializer_list<Tag> args;
};

const EncodingMember encodings[] = {
    {"get_Default", EncodingOp::Default, Encoding, {}},
    {"get_UTF8", EncodingOp::Utf8, Encoding, {}},
    {"get_Unicode", EncodingOp::Unicode, Encoding, {}},
    {"get_BigEndianUnicode", EncodingOp::BigEndian, Encoding, {}},
    {"get_ASCII", EncodingOp::Ascii, Encoding, {}},
    {"get_Latin1", EncodingOp::Latin1, Encoding, {}},
    {"get_UTF32", EncodingOp::Utf32, Encoding, {}},
    {"GetEncoding", EncodingOp::Get, Encoding, {Int}},
    {"GetEncoding", EncodingOp::Get, Encoding, {String}},
    {"Convert", EncodingOp::Convert, ByteArray, {Encoding, Encoding, ByteArray}},
    {"Convert", EncodingOp::Convert, ByteArray, {Encoding, Encoding, ByteArray, Int, Int}},
    {"get_CodePage", EncodingOp::CodePage, Int, {}},
    {"get_WebName", EncodingOp::Web, String, {}},
    {"get_HeaderName", EncodingOp::Header, String, {}},
    {"get_BodyName", EncodingOp::Body, String, {}},
    {"get_EncodingName", EncodingOp::Name, String, {}},
    {"get_WindowsCodePage", EncodingOp::WindowsPage, Int, {}},
    {"get_IsReadOnly", EncodingOp::ReadOnly, Boolean, {}},
    {"get_IsSingleByte", EncodingOp::SingleByte, Boolean, {}},
    {"get_IsBrowserDisplay", EncodingOp::Browser, Boolean, {}},
    {"get_IsBrowserSave", EncodingOp::BrowserSave, Boolean, {}},
    {"get_IsMailNewsDisplay", EncodingOp::Mail, Boolean, {}},
    {"get_IsMailNewsSave", EncodingOp::MailSave, Boolean, {}},
    {"IsAlwaysNormalized", EncodingOp::Normalized, Boolean, {}},
    {"IsAlwaysNormalized", EncodingOp::Normalized, Boolean, {Normalization}},
    {"GetPreamble", EncodingOp::Preamble, ByteArray, {}},
    {"get_Preamble", EncodingOp::Preamble, ByteSource, {}},
    {"GetMaxByteCount", EncodingOp::MaxBytes, Int, {Int}},
    {"GetMaxCharCount", EncodingOp::MaxChars, Int, {Int}},
    {"GetByteCount", EncodingOp::ByteCount, Int, {String}},
    {"GetByteCount", EncodingOp::ByteCount, Int, {String, Int, Int}},
    {"GetByteCount", EncodingOp::ByteCount, Int, {CharArray}},
    {"GetByteCount", EncodingOp::ByteCount, Int, {CharArray, Int, Int}},
    {"GetByteCount", EncodingOp::ByteCount, Int, {CharSource}},
    {"GetBytes", EncodingOp::Bytes, ByteArray, {String}},
    {"GetBytes", EncodingOp::Bytes, ByteArray, {String, Int, Int}},
    {"GetBytes", EncodingOp::Bytes, ByteArray, {CharArray}},
    {"GetBytes", EncodingOp::Bytes, ByteArray, {CharArray, Int, Int}},
    {"GetBytes", EncodingOp::Bytes, Int, {String, Int, Int, ByteArray, Int}},
    {"GetBytes", EncodingOp::Bytes, Int, {CharArray, Int, Int, ByteArray, Int}},
    {"GetBytes", EncodingOp::Bytes, Int, {CharSource, ByteTarget}},
    {"TryGetBytes", EncodingOp::TryBytes, Boolean, {CharSource, ByteTarget, OutInt}},
    {"GetCharCount", EncodingOp::CharCount, Int, {ByteArray}},
    {"GetCharCount", EncodingOp::CharCount, Int, {ByteArray, Int, Int}},
    {"GetCharCount", EncodingOp::CharCount, Int, {ByteSource}},
    {"GetChars", EncodingOp::Chars, CharArray, {ByteArray}},
    {"GetChars", EncodingOp::Chars, CharArray, {ByteArray, Int, Int}},
    {"GetChars", EncodingOp::Chars, Int, {ByteArray, Int, Int, CharArray, Int}},
    {"GetChars", EncodingOp::Chars, Int, {ByteSource, CharTarget}},
    {"TryGetChars", EncodingOp::TryChars, Boolean, {ByteSource, CharTarget, OutInt}},
    {"GetString", EncodingOp::String, String, {ByteArray}},
    {"GetString", EncodingOp::String, String, {ByteArray, Int, Int}},
    {"GetString", EncodingOp::String, String, {ByteSource}}
};

constexpr UnicodeBlock blocks[] = {
#include "vm/typed/unicode_ranges.inc"
};

bool bind_unicode_range(const BindingRequest& request, Call& result) {
    if ((request.parent & 7u) != 1 || request.int_comparer || request.forwarding_exception) return false;
    const auto ref = [&](uint32_t rid, std::string_view name) {
        return assembly_type_ref(request.module, rid, name, "System.Text.Unicode", unicode_range_identity);
    };
    using U = UnicodeRangeOp;
    const auto parent = request.parent >> 3;
    auto shape = request.shape;
    const auto returns_range = [&]() {
        uint32_t token = 0;
        return shape.take({0x12}) && shape.type_ref(token) && shape.end() &&
               ref(token & 0xffffffu, "UnicodeRange");
    };
    constexpr Type range{Kind::UnicodeRange};
    constexpr Type integer{Kind::I32};
    if (ref(parent, "UnicodeRanges")) {
        if (!shape.take({0, 0}) || !returns_range()) return false;
        uint32_t id = static_cast<uint32_t>(U::Block);
        for (const auto& block : blocks) {
            if (block.getter == request.name) {
                result = {{range, {}, false}, {}, request.token, Builtin::TextCodec, id};
                return true;
            }
            ++id;
        }
        return false;
    }
    if (!ref(parent, "UnicodeRange")) return false;
    if (request.name == ".ctor" && shape.end({0x20, 2, Void, Int, Int})) {
        result = {{{}, {integer, integer}, true}, range, request.token, Builtin::TextCodec,
                  static_cast<uint32_t>(U::Construct)};
    } else if (request.name == "Create" && shape.take({0, 2}) && shape.take({0x12})) {
        uint32_t token = 0;
        if (!shape.type_ref(token) || !ref(token & 0xffffffu, "UnicodeRange") ||
            !shape.end({Character, Character})) return false;
        result = {{range, {integer, integer}, false}, {}, request.token, Builtin::TextCodec,
                  static_cast<uint32_t>(U::Create)};
    } else if (shape.end({0x20, 0, Int}) &&
               (request.name == "get_FirstCodePoint" || request.name == "get_Length")) {
        const auto op = request.name == "get_Length" ? U::Length : U::First;
        result = {{integer, {}, true}, range, request.token, Builtin::TextCodec, static_cast<uint32_t>(op)};
    } else return false;
    return true;
}

#include "vm/typed/codec_stream_bind.inc"

bool bind_fallback(const BindingRequest& request, Call& result) {
    using F = FallbackOp;
    const auto name = request.name;
    auto s = request.shape;
    const bool encoding = request.runtime_owner("Encoding", "System.Text");
    for (const bool encoder : {true, false}) {
        const auto base = encoder ? "EncoderFallback" : "DecoderFallback";
        const Type type{encoder ? Kind::EncoderFallback : Kind::DecoderFallback};
        const auto bind = [&](F op, Type owner, Type ret, std::initializer_list<Type> args = {}) {
            result = {{ret, args, owner.kind != Kind::Void}, owner, request.token,
                      Builtin::TextCodec, static_cast<uint32_t>(op)};
            return true;
        };
        if (encoding) {
            if (name != (encoder ? "get_EncoderFallback" : "get_DecoderFallback")) continue;
            return s.take({0x20, 0, 0x12}) && s.runtime(base, "System.Text") && s.end() &&
                   bind(F::FromEncoding, {Kind::Encoding}, type);
        }
        const bool shared = request.runtime_owner(base, "System.Text");
        const bool replace = request.runtime_owner(
            encoder ? "EncoderReplacementFallback" : "DecoderReplacementFallback", "System.Text");
        if (!shared && !replace && !request.runtime_owner(
            encoder ? "EncoderExceptionFallback" : "DecoderExceptionFallback", "System.Text")) continue;
        if (name == ".ctor" && !shared) {
            if (s.end({0x20, 0, Void})) return bind(replace ? F::NewReplacement : F::NewException, type, {});
            return replace && s.end({0x20, 1, Void, String}) &&
                   bind(F::NewReplacement, type, {}, {{Kind::String}});
        }
        if (name == "get_MaxCharCount" && s.end({0x20, 0, Int})) return bind(F::MaxChars, type, {Kind::I32});
        if (replace && name == "get_DefaultString" && s.end({0x20, 0, String}))
            return bind(F::DefaultString, type, {Kind::String});
        if (!shared || (name != "get_ExceptionFallback" && name != "get_ReplacementFallback")) return false;
        return s.take({0, 0, 0x12}) && s.runtime(base, "System.Text") && s.end() &&
               bind(name == "get_ExceptionFallback" ? F::SharedException : F::SharedReplacement, {}, type);
    }
    return false;
}

bool bind_encoding(const BindingRequest& request, Call& result) {
    if (request.name == ".ctor") {
        const auto owner = [&](std::string_view name) {
            return (request.parent & 7u) == 1 && assembly_type_ref(request.module, request.parent >> 3, name,
                "System.Text", "System.Text.Encoding.Extensions, Version=10.0.0.0, Culture=neutral, "
                               "PublicKeyToken=b03f5f7f11d50a3a, Flags=0");
        };
        EncodingOp op;
        if (owner("UTF8Encoding")) op = EncodingOp::NewUtf8;
        else if (owner("UnicodeEncoding")) op = EncodingOp::NewUnicode;
        else if (owner("ASCIIEncoding")) op = EncodingOp::NewAscii;
        else if (owner("UTF32Encoding")) op = EncodingOp::NewUtf32;
        else return false;
        const bool utf8 = op == EncodingOp::NewUtf8;
        const auto& shape = request.shape;
        size_t n;
        if (shape.end({0x20, 0, 1})) n = 0;
        else if (utf8 && shape.end({0x20, 1, 1, 2})) n = 1;
        else if (op != EncodingOp::NewAscii && shape.end({0x20, 2, 1, 2, 2})) n = 2;
        else if (!utf8 && op != EncodingOp::NewAscii && shape.end({0x20, 3, 1, 2, 2, 2})) n = 3;
        else return false;
        result = {{{}, std::vector<Type>(n, Type{Kind::I32}), true}, {Kind::Encoding}, request.token,
                  Builtin::TextCodec, static_cast<uint32_t>(op)};
        return true;
    }
    const bool base = !request.runtime_owner("Encoding", "System.Text");
    if (base && !encoding_member_base(request.module, request.token)) return false;
    if (request.name == "GetEncoding") {
        auto s = request.shape;
        if (s.take({0, 3}) && match(s, Encoding)) {
            const bool named = s.take({String});
            if ((!named && !s.take({Int})) || !s.take({0x12}) || !s.runtime("EncoderFallback", "System.Text") ||
                !s.take({0x12}) || !s.runtime("DecoderFallback", "System.Text") || !s.end()) return false;
            Signature sig{{Kind::Encoding}, {{named ? Kind::String : Kind::I32}, {Kind::EncoderFallback},
                                              {Kind::DecoderFallback}}, false};
            result = {std::move(sig), {}, request.token, Builtin::TextCodec, static_cast<uint32_t>(EncodingOp::Get)};
            return true;
        }
    }
    for (const auto& member : encodings) {
        if (request.name != member.name) continue;
        auto shape = request.shape;
        const bool instance = member.op > EncodingOp::Convert;
        if (base && (!instance || (member.op != EncodingOp::ByteCount && member.op != EncodingOp::Bytes &&
            member.op != EncodingOp::TryBytes && member.op != EncodingOp::CharCount &&
            member.op != EncodingOp::Chars && member.op != EncodingOp::TryChars &&
            member.op != EncodingOp::String && member.op != EncodingOp::SingleByte &&
            member.op != EncodingOp::Preamble && member.op != EncodingOp::MaxBytes &&
            member.op != EncodingOp::MaxChars))) continue;
        const uint8_t cc = instance ? 0x20 : 0;
        if (!shape.take({cc, static_cast<uint8_t>(member.args.size())}) || !match(shape, member.result)) continue;
        Signature sig{type_of(member.result), {}, instance};
        for (const auto tag : member.args) {
            if (!match(shape, tag)) break;
            sig.parameters.push_back(type_of(tag));
        }
        if (sig.parameters.size() != member.args.size() || !shape.end()) continue;
        result = {std::move(sig), instance ? Type{Kind::Encoding} : Type{}, request.token,
                  Builtin::TextCodec, static_cast<uint32_t>(member.op)};
        return true;
    }
    return false;
}

enum class RadixOp : uint32_t {
    Encoded = 0x200, Decoded, Valid, Encode, Decode, EncodeSelf, DecodeSelf,
    UrlEncoded = 0x210, UrlDecoded, UrlValid, UrlEncode, UrlDecode, UrlEncodeSelf, UrlDecodeSelf
};

bool bind_radix(const BindingRequest& request, Call& result, bool url) {
    using R = RadixOp;
    const auto bind = [&](R op, Tag output, std::initializer_list<Tag> args) {
        auto shape = request.shape;
        if (!shape.take({0, static_cast<uint8_t>(args.size())}) || !match(shape, output)) return false;
        Signature sig{type_of(output), {}, false};
        for (auto tag : args) {
            if (!match(shape, tag)) return false;
            sig.parameters.push_back(type_of(tag));
        }
        if (!shape.end()) return false;
        result = {std::move(sig), {}, request.token, Builtin::TextCodec,
                  static_cast<uint32_t>(op) + (url ? 16u : 0u)};
        return true;
    };
    const auto name = request.name;
    if (name == (url ? "GetEncodedLength" : "GetMaxEncodedToUtf8Length")) return bind(R::Encoded, Int, {Int});
    if (name == (url ? "GetMaxDecodedLength" : "GetMaxDecodedFromUtf8Length")) return bind(R::Decoded, Int, {Int});
    if (name == "IsValid") {
        for (auto tag : {CharSource, ByteSource})
            if (bind(R::Valid, Boolean, {tag}) || bind(R::Valid, Boolean, {tag, OutInt})) return true;
        return false;
    }
    if (name == "DecodeFromUtf8InPlace") return url ? bind(R::DecodeSelf, Int, {ByteTarget}) :
        bind(R::DecodeSelf, Status, {ByteTarget, OutInt});
    if (name == (url ? "TryEncodeToUtf8InPlace" : "EncodeToUtf8InPlace"))
        return bind(R::EncodeSelf, url ? Boolean : Status, {ByteTarget, Int, OutInt});
    if (url && name == "EncodeToString") return bind(R::Encode, String, {ByteSource});
    for (bool text : {false, true}) {
        if (!url && text) break;
        auto source = text ? CharSource : ByteSource;
        auto target = text ? CharTarget : ByteTarget;
        if (name == (text ? "EncodeToChars" : "EncodeToUtf8"))
            return bind(R::Encode, Status, {ByteSource, target, OutInt, OutInt, Boolean}) ||
                (url && (bind(R::Encode, Int, {ByteSource, target}) ||
                         bind(R::Encode, text ? CharArray : ByteArray, {ByteSource})));
        if (name == (text ? "DecodeFromChars" : "DecodeFromUtf8"))
            return bind(R::Decode, Status, {source, ByteTarget, OutInt, OutInt, Boolean}) ||
                (url && (bind(R::Decode, Int, {source, ByteTarget}) ||
                         bind(R::Decode, ByteArray, {source})));
        if (url && name == (text ? "TryEncodeToChars" : "TryEncodeToUtf8"))
            return bind(R::Encode, Boolean, {ByteSource, target, OutInt});
        if (url && name == (text ? "TryDecodeFromChars" : "TryDecodeFromUtf8"))
            return bind(R::Decode, Boolean, {source, ByteTarget, OutInt});
    }
    return false;
}

bool bind_codec(const BindingRequest& request, Call& result) {
    if (request.runtime_owner("Base64", "System.Buffers.Text")) return bind_radix(request, result, false);
    if (request.runtime_owner("Base64Url", "System.Buffers.Text")) return bind_radix(request, result, true);
    const bool utf8 = request.runtime_owner("Utf8", "System.Text.Unicode");
    if (!utf8 && !request.runtime_owner("Ascii", "System.Text")) return bind_encoding(request, result);
    const auto bind = [&](TextOp op, Tag output, std::initializer_list<Tag> args) {
        auto shape = request.shape;
        if (!shape.take({0, static_cast<uint8_t>(args.size())}) || !match(shape, output)) return false;
        Signature sig{type_of(output), {}, false};
        for (auto tag : args) {
            if (!match(shape, tag)) return false;
            sig.parameters.push_back(type_of(tag));
        }
        if (!shape.end()) return false;
        result = {std::move(sig), {}, request.token, Builtin::TextCodec, static_cast<uint32_t>(op)};
        return true;
    };
    const auto name = request.name;
    if (utf8) {
        if (name == "IsValid") return bind(TextOp::ValidUtf8, Boolean, {ByteSource});
        if (name == "FromUtf16") return bind(TextOp::From16, Status,
            {CharSource, ByteTarget, OutInt, OutInt, Boolean, Boolean});
        if (name == "ToUtf16") return bind(TextOp::To16, Status,
            {ByteSource, CharTarget, OutInt, OutInt, Boolean, Boolean});
        return false;
    }
    if (name == "IsValid") return bind(TextOp::ValidByte, Boolean, {Byte}) ||
        bind(TextOp::ValidChar, Boolean, {Character}) || bind(TextOp::Valid, Boolean, {ByteSource}) ||
        bind(TextOp::Valid, Boolean, {CharSource});
    if (name == "FromUtf16") return bind(TextOp::Copy, Status, {CharSource, ByteTarget, OutInt});
    if (name == "ToUtf16") return bind(TextOp::Copy, Status, {ByteSource, CharTarget, OutInt});
    if (name == "ToLowerInPlace" || name == "ToUpperInPlace") {
        const auto op = name == "ToLowerInPlace" ? TextOp::LowerSelf : TextOp::UpperSelf;
        return bind(op, Status, {ByteTarget, OutInt}) || bind(op, Status, {CharTarget, OutInt});
    }
    for (const auto src : {ByteSource, CharSource}) {
        if (name == "Trim" && bind(TextOp::Trim, Range, {src})) return true;
        if (name == "TrimStart" && bind(TextOp::TrimStart, Range, {src})) return true;
        if (name == "TrimEnd" && bind(TextOp::TrimEnd, Range, {src})) return true;
        for (const auto other : {ByteSource, CharSource}) {
            if (name == "Equals" && bind(TextOp::Equal, Boolean, {src, other})) return true;
            if (name == "EqualsIgnoreCase" && bind(TextOp::EqualFold, Boolean, {src, other})) return true;
        }
        for (const auto dst : {ByteTarget, CharTarget}) {
            if (name == "ToLower" && bind(TextOp::Lower, Status, {src, dst, OutInt})) return true;
            if (name == "ToUpper" && bind(TextOp::Upper, Status, {src, dst, OutInt})) return true;
        }
    }
    return false;
}

bool valid(uint32_t value) {
    return value <= 0x10ffff && (value < 0xd800 || value > 0xdfff);
}

constexpr uint32_t done = 0, need_more = 2, invalid = 3; // System.Buffers.OperationStatus
constexpr uint32_t replacement = 0xfffd;

RuneConversion decode16(std::u16string_view s) {
    if (s.empty()) return {need_more, replacement, 0};
    if (valid(s[0])) return {done, s[0], 1};
    if (s.size() >= 2 && char_value(CharOp::IsSurrogatePair, s[0], s[1])) {
        const auto point = char_value(CharOp::ConvertToUtf32, s[0], s[1]);
        return {done, static_cast<uint32_t>(point), 2};
    }
    const bool partial = s.size() == 1 && char_value(CharOp::IsHighSurrogate, s[0]);
    return {partial ? need_more : invalid, replacement, 1};
}

uint32_t utf8_length(uint32_t value) {
    return value <= 0x7f ? 1 : value <= 0x7ff ? 2 : value <= 0xffff ? 3 : 4;
}

RuneConversion decode8(const uint8_t* bytes, uint32_t length) {
    if (length == 0) return {need_more, replacement, 0};
    const auto first = bytes[0];
    if (first < 0x80) return {done, first, 1};
    if (first < 0xc2 || first > 0xf4) return {invalid, replacement, 1};
    const uint32_t expected = first < 0xe0 ? 2 : first < 0xf0 ? 3 : 4;
    uint32_t point = first & (0x7fu >> expected);
    for (uint32_t i = 1; i < expected; ++i) {
        if (i == length) return {need_more, replacement, i};
        const auto b = bytes[i];
        // Consume only the maximal valid prefix, excluding overlong sequences,
        // surrogate encodings and code points beyond the last Unicode plane.
        if ((b & 0xc0u) != 0x80u || (i == 1 &&
            ((first == 0xe0 && b < 0xa0) || (first == 0xed && b >= 0xa0) ||
             (first == 0xf0 && b < 0x90) || (first == 0xf4 && b >= 0x90)))) {
            return {invalid, replacement, i};
        }
        point = (point << 6) | (b & 0x3fu);
    }
    return {done, point, expected};
}

}  // namespace

const UnicodeBlock& unicode_block(uint32_t id) {
    return blocks[id - static_cast<uint32_t>(UnicodeRangeOp::Block)];
}

bool concrete_encoding(const Module& module, uint32_t token) {
    if ((token >> 24) != 1) return false;
    constexpr std::string_view assembly =
        "System.Text.Encoding.Extensions, Version=10.0.0.0, Culture=neutral, PublicKeyToken=b03f5f7f11d50a3a, Flags=0";
    for (const auto name : {"UTF8Encoding", "UnicodeEncoding", "ASCIIEncoding"}) {
        if (assembly_type_ref(module, token & 0xffffffu, name, "System.Text", assembly)) return true;
    }
    return false;
}

uint32_t encoding_member_base(const Module& module, uint32_t method) {
    const auto row = method & 0xffffffu;
    if ((method >> 24) != 10 || !row || row > module.tables.count(10)) return 0;
    const auto parent = module.tables.get(10, row, 0);
    if ((parent & 7u) != 1) return 0;
    const auto token = 0x01000000u | (parent >> 3);
    return concrete_encoding(module, token) ? token : 0;
}

bool bind_rune(const BindingRequest& request, Call& result) {
    if (request.instantiated || request.method_arity) return false;
    if (!request.runtime_owner("Rune", "System.Text")) {
        if (bind_codec_stream(request, result)) return true;
        return bind_codec(request, result) || bind_unicode_range(request, result) || bind_fallback(request, result);
    }
    for (const auto& member : members) {
        if (request.name != member.name) continue;
        auto shape = request.shape;
        const uint8_t convention = member.instance ? 0x20 : 0;
        if (!shape.take({convention, member.arity()}) ||
            !match(shape, member.result)) continue;
        Signature signature{type_of(member.result), {}, member.instance};
        for (const auto tag : member.args) {
            if (!tag || !match(shape, tag)) break;
            signature.parameters.push_back(type_of(tag));
        }
        if (signature.parameters.size() != member.arity() || !shape.end()) continue;
        result = {signature, member.instance ? Type{Kind::Rune} : Type{}, request.token,
                  Builtin::Rune, static_cast<uint32_t>(member.op)};
        return true;
    }
    return false;
}

RuneConversion codec_decode_utf8(const uint8_t (&bytes)[4], uint32_t length, bool from_end) {
    if (length > 4) throw CharError{"System.InvalidProgramException"};
    if (!from_end) return decode8(bytes, length);
    if (!length) return {need_more, replacement, 0};
    auto start = length - 1;
    while (start && (bytes[start] & 0xc0u) == 0x80u) --start;
    const auto decoded = decode8(bytes + start, length - start);
    if (decoded.count == length - start) return decoded;
    return {invalid, replacement, 1};
}

uint32_t codec_encode_utf8(uint32_t scalar, uint8_t (&bytes)[4], uint32_t capacity) {
    if (!valid(scalar) || capacity > 4) throw CharError{"System.InvalidProgramException"};
    const auto count = utf8_length(scalar);
    if (capacity < count) return 0;
    for (auto i = count - 1; i; --i) {
        bytes[i] = static_cast<uint8_t>(0x80u | (scalar & 0x3fu));
        scalar >>= 6;
    }
    constexpr uint8_t prefixes[] = {0, 0, 0xc0, 0xe0, 0xf0};
    bytes[0] = static_cast<uint8_t>(prefixes[count] | scalar);
    return count;
}

namespace {

TextResult unicode_codec(TextOp op, TextSlice source, TextSlice target, bool replace, bool final_block,
                         Bytes& bytes, Chars& chars, const StringPool& strings) {
    const bool encode = op == TextOp::From16;
    const bool validate = op == TextOp::ValidUtf8;
    const auto input = encode ? chars.view(source.owner, source.index, source.count, strings)
                              : std::u16string_view{};
    uint32_t used = 0, written = 0;
    while (used < source.count) {
        uint8_t buffer[4]{};
        RuneConversion decoded{};
        if (encode) {
            decoded = decode16(input.substr(used));
        } else {
            const auto count = std::min(4u, source.count - used);
            for (uint32_t i = 0; i < count; ++i) buffer[i] = bytes.read(source.owner, source.index + used + i);
            decoded = decode8(buffer, count);
        }
        if (validate) {
            if (decoded.result != done) return {0};
            used += decoded.count;
            continue;
        }
        // An incomplete scalar belongs to the next block. For a final
        // block the decoder already supplies the maximal invalid prefix.
        if (decoded.result == need_more && !final_block) return {need_more, used, written};
        if (decoded.result != done && !replace) return {invalid, used, written};
        const auto point = decoded.scalar;
        const auto length = encode ? utf8_length(point) : point > 0xffff ? 2u : 1u;
        if (length > target.count - written) return {1, used, written};
        const auto at = target.index + written;
        if (encode) {
            codec_encode_utf8(point, buffer, length);
            for (uint32_t i = 0; i < length; ++i) bytes.write(target.owner, at + i, buffer[i]);
        } else if (length == 1) {
            chars.write(target.owner, at, static_cast<uint16_t>(point));
        } else {
            const auto offset = point - 0x10000u;
            chars.write(target.owner, at, static_cast<uint16_t>(0xd800 + (offset >> 10)));
            chars.write(target.owner, at + 1, static_cast<uint16_t>(0xdc00 + (offset & 1023)));
        }
        used += decoded.count;
        written += length;
    }
    return {validate ? 1u : done, used, written};
}

bool byte_span(Kind kind) {
    return kind == Kind::ByteSpan || kind == Kind::ReadOnlyByteSpan;
}

uint32_t fold_ascii(uint32_t c) {
    return c >= 'A' && c <= 'Z' ? c + 32 : c;
}

}  // namespace

TextResult text_codec(uint32_t id, TextSlice source, TextSlice target, bool replace, bool final_block,
                      Bytes& bytes, Chars& chars, const StringPool& strings) {
    const auto op = static_cast<TextOp>(id);
    if (op == TextOp::ValidByte) return {(source.owner & 255u) < 128};
    if (op == TextOp::ValidChar) return {(source.owner & 65535u) < 128};
    if (op >= TextOp::ValidUtf8) return unicode_codec(op, source, target, replace, final_block, bytes, chars, strings);
    const auto read = [&](TextSlice span, uint32_t i) -> uint32_t {
        if (byte_span(span.kind)) return bytes.read(span.owner, span.index + i);
        return chars.read(span.owner, span.index + i, &strings);
    };
    if (op == TextOp::Valid || op == TextOp::Equal || op == TextOp::EqualFold) {
        if (op != TextOp::Valid && source.count != target.count) return {0};
        for (uint32_t i = 0; i < source.count; ++i) {
            const auto a = read(source, i);
            if (a >= 128) return {0};
            if (op == TextOp::Valid) continue;
            const auto b = read(target, i);
            if (op == TextOp::EqualFold ? fold_ascii(a) != fold_ascii(b) : a != b) return {0};
        }
        return {1};
    }
    if (op == TextOp::Trim || op == TextOp::TrimStart || op == TextOp::TrimEnd) {
        const auto space = [&](uint32_t i) {
            const auto c = read(source, i);
            return c == 32 || (c >= 9 && c <= 13);
        };
        uint32_t start = 0, end = source.count;
        if (op != TextOp::TrimEnd) while (start < end && space(start)) ++start;
        if (op != TextOp::TrimStart) while (start < end && space(end - 1)) --end;
        return {start, 0, end};
    }
    if (op == TextOp::LowerSelf || op == TextOp::UpperSelf) {
        target = source;
    } else if (byte_span(source.kind) == byte_span(target.kind) && source.owner == target.owner &&
               source.count && target.count && source.index < target.index + target.count &&
               target.index < source.index + source.count) {
        throw StorageError{6, "System.InvalidOperationException"};
    }
    const auto count = std::min(source.count, target.count);
    for (uint32_t i = 0; i < count; ++i) {
        auto unit = read(source, i);
        if (unit >= 128) return {invalid, i, i};
        if (op == TextOp::Lower || op == TextOp::LowerSelf) unit = fold_ascii(unit);
        if ((op == TextOp::Upper || op == TextOp::UpperSelf) && unit >= 'a' && unit <= 'z') unit -= 32;
        if (byte_span(target.kind)) bytes.write(target.owner, target.index + i, static_cast<uint8_t>(unit));
        else chars.write(target.owner, target.index + i, static_cast<uint16_t>(unit));
    }
    return {count == source.count ? done : 1u, count, count};
}

namespace {

namespace enc = bcl::net10::encoding;
constexpr uint32_t ascii_page = 1, latin_page = 2, utf8_page = 3, little16 = 4, big16 = 5;
constexpr uint32_t little32 = 6, big32 = 7, bom = 8, strict = 16;
// A GetEncoding clone stores each fallback independently. Only the two
// singleton policies are representable; do not lose custom fallback identity.
constexpr uint32_t configured = 32, strict_decoder = 64, identity_shift = 7;
uint32_t fresh_encoding(uint32_t& serial, uint32_t descriptor) {
    if (serial >= (0x7fffffffu >> identity_shift)) throw StorageError{7, "encoding instance budget"};
    return (++serial << identity_shift) | descriptor;
}
struct Page {
    uint32_t number;
    std::u16string_view web;
    std::u16string_view description;
};
constexpr Page pages[] = {
    {0, {}, {}}, {20127, u"us-ascii", u"US-ASCII"}, {28591, u"iso-8859-1", u"Western European (ISO)"},
    {65001, u"utf-8", u"Unicode (UTF-8)"}, {1200, u"utf-16", u"Unicode"},
    {1201, u"utf-16BE", u"Unicode (Big-Endian)"}, {12000, u"utf-32", u"Unicode (UTF-32)"},
    {12001, u"utf-32BE", u"Unicode (UTF-32 Big-Endian)"}
};

[[noreturn]] void null_arg() { throw StorageError{6, "System.ArgumentNullException"}; }
[[noreturn]] void bad_range() { throw StorageError{6, "System.ArgumentOutOfRangeException"}; }
[[noreturn]] void bad_arg() { throw StorageError{6, "System.ArgumentException"}; }
[[noreturn]] void bad_encoding(bool encode, const enc::Conversion& conversion) {
    CodecFault fault{encode, static_cast<uint32_t>(conversion.index),
                     static_cast<uint32_t>(conversion.invalid_count), {}};
    if (fault.count > 4) throw StorageError{3, "invalid fallback sequence length"};
    for (uint32_t i = 0; i < fault.count; ++i) fault.invalid[i] = conversion.invalid.at(i);
    throw fault;
}

uint32_t get_page(uint32_t code) {
    if (!code) return utf8_page;
    if (code > 65535) bad_range();
    for (uint32_t page = 1; page <= big32; ++page) {
        if (pages[page].number == code) return page <= latin_page ? page : page | bom;
    }
    if (code <= 3 || code == 42) bad_arg();
    throw StorageError{6, "System.NotSupportedException"};
}

uint32_t named_page(std::u16string_view name) {
    if (name.size() > 64) bad_arg();
    std::u16string key(name);
    for (auto& c : key) c = static_cast<char16_t>(fold_ascii(c));
    if (key == u"us-ascii" || key == u"ascii" || key == u"us" || key == u"ibm367" ||
        key == u"ansi_x3.4-1968" || key == u"iso-ir-6" || key == u"csascii" || key == u"cp367") return ascii_page;
    if (key == u"iso-8859-1" || key == u"latin1" || key == u"l1" || key == u"ibm819" ||
        key == u"cp819" || key == u"iso-ir-100" || key == u"csisolatin1") return latin_page;
    if (key == u"utf-8" || key == u"unicode-1-1-utf-8") return utf8_page | bom;
    if (key == u"utf-16" || key == u"utf-16le" || key == u"unicode") return little16 | bom;
    if (key == u"utf-16be" || key == u"unicodefffe") return big16 | bom;
    if (key == u"utf-32" || key == u"utf-32le") return little32 | bom;
    if (key == u"utf-32be") return big32 | bom;
    if (key == u"utf-7") return get_page(65000);
    bad_arg();
}

uint8_t latin_byte(char16_t c) {
    if (c < 256) return static_cast<uint8_t>(c);
    if (c >= 0xff01 && c <= 0xff5e) return static_cast<uint8_t>(c - 0xfee0);
    // Latin1's default best-fit fallback, measured by encoding U+0100
    // through U+FFFF in ascending order with .NET 10.0.14. Consecutive
    // substitutions share a run. Other units fall back to '?'.
    struct Run { uint16_t first; std::string_view data; };
    constexpr Run runs[] = {
        {0x100, "AaAaAaCcCcCcCcDdDdEeEeEeEeEeGgGgGgGgHhHhIiIiIiIiIi"},
        {0x134, "JjKk"},
        {0x139, "LlLlLl"},
        {0x141, "LlNnNnNn"},
        {0x14c, "OoOoOoOoRrRrRrSsSsSsSsTtTtTtUuUuUuUuUuUuWwYyYZzZzZz"},
        {0x180, "b"},
        {0x189, "D"},
        {0x191, "Ff"},
        {0x197, "I"},
        {0x19a, "l"},
        {0x19f, "OOo"},
        {0x1ab, "t"},
        {0x1ae, "TUu"},
        {0x1b6, "z"},
        {0x1cd, "AaIiOoUuUuUuUuUu"},
        {0x1de, "Aa"},
        {0x1e4, "GgGgKkOoOo"},
        {0x1f0, "j"},
        {0x261, "g"},
        {0x2b9, "'\""},
        {0x2bc, "'"},
        {0x2c4, "^"},
        {0x2c6, "^"},
        {0x2c8, "'"},
        {0x2cb, "`"},
        {0x2cd, "_"},
        {0x2dc, "~"},
        {0x300, "`"},
        {0x302, "^~"},
        {0x30e, "\""},
        {0x331, "__"},
        {0x2000, "       "},
        {0x2010, "--"},
        {0x2013, "--"},
        {0x2018, "'',"},
        {0x201c, "\"\"\""},
        {0x2022, "."},
        {0x2026, "."},
        {0x2032, "'"},
        {0x2035, "`"},
        {0x2039, "<>"},
        {0x2122, "T"},
    };
    for (const auto& run : runs) {
        if (c < run.first) break;
        const auto index = static_cast<size_t>(c - run.first);
        if (index < run.data.size()) return static_cast<uint8_t>(run.data[index]);
    }
    return '?';
}

using Buffer = std::vector<uint8_t>;

Buffer encode_text(uint32_t encoding, std::u16string_view source) {
    const uint32_t page = encoding & 7;
    const auto mode = encoding & strict ? enc::Fallback::Strict : enc::Fallback::Replace;
    if (page <= latin_page) {
        Buffer result;
        result.reserve(source.size());
        for (const auto c : source) {
            if (encoding & configured) {
                const bool fits = c < (page == latin_page ? 256 : 128);
                if (!fits && (encoding & strict)) {
                    const auto index = static_cast<uint32_t>(result.size());
                    const bool pair = c - 0xd800u < 1024 && index + 1 < source.size() &&
                                      source[index + 1] - 0xdc00u < 1024;
                    throw CodecFault{true, index, pair ? 2u : 1u, {c, pair ? source[index + 1] : 0u}};
                }
                result.push_back(static_cast<uint8_t>(fits ? c : '?'));
            } else {
                result.push_back(page == latin_page ? latin_byte(c) : static_cast<uint8_t>(c < 128 ? c : '?'));
            }
        }
        return result;
    }
    // Explicit ReplacementFallback uses '?' even on Unicode encodings.
    // Inspect validity before encoding so a genuine U+FFFD survives.
    std::u16string repaired;
    if ((encoding & configured) && !(encoding & strict)) {
        for (size_t i = 0; i < source.size();) {
            const auto item = decode16(source.substr(i));
            if (item.result != done) {
                if (repaired.empty()) repaired.assign(source);
                repaired[i] = u'?';
            }
            i += item.count;
        }
        if (!repaired.empty()) source = repaired;
    }
    if (page >= little32) {
        Buffer result;
        const auto original_size = source.size();
        result.reserve(source.size() * 4);
        while (!source.empty()) {
            const auto item = decode16(source);
            if (item.result != done && (encoding & strict)) {
                const auto at = static_cast<uint32_t>(original_size - source.size());
                throw CodecFault{true, at, 1, {source.front()}};
            }
            for (uint32_t i = 0; i < 4; ++i) {
                const auto shift = (page == big32 ? 3 - i : i) * 8;
                result.push_back(static_cast<uint8_t>(item.scalar >> shift));
            }
            source.remove_prefix(item.count);
        }
        return result;
    }
    Buffer result(source.size() * (page == utf8_page ? 3 : 2));
    const auto order = page == big16 ? enc::ByteOrder::Big : enc::ByteOrder::Little;
    const auto conversion = page == utf8_page
        ? enc::Encoder(mode).convert(source.data(), source.size(), result.data(), result.size(), true)
        : enc::Utf16Encoder(order, mode).convert(source.data(), source.size(), result.data(), result.size(), true);
    if (conversion.status == enc::Status::InvalidData) bad_encoding(true, conversion);
    if (!conversion.completed || conversion.status != enc::Status::Ok) bad_arg();
    result.resize(conversion.written);
    return result;
}

std::u16string decode_text(uint32_t encoding, const Buffer& source) {
    const uint32_t page = encoding & 7;
    const auto policy = encoding & configured ? strict_decoder : strict;
    const auto mode = encoding & policy ? enc::Fallback::Strict : enc::Fallback::Replace;
    if (page <= latin_page) {
        std::u16string result;
        result.reserve(source.size());
        for (const auto b : source) {
            if (page == ascii_page && b >= 128 && (encoding & strict_decoder))
                throw CodecFault{false, static_cast<uint32_t>(result.size()), 1, {b}};
            result += static_cast<char16_t>(page == latin_page || b < 128 ? b : '?');
        }
        return result;
    }
    if ((encoding & configured) && mode == enc::Fallback::Replace) {
        std::u16string result;
        size_t offset = 0;
        while (offset < source.size()) {
            const auto item = codec_scalar(codec_format(encoding), source.data() + offset,
                                           static_cast<uint32_t>(source.size() - offset), true);
            if (item.malformed) result.push_back(u'?');
            else if (item.scalar < 65536) result.push_back(static_cast<char16_t>(item.scalar));
            else result += char_string(CharOp::ConvertFromUtf32, static_cast<int32_t>(item.scalar));
            offset += item.consumed;
        }
        return result;
    }
    if (page >= little32) {
        std::u16string result;
        for (size_t at = 0; at < source.size(); at += 4) {
            uint32_t cp = 0;
            if (source.size() - at < 4) cp = 0xffffffffu;
            else for (uint32_t j = 0; j < 4; ++j) {
                cp |= uint32_t{source[at + j]} << (8 * (page == big32 ? 3 - j : j));
            }
            if (!valid(cp)) {
                if (mode == enc::Fallback::Strict) {
                    const auto n = static_cast<uint32_t>(std::min<size_t>(source.size() - at, 4));
                    CodecFault fault{false, static_cast<uint32_t>(at), n, {}};
                    for (uint32_t i = 0; i < n; ++i) fault.invalid[i] = source[at + i];
                    throw fault;
                }
                cp = replacement;
            }
            if (cp < 65536) result += static_cast<char16_t>(cp);
            else result += char_string(CharOp::ConvertFromUtf32, static_cast<int32_t>(cp));
        }
        return result;
    }
    std::u16string result(source.size(), u'\0');
    const auto order = page == big16 ? enc::ByteOrder::Big : enc::ByteOrder::Little;
    const auto conversion = page == utf8_page
        ? enc::Decoder(mode).convert(source.data(), source.size(), result.data(), result.size(), true)
        : enc::Utf16Decoder(order, mode).convert(source.data(), source.size(), result.data(), result.size(), true);
    if (conversion.status == enc::Status::InvalidData) bad_encoding(false, conversion);
    if (!conversion.completed || conversion.status != enc::Status::Ok) bad_arg();
    result.resize(conversion.written);
    return result;
}

void bounds(uint32_t length, uint32_t index, uint32_t count) {
    if (index > length || count > length - index) bad_range();
}

uint32_t publish_bytes(Bytes& bytes, const Buffer& input) {
    const auto id = bytes.create(static_cast<int32_t>(input.size()));
    for (uint32_t i = 0; i < input.size(); ++i) bytes.write(id, i, input[i]);
    return id;
}

uint32_t encoded_size(uint32_t n, bool url) {
    if (n > 1610612733u) bad_range();
    return n / 3 * 4 + (n % 3 ? (url ? n % 3 + 1 : 4u) : 0u);
}

TextResult encode_radix(const Buffer& input, Buffer& output, uint32_t capacity, bool url, bool last) {
    constexpr char alphabet[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    uint32_t i = 0, written = 0;
    while (i < input.size()) {
        const auto count = std::min(3u, static_cast<uint32_t>(input.size()) - i);
        const auto width = url ? count + 1 : 4;
        if (width > capacity - written) return {1, i, written};
        if (count < 3 && !last) return {need_more, i, written};
        uint32_t bits = 0;
        for (uint32_t j = 0; j < count; ++j) bits |= input[i + j] << (16 - j * 8);
        for (uint32_t j = 0; j < width; ++j) {
            const auto digit = (bits >> (18 - j * 6)) & 63;
            output.push_back(static_cast<uint8_t>(j > count ? '=' :
                url && digit == 62 ? '-' : url && digit == 63 ? '_' : alphabet[digit]));
        }
        i += count;
        written += width;
    }
    return {done, i, written};
}

TextResult decode_radix(const Buffer& input, Buffer& output, uint32_t capacity, bool url, bool last) {
    const auto length = static_cast<uint32_t>(input.size());
    uint32_t i = 0, written = 0;
    while (i < length) {
        const auto start = i;
        uint32_t count = 0, padding = 0, bits = 0;
        bool malformed = false;
        while (i < length && count + padding < 4) {
            const auto ch = input[i++];
            if (ch == ' ' || ch == '\t' || ch == '\n' || ch == '\r') continue;
            if (ch == '=') { ++padding; continue; }
            if (padding) malformed = true;
            bits <<= 6;
            if (ch >= 'A' && ch <= 'Z') bits |= ch - 'A';
            else if (ch >= 'a' && ch <= 'z') bits |= ch - 'a' + 26;
            else if (ch >= '0' && ch <= '9') bits |= ch - '0' + 52;
            else if (ch == (url ? '-' : '+')) bits |= 62;
            else if (ch == (url ? '_' : '/')) bits |= 63;
            else malformed = true;
            ++count;
        }
        const auto total = count + padding;
        const auto consumed = i - total;
        if (!total) break;
        // A non-final complete quartet needs room for three bytes before
        // decoding, even when its eventual padding would be invalid.
        if (!last && total == 4 && capacity - written < 3) return {1, start, written};
        if (!last && total < 4) return {need_more, consumed, written};
        if (total < 4 && !url) return {invalid, consumed, written};
        if (length - start > 4 && capacity - written < 3 && !padding && consumed == start)
            return {1, start, written};
        if (count < 2 || malformed || (padding && !last) ||
            (count == 2 && (bits & 15)) || (count == 3 && (bits & 3)))
            return {invalid, consumed, written};
        if (count - 1 > capacity - written)
            return {total == 3 && capacity != written ? invalid : 1u, consumed, written};
        bits <<= 6 * (4 - count);
        for (uint32_t k = 0; k < count - 1; ++k)
            output.push_back(static_cast<uint8_t>(bits >> (16 - 8 * k)));
        written += count - 1;
        if (padding) {
            while (i < length && (input[i] == ' ' || input[i] == '\t' || input[i] == '\n' || input[i] == '\r')) ++i;
            if (i != length) return {invalid, i, written};
        }
    }
    return {done, length, written};
}

TextResult radix_call(const Call& call, const TextSlice* args, Bytes& bytes, Chars& chars, StringPool& strings) {
    using R = RadixOp;
    const bool url = call.id >= static_cast<uint32_t>(R::UrlEncoded);
    const auto op = static_cast<R>(call.id - (url ? 16u : 0u));
    const auto n = call.signature.parameters.size();
    auto src = args[0];
    if (op == R::Encoded) return {encoded_size(src.owner, url)};
    if (op == R::Decoded) {
        if (src.owner > INT32_MAX) bad_range();
        return {src.owner / 4 * 3 + (url ? src.owner % 4 * 3 / 4 : 0u)};
    }
    const bool self = op == R::EncodeSelf || op == R::DecodeSelf;
    const bool encode = op == R::Encode || op == R::EncodeSelf;
    const auto dest = self ? src : args[1];
    const bool allocate = n == 1 && !self;
    if (op == R::EncodeSelf) {
        src.count = args[1].owner;
        if (encoded_size(src.count, url) > dest.count) return {url ? 0u : 1u};
    }
    // Snapshot input before publishing writes so overlapping slices never see partial input.
    Buffer input, output;
    input.reserve(src.count);
    for (uint32_t i = 0; i < src.count; ++i) {
        const auto ch = byte_span(src.kind) ? bytes.read(src.owner, src.index + i) :
            chars.read(src.owner, src.index + i, &strings);
        input.push_back(static_cast<uint8_t>(ch <= 255 ? ch : 255));
    }
    const auto capacity = allocate || op == R::Valid ? static_cast<uint32_t>(INT32_MAX) : dest.count;
    const bool final = n != 5 || args[4].owner;
    const auto state = encode ? encode_radix(input, output, capacity, url, final) :
                                decode_radix(input, output, capacity, url, final);
    if (op == R::Valid) return {state.value == done, 0, state.value == done ? state.written : 0u};
    if (!allocate) {
        for (uint32_t i = 0; i < state.written; ++i) {
            if (byte_span(dest.kind)) bytes.write(dest.owner, dest.index + i, output[i]);
            else chars.write(dest.owner, dest.index + i, output[i]);
        }
    }
    if (!url || n == 5) return state;
    if (state.value == invalid) throw StorageError{6, "System.FormatException"};
    if (n == 3) return {state.value == done, 0, state.written};
    if (state.value != done) bad_arg();
    if (!allocate) return {state.written};
    if (call.signature.result.kind == Kind::ByteArray) return {publish_bytes(bytes, output)};
    std::u16string text(output.begin(), output.end());
    return {call.signature.result.kind == Kind::String ? strings.create(text) : chars.create(text)};
}

}  // namespace

EncodingFallback encoding_fallback(uint32_t descriptor, bool encoder) {
    if (descriptor & configured) {
        return (descriptor & (encoder ? strict : strict_decoder)) ?
            EncodingFallback::Exception : EncodingFallback::Replacement;
    }
    if (descriptor & strict) return EncodingFallback::Exception;
    const auto page = descriptor & 7u;
    if (page == ascii_page) return EncodingFallback::Replacement;
    if (page == latin_page) return encoder ? EncodingFallback::BestFit : EncodingFallback::Replacement;
    return EncodingFallback::Unicode;
}

uint8_t encoding_latin_byte(char16_t unit) { return latin_byte(unit); }

uint32_t codec_encode(CodecFormat format, uint32_t scalar, uint8_t (&output)[4]) {
    if (format == CodecFormat::Utf8)
        return codec_encode_utf8(scalar, output, 4);
    if (format == CodecFormat::Little32 || format == CodecFormat::Big32) {
        for (uint32_t i = 0; i < 4; ++i)
            output[i] = static_cast<uint8_t>(scalar >> (8 * (format == CodecFormat::Big32 ? 3 - i : i)));
        return 4;
    }
    const auto put = [&](uint32_t index, uint32_t unit) {
        const uint32_t low = format == CodecFormat::Big16 ? 1 : 0;
        output[index + low] = static_cast<uint8_t>(unit);
        output[index + 1 - low] = static_cast<uint8_t>(unit >> 8);
    };
    if (scalar < 65536) {
        put(0, scalar);
        return 2;
    }
    put(0, 0xd800u + ((scalar - 0x10000u) >> 10));
    put(2, 0xdc00u + (scalar & 1023));
    return 4;
}

// Consume a single Unicode scalar. Incomplete non-final input consumes
// nothing; malformed input consumes exactly the maximal invalid prefix.
CodecScalar codec_scalar(CodecFormat format, const uint8_t* input, uint32_t length, bool flush) {
    if (!length) return {};
    if (format == CodecFormat::Utf8) {
        const auto item = decode8(input, length);
        if (item.result == need_more && !flush) return {};
        return {item.scalar, item.count, item.result != done};
    }
    const bool wide = format == CodecFormat::Little32 || format == CodecFormat::Big32;
    const bool big = format == CodecFormat::Big32 || format == CodecFormat::Big16;
    const uint32_t width = wide ? 4u : 2u;
    if (length < width) return flush ? CodecScalar{replacement, length, true} : CodecScalar{};
    const auto unit = [&](uint32_t offset) {
        uint32_t value = 0;
        for (uint32_t i = 0; i < width; ++i)
            value |= uint32_t{input[offset + i]} << (8 * (big ? width - 1 - i : i));
        return value;
    };
    const auto first = unit(0);
    if (valid(first)) return {first, width, false};
    if (!wide && first < 0xdc00) {
        if (length < 4 && !flush) return {};
        if (length >= 4) {
            const auto low = unit(2);
            if (low - 0xdc00u < 1024)
                return {0x10000u + ((first - 0xd800u) << 10) + low - 0xdc00u, 4, false};
        }
    }
    return {replacement, width, true};
}

CodecFormat codec_format(uint32_t descriptor) {
    switch (descriptor & 7u) {
    case ascii_page: return CodecFormat::Ascii;
    case latin_page: return CodecFormat::Latin1;
    case little32: return CodecFormat::Little32;
    case big32: return CodecFormat::Big32;
    case utf8_page: return CodecFormat::Utf8;
    case little16: return CodecFormat::Little16;
    case big16: return CodecFormat::Big16;
    default: return CodecFormat::Unsupported;
    }
}

uint32_t shared_utf8_encoding() { return utf8_page | bom; }
uint32_t stream_writer_encoding() { return utf8_page | strict; }

std::vector<uint8_t> stream_preamble(uint32_t encoding) {
    if (!(encoding & bom)) return {};
    switch (encoding & 7) {
    case utf8_page: return {0xef, 0xbb, 0xbf};
    case little16: return {0xff, 0xfe};
    case big16: return {0xfe, 0xff};
    case little32: return {0xff, 0xfe, 0, 0};
    case big32: return {0, 0, 0xfe, 0xff};
    default: return {};
    }
}

void stream_detect(uint32_t& encoding, bool detect, std::vector<uint8_t>& bytes) {
    const auto consume = [&](uint32_t candidate) {
        const auto mark = stream_preamble(candidate);
        if (mark.empty() || bytes.size() < mark.size() || !std::equal(mark.begin(), mark.end(), bytes.begin()))
            return false;
        bytes.erase(bytes.begin(), bytes.begin() + mark.size());
        encoding = candidate;
        return true;
    };
    if (consume(encoding) || !detect) return;
    for (auto page : {little32, big32, utf8_page, little16, big16}) {
        if (consume(page | bom)) return;
    }
}

// Keep only an incomplete code unit or sequence between two buffer fills.
// Malformed complete input still follows the Encoding's real fallback policy.
size_t stream_pending(uint32_t encoding, const std::vector<uint8_t>& bytes) {
    const auto page = encoding & 7;
    const auto n = bytes.size();
    if (page >= little32) return n % 4;
    if (page == little16 || page == big16) {
        const auto count = n - n % 2;
        if (count >= 2) {
            const auto h = bytes[count - (page == little16 ? 1 : 2)];
            if (h >= 0xd8 && h < 0xdc) return n % 2 + 2;
        }
        return n % 2;
    }
    if (page != utf8_page) return 0;
    for (size_t suffix = 1; suffix < 4 && suffix <= n; ++suffix) {
        const auto c = bytes[n - suffix];
        if ((c & 0xc0) == 0x80) continue;
        if (c < 0xc2 || c > 0xf4) return 0;
        const unsigned width = c < 0xe0 ? 2 : c < 0xf0 ? 3 : 4;
        return suffix < width ? suffix : 0;
    }
    return 0;
}

uint32_t writer_encoding(uint32_t& serial, bool null_writer) {
    return null_writer ? little16 | bom : fresh_encoding(serial, little16);
}

std::vector<uint8_t> encode_io_text(uint32_t encoding, std::u16string_view units) {
    return encode_text(encoding, units);
}

std::u16string decode_io_text(uint32_t encoding, const std::vector<uint8_t>& bytes, bool final) {
    const uint32_t page = encoding & 7;
    if (final || page <= latin_page) return decode_text(encoding, bytes);
    if (page >= little32) return bytes.size() < 4 ? std::u16string{} : decode_text(encoding, bytes);
    const auto mode = encoding & strict ? enc::Fallback::Strict : enc::Fallback::Replace;
    const auto order = page == big16 ? enc::ByteOrder::Big : enc::ByteOrder::Little;
    char16_t units[4]{};
    const auto result = page == utf8_page ?
        enc::Decoder(mode).convert(bytes.data(), bytes.size(), units, 4, false) :
        enc::Utf16Decoder(order, mode).convert(bytes.data(), bytes.size(), units, 4, false);
    if (result.status == enc::Status::InvalidData) bad_encoding(false, result);
    if (result.status != enc::Status::Ok || result.consumed != bytes.size()) bad_arg();
    return std::u16string(units, result.written);
}
uint32_t shared_utf16_encoding() { return little16 | bom; }

// The XML memory adapters use the same scalar validation and encoders as
// System.Text.Encoding. Unsupported code pages never fall back to UTF-8.
std::u16string_view xml_encoding_name(uint32_t encoding) {
    switch (encoding & 7u) {
    case utf8_page: return u"utf-8";
    case little16: return u"utf-16";
    case big16: return u"utf-16BE";
    default: throw StorageError{5, "unsupported XML stream encoding"};
    }
}

uint32_t xml_decode_text(Bytes& bytes, uint32_t source, uint32_t offset, uint32_t count, StringPool& strings) {
    if (count > 0x400000) throw StorageError{7, "XML byte limit"};
    Buffer data;
    data.reserve(count);
    for (uint32_t i = 0; i < count; ++i) data.push_back(bytes.read(source, offset + i));
    uint32_t encoding = utf8_page;
    size_t skip = 0;
    if (count >= 3 && data[0] == 0xef && data[1] == 0xbb && data[2] == 0xbf) skip = 3;
    else if (count >= 2 && data[0] == 0xff && data[1] == 0xfe) { encoding = little16; skip = 2; }
    else if (count >= 2 && data[0] == 0xfe && data[1] == 0xff) { encoding = big16; skip = 2; }
    else if (count >= 2 && data[0] == 0 && data[1] == '<') encoding = big16;
    else if (count >= 2 && data[0] == '<' && data[1] == 0) encoding = little16;
    if (skip) data.erase(data.begin(), data.begin() + static_cast<std::ptrdiff_t>(skip));
    try {
        return strings.create(decode_text(encoding | strict, data));
    } catch (const StorageError& error) {
        if (error.status != 6) throw;
        throw StorageError{6, "System.Xml.XmlException"};
    }
}

uint32_t xml_encode_text(Bytes& bytes, std::u16string_view input, uint32_t encoding, bool preamble) {
    xml_encoding_name(encoding);
    auto data = encode_text(encoding, input);
    if (preamble && (encoding & bom)) {
        const auto page = encoding & 7u;
        const auto order = page == big16 ? enc::ByteOrder::Big : enc::ByteOrder::Little;
        const auto mark = page == utf8_page ? enc::utf8_preamble(true) : enc::utf16_preamble(order, true);
        data.insert(data.begin(), mark.bytes.begin(), mark.bytes.begin() + mark.size);
    }
    return publish_bytes(bytes, data);
}


uint32_t encode_string_bytes(uint32_t encoding, std::u16string_view value, Bytes& bytes) {
    if (!(encoding & 7u)) throw StorageError{3, "invalid string encoding"};
    return publish_bytes(bytes, encode_text(encoding, value));
}

std::u16string_view encoding_web_name(uint32_t encoding) {
    if (!(encoding & 7u)) throw StorageError{3, "invalid string encoding"};
    return pages[encoding & 7u].web;
}

TextResult encoding_call(const Call& call, uint32_t receiver, const TextSlice* args,
                         Bytes& bytes, Chars& chars, StringPool& strings, uint32_t& serial) {
    if (call.id >= static_cast<uint32_t>(RadixOp::Encoded)) return radix_call(call, args, bytes, chars, strings);
    using E = EncodingOp;
    const auto op = static_cast<E>(call.id);
    const auto n = call.signature.parameters.size();
    const auto arg = [args](size_t i) { return args[i].owner; };
    const auto result = call.signature.result.kind;
    if (op <= E::Utf32) {
        constexpr uint32_t builtins[] = {utf8_page, utf8_page | bom, little16 | bom, big16 | bom,
                                         ascii_page, latin_page, little32 | bom};
        return {builtins[call.id - encoding_base]};
    }
    if (op == E::Get) {
        const bool named = call.signature.parameters[0].kind == Kind::String;
        if (named && !arg(0)) null_arg();
        const auto page = named ? named_page(strings.text(arg(0))) : get_page(arg(0));
        if (n == 1) return {page};
        if (!arg(1) || !arg(2)) null_arg();
        if (arg(1) > 2 || arg(2) > 2) throw StorageError{5, "unsupported custom encoding fallback"};
        return {fresh_encoding(serial, page | configured | (arg(1) == 1 ? strict : 0u) |
                                       (arg(2) == 1 ? strict_decoder : 0u))};

    }
    if (op >= E::NewUtf8 && op <= E::NewUtf32) {

        uint32_t descriptor = ascii_page;
        if (op == E::NewUtf8) descriptor = utf8_page | (arg(0) ? bom : 0u) | (arg(1) ? strict : 0u);
        else if (op != E::NewAscii) {
            descriptor = (op == E::NewUnicode ? little16 : little32) + (arg(0) ? 1u : 0u);
            if (!n || arg(1)) descriptor |= bom;
            if (arg(2)) descriptor |= strict;
        }
        return {fresh_encoding(serial, descriptor)};
    }
    const auto read_bytes = [&](uint32_t id, uint32_t index, uint32_t count) {
        Buffer buffer(count);
        for (uint32_t i = 0; i < count; ++i) buffer[i] = bytes.read(id, index + i);
        return buffer;
    };
    if (op == E::Convert) {
        if (!arg(0) || !arg(1) || !arg(2)) null_arg();
        const auto length = bytes.size(arg(2));
        const auto start = n == 5 ? arg(3) : 0u;
        const auto count = n == 5 ? arg(4) : length;
        bounds(length, start, count);
        const auto input = decode_text(arg(0), read_bytes(arg(2), start, count));
        return {publish_bytes(bytes, encode_text(arg(1), input))};
    }
    const auto page = receiver & 7u;
    if (!page) throw StorageError{3, "invalid encoding descriptor"};
    switch (op) {
    case E::CodePage: return {pages[page].number};
    case E::WindowsPage: return {page <= latin_page ? 1252u : 1200u};
    case E::Header: case E::Body: case E::Web: return {strings.create(pages[page].web)};
    case E::Name: return {strings.create(pages[page].description)};
    case E::ReadOnly: return {(receiver & configured) == 0};
    case E::SingleByte: return {page <= latin_page};
    case E::Browser: return {page == latin_page || page == utf8_page};
    case E::BrowserSave: return {page >= latin_page && page <= little16};
    case E::Mail: case E::MailSave: return {page <= utf8_page};
    case E::Normalized: return {page == latin_page && (!n || arg(0) == 1)};
    case E::MaxBytes: case E::MaxChars: {
        const auto size = static_cast<uint64_t>(arg(0));
        if (size > INT32_MAX) bad_range();
        const auto scale = page <= latin_page ? 1u : page == utf8_page ? 3u : page <= big16 ? 2u : 4u;
        const auto count = op == E::MaxBytes ? (size + 1) * scale :
                           page <= latin_page ? size : page == utf8_page ? size + 1 :
                           page <= big16 ? (size + 1) / 2 + 1 : size / 2 + 2;
        if (count > INT32_MAX) bad_range();
        return {static_cast<uint32_t>(count)};
    }
    case E::Preamble: {
        Buffer data;
        if (receiver & bom) {
            if (page == little32) data = {0xff, 0xfe, 0, 0};
            else if (page == big32) data = {0, 0, 0xfe, 0xff};
            else {
                const auto order = page == big16 ? enc::ByteOrder::Big : enc::ByteOrder::Little;
                const auto mark = page == utf8_page ? enc::utf8_preamble(true) : enc::utf16_preamble(order, true);
                data.assign(mark.bytes.begin(), mark.bytes.begin() + mark.size);
            }
        }
        return {publish_bytes(bytes, data), 0, static_cast<uint32_t>(data.size())};
    }
    default: break;
    }
    const bool encode = op == E::ByteCount || op == E::Bytes || op == E::TryBytes;
    const bool attempt = op == E::TryBytes || op == E::TryChars;
    auto source = args[0];
    auto dest = args[1];
    const auto kind = call.signature.parameters[0].kind;
    if (kind == Kind::String || kind == Kind::CharArray || kind == Kind::ByteArray) {
        if (!source.owner || (n == 5 && !arg(3))) null_arg();
        const auto length = kind == Kind::String ? static_cast<uint32_t>(strings.text(source.owner).size()) :
                            encode ? chars.size(source.owner) : bytes.size(source.owner);
        source.index = n >= 3 ? arg(1) : 0u;
        source.count = n >= 3 ? arg(2) : length;
        bounds(length, source.index, source.count);
        if (kind == Kind::String) source.owner = chars.from_string(source.owner);
        if (n == 5) {
            dest = args[3];
            dest.index = arg(4);
            const auto size = encode ? bytes.size(dest.owner) : chars.size(dest.owner);
            if (dest.index > size) bad_range();
            dest.count = size - dest.index;
        }
    }
    if (encode) {
        const auto input = chars.view(source.owner, source.index, source.count, strings);
        const auto data = encode_text(receiver, input);
        const auto count = static_cast<uint32_t>(data.size());
        if (op == E::ByteCount) return {count};
        if (result == Kind::ByteArray) return {publish_bytes(bytes, data)};
        uint32_t copy = std::min(dest.count, count);
        if (copy < count) {
            // Never split an encoded scalar at a destination boundary.
            if (page == utf8_page) while (copy && (data[copy] & 0xc0u) == 0x80u) --copy;
            if (page >= little16 && attempt) return {0};
            if (page == little16 || page == big16) {
                copy &= ~1u;
                if (copy && char_value(CharOp::IsSurrogatePair, input[copy / 2 - 1], input[copy / 2])) copy -= 2;
            } else if (page >= little32) copy &= ~3u;
        }
        for (uint32_t i = 0; i < copy; ++i) bytes.write(dest.owner, dest.index + i, data[i]);
        if (copy < count) {
            if (attempt) return {0};
            bad_arg();
        }
        return {attempt ? 1u : count, 0, count};
    }
    const auto data = decode_text(receiver, read_bytes(source.owner, source.index, source.count));
    const auto count = static_cast<uint32_t>(data.size());
    if (op == E::CharCount) return {count};
    if (result == Kind::String) return {strings.create(data)};
    if (result == Kind::CharArray) return {chars.create(data)};
    auto copy = std::min(dest.count, count);
    if (copy < count) {
        if (page == latin_page || (attempt && page >= little16)) copy = 0;
        if (copy && char_value(CharOp::IsHighSurrogate, data[copy - 1])) --copy;
    }
    if (copy) chars.copy(dest.owner, dest.index, std::u16string_view(data).substr(0, copy));
    if (copy < count) {
        if (attempt) return {0};
        bad_arg();
    }
    return {attempt ? 1u : count, 0, count};
}

bool bind_constrained_rune(const Module& module, uint32_t token, uint32_t constraint,
                           Call& result) {
    // C# emits constrained. Rune followed by a callvirt to the Object declaration.
    // The same MemberRef in an unconstrained call must not select this override.
    const auto rid = token & 0xffffffu;
    const auto type = constraint & 0xffffffu;
    const auto& tables = module.tables;
    if (token >> 24 != 0x0a || !rid || rid > tables.count(10) ||
        constraint >> 24 != 1 || !type || type > tables.count(1) ||
        !runtime_type(module, type, "Rune", "System.Text")) return false;
    const auto parent = tables.get(10, rid, 0);
    if ((parent & 7u) != 1 || !runtime_type(module, parent >> 3, "Object")) return false;
    const auto name = tables.string(tables.get(10, rid, 1));
    Shape shape(module, tables.blob(tables.get(10, rid, 2)));
    if (name != "ToString" || !shape.end({0x20, 0, String})) return false;
    result = {{{Kind::String}, {}, true}, {Kind::Rune}, token,
              Builtin::Rune, static_cast<uint32_t>(Op::ToString)};
    return true;
}

RuneResult rune_call(uint32_t id, uint32_t receiver, uint32_t x) {
    const auto op = static_cast<Op>(id);
    RuneResult result;
    auto& bits = result.bits;
    switch (op) {
    case Op::ToString: result.string = char_string(CharOp::ConvertFromUtf32, receiver); break;
    case Op::Lower: bits = char_case(x, false); break;
    case Op::Upper: bits = char_case(x, true); break;
    default: throw CharError{"System.InvalidProgramException"};
    }
    return result;
}

}  // namespace novaclr::vm::typed

#include "vm/typed/linked_encoding.inc"
