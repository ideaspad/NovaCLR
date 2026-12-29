#include "vm/typed/color_value.h"
#include "vm/typed/strings.h"

#include <algorithm>
#include <charconv>
#include <cstring>
#include <iterator>
#include <string>

namespace novaclr::vm::typed {
namespace {

struct Entry {
    std::string_view name;
    uint32_t argb;
    bool system;
};
constexpr Entry palette[] = {
#include "vm/typed/known_colors.inc"
};

struct SystemEntry {
    uint32_t key;
    uint32_t alternative;
    uint32_t ole;
    std::string_view html;
};
constexpr SystemEntry system_palette[] = {
#include "vm/typed/color_formats.inc"
};

enum class Op : uint32_t {
    Argb, Alpha, Rgb, Components, FromKnown, FromName,
    ToArgb, ToKnown, Name, A, R, G, B, Known, Named, Empty, System,
    Equal, NotEqual, Equals, Hue, Saturation, Brightness, Format,
    FromHtml, ToHtml, FromOle, ToOle, ToWin32, GetPalette, SetPalette,
    Hash, EqualsObject, NamedBase = 256
};
enum Tag : uint8_t { Void = 1, Bool = 2, Byte = 5, Int = 8, Float = 12, String = 14, Color, Known, Object = 28 };
struct Member {
    std::string_view name;
    Op op;
    bool instance;
    Tag result;
    Tag parameters[4];
};

constexpr Member translators[] = {
    {"FromHtml", Op::FromHtml, false, Color, {String}},
    {"FromOle", Op::FromOle, false, Color, {Int}},
    {"FromWin32", Op::FromOle, false, Color, {Int}},
    {"ToHtml", Op::ToHtml, false, String, {Color}},
    {"ToOle", Op::ToOle, false, Int, {Color}},
    {"ToWin32", Op::ToWin32, false, Int, {Color}}
};
constexpr Member system_members[] = {
    {"get_UseAlternativeColorSet", Op::GetPalette, false, Bool, {}},
    {"set_UseAlternativeColorSet", Op::SetPalette, false, Void, {Bool}}
};
constexpr Member members[] = {
    {"FromArgb", Op::Argb, false, Color, {Int}},
    {"FromArgb", Op::Alpha, false, Color, {Int, Color}},
    {"FromArgb", Op::Rgb, false, Color, {Int, Int, Int}},
    {"FromArgb", Op::Components, false, Color, {Int, Int, Int, Int}},
    {"FromKnownColor", Op::FromKnown, false, Color, {Known}},
    {"FromName", Op::FromName, false, Color, {String}},
    {"ToArgb", Op::ToArgb, true, Int, {}},
    {"ToKnownColor", Op::ToKnown, true, Known, {}},
    {"get_Name", Op::Name, true, String, {}},
    {"get_A", Op::A, true, Byte, {}},
    {"get_R", Op::R, true, Byte, {}},
    {"get_G", Op::G, true, Byte, {}},
    {"get_B", Op::B, true, Byte, {}},
    {"get_IsKnownColor", Op::Known, true, Bool, {}},
    {"get_IsNamedColor", Op::Named, true, Bool, {}},
    {"get_IsEmpty", Op::Empty, true, Bool, {}},
    {"get_IsSystemColor", Op::System, true, Bool, {}},
    {"op_Equality", Op::Equal, false, Bool, {Color, Color}},
    {"op_Inequality", Op::NotEqual, false, Bool, {Color, Color}},
    {"Equals", Op::Equals, true, Bool, {Color}},
    {"Equals", Op::EqualsObject, true, Bool, {Object}},
    {"GetHashCode", Op::Hash, true, Int, {}},
    {"GetHue", Op::Hue, true, Float, {}},
    {"GetSaturation", Op::Saturation, true, Float, {}},
    {"GetBrightness", Op::Brightness, true, Float, {}},
    {"ToString", Op::Format, true, String, {}}
};

bool drawing(const Module& module, uint32_t rid, std::string_view name) {
    return assembly_type_ref(module, rid, name, "System.Drawing", drawing_identity);
}
bool match(Shape& shape, const Module& module, Tag tag) {
    if (tag != Color && tag != Known) return shape.take({static_cast<uint8_t>(tag)});
    uint32_t ref = 0;
    return shape.take({0x11}) && shape.type_ref(ref) &&
           drawing(module, ref & 0xffffffu, tag == Color ? "Color" : "KnownColor");
}
Type type(Tag tag) {
    if (tag == Void) return {};
    if (tag == Object) return {Kind::Object};
    return {tag == Color ? Kind::ColorValue : tag == Float ? Kind::F32 :
            tag == String ? Kind::String : Kind::I32};
}

// The high word distinguishes default, explicit ARGB, custom named colors
// and known entries. Equal channels alone do not give Color value equality.
constexpr uint64_t raw = uint64_t{1} << 32;
constexpr uint64_t named = uint64_t{2} << 32;
Number known(uint32_t index) {
    return {Kind::ColorValue, (uint64_t{index + 2} << 32) | palette[index - 1].argb};
}
uint32_t key(Number c) {
    const auto state = static_cast<uint32_t>(c.bits >> 32);
    return state > 2 ? state - 2 : 0;
}
uint32_t low(Number c) { return static_cast<uint32_t>(c.bits); }
bool custom(Number c) { return (c.bits >> 32) == 2; }
const SystemEntry* system_entry(uint32_t index) {
    if (index && palette[index - 1].system) {
        for (const auto& item : system_palette) if (item.key == index) return &item;
    }
    return nullptr;
}
// Known system colors are live handles. Switching the palette also changes
// the channels observed through copies created before the switch.
uint32_t argb(Number c, bool alternative) {
    if (alternative) {
        if (const auto entry = system_entry(key(c))) return entry->alternative;
    }
    return custom(c) ? 0 : low(c);
}
std::u16string widen(std::string_view s) { return {s.begin(), s.end()}; }
bool matches(std::u16string_view text, std::string_view name) {
    if (text.size() != name.size()) return false;
    const auto lower = [](uint32_t c) { return c >= 'A' && c <= 'Z' ? c + 32 : c; };
    for (size_t i = 0; i < name.size(); ++i) {
        if (lower(text[i]) != lower(static_cast<uint8_t>(name[i]))) return false;
    }
    return true;
}
uint32_t reverse_rgb(uint32_t rgb) {
    return ((rgb & 255u) << 16) | (rgb & 0xff00u) | ((rgb >> 16) & 255u);
}

Number from_ole(uint32_t ole) {
    for (const auto& item : system_palette) {
        if (item.ole == ole) return known(item.key);
    }
    const uint32_t color = 0xff000000u | reverse_rgb(ole);
    // COLORREF has no alpha. Rehydrate a web color where possible, with
    // KnownColor order resolving synonyms such as Aqua/Cyan.
    uint32_t id = 1;
    for (const auto& entry : palette) {
        if (!entry.system && entry.argb == color) return known(id);
        ++id;
    }
    return {Kind::ColorValue, raw | color};
}

std::u16string to_html(Number color, StringPool& strings) {
    if (!color.bits) return {};
    if (custom(color)) return strings.text(low(color));
    if (const auto id = key(color)) {
        if (const auto item = system_entry(id)) return widen(item->html);
        const auto name = palette[id - 1].name;
        return widen(name == "LightGray" ? "LightGrey" : name);
    }
    std::u16string result = u"#000000";
    auto bits = low(color);
    for (size_t i = 6; i; --i, bits >>= 4) result[i] = u"0123456789ABCDEF"[bits & 15];
    return result;
}

std::u16string_view trim(std::u16string_view input) {
    const auto space = [](char16_t c) {
        return (c >= 9 && c <= 13) || c == 32 || c == 0x85 || c == 0xa0 || c == 0x1680 ||
               (c >= 0x2000 && c <= 0x200a) || c == 0x2028 || c == 0x2029 || c == 0x202f ||
               c == 0x205f || c == 0x3000;
    };
    while (!input.empty() && space(input.front())) input.remove_prefix(1);
    while (!input.empty() && space(input.back())) input.remove_suffix(1);
    return input;
}

uint32_t parse_digits(std::u16string_view input, uint32_t radix, uint32_t limit, const char* error) {
    if (input.empty()) throw ColorError{error};
    uint32_t result = 0;
    for (auto c : input) {
        uint32_t digit;
        if (c >= '0' && c <= '9') digit = c - '0';
        else if (c >= 'a' && c <= 'f') digit = c - 'a' + 10;
        else if (c >= 'A' && c <= 'F') digit = c - 'A' + 10;
        else throw ColorError{error};
        if (digit >= radix || result > (limit - digit) / radix) throw ColorError{error};
        result = result * radix + digit;
    }
    return result;
}

constexpr auto invalid_color = "System.ArgumentException";
// ColorTranslator uses base-16 integer conversion after stripping its own
// prefix. That conversion accepts a leading plus followed by an optional 0x.
// A minus is an argument error even for direct #RGB and #RRGGBB channels.
uint32_t html_hex(std::u16string_view input, uint32_t limit, const char* error) {
    if (!input.empty() && input.front() == '-') throw ColorError{invalid_color};
    if (!input.empty() && input.front() == '+') input.remove_prefix(1);
    if (matches(input.substr(0, 2), "0x")) input.remove_prefix(2);
    return parse_digits(input, 16, limit, error);
}

uint32_t html_number(std::u16string_view input, bool rgb) {
    input = trim(input);
    if (input.empty()) throw ColorError{invalid_color};
    if (input.front() == '#' || matches(input.substr(0, 2), "0x") || matches(input.substr(0, 2), "&h")) {
        input.remove_prefix(input.front() == '#' ? 1 : 2);
        // The original width controls opacity, before consuming the sign or nested prefix.
        const auto value = html_hex(input, UINT32_MAX, invalid_color);
        return rgb && input.size() == 6 ? value | 0xff000000u : value;
    }
    const bool negative = input.front() == '-';
    if (negative || input.front() == '+') input.remove_prefix(1);
    const auto value = parse_digits(input, 10, negative ? 0x80000000u : 0x7fffffffu, invalid_color);
    return negative ? 0u - value : value;
}

uint32_t find_name(std::u16string_view input) {
    uint32_t id = 1;
    for (const auto& entry : palette) {
        if (matches(input, entry.name)) return id;
        ++id;
    }
    return 0;
}

Number from_html(uint32_t id, StringPool& strings, bool alternative) {
    if (!id) return {Kind::ColorValue, 0};
    auto input = std::u16string_view(strings.text(id));
    if (input.empty()) return {Kind::ColorValue, 0};
    // Direct HTML syntax preserves explicit ARGB identity even when an
    // equivalent KnownColor exists. The converter fallback below does not.
    if (input.front() == '#' && (input.size() == 4 || input.size() == 7)) {
        const size_t width = (input.size() - 1) / 3;
        uint32_t color = 255;
        for (size_t i = 1; i < input.size(); i += width) {
            const auto channel = html_hex(input.substr(i, width), 255, "System.FormatException");
            color = (color << 8) | (width == 1 ? channel * 17 : channel);
        }
        return {Kind::ColorValue, raw | color};
    }
    if (matches(input, "lightgrey")) return known(find_name(u"LightGray"));
    if (matches(input, "threedface")) return known(find_name(u"Control"));
    if (matches(input, "threedhighlight")) return known(find_name(u"ControlLight"));
    if (matches(input, "threedlightshadow")) return known(find_name(u"ControlLightLight"));
    for (const auto& item : system_palette) {
        if (matches(input, item.html)) return known(item.key);
    }

    input = trim(input);
    if (input.empty()) return {Kind::ColorValue, 0};
    if (const auto index = find_name(input)) return known(index);
    uint32_t color = 0;
    if (input.find(',') == input.npos) {
        if (input.size() >= 2 && (input.front() == '\'' || input.front() == '"') &&
            input.front() == input.back()) {
            input = input.substr(1, input.size() - 2);
            if (const auto index = find_name(input)) return known(index);
            return {Kind::ColorValue, named | strings.create(input)};
        }
        color = html_number(input, true);
    } else {
        unsigned count = 0;
        for (;;) {
            const auto pos = input.find(',');
            const auto channel = html_number(input.substr(0, pos), false);
            if (channel > 255 || ++count > 4) throw ColorError{invalid_color};
            color = (color << 8) | channel;
            if (pos == input.npos) break;
            input.remove_prefix(pos + 1);
        }
        if (count == 3) color |= 0xff000000u;
        else if (count != 4) throw ColorError{invalid_color};
    }
    for (uint32_t i = 1; i <= std::size(palette); ++i) {
        if (!palette[i - 1].system && palette[i - 1].argb == color) return known(i);
    }
    // Web colors take precedence over system colors. For a shared system
    // value use the first property name in ordinal order, not enum order.
    uint32_t selected = 0;
    for (const auto& entry : system_palette) {
        if (argb(known(entry.key), alternative) != color) continue;
        if (!selected || palette[entry.key - 1].name < palette[selected - 1].name) selected = entry.key;
    }
    if (selected) return known(selected);
    return {Kind::ColorValue, raw | color};
}

Number single(float value) {
    uint32_t bits;
    std::memcpy(&bits, &value, sizeof(bits));
    return {Kind::F32, bits};
}

}  // namespace

bool bind_color_field(const Module& module, uint32_t token, Call& result) {
    const auto& tables = module.tables;
    const auto row = token & 0xffffffu;
    if (token >> 24 != 10 || !row || row > tables.count(10)) return false;
    const auto parent = tables.get(10, row, 0);
    if ((parent & 7) != 1 || !drawing(module, parent >> 3, "Color") ||
        tables.string(tables.get(10, row, 1)) != "Empty") return false;
    Shape sig(module, tables.blob(tables.get(10, row, 2)));
    if (!sig.take({6}) || !match(sig, module, Color) || !sig.end()) return false;
    result = {{{Kind::ColorValue}, {}, false}, {}, token, Builtin::ColorField, 0};
    return true;
}

bool bind_constrained_color(const Module& module, uint32_t token, uint32_t constraint, Call& result) {
    const auto& tables = module.tables;
    const auto row = token & 0xffffffu;
    if (token >> 24 != 10 || !row || row > tables.count(10) || constraint >> 24 != 1 ||
        !drawing(module, constraint & 0xffffffu, "Color")) return false;
    const auto parent = tables.get(10, row, 0);
    if ((parent & 7) != 1 || !runtime_type(module, parent >> 3, "Object")) return false;
    const auto name = tables.string(tables.get(10, row, 1));
    Shape sig(module, tables.blob(tables.get(10, row, 2)));
    if (name == "ToString" && sig.end({0x20, 0, String})) {
        result = {{{Kind::String}, {}, true}, {Kind::ColorValue}, token, Builtin::ColorValue,
                  static_cast<uint32_t>(Op::Format)};
    } else if (name == "Equals" && sig.end({0x20, 1, Bool, Object})) {
        result = {{{Kind::I32}, {{Kind::Object}}, true}, {Kind::ColorValue}, token, Builtin::ColorValue,
                  static_cast<uint32_t>(Op::EqualsObject)};
    } else if (name == "GetHashCode" && sig.end({0x20, 0, Int})) {
        result = {{{Kind::I32}, {}, true}, {Kind::ColorValue}, token, Builtin::ColorValue,
                  static_cast<uint32_t>(Op::Hash)};
    } else return false;
    return true;
}

bool equal_colors(uint64_t a, uint64_t b, StringPool& strings) {
    if (a == b) return true;
    return a >> 32 == 2 && b >> 32 == 2 &&
           strings.text(static_cast<uint32_t>(a)) == strings.text(static_cast<uint32_t>(b));
}

namespace {
template<size_t N>
bool bind_members(const BindingRequest& request, Call& result, const Member (&table)[N]) {
    for (const auto& member : table) {
        if (member.name != request.name) continue;
        auto shape = request.shape;
        uint8_t n = 0;
        for (const auto tag : member.parameters) if (tag) ++n;
        const uint8_t cc = member.instance ? 0x20 : 0;
        if (!shape.take({cc, n}) || !match(shape, request.module, member.result)) continue;
        Signature signature{type(member.result), {}, member.instance};
        for (const auto tag : member.parameters) {
            if (!tag || !match(shape, request.module, tag)) break;
            signature.parameters.push_back(type(tag));
        }
        if (signature.parameters.size() != n || !shape.end()) continue;
        result = {std::move(signature), member.instance ? type(Color) : Type{}, request.token,
                  Builtin::ColorValue, static_cast<uint32_t>(member.op)};
        return true;
    }
    return false;
}

}  // namespace

bool bind_color(const BindingRequest& request, Call& result) {
    if (request.instantiated || request.method_arity || request.int_comparer ||
        request.forwarding_exception || (request.parent & 7u) != 1) return false;
    const auto rid = request.parent >> 3;
    if (drawing(request.module, rid, "ColorTranslator")) return bind_members(request, result, translators);
    const bool system = drawing(request.module, rid, "SystemColors");
    if (!system && !drawing(request.module, rid, "Color")) return false;
    if (request.name.substr(0, 4) == "get_") {
        auto shape = request.shape;
        if (shape.take({0, 0}) && match(shape, request.module, Color) && shape.end()) {
            const auto name = request.name.substr(4);
            uint32_t id = static_cast<uint32_t>(Op::NamedBase);
            for (const auto& item : palette) {
                if (item.system == system && name == item.name) {
                    result = {{type(Color), {}, false}, {}, request.token, Builtin::ColorValue, id};
                    return true;
                }
                ++id;
            }
            return false;
        }
    }
    if (system) return bind_members(request, result, system_members);
    return bind_members(request, result, members);
}

Number color_value(const Call& call, Number receiver, const Number* args, StringPool& strings,
                   bool& alternative_colors) {
    const auto op = static_cast<Op>(call.id);
    if (op >= Op::NamedBase) return known(call.id - static_cast<uint32_t>(Op::NamedBase) + 1);
    const auto integer = [](uint32_t n) { return Number{Kind::I32, n}; };
    const auto value = [](uint32_t n) { return Number{Kind::ColorValue, raw | n}; };
    const auto channel = [&](size_t index) {
        const uint32_t c = low(args[index]);
        if (c > 255) throw ColorError{"System.ArgumentException"};
        return c;
    };
    const auto text = [&](std::u16string_view s) { return Number{Kind::String, strings.create(s)}; };
    const auto code = key(receiver);
    const auto packed = argb(receiver, alternative_colors);
    const auto a = packed >> 24;
    const auto r = (packed >> 16) & 255u;
    const auto g = (packed >> 8) & 255u;
    const auto b = packed & 255u;
    switch (op) {
    case Op::Argb: return value(low(args[0]));
    case Op::Alpha: return value((channel(0) << 24) | (argb(args[1], alternative_colors) & 0xffffffu));
    case Op::GetPalette: return integer(alternative_colors);
    case Op::SetPalette:
        alternative_colors = low(args[0]) != 0;
        return {};
    case Op::FromOle: return from_ole(low(args[0]));
    case Op::FromHtml: return from_html(low(args[0]), strings, alternative_colors);
    case Op::ToWin32:
    case Op::ToOle:
        if (op == Op::ToOle) {
            if (const auto entry = system_entry(key(args[0]))) return integer(entry->ole);
        }
        return integer(reverse_rgb(argb(args[0], alternative_colors)));
    case Op::ToHtml: return text(to_html(args[0], strings));
    case Op::Rgb:
    case Op::Components: {
        uint32_t result = op == Op::Rgb ? 255u : 0u;
        for (size_t i = 0; i < call.signature.parameters.size(); ++i) result = (result << 8) | channel(i);
        return value(result);
    }
    case Op::FromKnown: {
        const auto id = low(args[0]);
        if (id && id <= std::size(palette)) return known(id);
        int32_t signed_id;
        std::memcpy(&signed_id, &id, sizeof(id));
        return {Kind::ColorValue, named | strings.create(widen(std::to_string(signed_id)))};
    }
    case Op::FromName: {
        const auto id = low(args[0]);
        if (!id) throw ColorError{"System.ArgumentNullException"};
        const auto& name = strings.text(id);
        if (const auto index = find_name(name)) return known(index);
        return {Kind::ColorValue, named | id};
    }
    case Op::ToArgb: return integer(packed);
    case Op::ToKnown: return integer(code);
    case Op::A: return integer(a);
    case Op::R: return integer(r);
    case Op::G: return integer(g);
    case Op::B: return integer(b);
    case Op::Known: return integer(code != 0);
    case Op::Named: return integer(code || custom(receiver));
    case Op::System: return integer(code && palette[code - 1].system);
    case Op::Empty: return integer(receiver.bits == 0);
    case Op::Hash:
        if (custom(receiver)) return integer(ordinal_string_hash(strings.text(low(receiver)), false));
        return integer(low(receiver) ^ static_cast<uint32_t>(receiver.bits >> 32));
    case Op::EqualsObject:
        return integer(args[0].kind == Kind::ColorValue && equal_colors(receiver.bits, args[0].bits, strings));
    case Op::Equals:
    case Op::Equal:
    case Op::NotEqual: {
        const auto left = op == Op::Equals ? receiver : args[1];
        const bool equal = equal_colors(left.bits, args[0].bits, strings);
        return integer(op == Op::NotEqual ? !equal : equal);
    }
    case Op::Name:
    case Op::Format: {
        std::u16string name;
        if (custom(receiver)) name = strings.text(low(receiver));
        else if (code) name = widen(palette[code - 1].name);
        else if (op == Op::Name) {
            char buffer[8];
            const auto end = std::to_chars(buffer, buffer + sizeof(buffer), packed, 16).ptr;
            name.assign(buffer, end);
        } else if (!receiver.bits) name = u"Empty";
        else name = widen("A=" + std::to_string(a) + ", R=" + std::to_string(r) +
                          ", G=" + std::to_string(g) + ", B=" + std::to_string(b));
        if (op == Op::Format) name = u"Color [" + name + u"]";
        return text(name);
    }
    case Op::Saturation:
    case Op::Brightness:
    case Op::Hue: {
        const auto hi = std::max({r, g, b});
        const auto lo = std::min({r, g, b});
        const auto sum = hi + lo;
        if (op == Op::Brightness) return single(static_cast<float>(sum) / 510.0f);
        if (hi == lo) return single(0);
        const auto width = static_cast<float>(hi - lo);
        if (op == Op::Saturation) return single(width / static_cast<float>(sum > 255 ? 510 - sum : sum));
        const auto red = static_cast<float>(r);
        const auto green = static_cast<float>(g);
        const auto blue = static_cast<float>(b);
        float hue = hi == r ? (green - blue) / width :
                    hi == g ? 2.0f + (blue - red) / width : 4.0f + (red - green) / width;
        hue *= 60.0f;
        return single(hue < 0 ? hue + 360.0f : hue);
    }
    default: throw ColorError{"System.InvalidOperationException"};
    }
}

}  // namespace novaclr::vm::typed
