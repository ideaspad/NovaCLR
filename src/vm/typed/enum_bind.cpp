#include "vm/typed/enum_bind.h"

#include "vm/typed/char_bind.h"
#include "vm/typed/storage.h"
#include "vm/typed/strings.h"

#include <algorithm>
#include <set>

namespace novaclr::vm::typed {
namespace {

using Op = EnumOperation;
constexpr Type i32{Kind::I32}, str{Kind::String}, object{Kind::Object}, type{Kind::RuntimeType};
constexpr Type array{Kind::Array}, names{Kind::StringArray}, chars{Kind::ReadOnlyCharSpan};

bool named(Shape& signature, std::string_view name) {
    return signature.take({0x12}) && signature.runtime(name);
}

bool char_span(Shape& signature, bool writable = false) {
    return signature.take({0x15, 0x11}) &&
           signature.runtime(writable ? "Span`1" : "ReadOnlySpan`1") && signature.take({1, 3});
}

bool parse_signature(const BindingRequest& req, Call& result, bool attempt) {
    for (const bool ignore : {false, true}) {
        auto s = req.shape;
        const uint8_t count = static_cast<uint8_t>(1 + attempt + ignore + !req.instantiated);
        if (req.instantiated ? !s.take({0x10, 1, count}) : !s.take({0, count})) continue;
        if (attempt ? !s.take({2}) : req.instantiated ? !s.take({0x1e, 0}) : !s.take({0x1c})) continue;
        Signature sig{attempt || req.instantiated ? i32 : object, {}};
        if (!req.instantiated) {
            if (!named(s, "Type")) continue;
            sig.parameters.push_back(type);
        }
        if (s.take({0x0e})) sig.parameters.push_back(str);
        else if (char_span(s)) sig.parameters.push_back(chars);
        else continue;
        if (ignore) {
            if (!s.take({2})) continue;
            sig.parameters.push_back(i32);
        }
        if (attempt) {
            if (req.instantiated) {
                if (!s.take({0x10, 0x1e, 0})) continue;
                sig.parameters.push_back({Kind::ByRef, req.method_argument_token});
            } else {
                if (!s.take({0x10, 0x1c})) continue;
                sig.parameters.push_back({Kind::ReferenceAddress, static_cast<uint32_t>(Kind::Object)});
            }
        }
        if (!s.end()) continue;
        const auto owner = req.instantiated ? Type{Kind::I32, req.method_argument_token} : Type{};
        result = {std::move(sig), owner, req.token, Builtin::EnumOperation,
                  static_cast<uint32_t>(attempt ? Op::TryParse : Op::Parse)};
        return true;
    }
    return false;
}

// Tables::string validates UTF-8 and rejects incomplete sequences.
std::u16string decode_name(std::string_view text) {
    std::u16string name;
    for (size_t i = 0; i < text.size();) {
        uint32_t point = static_cast<uint8_t>(text[i++]);
        if (point >= 0x80) {
            const unsigned tail = point < 0xe0 ? 1 : point < 0xf0 ? 2 : 3;
            point &= 0x3fu >> tail;
            for (unsigned n = 0; n < tail; ++n) {
                point = point << 6 | (text[i++] & 0x3fu);
            }
        }
        if (point > 0xffff) {
            point -= 0x10000;
            name.push_back(static_cast<char16_t>(0xd800 + (point >> 10)));
            point = 0xdc00 + (point & 0x3ffu);
        }
        name.push_back(static_cast<char16_t>(point));
    }
    return name;
}

bool literal_signature(const Module& module, uint32_t row, uint32_t owner) {
    const auto& t = module.tables;
    auto s = Shape(module, t.blob(t.get(4, row, 2)));
    if (!s.take({6, 0x11})) return false;
    const auto code = owner << 2;
    const auto low = static_cast<uint8_t>(code);
    if (code < 0x80) return s.end({low});
    const auto high = static_cast<uint8_t>(code >> 8);
    if (code < 0x4000) return s.end({static_cast<uint8_t>(high | 0x80u), low});
    return s.end({static_cast<uint8_t>((code >> 24) | 0xc0u), static_cast<uint8_t>(code >> 16), high, low});
}

bool has_flags(const Module& module, uint32_t rid) {
    const auto& t = module.tables;
    for (uint32_t row = 1; row <= t.count(12); ++row) {
        if (t.get(12, row, 0) != ((rid << 5) | 3u)) continue;
        const auto ctor = t.get(12, row, 1);
        if ((ctor & 7u) != 3) continue;
        const auto parent = t.get(10, ctor >> 3, 0);
        if ((parent & 7u) == 1 && runtime_type(module, parent >> 3, "FlagsAttribute") &&
            t.string(t.get(10, ctor >> 3, 1)) == ".ctor" &&
            Shape(module, t.blob(t.get(10, ctor >> 3, 2))).end({0x20, 0, 1}) &&
            Shape(module, t.blob(t.get(12, row, 2))).end({1, 0, 0, 0})) return true;
    }
    return false;
}

}  // namespace

bool bind_enum(const BindingRequest& req, Call& result) {
    if (!req.runtime_owner("Enum")) return false;
    const auto name = req.name;
    const auto token = req.method_argument_token;
    if (req.instantiated && (req.method_arity != 1 || req.method_argument_tag != 0x11 ||
                             !enum_type(req.module, token))) return false;
    auto bind = [&](Op op, Type ret, std::vector<Type> args, bool instance = false) {
        const auto owner = instance ? object : req.instantiated ? Type{Kind::I32, token} : Type{};
        result = {{ret, std::move(args), instance}, owner, req.token, Builtin::EnumOperation,
                  static_cast<uint32_t>(op)};
        return true;
    };
    if (name == "Parse" || name == "TryParse") return parse_signature(req, result, name == "TryParse");
    auto s = req.shape;
    if (req.instantiated) {
        if (name == "GetName" && s.end({0x10, 1, 1, 0xe, 0x1e, 0})) return bind(Op::Name, str, {i32});
        if (name == "IsDefined" && s.end({0x10, 1, 1, 2, 0x1e, 0})) return bind(Op::Defined, i32, {i32});
        if (name == "GetNames" && s.end({0x10, 1, 0, 0x1d, 0xe})) return bind(Op::Names, names, {});
        if (name == "GetValues" && s.end({0x10, 1, 0, 0x1d, 0x1e, 0}))
            return bind(Op::Values, {Kind::Array, token}, {});
        if (name == "GetValuesAsUnderlyingType" && s.take({0x10, 1, 0}) && named(s, "Array") && s.end())
            return bind(Op::UnderlyingValues, array, {});
        if (name == "TryFormat" && s.take({0x10, 1, 4, 2, 0x1e, 0}) && char_span(s, true) &&
            s.take({0x10, 8}) && char_span(s) && s.end())
            return bind(Op::TryFormat, i32, {i32, {Kind::CharSpan}, {Kind::ByRef}, chars});
        return false;
    }
    if (name == "GetName" && s.take({0, 2, 0xe}) && named(s, "Type") && s.end({0x1c}))
        return bind(Op::Name, str, {type, object});
    if (name == "IsDefined" && s.take({0, 2, 2}) && named(s, "Type") && s.end({0x1c}))
        return bind(Op::Defined, i32, {type, object});
    if (name == "Format" && s.take({0, 3, 0xe}) && named(s, "Type") && s.end({0x1c, 0xe}))
        return bind(Op::Format, str, {type, object, str});
    if (name == "GetUnderlyingType" && s.take({0, 1}) && named(s, "Type") && named(s, "Type") && s.end())
        return bind(Op::UnderlyingType, type, {type});
    if (name == "GetNames" && s.take({0, 1, 0x1d, 0xe}) && named(s, "Type") && s.end())
        return bind(Op::Names, names, {type});
    if ((name == "GetValues" || name == "GetValuesAsUnderlyingType") &&
        s.take({0, 1}) && named(s, "Array") && named(s, "Type") && s.end())
        return bind(name == "GetValues" ? Op::Values : Op::UnderlyingValues, array, {type});
    if (name == "ToObject" && s.take({0, 2, 0x1c}) && named(s, "Type")) {
        for (uint8_t tag = 4; tag <= 11; ++tag) {
            if (s.end({tag})) return bind(Op::ToObject, object, {type, tag < 10 ? i32 : Type{Kind::I64}});
        }
        if (s.end({0x1c})) return bind(Op::ToObject, object, {type, object});
    }
    if (name == "GetTypeCode" && s.take({0x20, 0, 0x11}) && s.runtime("TypeCode") && s.end())
        return bind(Op::TypeCode, i32, {}, true);
    if (name == "CompareTo" && s.end({0x20, 1, 8, 0x1c})) return bind(Op::Compare, i32, {object}, true);
    if (name == "Equals" && s.end({0x20, 1, 2, 0x1c})) return bind(Op::Equal, i32, {object}, true);
    if (name == "GetHashCode" && s.end({0x20, 0, 8})) return bind(Op::Hash, i32, {}, true);
    if (name == "HasFlag" && s.take({0x20, 1, 2}) && named(s, "Enum") && s.end())
        return bind(Op::HasFlag, i32, {object}, true);
    if (name == "ToString") {
        if (s.end({0x20, 0, 0xe})) return bind(Op::ToString, str, {}, true);
        if (s.end({0x20, 1, 0xe, 0xe})) return bind(Op::ToString, str, {str}, true);
        if (s.take({0x20, 1, 0xe}) && named(s, "IFormatProvider") && s.end())
            return bind(Op::ToString, str, {number_provider}, true);
        auto pair = req.shape;
        if (pair.take({0x20, 2, 0xe, 0xe}) && named(pair, "IFormatProvider") && pair.end())
            return bind(Op::ToString, str, {str, number_provider}, true);
    }
    return false;
}

bool bind_constrained_enum_format(const Module& module, uint32_t token, uint32_t constraint, Call& result) {
    const auto tag = enum_storage_tag(module, constraint);
    if (!tag || token >> 24 != 10) return false;
    const auto row = token & 0xffffffu;
    if (!row || row > module.tables.count(10)) return false;
    const auto parent = module.tables.get(10, row, 0);
    if ((parent & 7u) != 1) return false;
    const auto owner_rid = parent >> 3;
    const bool is_object = runtime_type(module, owner_rid, "Object");
    const bool is_enum = runtime_type(module, owner_rid, "Enum");
    const bool is_formattable = runtime_type(module, owner_rid, "IFormattable");
    if (!is_object && !is_enum && !is_formattable) return false;
    if (module.tables.string(module.tables.get(10, row, 1)) != "ToString") return false;
    const Type owner{tag >= 10 ? Kind::I64 : Kind::I32, constraint};
    auto finish = [&](std::vector<Type> args) {
        result = {{str, std::move(args), true}, owner, token, Builtin::EnumOperation,
                  static_cast<uint32_t>(Op::ToString)};
        return true;
    };
    const auto blob = module.tables.blob(module.tables.get(10, row, 2));
    auto s = Shape(module, blob);
    if ((is_object || is_enum) && s.end({0x20, 0, 0xe})) return finish({});
    if (is_enum) {
        auto s1 = Shape(module, blob);
        if (s1.end({0x20, 1, 0xe, 0xe})) return finish({str});
        auto s2 = Shape(module, blob);
        if (s2.take({0x20, 1, 0xe}) && named(s2, "IFormatProvider") && s2.end()) return finish({number_provider});
    }
    if (is_enum || is_formattable) {
        auto s3 = Shape(module, blob);
        if (s3.take({0x20, 2, 0xe, 0xe}) && named(s3, "IFormatProvider") && s3.end())
            return finish({str, number_provider});
    }
    return false;
}

namespace {
// Non-Int32 signatures need metadata validation without creating a
// truncated Int32 literal table for reflection or boxing.
void enum_literals(const Module& module, uint32_t token, uint8_t tag, EnumInfo* info) {
    const size_t width = tag < 6 ? 1 : tag < 8 ? 2 : tag < 10 ? 4 : 8;
    const auto& t = module.tables;
    const auto rid = token & 0xffffffu;
    const auto start = t.get(2, rid, 4) + 1;
    const auto limit = rid == t.count(2) ? t.count(4) + 1 : t.get(2, rid + 1, 4);
    if (limit - start > 65536) fail(token, 0, 7, "enum member limit");
    if (info) info->flags = has_flags(module, rid);
    std::map<uint32_t, uint32_t> constants;
    for (uint32_t i = 1; i <= t.count(11); ++i) {
        const auto parent = t.get(11, i, 1);
        const auto field = parent >> 2;
        if ((parent & 3u) || field < start || field >= limit) continue;
        const auto blob = t.blob(t.get(11, i, 2));
        if (t.get(11, i, 0) != tag || blob.size != width || constants.count(field))
            fail(token, 0, 3, "invalid enum constant");
        const auto value = !info ? 0u : tag == 5 ? module.image.bytes[blob.offset] :
            metadata::ByteReader(module.image.bytes, blob).read32(blob.offset);
        constants.emplace(field, value);
    }
    std::set<std::string_view> unique;
    for (uint32_t field = start; field < limit; ++field) {
        const auto name = t.string(t.get(4, field, 1));
        if (t.get(4, field, 0) != 0x8056 || !literal_signature(module, field, rid) ||
            name.empty() || !unique.insert(name).second || !constants.count(field))
            fail(token, 0, 3, "invalid enum literal");
        if (info) info->members.push_back({constants.at(field), decode_name(name)});
    }
}
}  // namespace

void validate_enum_storage(const Module& module, uint32_t token) {
    const auto tag = enum_storage_tag(module, token);
    if (!tag) fail(token, 0, 5, "unsupported enum declaration");
    enum_literals(module, token, tag, nullptr);
}

static EnumInfo read_enum_info(const Module& module, uint32_t token, uint8_t tag) {
    if (enum_storage_tag(module, token) != tag) fail(token, 0, 5, "unsupported enum declaration");
    EnumInfo info;
    enum_literals(module, token, tag, &info);
    std::stable_sort(info.members.begin(), info.members.end(), [](const auto& a, const auto& b) {
        return a.bits < b.bits;
    });
    return info;
}

EnumInfo read_enum(const Module& module, uint32_t token) {
    return read_enum_info(module, token, 8);
}

EnumInfo read_byte_enum(const Module& module, uint32_t token) {
    return read_enum_info(module, token, 5);
}

bool enum_has_flags(const Module& module, uint32_t token) {
    if (!enum_storage_tag(module, token)) return false;
    return has_flags(module, token & 0xffffffu);
}

bool read_enum_metadata(const Module& module, uint32_t token, uint8_t& tag, bool& flags,
                        std::vector<uint64_t>& values, std::vector<std::u16string>& literal_names,
                        bool need_names) {
    tag = enum_storage_tag(module, token);
    if (!tag) return false;
    const size_t width = tag < 6 ? 1 : tag < 8 ? 2 : tag < 10 ? 4 : 8;
    const auto& t = module.tables;
    const auto rid = token & 0xffffffu;
    const auto start = t.get(2, rid, 4) + 1;
    const auto limit = rid == t.count(2) ? t.count(4) + 1 : t.get(2, rid + 1, 4);
    if (limit - start > 65536) fail(token, 0, 7, "enum member limit");
    flags = has_flags(module, rid);
    std::map<uint32_t, uint64_t> constants;
    for (uint32_t i = 1; i <= t.count(11); ++i) {
        const auto parent = t.get(11, i, 1);
        const auto field = parent >> 2;
        if ((parent & 3u) || field < start || field >= limit) continue;
        const auto blob = t.blob(t.get(11, i, 2));
        if (t.get(11, i, 0) != tag || blob.size != width || constants.count(field))
            fail(token, 0, 3, "invalid enum constant");
        uint64_t value = 0;
        const auto* bytes = module.image.bytes.data() + blob.offset;
        for (size_t b = 0; b < width; ++b) value |= static_cast<uint64_t>(bytes[b]) << (b * 8u);
        constants.emplace(field, value);
    }
    values.clear();
    literal_names.clear();
    std::set<std::string_view> unique;
    for (uint32_t field = start; field < limit; ++field) {
        const auto name = t.string(t.get(4, field, 1));
        if (t.get(4, field, 0) != 0x8056 || !literal_signature(module, field, rid) ||
            name.empty() || !unique.insert(name).second || !constants.count(field))
            fail(token, 0, 3, "invalid enum literal");
        values.push_back(constants.at(field));
        if (need_names) literal_names.push_back(decode_name(name));
    }
    return true;
}

const std::u16string* enum_name(const EnumInfo& info, uint32_t bits) {
    const auto match = std::lower_bound(info.members.begin(), info.members.end(), bits,
        [](const EnumInfo::Member& member, uint32_t value) { return member.bits < value; });
    return match != info.members.end() && match->bits == bits ? &match->name : nullptr;
}

bool enum_defined(const EnumInfo& info, std::u16string_view name) {
    return std::any_of(info.members.begin(), info.members.end(),
        [&](const auto& member) { return member.name == name; });
}

namespace {

std::u16string_view trim(std::u16string_view text) {
    while (!text.empty() && char_value(CharOp::IsWhiteSpace, text.front())) text.remove_prefix(1);
    while (!text.empty() && char_value(CharOp::IsWhiteSpace, text.back())) text.remove_suffix(1);
    return text;
}

uint32_t next_character(std::u16string_view& text) {
    uint32_t value = text.front();
    text.remove_prefix(1);
    if (value >= 0xd800 && value <= 0xdbff && !text.empty() &&
        text.front() >= 0xdc00 && text.front() <= 0xdfff) {
        value = 0x10000 + ((value - 0xd800) << 10) + (text.front() - 0xdc00);
        text.remove_prefix(1);
    }
    return value;
}

bool equal_name(std::u16string_view a, std::u16string_view b, bool fold) {
    if (!fold) return a == b;
    if (a.size() != b.size()) return false;
    while (!a.empty() && !b.empty()) {
        const auto x = next_character(a), y = next_character(b);
        if (x != y && ((x < 128) != (y < 128) || char_case(x, true) != char_case(y, true))) return false;
    }
    return a.empty() && b.empty();
}

std::u16string decimal(uint32_t value) {
    const auto number = value <= 0x7fffffffu ? static_cast<int64_t>(value)
                                             : static_cast<int64_t>(value) - 0x100000000ll;
    const auto digits = std::to_string(number);
    return {digits.begin(), digits.end()};
}

}  // namespace

EnumParse parse_enum(const EnumInfo& info, std::u16string_view value, bool ignore_case, uint32_t& bits) {
    bits = 0;
    while (!value.empty() && char_value(CharOp::IsWhiteSpace, value.front())) value.remove_prefix(1);
    if (value.empty()) return EnumParse::Invalid;
    const bool negative = value.front() == '-';
    auto digits = value;
    if (negative || digits.front() == '+') digits.remove_prefix(1);
    // The numeric parser permits ASCII trailing whitespace followed by NULs.
    // Name lists below use Unicode trimming on each individual component.
    while (!digits.empty() && digits.back() == 0) digits.remove_suffix(1);
    while (!digits.empty() && (digits.back() == ' ' || (digits.back() >= 9 && digits.back() <= 13)))
        digits.remove_suffix(1);
    if (!digits.empty() && std::all_of(digits.begin(), digits.end(),
            [](char16_t c) { return c >= '0' && c <= '9'; })) {
        const uint32_t limit = negative ? 0x80000000u : 0x7fffffffu;
        uint32_t n = 0;
        for (const auto c : digits) {
            const auto digit = static_cast<uint32_t>(c - '0');
            if (n > (limit - digit) / 10) return EnumParse::Overflow;
            n = n * 10 + digit;
        }
        bits = negative ? 0u - n : n;
        return EnumParse::Success;
    }
    uint32_t combined = 0;
    size_t budget = 1u << 20;
    for (;;) {
        const auto comma = value.find(u',');
        const auto part = trim(value.substr(0, comma));
        const auto it = std::find_if(info.members.begin(), info.members.end(), [&](const auto& member) {
            if (!budget--) throw StorageError{7, "enum parse limit"};
            return equal_name(part, member.name, ignore_case);
        });
        if (it == info.members.end()) return EnumParse::Invalid;
        combined |= it->bits;
        if (comma == std::u16string_view::npos) break;
        value.remove_prefix(comma + 1);
    }
    bits = combined;
    return EnumParse::Success;
}

std::u16string format_enum(const EnumInfo& info, uint32_t bits, std::u16string_view format) {
    if (format.size() > 1) throw StorageError{6, "System.FormatException"};
    const auto code = format.empty() ? u'G' : format.front();
    switch (code) {
    case u'D': case u'd': return decimal(bits);
    case u'X': case u'x': {
        std::u16string result(8, u'0');
        for (size_t i = 0; i < 8; ++i) {
            result[7 - i] = u"0123456789ABCDEF"[bits & 15];
            bits >>= 4;
        }
        return result;
    }
    case u'G': case u'g':
        if (!info.flags) {
            const auto* match = enum_name(info, bits);
            return match ? *match : decimal(bits);
        }
        break;
    case u'F': case u'f': break;
    default: throw StorageError{6, "System.FormatException"};
    }
    if (!bits) {
        const auto* zero = enum_name(info, 0);
        return zero ? *zero : u"0";
    }
    uint32_t remaining = bits;
    std::vector<std::u16string_view> pieces;
    for (auto it = info.members.rbegin(); it != info.members.rend() && remaining; ++it) {
        if (it->bits && (remaining & it->bits) == it->bits) {
            pieces.push_back(it->name);
            remaining &= ~it->bits;
        }
    }
    if (remaining) return decimal(bits);
    std::u16string result;
    for (auto it = pieces.rbegin(); it != pieces.rend(); ++it) {
        if (!result.empty()) result += u", ";
        result += *it;
    }
    return result;
}

}  // namespace novaclr::vm::typed
