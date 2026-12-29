#include "vm/typed/wide_members.h"
#include "vm/typed/big_integer_bind.h"
#include "vm/typed/native_integer.h"
#include "vm/typed/multiply_high.h"
#include "vm/typed/nfloat.h"

#include "bcl/net10/integer.h"
#include "metadata/assembly_refs.h"
#include "vm/typed/bind_extension.h"
#include "vm/typed/binary.h"
#include "vm/typed/char_span.h"
#include "vm/typed/geometry_pair.h"
#include "vm/typed/strings.h"

#include <array>
#include <iterator>
#include <string_view>

namespace novaclr::vm::typed {
namespace {

static_assert(sizeof(void*) == 4 || sizeof(void*) == 8);
constexpr Kind native_kind = sizeof(void*) == 8 ? Kind::I64 : Kind::I32;
constexpr uint32_t width = sizeof(void*) * 8;
constexpr uint64_t mask = UINTPTR_MAX;
constexpr uint64_t sign_bit = uint64_t{1} << (width - 1);

enum class Operation {
    Size, MinValue, MaxValue,
    Add, Subtract, Leading,
    Trailing, Log2, Compare, Equals, Hash, To32, To64,
    CreateChecked, CreateSaturating, CreateTruncating, Equal, NotEqual, FromInteger,
    Parse, Format, CompareNull, EqualsNull, TryParse, BigMul, TryFormat,
    DivRem, PointerIn, PointerOut
};

// Signature tags remain distinct even when their evaluation widths agree.
enum Tag : uint8_t {
    None, Void = 1, Boolean = 2, I32 = 8, U32 = 9, I64 = 10, U64 = 11, Text = 14,
    Output = 16, Styles = 17, Provider = 18, Native = 0x18, NullObject = 0x1c, Generic = 0x1e,
    CharText = 0x50, ByteText, ByteDestination, CountOutput, CharDestination, Pair, VoidPointer
};
enum Owner { Both, Signed, Unsigned };
struct Overload {
    std::string_view name;
    Operation operation;
    Tag result;
    std::array<Tag, 4> parameters{};
    Owner owner = Both;
    bool instance = false;
};

constexpr Overload overloads[] = {
    {"get_Size", Operation::Size, I32},
    {"get_MinValue", Operation::MinValue, Native},
    {"get_MaxValue", Operation::MaxValue, Native},
    {}, {}, {}, {}, // Retired Min, Max, Clamp and Sign slots keep trace IDs stable.
    {}, {}, {}, {}, // IsNegative, IsPositive, IsEvenInteger and IsOddInteger.
    {}, {}, {}, // IsPow2, MaxMagnitude and MinMagnitude.
    {}, {},
    {"Add", Operation::Add, Native, {Native, I32}},
    {"Subtract", Operation::Subtract, Native, {Native, I32}},
    {"LeadingZeroCount", Operation::Leading, Native, {Native}},
    {"TrailingZeroCount", Operation::Trailing, Native, {Native}},
    {}, // PopCount.
    {"Log2", Operation::Log2, Native, {Native}},
    {}, {}, // RotateLeft and RotateRight.
    {"CompareTo", Operation::Compare, I32, {Native}, Both, true},
    {"Equals", Operation::Equals, Boolean, {Native}, Both, true},
    {"GetHashCode", Operation::Hash, I32, {}, Both, true},
    {"ToInt32", Operation::To32, I32, {}, Signed, true},
    {"ToUInt32", Operation::To32, U32, {}, Unsigned, true},
    {"ToInt64", Operation::To64, I64, {}, Signed, true},
    {"ToUInt64", Operation::To64, U64, {}, Unsigned, true},
    {"CreateChecked", Operation::CreateChecked, Native, {Generic}},
    {"CreateSaturating", Operation::CreateSaturating, Native, {Generic}},
    {"CreateTruncating", Operation::CreateTruncating, Native, {Generic}},
    {"op_Addition", Operation::Add, Native, {Native, I32}},
    {"op_Subtraction", Operation::Subtract, Native, {Native, I32}},
    {"op_Equality", Operation::Equal, Boolean, {Native, Native}},
    {"op_Inequality", Operation::NotEqual, Boolean, {Native, Native}},
    {"op_Explicit", Operation::FromInteger, Native, {I32}, Signed},
    {"op_Explicit", Operation::FromInteger, Native, {I64}, Signed},
    {"op_Explicit", Operation::FromInteger, Native, {U32}, Unsigned},
    {"op_Explicit", Operation::FromInteger, Native, {U64}, Unsigned},
    {"op_Explicit", Operation::To32, I32, {Native}, Signed},
    {"op_Explicit", Operation::To32, U32, {Native}, Unsigned},
    {"op_Explicit", Operation::To64, I64, {Native}, Signed},
    {"op_Explicit", Operation::To64, U64, {Native}, Unsigned},
    {"Parse", Operation::Parse, Native, {Text}},
    {"Parse", Operation::Parse, Native, {Text, Styles}},
    {"Parse", Operation::Parse, Native, {Text, Provider}},
    {"Parse", Operation::Parse, Native, {Text, Styles, Provider}},
    {"ToString", Operation::Format, Text, {}, Both, true},
    {"ToString", Operation::Format, Text, {Text}, Both, true},
    {"ToString", Operation::Format, Text, {Provider}, Both, true},
    {"ToString", Operation::Format, Text, {Text, Provider}, Both, true},
    {".ctor", Operation::FromInteger, Void, {I32}, Signed, true},
    {".ctor", Operation::FromInteger, Void, {I64}, Signed, true},
    {".ctor", Operation::FromInteger, Void, {U32}, Unsigned, true},
    {".ctor", Operation::FromInteger, Void, {U64}, Unsigned, true},
    // Object comparisons with a non-null operand need boxed native identity.
    {"CompareTo", Operation::CompareNull, I32, {NullObject}, Both, true},
    {"Equals", Operation::EqualsNull, Boolean, {NullObject}, Both, true},
    {"TryParse", Operation::TryParse, Boolean, {Text, Output}},
    {"TryParse", Operation::TryParse, Boolean, {Text, Provider, Output}},
    {"TryParse", Operation::TryParse, Boolean, {Text, Styles, Provider, Output}},
    {"BigMul", Operation::BigMul, Native, {Native, Native, Output}},
    {"Parse", Operation::Parse, Native, {CharText, Provider}},
    {"Parse", Operation::Parse, Native, {CharText, Styles, Provider}},
    {"TryParse", Operation::TryParse, Boolean, {CharText, Output}},
    {"TryParse", Operation::TryParse, Boolean, {CharText, Provider, Output}},
    {"TryParse", Operation::TryParse, Boolean, {CharText, Styles, Provider, Output}},
    {"Parse", Operation::Parse, Native, {ByteText, Provider}},
    {"Parse", Operation::Parse, Native, {ByteText, Styles, Provider}},
    {"TryParse", Operation::TryParse, Boolean, {ByteText, Output}},
    {"TryParse", Operation::TryParse, Boolean, {ByteText, Provider, Output}},
    {"TryParse", Operation::TryParse, Boolean, {ByteText, Styles, Provider, Output}},
    {"TryFormat", Operation::TryFormat, Boolean, {ByteDestination, CountOutput, CharText, Provider}, Both, true},
    {"TryFormat", Operation::TryFormat, Boolean, {CharDestination, CountOutput, CharText, Provider}, Both, true},
    {"DivRem", Operation::DivRem, Pair, {Native, Native}},
    {".ctor", Operation::PointerIn, Void, {VoidPointer}, Both, true},
    {"ToPointer", Operation::PointerOut, VoidPointer, {}, Both, true},
    {"op_Explicit", Operation::PointerIn, Native, {VoidPointer}},
    {"op_Explicit", Operation::PointerOut, VoidPointer, {Native}},
};

constexpr uint8_t tag(Tag type, bool unsigned_owner) noexcept {
    return type == Native && unsigned_owner ? uint8_t{0x19} : static_cast<uint8_t>(type);
}

constexpr Kind kind(Tag type) noexcept {
    if (type == Void) return Kind::Void;
    if (type == Text) return Kind::String;
    if (type == Provider || type == NullObject) return Kind::Null;
    if (type == Output) return sizeof(void*) == 4 ? Kind::ByRef : Kind::NativeAddress;
    if (type == CountOutput) return Kind::ByRef;
    if (type == CharText) return Kind::ReadOnlyCharSpan;
    if (type == ByteText) return Kind::ReadOnlyByteSpan;
    if (type == ByteDestination) return Kind::ByteSpan;
    if (type == CharDestination) return Kind::CharSpan;
    if (type == Pair) return Kind::NativePair;
    if (type == Native || type == VoidPointer) return native_kind;
    return type == I64 || type == U64 ? Kind::I64 : Kind::I32;
}

constexpr uint8_t arity(const Overload& overload) noexcept {
    uint8_t n = 0;
    for (const auto type : overload.parameters) {
        if (type != None) ++n;
    }
    return n;
}

bool span_shape(Shape& shape, Tag type) {
    const uint8_t element = (type == CharText || type == CharDestination) ? 3 : 5;
    const bool writable = type == ByteDestination || type == CharDestination;
    return shape.take({0x15, 0x11}) && shape.runtime(writable ? "Span`1" : "ReadOnlySpan`1") &&
           shape.take({1, element});
}

bool native_pair(Shape& shape, uint8_t tag_value) {
    return shape.take({0x15, 0x11}) && shape.runtime("ValueTuple`2") &&
           shape.take({2, tag_value, tag_value});
}

bool string_span_owner(const BindingRequest& request) {
    if (request.name == "op_Implicit") return request.runtime_owner("String");
    if (request.name != "AsSpan" || (request.parent & 7) != 1) return false;
    const auto& tables = request.module.tables;
    const auto rid = request.parent >> 3;
    if (!rid || rid > tables.count(1)) return false;
    if (tables.string(tables.get(1, rid, 1)) != "MemoryExtensions" ||
        tables.string(tables.get(1, rid, 2)) != "System") return false;
    const auto scope = tables.get(1, rid, 0);
    constexpr std::string_view identity =
        "System.Memory, Version=10.0.0.0, Culture=neutral, PublicKeyToken=cc7b13ffcd2ddd51, Flags=0";
    return (scope & 3) == 2 && metadata::read_assembly_ref(request.module.pe, tables, scope >> 2) == identity;
}

bool matches(const Overload& overload, const BindingRequest& request, bool unsigned_owner) {
    auto shape = request.shape;
    // bind_call validates the single MethodSpec argument as System.Int32.
    const bool generic = overload.parameters[0] == Generic;
    if (request.instantiated != generic || request.method_arity != (generic ? 1u : 0u)) return false;
    if (generic ? !shape.take({0x10, 1}) : !shape.take({static_cast<uint8_t>(overload.instance ? 0x20 : 0)}))
        return false;
    if (!shape.take({arity(overload)})) return false;
    if (overload.result == Pair) {
        if (!native_pair(shape, tag(Native, unsigned_owner))) return false;
    } else if (overload.result == VoidPointer) {
        if (!shape.take({0x0f, 1})) return false;
    } else if (!shape.take({tag(overload.result, unsigned_owner)})) return false;
    for (const auto type : overload.parameters) {
        if (type == CharText || type == ByteText || type == ByteDestination || type == CharDestination) {
            if (!span_shape(shape, type)) return false;
            continue;
        }
        if (type == VoidPointer) {
            if (!shape.take({0x0f, 1})) return false;
            continue;
        }
        if (type == CountOutput) {
            if (!shape.take({0x10, 8})) return false;
            continue;
        }
        if (type != None && !shape.take({tag(type, unsigned_owner)})) return false;
        if (type == Generic && !shape.take({0})) return false;
        if (type == Output && !shape.take({tag(Native, unsigned_owner)})) return false;
        if (type == Styles && !shape.runtime("NumberStyles", "System.Globalization")) return false;
        if (type == Provider && !shape.runtime("IFormatProvider")) return false;
    }
    return shape.end();
}

constexpr uint32_t leading(uint64_t value) noexcept {
    using bcl::integer_detail::leading_zeros;
    const auto high = static_cast<uint32_t>(value >> 32);
    if (high) return static_cast<uint32_t>(leading_zeros(high));
    return width - 32 + static_cast<uint32_t>(leading_zeros(static_cast<uint32_t>(value)));
}

constexpr uint64_t magnitude(uint64_t bits) noexcept {
    return bits & sign_bit ? (0 - bits) & mask : bits;
}

constexpr Number native(uint64_t bits) noexcept {
    return {native_kind, bits & mask};
}

constexpr Number small(int32_t value) noexcept {
    return {Kind::I32, static_cast<uint32_t>(value)};
}

static_assert(multiply_high<32>(UINT32_MAX, UINT32_MAX, true) == UINT32_MAX - 1);
static_assert(multiply_high<32>(0x80000000, 0x80000000, false) == 0x40000000);
static_assert(multiply_high<64>(UINT64_MAX, UINT64_MAX, true) == UINT64_MAX - 1);
static_assert(multiply_high<64>(UINT64_MAX, 1, false) == UINT64_MAX);

void check(Number value, Kind expected) {
    if (value.kind != expected || (expected == Kind::I32 && value.bits > UINT32_MAX)) {
        throw StorageError{3, "invalid native integer value"};
    }
}

constexpr bool integer_space(char16_t c) noexcept {
    return c == u' ' || (c >= u'\t' && c <= u'\r');
}

constexpr uint32_t digit(char16_t c) noexcept {
    if (c >= u'0' && c <= u'9') return c - u'0';
    if (c >= u'A' && c <= u'F') return c - u'A' + 10;
    if (c >= u'a' && c <= u'f') return c - u'a' + 10;
    return 16;
}

void validate_bytes(NativeBytes bytes, uint32_t id) {
    if (!bytes.pool) throw StorageError{3, "missing byte span storage"};
    const auto size = id ? bytes.pool->size(id) : 0;
    if (bytes.start > size || bytes.count > size - bytes.start) {
        throw StorageError{3, "invalid native integer byte span"};
    }
}

// Support invariant Integer and the binary/hexadecimal forms. A valid style
// requiring other culture data must not silently fall back to Integer.
Number parse_integer(StringPool& pool, Number input, NativeBytes bytes, std::u16string_view chars,
                     uint32_t style, bool unsigned_owner) {
    constexpr uint32_t hex = 0x200, binary = 0x400;
    if ((style & ~0x7ffu) || ((style & hex) && (style & ~(hex | 3u))) ||
        ((style & binary) && (style & ~(binary | 3u)))) {
        throw StorageError{6, "System.ArgumentException"};
    }
    const auto handle = static_cast<uint32_t>(input.bits);
    if (!handle && (input.kind == Kind::String || input.kind == Kind::Null)) {
        throw StorageError{6, "System.ArgumentNullException"};
    }
    if (style & ~(hex | binary | 7u)) throw StorageError{5, "unsupported integer style"};
    // Integer and radix styles accept ASCII digits and whitespace in both
    // encodings. Scan byte slices in place without allocating a UTF-16 copy.
    const bool utf8 = input.kind == Kind::ReadOnlyByteSpan;
    std::u16string_view text;
    if (utf8) validate_bytes(bytes, handle);
    else if (input.kind == Kind::ReadOnlyCharSpan) text = chars;
    else if (handle) text = pool.text(handle);
    const auto at = [&](size_t i) -> char16_t {
        return utf8 ? bytes.pool->read(handle, bytes.start + static_cast<uint32_t>(i)) : text[i];
    };
    size_t first = 0, last = utf8 ? bytes.count : text.size();
    while (last && at(last - 1) == 0) --last;
    if (style & 1) {
        while (first < last && integer_space(at(first))) ++first;
    }
    if (style & 2) {
        while (first < last && integer_space(at(last - 1))) --last;
    }
    bool negative = false;
    if ((style & 4) && first < last && (at(first) == u'-' || at(first) == u'+')) {
        negative = at(first) == u'-';
        ++first;
    }
    if (first == last) throw StorageError{6, "System.FormatException"};
    const uint32_t base = style & hex ? 16 : (style & binary ? 2 : 10);
    const uint64_t limit = base != 10 || unsigned_owner ? mask : (negative ? sign_bit : sign_bit - 1);
    uint64_t bits = 0;
    bool overflow = false;
    for (size_t i = first; i < last; ++i) {
        const auto value = digit(at(i));
        if (value >= base) throw StorageError{6, "System.FormatException"};
        // Invalid trailing text takes precedence over a numeric overflow.
        if (bits > (limit - value) / base) overflow = true;
        bits = bits * base + value;
    }
    if (overflow || (negative && unsigned_owner && bits)) throw StorageError{6, "System.OverflowException"};
    return native(negative ? 0 - bits : bits);
}

std::u16string format_integer(std::u16string_view format, uint64_t bits, bool unsigned_owner) {
    format = format.substr(0, format.find(u'\0'));
    const auto code = format.empty() ? u'G' : format.front();
    const auto upper = code >= u'a' && code <= u'z' ? code - 32 : code;
    if (upper != u'G' && upper != u'D' && upper != u'B' && upper != u'X') {
        throw StorageError{5, "unsupported native integer format"};
    }
    uint32_t precision = 0;
    for (size_t i = 1; i < format.size(); ++i) {
        if (digit(format[i]) >= 10) throw StorageError{5, "custom integer format"};
        precision = precision * 10 + digit(format[i]);
        if (precision > 1024 * 1024) throw StorageError{7, "integer precision limit"};
    }
    if (upper == u'G' && precision) throw StorageError{5, "general format precision"};
    const uint32_t base = upper == u'X' ? 16 : (upper == u'B' ? 2 : 10);
    const bool negative = base == 10 && !unsigned_owner && (bits & sign_bit);
    if (negative) bits = magnitude(bits);
    const auto* alphabet = code == u'x' ? u"0123456789abcdef" : u"0123456789ABCDEF";
    char16_t buffer[64];
    auto* first = std::end(buffer);
    do {
        *--first = alphabet[bits % base];
        bits /= base;
    } while (bits);
    std::u16string result;
    if (negative) result.push_back(u'-');
    const auto length = static_cast<size_t>(std::end(buffer) - first);
    if (precision > length) result.append(precision - length, u'0');
    result.append(first, length);
    return result;
}

Number convert_text(const Overload& overload, bool unsigned_owner, Number receiver,
                    const Number* args, StringPool& pool, NativeBytes bytes, NativeChars chars) {
    const auto handle = overload.parameters[0] == Text ? static_cast<uint32_t>(args[0].bits) : 0;
    if (overload.operation == Operation::Parse || overload.operation == Operation::TryParse) {
        const auto style = overload.parameters[1] == Styles ? static_cast<uint32_t>(args[1].bits) : 7u;
        return parse_integer(pool, args[0], bytes, chars.input, style, unsigned_owner);
    }
    std::u16string_view format;
    if (handle) format = pool.text(handle);
    return {Kind::String, pool.create(format_integer(format, receiver.bits, unsigned_owner))};
}

}  // namespace

bool bind_native_field(const Module& module, uint32_t token, Call& result) {
    const auto rid = token & 0xffffffu;
    const auto& tables = module.tables;
    if ((token >> 24) != 10 || !rid || rid > tables.count(10)) return false;
    const auto parent = tables.get(10, rid, 0);
    const auto owner = parent >> 3;
    const auto name = tables.string(tables.get(10, rid, 1));
    const Shape field(module, tables.blob(tables.get(10, rid, 2)));
    if (name == "Zero" && (parent & 7) == 1 && owner && owner <= tables.count(1)) {
        const bool unsigned_owner = runtime_type(module, owner, "UIntPtr");
        if (!unsigned_owner && !runtime_type(module, owner, "IntPtr")) return false;
        const auto element = tag(Native, unsigned_owner);
        if (!field.end({6, element})) return false;
        result = {{{native_kind}, {}, false}, {}, token, Builtin::NativeZero, element};
        return true;
    }
    if ((parent & 7) != 4 || !owner || owner > tables.count(27) ||
        (name != "Item1" && name != "Item2")) return false;
    const auto index = static_cast<uint8_t>(name.back() - '1');
    if (!field.end({6, 0x13, index})) return false;
    // Math.DivRem and SinCos also produce homogeneous numeric value pairs.
    Shape vectors(module, tables.blob(tables.get(27, owner, 0)));
    const auto vector = geometry_pair::signature(vectors);
    if (vector.kind == Kind::GeometryValue && vectors.end()) {
        result = {{vector, {}, true}, geometry_pair::pair(vector), token, Builtin::NativePairField, index};
        return true;
    }
    Shape pair(module, tables.blob(tables.get(27, owner, 0)));
    if (pair.take({0x15, 0x11}) && pair.runtime("ValueTuple`2") && pair.take({2}) &&
        nfloat_type(pair) && nfloat_type(pair) && pair.end()) {
        result = {{{Kind::NFloatBits}, {}, true}, {Kind::NativePair, nfloat_tag},
                  token, Builtin::NativePairField, index};
        return true;
    }
    for (const bool sign : {true, false}) {
        Shape wide(module, tables.blob(tables.get(27, owner, 0)));
        if (!wide_members::pair_signature(wide, sign) || !wide.end()) continue;
        result = {{wide_members::value(sign), {}, true}, wide_members::pair(sign),
                  token, Builtin::NativePairField, index};
        return true;
    }
    Shape half_pair(module, tables.blob(tables.get(27, owner, 0)));
    if (half_pair.take({0x15, 0x11}) && half_pair.runtime("ValueTuple`2") && half_pair.take({2, 0x11}) &&
        half_pair.runtime("Half") && half_pair.take({0x11}) && half_pair.runtime("Half") && half_pair.end()) {
        result = {{{Kind::HalfBits}, {}, true}, {Kind::NativePair, 0x101}, token, Builtin::NativePairField, index};
        return true;
    }
    Shape big_pair(module, tables.blob(tables.get(27, owner, 0)));
    if (big_integer::pair_signature(big_pair) && big_pair.end()) {
        result = {{big_integer::value_type, {}, true}, {Kind::NativePair, big_integer::pair_tag},
                  token, Builtin::NativePairField, index};
        return true;
    }
    // Int32 pairs already use the general ValueTuple<Int32,...> machinery.
    constexpr uint8_t elements[] = {4, 5, 6, 7, 9, 10, 11, 12, 13, 0x18, 0x19};
    for (const auto element : elements) {
        Shape shape(module, tables.blob(tables.get(27, owner, 0)));
        if (!native_pair(shape, element) || !shape.end()) continue;
        const auto type = element < 10 ? Kind::I32 : element < 12 ? Kind::I64 :
                          element == 12 ? Kind::F32 : element == 13 ? Kind::F64 : native_kind;
        result = {{{type}, {}, true}, {Kind::NativePair, element}, token, Builtin::NativePairField, index};
        return true;
    }
    return false;
}

bool bind_native_integer(const BindingRequest& request, Call& result) {
    if (!request.instantiated && !request.method_arity && string_span_owner(request)) {
        auto shape = request.shape;
        if (!shape.take({0, 1}) || !span_shape(shape, CharText) || !shape.end({Text})) return false;
        result = {{{Kind::ReadOnlyCharSpan}, {{Kind::String}}, false}, {}, request.token, Builtin::StringToCharSpan};
        return true;
    }
    const bool unsigned_owner = request.runtime_owner("UIntPtr");
    if (!unsigned_owner && !request.runtime_owner("IntPtr")) return false;
    for (uint32_t index = 0; index < std::size(overloads); ++index) {
        const auto& overload = overloads[index];
        if (overload.name.empty() || overload.name != request.name || (unsigned_owner ? overload.owner == Signed : overload.owner == Unsigned) ||
            !matches(overload, request, unsigned_owner)) {
            continue;
        }
        Signature signature{{kind(overload.result)}, {}, overload.instance};
        if (overload.result == Pair) signature.result.token = tag(Native, unsigned_owner);
        for (const auto type : overload.parameters) {
            if (type != None) signature.parameters.push_back({kind(type)});
        }
        const Type owner = overload.instance ? Type{native_kind} : Type{};
        const auto builtin = overload.result == Void ? Builtin::NativeIntegerCtor :
                             overload.operation == Operation::TryParse ? Builtin::NativeTryParse :
                             overload.operation == Operation::BigMul ? Builtin::NativeBigMul :
                             overload.operation == Operation::TryFormat ? Builtin::NativeTryFormat :
                             overload.operation == Operation::DivRem ? Builtin::NativeDivRem :
                             Builtin::NativeInteger;
        result = {signature, owner, request.token, builtin,
                  2 * index + static_cast<uint32_t>(unsigned_owner)};
        return true;
    }
    return false;
}

Number native_integer_call(uint32_t id, Number receiver, const Number* args, size_t count,
                           StringPool* strings, Number* output, NativeBytes bytes, NativeChars chars) {
    if (id / 2 >= std::size(overloads)) throw StorageError{3, "invalid native integer operation"};
    const auto& overload = overloads[id / 2];
    const bool unsigned_owner = (id & 1) != 0;
    if (overload.name.empty() || count != arity(overload) || (count && !args) ||
        (unsigned_owner ? overload.owner == Signed : overload.owner == Unsigned)) {
        throw StorageError{3, "invalid native integer arguments"};
    }
    if (overload.instance && overload.result != Void) check(receiver, native_kind);
    for (size_t i = 0; i < count; ++i) {
        const auto type = overload.parameters[i];
        if (type == Text && args[i].kind == Kind::Null && !args[i].bits) continue;
        check(args[i], kind(type));
        if (type == Provider && args[i].bits) throw StorageError{5, "unsupported format provider"};
        if (type == NullObject && args[i].bits) throw StorageError{5, "unsupported boxed native integer"};
        if ((type == Text || type == CharText || type == ByteText || type == ByteDestination || type == CharDestination) &&
            args[i].bits > UINT32_MAX) throw StorageError{3, "invalid native integer text handle"};
    }

    // Bias signed values into unsigned sort order. Keep all arithmetic in
    // unsigned bits, including IntPtr.MinValue and negative rotation counts.
    const uint64_t bias = unsigned_owner ? 0 : sign_bit;
    const auto compare = [bias](uint64_t a, uint64_t b) {
        return ((a ^ bias) > (b ^ bias)) - ((a ^ bias) < (b ^ bias));
    };
    const auto op = overload.operation;
    const uint64_t x = count ? args[0].bits : 0;
    const uint64_t y = count > 1 ? args[1].bits : 0;
    switch (op) {
    case Operation::Size: return small(sizeof(void*));
    case Operation::PointerIn: case Operation::PointerOut:
        // Only the null value is representable. Never turn an integer into
        // a host pointer or expose an internal address through this binding.
        if (overload.instance && overload.result != Void ? receiver.bits : x) {
            throw StorageError{5, "non-null native pointer"};
        }
        return native(0);
    case Operation::DivRem: {
        if (!output) throw StorageError{3, "missing native remainder output"};
        const auto quotient = numeric_binary(unsigned_owner ? 0x5c : 0x5b, args[0], args[1]);
        *output = native(x - quotient.bits * y);
        return quotient;
    }
    case Operation::BigMul:
        if (!output) throw StorageError{3, "missing native integer multiplication output"};
        *output = native(x * y);
        return native(multiply_high<width>(x, y, unsigned_owner));
    case Operation::MinValue: return native(bias);
    case Operation::MaxValue: return native(mask ^ bias);
    case Operation::Add: case Operation::Subtract: {
        const auto offset = numeric_unary(0xd3, args[1]).bits; // signed Int32 offset for both owners
        return native(op == Operation::Add ? x + offset : x - offset);
    }
    case Operation::Leading: return native(leading(x));
    case Operation::Trailing: return native(x ? width - 1 - leading(x & (0 - x)) : width);
    case Operation::Log2:
        if (x & bias) throw StorageError{6, "System.ArgumentOutOfRangeException"};
        return native(x ? width - 1 - leading(x) : 0);
    case Operation::Compare: return small(compare(receiver.bits, x));
    case Operation::Equals: return small(receiver.bits == x);
    case Operation::CompareNull: return small(1);
    case Operation::EqualsNull: return small(0);
    case Operation::Hash:
        return {Kind::I32, static_cast<uint32_t>(receiver.bits ^ (receiver.bits >> 32))};
    case Operation::To32: return numeric_unary(unsigned_owner ? 0x88 : 0xb7, overload.instance ? receiver : args[0]);
    case Operation::To64: return numeric_unary(unsigned_owner ? 0x6e : 0x6a, overload.instance ? receiver : args[0]);
    case Operation::Equal: return small(x == y);
    case Operation::NotEqual: return small(x != y);
    case Operation::FromInteger: return numeric_unary(unsigned_owner ? 0x8b : 0xd4, args[0]);
    case Operation::CreateChecked: return numeric_unary(unsigned_owner ? 0xd5 : 0xd4, args[0]);
    case Operation::CreateSaturating:
        if (unsigned_owner && (x >> 31)) return native(0);
        [[fallthrough]];
    case Operation::CreateTruncating: return numeric_unary(0xd3, args[0]);
    case Operation::Parse: case Operation::Format:
        if (!strings) throw StorageError{3, "missing native integer string pool"};
        return convert_text(overload, unsigned_owner, receiver, args, *strings, bytes, chars);
    case Operation::TryFormat: {
        if (!strings || !output) throw StorageError{3, "missing native integer format output"};
        const auto handle = static_cast<uint32_t>(x);
        const bool utf8 = overload.parameters[0] == ByteDestination;
        if (utf8) validate_bytes(bytes, handle);
        else if (!chars.destination) throw StorageError{3, "missing character span storage"};
        const auto text = format_integer(chars.input, receiver.bits, unsigned_owner);
        if (text.size() > (utf8 ? bytes.count : chars.count)) {
            *output = small(0);
            return small(0);
        }
        if (utf8) {
            for (uint32_t i = 0; i < text.size(); ++i) {
                bytes.pool->write(handle, bytes.start + i, static_cast<uint8_t>(text[i]));
            }
        } else {
            chars.destination->copy(handle, chars.start, text);
        }
        *output = small(static_cast<int32_t>(text.size()));
        return small(1);
    }
    case Operation::TryParse:
        if (!strings || !output) throw StorageError{3, "missing native integer parse output"};
        try {
            *output = convert_text(overload, unsigned_owner, receiver, args, *strings, bytes, chars);
            return small(1);
        } catch (const StorageError& error) {
            const std::string_view reason = error.reason;
            if (error.status != 6 || (reason != "System.FormatException" &&
                reason != "System.OverflowException" && reason != "System.ArgumentNullException")) {
                throw;
            }
            *output = native(0);
            return small(0);
        }
    }
    throw StorageError{3, "unknown native integer operation"};
}

}  // namespace novaclr::vm::typed
