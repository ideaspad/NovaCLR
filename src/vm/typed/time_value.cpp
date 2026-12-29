#include "vm/typed/time_value.h"
#include "vm/typed/component_convert.h"

#include "vm/typed/regex_types.h"
#include "vm/typed/char_bind.h"
#include "vm/typed/storage.h"
#include "vm/typed/strings.h"

#include <cstring>

#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#elif defined(__EMSCRIPTEN__)
#include <emscripten.h>

// Emscripten clock() advances during idle waits. On Node, request the
// process CPU counters directly and keep all unit conversion in native code.
EM_JS(double, novaclr_process_cpu_microseconds, (), {
    if (typeof process !== 'object' || !process || typeof process.cpuUsage !== 'function') return -1;
    const usage = process.cpuUsage();
    return usage.user + usage.system;
});
#elif defined(__unix__) || defined(__APPLE__)
#include <sys/resource.h>
#endif

namespace novaclr::vm::typed {
namespace {

constexpr Type integer{Kind::I32};
constexpr Type boolean{Kind::NullableBool};
constexpr Type interval{Kind::TimeSpan};
constexpr Type text{Kind::String};
using Op = TimeValueOp;

// Exact CLI tags keep Boolean distinct from the Int32 evaluation stack.
enum class IntervalOp : uint32_t {
    Ctor = static_cast<uint32_t>(Op::FirstIntervalOperation),
    Ticks, Days, Hours, Minutes, Seconds, Milliseconds, Microseconds, Nanoseconds,
    TotalDays, TotalHours, TotalMinutes, TotalSeconds, TotalMilliseconds, TotalMicroseconds, TotalNanoseconds,
    FromDays, FromHours, FromMinutes, FromSeconds, FromMilliseconds, FromMicroseconds,
    FromTicks, Add, Subtract, Compare, Equal, NotEqual, Less, Greater, LessEqual, GreaterEqual,
    Positive, Negate, Duration,
    // Keep retired property, factory, arithmetic, comparison, scaling, equality,
    // and hash IDs reserved so later trace IDs stay stable.
    Multiply, ReverseMultiply, Divide, Ratio, Hash, Format,
    Zero, Minimum, Maximum, Parse, TryParse, ParseExact, TryParseExact, TryFormat,
    InfiniteMatchTimeout,
    InfiniteTimeout,
};
using Iv = IntervalOp;
enum Tag : uint8_t {
    End, Void = 1, Bool = 2, Long = 10, String = 14, OutTime = 16, Time = 17,
    Provider = 18, Styles, TextSpan, CharTarget, ByteTarget, CountOut, Formats
};
struct IntervalMethod {
    std::string_view name;
    Iv op;
    bool instance;
    Tag result;
    Tag parameters[6] = {};
};

constexpr IntervalMethod methods[] = {
    {".ctor", Iv::Ctor, true, Void, {Long}},
    {"ToString", Iv::Format, true, String},
    {"ToString", Iv::Format, true, String, {String}},
    {"ToString", Iv::Format, true, String, {String, Provider}},
    {"Parse", Iv::Parse, false, Time, {String}},
    {"Parse", Iv::Parse, false, Time, {String, Provider}},
    {"TryParse", Iv::TryParse, false, Bool, {String, OutTime}},
    {"TryParse", Iv::TryParse, false, Bool, {String, Provider, OutTime}},
    {"ParseExact", Iv::ParseExact, false, Time, {String, String, Provider}},
    {"TryParseExact", Iv::TryParseExact, false, Bool, {String, String, Provider, OutTime}},
    {"ParseExact", Iv::ParseExact, false, Time, {String, String, Provider, Styles}},
    {"TryParseExact", Iv::TryParseExact, false, Bool, {String, String, Provider, Styles, OutTime}},
    {"Parse", Iv::Parse, false, Time, {TextSpan, Provider}},
    {"TryParse", Iv::TryParse, false, Bool, {TextSpan, OutTime}},
    {"TryParse", Iv::TryParse, false, Bool, {TextSpan, Provider, OutTime}},
    {"ParseExact", Iv::ParseExact, false, Time, {TextSpan, TextSpan, Provider, Styles}},
    {"TryParseExact", Iv::TryParseExact, false, Bool, {TextSpan, TextSpan, Provider, OutTime}},
    {"TryParseExact", Iv::TryParseExact, false, Bool, {TextSpan, TextSpan, Provider, Styles, OutTime}},
    {"ParseExact", Iv::ParseExact, false, Time, {String, Formats, Provider}},
    {"ParseExact", Iv::ParseExact, false, Time, {String, Formats, Provider, Styles}},
    {"ParseExact", Iv::ParseExact, false, Time, {TextSpan, Formats, Provider, Styles}},
    {"TryParseExact", Iv::TryParseExact, false, Bool, {String, Formats, Provider, OutTime}},
    {"TryParseExact", Iv::TryParseExact, false, Bool, {String, Formats, Provider, Styles, OutTime}},
    {"TryParseExact", Iv::TryParseExact, false, Bool, {TextSpan, Formats, Provider, OutTime}},
    {"TryParseExact", Iv::TryParseExact, false, Bool, {TextSpan, Formats, Provider, Styles, OutTime}},
    {"TryFormat", Iv::TryFormat, true, Bool, {CharTarget, CountOut, TextSpan, Provider}},
    {"TryFormat", Iv::TryFormat, true, Bool, {ByteTarget, CountOut, TextSpan, Provider}}
};

Type stack_type(Tag tag) {
    switch (tag) {
    case Time: return interval;
    case OutTime: return {Kind::TimeSpanAddress};
    case Provider: return {Kind::InvariantCulture};
    case TextSpan: return {Kind::ReadOnlyCharSpan};
    case CharTarget: return {Kind::CharSpan};
    case ByteTarget: return {Kind::ByteSpan};
    case CountOut: return {Kind::ByRef};
    case Formats: return {Kind::StringArray};
    case Long: return {Kind::I64};
    case String: return text;
    case Bool: case Styles: return integer;
    default: return {};
    }
}

bool match_type(Shape& signature, Tag tag) {
    if (tag == Formats) return signature.take({0x1d, 0x0e});
    if (tag == CountOut) return signature.take({0x10, 0x08});
    if (tag == TextSpan || tag == CharTarget || tag == ByteTarget) {
        return signature.take({0x15, 0x11}) &&
               signature.runtime(tag == TextSpan ? "ReadOnlySpan`1" : "Span`1") &&
               signature.take({1, static_cast<uint8_t>(tag == ByteTarget ? 0x05 : 0x03)});
    }
    if (tag == Styles) return signature.take({0x11}) && signature.runtime("TimeSpanStyles", "System.Globalization");
    if (!signature.take({static_cast<uint8_t>(tag)})) return false;
    if (tag == OutTime) return signature.take({0x11}) && signature.runtime("TimeSpan");
    if (tag == Provider) return signature.runtime("IFormatProvider");
    return tag != Time || signature.runtime("TimeSpan");
}

bool match_interval(uint32_t token, std::string_view name, Shape signature, Call& result) {
    for (const auto& method : methods) {
        if (method.name != name) continue;
        uint8_t count = 0;
        while (count < 6 && method.parameters[count] != End) ++count;
        auto sig = signature;
        if (!sig.take({static_cast<uint8_t>(method.instance ? 0x20 : 0), count}) ||
            !match_type(sig, method.result)) continue;
        uint8_t i = 0;
        while (i < count && match_type(sig, method.parameters[i])) ++i;
        if (i != count || !sig.end()) continue;
        result = {{stack_type(method.result), {}, method.instance}, method.instance ? interval : Type{},
                  token, Builtin::TimeValue, static_cast<uint32_t>(method.op)};
        for (i = 0; i < count; ++i) result.signature.parameters.push_back(stack_type(method.parameters[i]));
        return true;
    }
    return false;
}

bool boolean_owner(const BindingRequest& request) {
    const auto row = request.parent >> 3;
    const auto& tables = request.module.tables;
    if ((request.parent & 7) != 4 || !row || row > tables.count(27)) return false;
    Shape type(request.module, tables.blob(tables.get(27, row, 0)));
    return type.take({0x15, 0x11}) && type.runtime("Nullable`1") && type.end({1, 2});
}

}  // namespace

bool bind_time_value(const BindingRequest& request, Call& result) {
    if (request.instantiated || request.method_arity) return false;
    const auto bind = [&](Op op, Type owner, Type ret, std::initializer_list<Type> args = {}) {
        result = {{ret, args, owner.kind != Kind::Void}, owner, request.token,
                  Builtin::TimeValue, static_cast<uint32_t>(op)};
        return true;
    };
    const auto name = request.name;
    auto shape = request.shape;
    if (request.runtime_owner("AppDomain")) {
        const Type domain{Kind::AppDomain, 0x01000000u | (request.parent >> 3)};
        if (name == "get_MonitoringTotalProcessorTime" && shape.take({0x20, 0, 0x11}) &&
            shape.runtime("TimeSpan") && shape.end()) {
            return bind(Op::ProcessorTime, domain, interval);
        }
        if (name == "IsCompatibilitySwitchSet" && shape.take({0x20, 1, 0x15, 0x11}) &&
            shape.runtime("Nullable`1") && shape.end({1, 2, 0x0e})) {
            return bind(Op::Switch, domain, boolean, {text});
        }
    } else if (request.runtime_owner("AppContext")) {
        if (name == "TryGetSwitch" && shape.end({0, 2, 2, 0x0e, 0x10, 2})) {
            return bind(Op::TryGetSwitch, {}, integer, {text, {Kind::ByRef, 2}});
        }
        if (name == "SetSwitch" && shape.end({0, 2, 1, 0x0e, 2})) {
            return bind(Op::SetSwitch, {}, {}, {text, integer});
        }
    } else if (request.runtime_owner("TimeSpan")) {
        return match_interval(request.token, name, shape, result);
    } else if (boolean_owner(request)) {
        if (name == "get_HasValue" && shape.end({0x20, 0, 2})) {
            return bind(Op::HasValue, boolean, integer);
        }
        if (name == "get_Value" && shape.end({0x20, 0, 0x13, 0})) {
            return bind(Op::Value, boolean, integer);
        }
        if (name == "GetValueOrDefault") {
            if (shape.end({0x20, 0, 0x13, 0})) return bind(Op::Default, boolean, integer);
            if (shape.end({0x20, 1, 0x13, 0, 0x13, 0})) return bind(Op::Fallback, boolean, integer, {integer});
        }
    }
    return false;
}

bool bind_time_field(const Module& module, uint32_t token, Call& result) {
    const auto& tables = module.tables;
    const auto row = token & 0xffffffu;
    if (token >> 24 != 10 || !row || row > tables.count(10)) return false;
    const auto parent = tables.get(10, row, 0);
    if ((parent & 7) != 1) return false;
    const bool infinite = assembly_type_ref(module, parent >> 3, "Regex", regex_bcl::domain, regex_bcl::identity);
    const bool timeout = runtime_type(module, parent >> 3, "Timeout", "System.Threading");
    if (!timeout && !infinite && !runtime_type(module, parent >> 3, "TimeSpan")) return false;
    Shape sig(module, tables.blob(tables.get(10, row, 2)));
    if (!sig.take({6}) || !match_type(sig, Time) || !sig.end()) return false;
    const auto name = tables.string(tables.get(10, row, 1));
    if (infinite) {
        if (name != "InfiniteMatchTimeout") return false;
        result = {{interval, {}, false}, {}, token, Builtin::TimeField, static_cast<uint32_t>(Iv::InfiniteMatchTimeout)};
        return true;
    }
    if (timeout) {
        if (name != "InfiniteTimeSpan") return false;
        result = {{interval, {}, false}, {}, token, Builtin::TimeField, static_cast<uint32_t>(Iv::InfiniteTimeout)};
        return true;
    }
    if (name != "Zero" && name != "MinValue" && name != "MaxValue") return false;
    const auto op = name == "Zero" ? Iv::Zero : name == "MinValue" ? Iv::Minimum : Iv::Maximum;
    result = {{interval, {}, false}, {}, token, Builtin::TimeField, static_cast<uint32_t>(op)};
    return true;
}

bool bind_constrained_time(const Module& module, uint32_t token, uint32_t constraint, Call& result) {
    const auto& tables = module.tables;
    const auto row = token & 0xffffffu;
    if (token >> 24 != 10 || !row || row > tables.count(10) || constraint >> 24 != 1 ||
        !runtime_type(module, constraint & 0xffffffu, "TimeSpan")) return false;
    const auto parent = tables.get(10, row, 0);
    if ((parent & 7) != 1 || !runtime_type(module, parent >> 3, "Object")) return false;
    const auto name = tables.string(tables.get(10, row, 1));
    Call candidate;
    if (name != "ToString" ||
        !match_interval(token, name, Shape(module, tables.blob(tables.get(10, row, 2))), candidate) ||
        !candidate.signature.parameters.empty()) return false;
    result = candidate;
    return true;
}

bool bind_linked_constrained_time(const Module& module, uint32_t token, uint32_t constraint, Call& result) {
    const auto& tables = module.tables;
    const auto row = token & 0xffffffu;
    if (token >> 24 != 10 || !row || row > tables.count(10) || constraint >> 24 != 1 ||
        !runtime_type(module, constraint & 0xffffffu, "TimeSpan")) return false;
    const auto parent = tables.get(10, row, 0);
    if ((parent & 7) != 1 || !runtime_type(module, parent >> 3, "Object")) return false;
    const auto name = tables.string(tables.get(10, row, 1));
    Shape sig(module, tables.blob(tables.get(10, row, 2)));
    if (name == "GetHashCode" && sig.end({0x20, 0, 8})) {
        result = {{integer, {}, true}, interval, token, Builtin::None, 0};
        return true;
    }
    if (name == "Equals" && sig.end({0x20, 1, 2, 0x1c})) {
        result = {{integer, {{Kind::Object}}, true}, interval, token, Builtin::None, 0};
        return true;
    }
    return false;
}

bool time_constructor(const Call& call) {
    return call.builtin == Builtin::TimeValue && call.id == static_cast<uint32_t>(Iv::Ctor);
}

Number interval_field(const Call& call) {
    switch (static_cast<Iv>(call.id)) {
    case Iv::InfiniteMatchTimeout: return {Kind::TimeSpan, UINT64_MAX - 9999u};
    case Iv::Zero: return {Kind::TimeSpan, 0};
    case Iv::InfiniteTimeout: return {Kind::TimeSpan, static_cast<uint64_t>(-10000)};
    case Iv::Minimum: return {Kind::TimeSpan, uint64_t{1} << 63};
    case Iv::Maximum: return interval_maximum;
    default: throw StorageError{3, "invalid TimeSpan field"};
    }
}

namespace {

constexpr int64_t units[] = {864000000000, 36000000000, 600000000, 10000000, 10000, 10};

int64_t signed_ticks(uint64_t bits) {
    int64_t value = 0;
    std::memcpy(&value, &bits, sizeof(value));
    return value;
}

Number duration(int64_t value) {
    return {Kind::TimeSpan, static_cast<uint64_t>(value)};
}

Number scalar(int64_t value) {
    return {Kind::I32, static_cast<uint32_t>(value)};
}

[[noreturn]] void overflow() {
    throw StorageError{6, "System.OverflowException"};
}

using View = std::u16string_view;
enum class ParseStatus { Ok, Invalid, Range };

struct Parts {
    uint32_t fields[5] = {}; // days, hours, minutes, seconds, fractional ticks
    bool negative = false;

    ParseStatus convert(Number& result) const {
        if (fields[0] > 10675199 || fields[1] > 23 || fields[2] > 59 || fields[3] > 59) {
            return ParseStatus::Range;
        }
        uint64_t magnitude = fields[4];
        for (size_t i = 0; i < 4; ++i) magnitude += static_cast<uint64_t>(units[i]) * fields[i];
        if (magnitude > static_cast<uint64_t>(INT64_MAX) + (negative ? 1u : 0u)) return ParseStatus::Range;
        result = {Kind::TimeSpan, negative ? uint64_t{0} - magnitude : magnitude};
        return ParseStatus::Ok;
    }
};

Parts split(int64_t ticks) {
    const bool negative = ticks < 0;
    const uint64_t raw = static_cast<uint64_t>(ticks);
    const auto magnitude = negative ? uint64_t{0} - raw : raw;
    Parts p;
    p.negative = negative;
    p.fields[0] = static_cast<uint32_t>(magnitude / units[0]);
    p.fields[1] = static_cast<uint32_t>(magnitude / units[1] % 24);
    p.fields[2] = static_cast<uint32_t>(magnitude / units[2] % 60);
    p.fields[3] = static_cast<uint32_t>(magnitude / units[3] % 60);
    p.fields[4] = static_cast<uint32_t>(magnitude % units[3]);
    return p;
}

void append_digits(std::u16string& out, uint32_t number, size_t width) {
    const auto s = std::to_string(number);
    if (width > s.size()) out.append(width - s.size(), u'0');
    out.append(s.begin(), s.end());
}

void append_fraction(std::u16string& out, uint32_t ticks, size_t width, bool trim) {
    const auto first = out.size();
    append_digits(out, ticks, 7);
    out.resize(first + width);
    if (trim) while (out.size() > first && out.back() == u'0') out.pop_back();
}

[[noreturn]] void invalid_format() {
    throw StorageError{6, "System.FormatException"};
}

// Both custom parsers and formatters require literal delimiters to be
// escaped or quoted. Walk the format once, without building a token array.
template<class Literal, class Field>
bool custom_format(View format, Literal literal, Field field) {
    while (!format.empty()) {
        auto c = format.front();
        format.remove_prefix(1);
        if (c == u'\\') {
            if (format.empty() || !literal(format.front())) return false;
            format.remove_prefix(1);
            continue;
        }
        if (c == u'\'' || c == u'"') {
            while (!format.empty() && format.front() != c) {
                if (format.front() == u'\\') format.remove_prefix(1);
                if (format.empty() || !literal(format.front())) return false;
                format.remove_prefix(1);
            }
            if (format.empty()) return false;
            format.remove_prefix(1);
            continue;
        }
        size_t width = 1;
        if (c == u'%') {
            if (format.empty()) return false;
            c = format.front();
            format.remove_prefix(1);
        } else {
            while (!format.empty() && format.front() == c) {
                ++width;
                format.remove_prefix(1);
            }
        }
        const size_t part = View(u"dhmsf").find(c == u'F' ? u'f' : c);
        if (part == View::npos || width > (part == 0 ? 8u : part == 4 ? 7u : 2u) ||
            !field(part, width, c == u'F')) return false;
    }
    return true;
}

bool constant_spec(View format) {
    return format == u"c" || format == u"t" || format == u"T";
}

std::u16string format_interval(int64_t ticks, View format) {
    const auto p = split(ticks);
    std::u16string out;
    if (format.size() > 1) {
        const auto literal = [&](char16_t c) { out.push_back(c); return true; };
        const auto field = [&](size_t part, size_t width, bool trim) {
            if (part == 4) append_fraction(out, p.fields[4], width, trim);
            else append_digits(out, p.fields[part], width);
            return true;
        };
        if (!custom_format(format, literal, field)) invalid_format();
        return out;
    }
    const bool short_form = format == u"g";
    const bool long_form = format == u"G";
    if (!format.empty() && !constant_spec(format) && !short_form && !long_form) invalid_format();
    if (p.negative) out.push_back(u'-');
    if (p.fields[0] || long_form) {
        append_digits(out, p.fields[0], 1);
        out.push_back(short_form || long_form ? u':' : u'.');
    }
    append_digits(out, p.fields[1], short_form ? 1 : 2);
    out.push_back(u':');
    append_digits(out, p.fields[2], 2);
    out.push_back(u':');
    append_digits(out, p.fields[3], 2);
    if (p.fields[4] || long_form) {
        out.push_back(u'.');
        append_fraction(out, p.fields[4], 7, short_form);
    }
    return out;
}

View digits(View& input, size_t max = View::npos) {
    size_t count = 0;
    while (count < input.size() && count < max && input[count] >= u'0' && input[count] <= u'9') ++count;
    const auto token = input.substr(0, count);
    input.remove_prefix(count);
    return token;
}

uint32_t decimal_part(View token) {
    uint32_t value = 0;
    for (const auto c : token) {
        if (value >= 100000000) return 1000000000;
        value = value * 10 + static_cast<uint32_t>(c - u'0');
    }
    return value;
}

uint32_t fraction_part(View token) {
    auto value = decimal_part(token.substr(0, 7));
    for (size_t i = token.size(); i < 7; ++i) value *= 10;
    if (token.size() > 7 && token[7] >= u'5') ++value;
    return value;
}

ParseStatus custom_parse(View input, View format, bool assume_negative, Number& result) {
    Parts p;
    p.negative = assume_negative;
    bool seen[5] = {};
    const auto literal = [&](char16_t c) {
        if (input.empty() || input.front() != c) return false;
        input.remove_prefix(1);
        return true;
    };
    const auto field = [&](size_t part, size_t width, bool optional) {
        if (seen[part]) return false;
        seen[part] = true;
        const auto token = digits(input, width == 1 && part != 4 ? (part == 0 ? 8 : 2) : width);
        if (token.size() < width && !optional) return false;
        p.fields[part] = part == 4 ? fraction_part(token) : decimal_part(token);
        return true;
    };
    if (!custom_format(format, literal, field) || !input.empty()) return ParseStatus::Invalid;
    return p.convert(result);
}

ParseStatus parse_interval(View input, View format, bool exact, bool assume_negative, Number& result) {
    using Status = ParseStatus;
    if (exact && format.size() > 1) return custom_parse(input, format, assume_negative, result);
    const bool constant = exact && constant_spec(format);
    const bool full = exact && format == u"G";
    if (exact && !constant && !full && format != u"g") return Status::Invalid;
    const auto blank = [constant](char16_t c) {
        return constant ? c == u' ' || c == u'\t' : char_value(CharOp::IsWhiteSpace, c) != 0;
    };
    while (!input.empty() && blank(input.front())) input.remove_prefix(1);
    while (!input.empty() && blank(input.back())) input.remove_suffix(1);
    Parts p;
    p.negative = !input.empty() && input.front() == u'-';
    if (p.negative) input.remove_prefix(1);
    View fields[5] = {};
    char16_t delimiters[4] = {};
    size_t count = 0;
    for (;;) {
        const auto token = digits(input);
        const bool omitted_seconds = count > 0 && delimiters[count - 1] == u':' &&
            !input.empty() && input.front() == u'.';
        if (token.empty() && !omitted_seconds && !(constant && count > 0 && input.empty() &&
            delimiters[count - 1] == u'.')) return Status::Invalid;
        if (decimal_part(token) >= 1000000000) {
            if (constant && count >= 3 && delimiters[count - 1] == u'.') return Status::Invalid;
            return Status::Range;
        }
        fields[count++] = token;
        if (input.empty()) break;
        if (count == 5 || (input.front() != u':' && input.front() != u'.')) return Status::Invalid;
        delimiters[count - 1] = input.front();
        input.remove_prefix(1);
    }
    const View pattern(delimiters, count - 1);
    // The full general pattern requires five numeric fields. The tokenizer
    // also recognizes ":." for the short grammar, with no seconds token.
    if (full && (pattern != u":::." || fields[3].empty())) return Status::Invalid;
    const bool colon_days = !constant && (pattern == u":::" || pattern == u":::.");
    const bool dot_days = (!exact || constant) && (pattern == u".:" || pattern == u".::" || pattern == u".::.");
    if (pattern.empty()) {
        p.fields[0] = decimal_part(fields[0]);
        return p.convert(result);
    }
    if (!colon_days && !dot_days && pattern != u":" && pattern != u"::" && pattern != u"::.") {
        return Status::Invalid;
    }
    if (pattern.back() == u'.') {
        const auto fraction = fields[--count];
        if (fraction.size() > 7 && constant) return Status::Invalid;
        if (fraction.size() > 7 && fraction.front() != u'0') return Status::Range;
        p.fields[4] = fraction_part(fraction);
    }
    const size_t offset = colon_days || dot_days ? 0 : 1;
    for (size_t i = 0; i < count; ++i) p.fields[offset + i] = decimal_part(fields[i]);
    auto status = p.convert(result);
    // The non-constant grammar retries an out-of-range h:m:s as d:h:m.
    if (status == Status::Range && pattern == u"::" && !constant) {
        p.fields[0] = p.fields[1];
        p.fields[1] = p.fields[2];
        p.fields[2] = p.fields[3];
        p.fields[3] = 0;
        status = p.convert(result);
    }
    return status;
}

View optional_text(Number argument, StringPool& strings) {
    return argument.bits ? View(strings.text(static_cast<uint32_t>(argument.bits))) : View{};
}

ParseStatus parse_formats(View input, const std::vector<uint32_t>& formats, StringPool& strings,
                          bool assume_negative, Number& value) {
    // An empty candidate stops the search. Other failures, even overflow,
    // try the next format and become FormatException if none succeeds.
    if (input.empty()) return ParseStatus::Invalid;
    for (const auto id : formats) {
        if (!id || strings.text(id).empty()) break;
        if (parse_interval(input, strings.text(id), true, assume_negative, value) == ParseStatus::Ok) {
            return ParseStatus::Ok;
        }
    }
    return ParseStatus::Invalid;
}

Number parse_value(const Call& call, const std::vector<Number>& args, StringPool& strings,
                   Number& parsed, IntervalText views) {
    const auto op = static_cast<Iv>(call.id);
    const bool exact = op == Iv::ParseExact || op == Iv::TryParseExact;
    const bool attempt = op == Iv::TryParse || op == Iv::TryParseExact;
    const bool has_styles = exact && args.size() == (attempt ? 5u : 4u);
    const auto styles = has_styles ? args[3].bits : 0;
    if (styles > 1) throw TimeArgumentError{"System.ArgumentException", u"styles"};
    const auto& types = call.signature.parameters;
    const bool span = types[0].kind == Kind::ReadOnlyCharSpan;
    const bool multiple = exact && types[1].kind == Kind::StringArray;
    const bool no_input = !span && !args[0].bits;
    const bool no_format = exact && types[1].kind != Kind::ReadOnlyCharSpan && !args[1].bits;
    Number value = duration(0);
    auto status = ParseStatus::Invalid;
    if (no_input || no_format) {
        if (!attempt) throw TimeArgumentError{"System.ArgumentNullException",
            no_input ? u"input" : multiple ? u"formats" : u"format"};
    } else {
        const View input = span ? views.input : optional_text(args[0], strings);
        if (multiple) {
            const auto& formats = strings.array(static_cast<uint32_t>(args[1].bits));
            status = parse_formats(input, formats, strings, styles == 1, value);
        } else {
            const View format = !exact ? View{} : span ? views.format : optional_text(args[1], strings);
            status = parse_interval(input, format, exact, styles == 1, value);
        }
    }
    if (attempt) {
        parsed = value;
        return scalar(status == ParseStatus::Ok);
    }
    if (status == ParseStatus::Range) overflow();
    if (status == ParseStatus::Invalid) invalid_format();
    return value;
}

}  // namespace

bool interval_try_format(const Call& call) {
    return call.builtin == Builtin::TimeValue && call.id == static_cast<uint32_t>(Iv::TryFormat);
}

Number component_convert::parse_component_time_span(std::u16string_view input) {
    Number result{};
    const auto status = parse_interval(input, {}, false, false, result);
    if (status == ParseStatus::Range) throw StorageError{6, "System.OverflowException"};
    if (status != ParseStatus::Ok) throw StorageError{6, "System.FormatException"};
    return result;
}

std::u16string interval_output(Number value, std::u16string_view format) {
    return format_interval(signed_ticks(value.bits), format);
}

bool interval_utf8_input(std::u16string_view input, std::u16string_view format, Number& result) {
    return parse_interval(input, format, true, false, result) == ParseStatus::Ok;
}

std::vector<uint8_t> interval_utf8(std::u16string_view characters) {
    // Custom TimeSpan format literals are converted one Char at a time.
    // A surrogate, including the first half of a pair, is not a scalar.
    std::vector<uint8_t> bytes;
    bytes.reserve(characters.size());
    for (const uint32_t c : characters) {
        if (c < 0x80) {
            bytes.push_back(static_cast<uint8_t>(c));
            continue;
        }
        if (c >= 0xd800 && c <= 0xdfff) throw TimeArgumentError{"System.ArgumentOutOfRangeException", u"ch"};
        if (c < 0x800) {
            bytes.push_back(static_cast<uint8_t>(0xc0 | (c >> 6)));
        } else {
            bytes.push_back(static_cast<uint8_t>(0xe0 | (c >> 12)));
            bytes.push_back(static_cast<uint8_t>(0x80 | ((c >> 6) & 63)));
        }
        bytes.push_back(static_cast<uint8_t>(0x80 | (c & 63)));
    }
    return bytes;
}

Number interval_value(const Call& call, Number receiver, const std::vector<Number>& args,
                      StringPool& strings, Number& parsed, IntervalText views) {
    const auto op = static_cast<Iv>(call.id);
    if (op >= Iv::Parse && op <= Iv::TryParseExact) return parse_value(call, args, strings, parsed, views);
    if (op == Iv::Ctor) return duration(signed_ticks(args.at(0).bits));
    if (op == Iv::Format) {
        const auto format = args.empty() ? View{} : optional_text(args[0], strings);
        return {Kind::String, strings.create(format_interval(signed_ticks(receiver.bits), format))};
    }
    throw StorageError{3, "invalid TimeSpan operation"};
}

uint64_t processor_time_ticks() {
#if defined(_WIN32)
    FILETIME started{}, ended{}, kernel{}, user{};
    if (GetProcessTimes(GetCurrentProcess(), &started, &ended, &kernel, &user)) {
        const auto ticks = [](FILETIME time) {
            return (uint64_t{time.dwHighDateTime} << 32) | time.dwLowDateTime;
        };
        return ticks(kernel) + ticks(user);
    }
#elif defined(__EMSCRIPTEN__)
    const auto micros = novaclr_process_cpu_microseconds();
    if (micros >= 0 && micros <= 9007199254740991.0) {
        return static_cast<uint64_t>(micros) * 10;
    }
#elif defined(__unix__) || defined(__APPLE__)
    rusage usage{};
    if (getrusage(RUSAGE_SELF, &usage) == 0) {
        const auto ticks = [](const timeval& time) {
            return static_cast<uint64_t>(time.tv_sec) * 10000000 +
                   static_cast<uint64_t>(time.tv_usec) * 10;
        };
        return ticks(usage.ru_utime) + ticks(usage.ru_stime);
    }
#endif
    throw StorageError{5, "process CPU time unavailable"};
}

void DomainSwitches::set(std::u16string_view key, bool value) {
    auto it = switches_.find(key);
    if (it != switches_.end()) {
        it->second = value;
        return;
    }
    if (switches_.size() >= 4096 || key.size() > 1048576 - units_) {
        throw StorageError{7, "domain switch storage limit"};
    }
    switches_.emplace(key, value);
    units_ += key.size();
}

std::optional<bool> DomainSwitches::find(std::u16string_view key) const {
    const auto it = switches_.find(key);
    if (it == switches_.end()) return std::nullopt;
    return it->second;
}

std::optional<bool> DomainSwitches::parse(std::u16string_view input) {
    const auto trim = [](char16_t c) { return !c || char_value(CharOp::IsWhiteSpace, c); };
    while (!input.empty() && trim(input.front())) input.remove_prefix(1);
    while (!input.empty() && trim(input.back())) input.remove_suffix(1);
    if (input.size() != 4 && input.size() != 5) return std::nullopt;
    const bool value = input.size() == 4;
    const auto expected = value ? u"true" : u"false";
    for (size_t i = 0; i < input.size(); ++i) {
        const char16_t c = input[i];
        if (c != expected[i] && c != expected[i] - (u'a' - u'A')) return std::nullopt;
    }
    return value;
}

}  // namespace novaclr::vm::typed
