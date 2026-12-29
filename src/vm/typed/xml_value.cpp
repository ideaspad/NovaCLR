#include "vm/typed/strings.h"
#include "vm/typed/xml_value.h"
#include "vm/typed/io_reader.h"
#include "vm/typed/io_writer.h"
#include "vm/typed/io_record.h"
#include "vm/typed/array_bind.h"
#include "vm/typed/bind_extension.h"
#include "vm/typed/char_bind.h"
#include "vm/typed/decimal_value.h"
#include "vm/typed/exception_catalog.h"
#include "vm/typed/guid_value.h"
#include "vm/typed/rune.h"

#include <algorithm>
#include <iterator>

namespace novaclr::vm::typed {
namespace {

using Text = std::u16string_view;
enum Op : uint32_t {
    IsChar, IsSpace, IsPublic, IsStart, IsName, IsPair,
    CheckChars, CheckSpace, CheckPublic, CheckToken, CheckName, CheckLocal, CheckNmtoken,
    Encode, Local, NmToken, Decode,
    ReaderName, ReaderToken, QualifiedName, MakeValid, MakeCamel, MakePascal
};
constexpr std::string_view operations[] = {
    "IsXmlChar", "IsWhitespaceChar", "IsPublicIdChar", "IsStartNCNameChar", "IsNCNameChar",
    "IsXmlSurrogatePair", "VerifyXmlChars", "VerifyWhitespace", "VerifyPublicId", "VerifyTOKEN",
    "VerifyName", "VerifyNCName", "VerifyNMTOKEN", "EncodeName", "EncodeLocalName",
    "EncodeNmToken", "DecodeName"
};
constexpr std::string_view conversions[] = {
    "", "", "ToBoolean", "ToChar", "ToSByte", "ToByte", "ToInt16", "ToUInt16",
    "ToInt32", "ToUInt32", "ToInt64", "ToUInt64", "ToSingle", "ToDouble", "", "ToDecimal", "ToTimeSpan"
};
constexpr uint8_t text = 14, decimal = 15, duration = 16;

Type project(uint8_t tag) {
    switch (tag) {
    case 10: case 11: return {Kind::I64};
    case 12: return {Kind::F32};
    case 13: return {Kind::F64};
    case text: return {Kind::String};
    case decimal: return {Kind::Decimal};
    case duration: return {Kind::TimeSpan};
    default: return {Kind::I32};
    }
}

bool consume(Shape& shape, uint8_t tag) {
    if (tag == decimal) return shape.take({0x11}) && shape.runtime("Decimal");
    if (tag == duration) return shape.take({0x11}) && shape.runtime("TimeSpan");
    return shape.take({tag});
}

struct Range { char16_t first, last; int category; };
constexpr Range names[] = {
#include "vm/typed/xml_ranges.inc"
};

int name_class(char16_t c) {
    const auto it = std::lower_bound(std::begin(names), std::end(names), c,
        [](const Range& range, char16_t unit) { return range.last < unit; });
    return it != std::end(names) && it->first <= c ? it->category : 0;
}

bool reader_name(Text input, bool token) {
    if (input.empty()) return false;
    for (const auto c : input) {
        if (c != u':' && name_class(c) < (token ? 1 : 2)) return false;
        token = true;
    }
    return true;
}

std::u16string code_identifier(uint32_t op, Text input) {
    std::u16string name;
    for (const auto c : input) {
        const auto category = char_value(CharOp::GetUnicodeCategory, c);
        // Letter categories, nonspacing and spacing marks, decimal digits and connectors.
        if (category > 6 && category != 8 && category != 18) continue;
        if (name.empty() && category == 8) name = u"Item";
        name.push_back(c);
        if (name.size() == 511) break;
    }
    if (name.empty()) name = u"Item";
    if (op == MakeValid) return name;
    if (name.size() > 2 && !char_value(op == MakePascal ? CharOp::IsLower : CharOp::IsUpper, name.front()))
        return name;
    const auto count = name.size() <= 2 ? name.size() : 1;
    for (size_t i = 0; i < count; ++i)
        name[i] = static_cast<char16_t>(char_case(name[i], op == MakePascal));
    return name;
}

bool pair(char16_t high, char16_t low) {
    return high >= 0xd800 && high <= 0xdbff && low >= 0xdc00 && low <= 0xdfff;
}

bool whitespace(char16_t c) { return c == 9 || c == 10 || c == 13 || c == 32; }
bool xml_char(char16_t c) {
    return whitespace(c) || (c >= 32 && c < 0xd800) || (c >= 0xe000 && c <= 0xfffd);
}

bool public_id(char16_t c) {
    return (c >= u'0' && c <= u'9') || (c >= u'a' && c <= u'z') || (c >= u'A' && c <= u'Z') ||
        Text(u" \r\n-'()+,./:=?;!*#@$_%").find(c) != Text::npos;
}

void check(uint32_t op, Text input) {
    if (input.empty() && (op == CheckName || op == CheckLocal))
        throw StorageError{6, "System.ArgumentException"};
    if (input.empty() && op == CheckNmtoken) throw StorageError{6, "System.Xml.XmlException"};
    for (size_t i = 0; i < input.size(); ++i) {
        const auto c = input[i];
        bool ok;
        if (op == CheckChars) {
            if (i + 1 < input.size() && pair(c, input[i + 1])) { ++i; continue; }
            ok = xml_char(c);
        } else if (op == CheckPublic) ok = public_id(c);
        else if (op == CheckSpace) ok = whitespace(c);
        else if (op == CheckToken) {
            ok = c != 9 && c != 10 && c != 13 &&
                (c != u' ' || (i && i + 1 < input.size() && input[i - 1] != u' '));
        } else {
            ok = (c == u':' && op != CheckLocal) || name_class(c) >= (!i && op != CheckNmtoken ? 2 : 1);
        }
        if (!ok) throw StorageError{6, "System.Xml.XmlException"};
    }
}

size_t escape(Text input, uint32_t& value) {
    if (input.size() < 7 || input[0] != u'_' || (input[1] != u'x' && input[1] != u'X')) return 0;
    value = 0;
    for (size_t i = 2; i < 10 && i < input.size(); ++i) {
        const auto c = input[i];
        if (i == 6 && c == u'_') return 7;
        value <<= 4;
        if (c >= u'0' && c <= u'9') value += c - u'0';
        else if (c >= u'A' && c <= u'F') value += c - u'A' + 10;
        else if (c >= u'a' && c <= u'f') value += c - u'a' + 10;
        else return 0;
    }
    return input.size() >= 11 && input[10] == u'_' ? 11 : 0;
}

uint32_t transform_name(uint32_t op, uint32_t id, Text input, StringPool& strings) {
    std::u16string output;
    size_t start = 0;
    for (size_t i = 0; i < input.size(); ++i) {
        const auto c = input[i];
        uint32_t code = 0;
        const auto length = c == u'_' ? escape(input.substr(i), code) : 0;
        if (op == Decode) {
            if (!length) continue;
            // DecodeName accumulates eight hex digits as a signed Int32.
            // Negative values follow the single UTF-16 unit conversion.
            if (code & 0x80000000u) code &= 0xffffu;
            if (code > 0x10ffff) continue;
            output.append(input.substr(start, i - start));
            if (code < 0x10000) output.push_back(static_cast<char16_t>(code));
            else {
                code -= 0x10000;
                output.push_back(static_cast<char16_t>(0xd800 + (code >> 10)));
                output.push_back(static_cast<char16_t>(0xdc00 + (code & 1023)));
            }
            i += length - 1;
        } else {
            if (!length && ((c == u':' && op != Local) ||
                name_class(c) >= (!i && op != NmToken ? 2 : 1))) continue;
            output.append(input.substr(start, i - start));
            code = c;
            if (i + 1 < input.size() && pair(c, input[i + 1]))
                code = 0x10000u + ((c - 0xd800u) << 10) + input[++i] - 0xdc00u;
            output += u"_x";
            for (int shift = code > 65535 ? 28 : 12; shift >= 0; shift -= 4)
                output.push_back(u"0123456789ABCDEF"[(code >> shift) & 15]);
            output.push_back(u'_');
            if (output.size() > 0x800000u) throw StorageError{7, "XML name length"};
        }
        start = i + 1;
    }
    if (!start) return id;
    output.append(input.substr(start));
    return strings.create(output);
}

constexpr uint64_t ticks_per_second = 10000000;

// XSD durations accept String.Trim whitespace, unlike the XML name checks.
bool trim_space(char16_t c) {
    return (c >= 9 && c <= 13) || c == 32 || c == 0x85 || c == 0xa0 || c == 0x1680 ||
        (c >= 0x2000 && c <= 0x200a) || c == 0x2028 || c == 0x2029 || c == 0x202f ||
        c == 0x205f || c == 0x3000;
}

uint64_t parse_duration(Text input) {
    const StorageError invalid{6, "System.FormatException"};
    while (!input.empty() && trim_space(input.front())) input.remove_prefix(1);
    while (!input.empty() && trim_space(input.back())) input.remove_suffix(1);
    auto take = [&](char16_t c) {
        if (input.empty() || input.front() != c) return false;
        input.remove_prefix(1);
        return true;
    };
    auto digit = [&] { return !input.empty() && input.front() >= u'0' && input.front() <= u'9'; };
    const bool negative = take(u'-');
    if (!take(u'P') || input.empty()) throw invalid;
    uint64_t parts[6]{}, fraction = 0;
    size_t next = 0;
    bool time = false;
    while (!input.empty()) {
        if (!time && take(u'T')) {
            time = true;
            next = 3;
        }
        const bool number = digit();
        uint64_t value = 0;
        while (digit()) {
            value = value * 10 + (input.front() - u'0');
            if (value > INT32_MAX) throw invalid;
            input.remove_prefix(1);
        }
        if (time && take(u'.')) {
            uint64_t place = ticks_per_second;
            while (digit()) {
                place /= 10;
                fraction += (input.front() - u'0') * place;
                input.remove_prefix(1);
            }
            next = 5;
        } else if (!number) throw invalid;
        const size_t limit = time ? 6 : 3;
        while (next < limit && !take(u"YMDHMS"[next])) ++next;
        if (next == limit) throw invalid;
        parts[next++] = value;
    }
    // Whole years (including groups of 12 months) are 365 days, remaining months 30 days.
    const uint64_t days = (parts[0] + parts[1] / 12) * 365 + parts[1] % 12 * 30 + parts[2];
    const uint64_t seconds = ((days * 24 + parts[3]) * 60 + parts[4]) * 60 + parts[5];
    const uint64_t maximum = uint64_t{INT64_MAX} + negative;
    if (seconds > (maximum - fraction) / ticks_per_second) throw StorageError{6, "System.OverflowException"};
    const uint64_t ticks = seconds * ticks_per_second + fraction;
    return negative ? uint64_t{0} - ticks : ticks;
}

std::u16string format_duration(uint64_t bits) {
    const bool negative = bits >> 63 != 0;
    const uint64_t ticks = negative ? uint64_t{0} - bits : bits;
    const uint64_t seconds = ticks / ticks_per_second;
    uint64_t fraction = ticks % ticks_per_second;
    std::u16string output = negative ? u"-P" : u"P";
    auto append = [&](uint64_t value, char16_t unit) {
        if (!value) return;
        const auto digits = std::to_string(value);
        output.append(digits.begin(), digits.end());
        output.push_back(unit);
    };
    append(seconds / 86400, u'D');
    if (ticks && !(seconds % 86400) && !fraction) return output;
    output.push_back(u'T');
    append(seconds / 3600 % 24, u'H');
    append(seconds / 60 % 60, u'M');
    if (fraction || seconds % 60 || !ticks) {
        if (seconds % 60 >= 10) output.push_back(static_cast<char16_t>(u'0' + seconds % 60 / 10));
        output.push_back(static_cast<char16_t>(u'0' + seconds % 10));
        if (fraction) output.push_back(u'.');
        for (auto place = ticks_per_second / 10; fraction; place /= 10) {
            output.push_back(static_cast<char16_t>(u'0' + fraction / place));
            fraction %= place;
        }
        output.push_back(u'S');
    }
    return output;
}

}  // namespace

#include "vm/typed/xml_settings.inc"

bool bind_xml_value(const BindingRequest& request, Call& result) {
    if (request.instantiated || request.method_arity || (request.parent & 7u) != 1) return false;
    const auto row = request.parent >> 3;
    const auto xml = exception_catalog::Scope::XmlReaderWriter;
    if (request.name == "IsName" || request.name == "IsNameToken") {
        if (!assembly_type_ref(request.module, row, "XmlReader", "System.Xml", xml) ||
            !request.shape.end({0, 1, 2, text})) return false;
        const auto op = request.name == "IsName" ? ReaderName : ReaderToken;
        result = {{{Kind::I32}, {{Kind::String}}, false}, {}, request.token, Builtin::ConvertValue,
                  xml_value_base + op};
        return true;
    }
    if (request.name == "ToString" && request.shape.end({0, 2, text, text, text}) &&
        assembly_type_ref(request.module, row, "XmlQualifiedName", "System.Xml", xml)) {
        result = {{{Kind::String}, {{Kind::String}, {Kind::String}}, false}, {}, request.token,
                  Builtin::ConvertValue, xml_value_base + QualifiedName};
        return true;
    }
    const auto settings = xml_settings_type(request.module, row);
    if (settings.kind == Kind::XmlSettings) return bind_settings(request, settings, result);
    if (request.name == "MakeValid" || request.name == "MakeCamel" || request.name == "MakePascal") {
        constexpr auto serializer = "System.Xml.XmlSerializer, Version=10.0.0.0, Culture=neutral, "
            "PublicKeyToken=b03f5f7f11d50a3a, Flags=0";
        if (!assembly_type_ref(request.module, row, "CodeIdentifier", "System.Xml.Serialization", serializer) ||
            !request.shape.end({0, 1, text, text})) return false;
        const auto op = request.name == "MakeValid" ? MakeValid : request.name == "MakeCamel" ? MakeCamel : MakePascal;
        result = {{{Kind::String}, {{Kind::String}}, false}, {}, request.token,
                  Builtin::ConvertValue, xml_value_base + op};
        return true;
    }
    if (!assembly_type_ref(request.module, row, "XmlConvert", "System.Xml", xml)) return false;
    for (uint32_t i = 0; i < std::size(operations); ++i) {
        if (request.name != operations[i]) continue;
        const auto type = project(i < CheckChars ? 3 : text);
        Signature sig{type, {type}, false};
        if (i == IsPair) {
            if (!request.shape.end({0, 2, 2, 3, 3})) return false;
            sig.parameters.push_back(type);
        } else if (i < CheckChars ? !request.shape.end({0, 1, 2, 3}) :
                                   !request.shape.end({0, 1, text, text})) return false;
        result = {std::move(sig), {}, request.token, Builtin::ConvertValue, xml_value_base + i};
        return true;
    }
    const bool format = request.name == "ToString";
    for (uint8_t tag = 2; tag <= duration; ++tag) {
        if (tag == text || (!format && request.name != conversions[tag])) continue;
        const auto from = format ? tag : text, to = format ? text : tag;
        auto shape = request.shape;
        if (!shape.take({0, 1}) || !consume(shape, to) || !consume(shape, from) || !shape.end()) continue;
        result = {{project(to), {project(from)}, false}, {}, request.token, Builtin::ConvertValue,
                  xml_value_base + (uint32_t{to} << 8) + from};
        return true;
    }
    return false;
}

uint32_t xml_value(const Call& call, const ConvertArgument* args, StringPool& strings,
                   DecimalValues& decimals, ConvertResult& result) {
    const auto op = call.id - xml_value_base;
    const auto id = args[0].id();
    const auto c = static_cast<char16_t>(id);
    if (op < CheckChars) {
        if (op == IsChar) result.bits = xml_char(c);
        if (op == IsSpace) result.bits = whitespace(c);
        if (op == IsPublic) result.bits = public_id(c);
        if (op == IsStart) result.bits = name_class(c) == 2;
        if (op == IsName) result.bits = name_class(c) != 0;
        if (op == IsPair) result.bits = pair(static_cast<char16_t>(args[1].id()), c);
        return 0;
    }
    if (op <= Decode) {
        if (!id && op != CheckToken && op < Encode) throw StorageError{6, "System.ArgumentNullException"};
        if (id && op < Encode) check(op, strings.text(id));
        result.bits = id && op >= Encode ? transform_name(op, id, strings.text(id), strings) : id;
        return 0;
    }
    if (op == QualifiedName) {
        const auto ns = args[1].id();
        if (!ns || strings.text(ns).empty()) result.bits = id;
        else {
            std::u16string output(strings.text(ns));
            output.push_back(u':');
            if (id) output.append(strings.text(id));
            result.bits = strings.create(output);
        }
        return 0;
    }
    if (op == ReaderName || op == ReaderToken) {
        if (!id) throw StorageError{6, "System.ArgumentNullException"};
        result.bits = reader_name(strings.text(id), op == ReaderToken);
        return 0;
    }
    if (op >= MakeValid && op <= MakePascal) {
        if (!id) throw StorageError{6, "System.ArgumentNullException"};
        result.bits = strings.create(code_identifier(op, strings.text(id)));
        return 0;
    }
    const auto to = op >> 8, from = op & 255;
    if (to == duration) {
        result.bits = parse_duration(id ? strings.text(id) : Text{});
        return 0;
    }
    if (to == text) {
        if (from == duration) result.bits = strings.create(format_duration(args[0].value.bits));
        else if (from == 2) result.bits = strings.create(id ? u"true" : u"false");
        else if (from == 12 && (id & 0x7fffffffu) == 0x7f800000u)
            result.bits = strings.create(id >> 31 ? u"-INF" : u"INF");
        else if (from == 13 && (args[0].value.bits & 0x7fffffffffffffffull) == 0x7ff0000000000000ull)
            result.bits = strings.create(args[0].value.bits >> 63 ? u"-INF" : u"INF");
        else return op;
        return 0;
    }
    if (!id) throw StorageError{6, to == 2 ? "System.FormatException" : "System.ArgumentNullException"};
    Text input = strings.text(id);
    if (to == 3) return op;
    while (!input.empty() && whitespace(input.front())) input.remove_prefix(1);
    while (!input.empty() && whitespace(input.back())) input.remove_suffix(1);
    if (to == 2) {
        if (input == u"1" || input == u"true") result.bits = 1;
        else if (input == u"0" || input == u"false") result.bits = 0;
        else throw StorageError{6, "System.FormatException"};
        return 0;
    }
    if (to == decimal) {
        result.bits = decimals.parse(strings.text(id), 1u | 2u | 4u | 32u).bits; // whitespace, sign and decimal point
        return 0;
    }
    if (to == 12 || to == 13) {
        if (input == u"INF" || input == u"-INF") {
            const bool minus = input.front() == u'-';
            result.bits = to == 12 ? (minus ? 0xff800000ull : 0x7f800000ull) :
                                     (minus ? 0xfff0000000000000ull : 0x7ff0000000000000ull);
            return 0;
        }
        if (input.find(u',') != Text::npos) throw StorageError{6, "System.FormatException"};
    } else if ((to & 1u) && input.find_first_of(u"+-") != Text::npos)
        throw StorageError{6, "System.FormatException"};
    return op;
}

}  // namespace novaclr::vm::typed
