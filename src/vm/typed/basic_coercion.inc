// Preserve source and destination widths through verification. Numeric tags
// 2..14 are ECMA primitive types. The remaining forms are verified below.
namespace vb {

enum class Operation {
    Convert, Parse, Chars, Text, IsNumeric, TypeName, VbTypeName, SystemTypeName,
    IsNothing, IsReference, IsArray, IsDBNull, IsError, VarType, Color, Fix, Int, Hex, Oct, Str,
    CmpString, Add, Sub, Mul, Div, IDiv, Mod, Pow, And, Or, Xor, ShiftLeft, ShiftRight,
    Not, Plus, Minus, Cat, Equal, NotEqual, Greater, GreaterEqual, Less, LessEqual, Cmp, Copy,
    Choose, IIf, Switch, Partition, Asc, Chr, Filter, Find, ReverseFind, Join, Lower, Upper, Length,
    Replace, Split, Repeat, Reverse, Financial, Val, LowerBound, UpperBound, NumericFormat, DateFormat,
    ConvertDate, IsDate, DateString, Like
};

constexpr uint8_t decimal_tag = 15, object_tag = 28, chars_tag = 29, provider_tag = 30, variant_tag = 31;
constexpr uint8_t object_array_tag = 32, string_array_tag = 33, compare_tag = 34, date_tag = 35;
constexpr uint8_t due_tag = 36, array_tag = 37, tri_tag = 38, date_format_tag = 39, culture_tag = 40;
constexpr uint32_t base = 0x2000;

struct Method {
    std::string_view owner;
    std::string_view name;
    Operation op;
    uint8_t result;
    uint8_t first;
    uint8_t second = 0;
    uint8_t third = 0;
    uint8_t fourth = 0;
    uint8_t fifth = 0;
    uint8_t sixth = 0;
};

constexpr Method methods[] = {
    {"Interaction", "Choose", Operation::Choose, 28, 13, 32},
    {"Interaction", "IIf", Operation::IIf, 28, 2, 28, 28},
    {"Interaction", "Switch", Operation::Switch, 28, 32},
    {"Interaction", "Partition", Operation::Partition, 14, 10, 10, 10, 10},
    {"Strings", "Asc", Operation::Asc, 8, 3},
    {"Strings", "Asc", Operation::Asc, 8, 14},
    {"Strings", "Chr", Operation::Chr, 3, 8},
    {"Strings", "Filter", Operation::Filter, 33, 32, 14, 2, 34},
    {"Strings", "Filter", Operation::Filter, 33, 33, 14, 2, 34},
    {"Strings", "InStr", Operation::Find, 8, 14, 14, 34},
    {"Strings", "InStr", Operation::Find, 8, 8, 14, 14, 34},
    {"Strings", "InStrRev", Operation::ReverseFind, 8, 14, 14, 8, 34},
    {"Strings", "Join", Operation::Join, 14, 32, 14},
    {"Strings", "Join", Operation::Join, 14, 33, 14},
    {"Strings", "LCase", Operation::Lower, 3, 3},
    {"Strings", "LCase", Operation::Lower, 14, 14},
    {"Strings", "UCase", Operation::Upper, 3, 3},
    {"Strings", "UCase", Operation::Upper, 14, 14},
    {"Strings", "Len", Operation::Length, 8, 28},
    {"Strings", "Len", Operation::Length, 8, 15},
    {"Strings", "Len", Operation::Length, 8, 35},
    {"Strings", "Replace", Operation::Replace, 14, 14, 14, 14, 8, 8, 34},
    {"Strings", "Split", Operation::Split, 33, 14, 14, 8, 34},
    {"Strings", "StrComp", Operation::CmpString, 8, 14, 14, 34},
    {"Strings", "StrDup", Operation::Repeat, 28, 8, 28},
    {"Strings", "StrReverse", Operation::Reverse, 14, 14},
    {"Conversions", "ToBoolean", Operation::Convert, 2, 14},
    {"Conversions", "ToBoolean", Operation::Convert, 2, 28},
    {"BooleanType", "FromObject", Operation::Convert, 2, 28},
    {"BooleanType", "FromString", Operation::Convert, 2, 14},
    {"Conversions", "ToChar", Operation::Convert, 3, 28},
    {"CharType", "FromObject", Operation::Convert, 3, 28},
    {"Conversions", "ToSByte", Operation::Convert, 4, 14},
    {"Conversions", "ToSByte", Operation::Convert, 4, 28},
    {"Conversions", "ToByte", Operation::Convert, 5, 14},
    {"Conversions", "ToByte", Operation::Convert, 5, 28},
    {"ByteType", "FromObject", Operation::Convert, 5, 28},
    {"ByteType", "FromString", Operation::Convert, 5, 14},
    {"Conversions", "ToShort", Operation::Convert, 6, 14},
    {"Conversions", "ToShort", Operation::Convert, 6, 28},
    {"ShortType", "FromObject", Operation::Convert, 6, 28},
    {"ShortType", "FromString", Operation::Convert, 6, 14},
    {"Conversions", "ToUShort", Operation::Convert, 7, 14},
    {"Conversions", "ToUShort", Operation::Convert, 7, 28},
    {"Conversions", "ToInteger", Operation::Convert, 8, 14},
    {"Conversions", "ToInteger", Operation::Convert, 8, 28},
    {"IntegerType", "FromObject", Operation::Convert, 8, 28},
    {"IntegerType", "FromString", Operation::Convert, 8, 14},
    {"Conversions", "ToUInteger", Operation::Convert, 9, 14},
    {"Conversions", "ToUInteger", Operation::Convert, 9, 28},
    {"Conversions", "ToLong", Operation::Convert, 10, 14},
    {"Conversions", "ToLong", Operation::Convert, 10, 28},
    {"LongType", "FromObject", Operation::Convert, 10, 28},
    {"LongType", "FromString", Operation::Convert, 10, 14},
    {"Conversions", "ToULong", Operation::Convert, 11, 14},
    {"Conversions", "ToULong", Operation::Convert, 11, 28},
    {"Conversions", "ToSingle", Operation::Convert, 12, 14},
    {"Conversions", "ToSingle", Operation::Convert, 12, 28},
    {"SingleType", "FromObject", Operation::Convert, 12, 28},
    {"SingleType", "FromString", Operation::Convert, 12, 14},
    {"SingleType", "FromObject", Operation::Convert, 12, 28, 30},
    {"SingleType", "FromString", Operation::Convert, 12, 14, 30},
    {"Conversions", "ToString", Operation::Convert, 14, 12},
    {"Conversions", "ToString", Operation::Convert, 14, 12, 30},
    {"StringType", "FromSingle", Operation::Convert, 14, 12},
    {"StringType", "FromSingle", Operation::Convert, 14, 12, 30},
    {"Conversions", "ToDouble", Operation::Convert, 13, 14},
    {"Conversions", "ToDouble", Operation::Convert, 13, 28},
    {"DoubleType", "FromObject", Operation::Convert, 13, 28},
    {"DoubleType", "FromString", Operation::Convert, 13, 14},
    {"DoubleType", "FromObject", Operation::Convert, 13, 28, 30},
    {"DoubleType", "FromString", Operation::Convert, 13, 14, 30},
    {"Conversions", "ToString", Operation::Convert, 14, 13},
    {"Conversions", "ToString", Operation::Convert, 14, 13, 30},
    {"StringType", "FromDouble", Operation::Convert, 14, 13},
    {"StringType", "FromDouble", Operation::Convert, 14, 13, 30},
    {"Conversions", "ToString", Operation::Convert, 14, 28},
    {"StringType", "FromObject", Operation::Convert, 14, 28},
    {"Conversions", "ToDecimal", Operation::Convert, 15, 14},
    {"Conversions", "ToDecimal", Operation::Convert, 15, 28},
    {"DecimalType", "FromObject", Operation::Convert, 15, 28},
    {"DecimalType", "FromString", Operation::Convert, 15, 14},
    {"DecimalType", "FromObject", Operation::Convert, 15, 28, 30},
    {"DecimalType", "FromString", Operation::Convert, 15, 14, 30},
    {"Conversions", "ToString", Operation::Convert, 14, 15},
    {"Conversions", "ToString", Operation::Convert, 14, 15, 30},
    {"StringType", "FromDecimal", Operation::Convert, 14, 15},
    {"StringType", "FromDecimal", Operation::Convert, 14, 15, 30},
    {"DoubleType", "Parse", Operation::Parse, 13, 14, 30},
    {"DoubleType", "Parse", Operation::Parse, 13, 14},
    {"DecimalType", "Parse", Operation::Parse, 15, 14, 30},
    {"Conversions", "ToDecimal", Operation::Convert, 15, 2},
    {"DecimalType", "FromBoolean", Operation::Convert, 15, 2},
    {"Conversions", "ToCharArrayRankOne", Operation::Chars, 29, 14},
    {"CharArrayType", "FromString", Operation::Chars, 29, 14},
    {"Conversions", "ToCharArrayRankOne", Operation::Chars, 29, 28},
    {"CharArrayType", "FromObject", Operation::Chars, 29, 28},
    {"Conversions", "FromCharArray", Operation::Text, 14, 29},
    {"Conversions", "FromCharArraySubset", Operation::Text, 14, 29, 8, 8},
    {"Information", "IsNumeric", Operation::IsNumeric, 2, 28},
    {"Information", "TypeName", Operation::TypeName, 14, 28},
    {"Information", "VbTypeName", Operation::VbTypeName, 14, 14},
    {"Information", "SystemTypeName", Operation::SystemTypeName, 14, 14},
    {"Versioned", "IsNumeric", Operation::IsNumeric, 2, 28},
    {"Versioned", "TypeName", Operation::TypeName, 14, 28},
    {"Versioned", "VbTypeName", Operation::VbTypeName, 14, 14},
    {"Versioned", "SystemTypeName", Operation::SystemTypeName, 14, 14},
    {"Information", "IsNothing", Operation::IsNothing, 2, 28},
    {"Information", "IsReference", Operation::IsReference, 2, 28},
    {"Information", "IsArray", Operation::IsArray, 2, 28},
    {"Information", "IsDBNull", Operation::IsDBNull, 2, 28},
    {"Information", "IsError", Operation::IsError, 2, 28},
    {"Information", "VarType", Operation::VarType, 31, 28},
    {"Information", "QBColor", Operation::Color, 8, 8},
    {"Conversion", "Fix", Operation::Fix, 28, 28},
    {"Conversion", "Int", Operation::Int, 28, 28},
    {"Conversion", "Hex", Operation::Hex, 14, 28},
    {"Conversion", "Oct", Operation::Oct, 14, 28},
    {"Conversion", "Str", Operation::Str, 14, 28},
    {"Operators", "CompareString", Operation::CmpString, 8, 14, 14, 2},
    {"StringType", "StrCmp", Operation::CmpString, 8, 14, 14, 2},
    {"Operators", "AddObject", Operation::Add, 28, 28, 28},
    {"ObjectType", "AddObj", Operation::Add, 28, 28, 28},
    {"Operators", "SubtractObject", Operation::Sub, 28, 28, 28},
    {"ObjectType", "SubObj", Operation::Sub, 28, 28, 28},
    {"Operators", "MultiplyObject", Operation::Mul, 28, 28, 28},
    {"ObjectType", "MulObj", Operation::Mul, 28, 28, 28},
    {"Operators", "DivideObject", Operation::Div, 28, 28, 28},
    {"ObjectType", "DivObj", Operation::Div, 28, 28, 28},
    {"Operators", "IntDivideObject", Operation::IDiv, 28, 28, 28},
    {"ObjectType", "IDivObj", Operation::IDiv, 28, 28, 28},
    {"Operators", "ModObject", Operation::Mod, 28, 28, 28},
    {"ObjectType", "ModObj", Operation::Mod, 28, 28, 28},
    {"Operators", "ExponentObject", Operation::Pow, 28, 28, 28},
    {"ObjectType", "PowObj", Operation::Pow, 28, 28, 28},
    {"Operators", "AndObject", Operation::And, 28, 28, 28},
    {"ObjectType", "BitAndObj", Operation::And, 28, 28, 28},
    {"Operators", "OrObject", Operation::Or, 28, 28, 28},
    {"ObjectType", "BitOrObj", Operation::Or, 28, 28, 28},
    {"Operators", "XorObject", Operation::Xor, 28, 28, 28},
    {"ObjectType", "BitXorObj", Operation::Xor, 28, 28, 28},
    {"Operators", "LeftShiftObject", Operation::ShiftLeft, 28, 28, 28},
    {"ObjectType", "ShiftLeftObj", Operation::ShiftLeft, 28, 28, 8},
    {"Operators", "RightShiftObject", Operation::ShiftRight, 28, 28, 28},
    {"ObjectType", "ShiftRightObj", Operation::ShiftRight, 28, 28, 8},
    {"Operators", "NotObject", Operation::Not, 28, 28},
    {"ObjectType", "NotObj", Operation::Not, 28, 28},
    {"Operators", "PlusObject", Operation::Plus, 28, 28},
    {"ObjectType", "PlusObj", Operation::Plus, 28, 28},
    {"Operators", "NegateObject", Operation::Minus, 28, 28},
    {"ObjectType", "NegObj", Operation::Minus, 28, 28},
    {"Operators", "ConcatenateObject", Operation::Cat, 28, 28, 28},
    {"ObjectType", "StrCatObj", Operation::Cat, 28, 28, 28},
    {"Operators", "CompareObjectEqual", Operation::Equal, 28, 28, 28, 2},
    {"Operators", "ConditionalCompareObjectEqual", Operation::Equal, 2, 28, 28, 2},
    {"Operators", "CompareObjectNotEqual", Operation::NotEqual, 28, 28, 28, 2},
    {"Operators", "ConditionalCompareObjectNotEqual", Operation::NotEqual, 2, 28, 28, 2},
    {"Operators", "CompareObjectGreater", Operation::Greater, 28, 28, 28, 2},
    {"Operators", "ConditionalCompareObjectGreater", Operation::Greater, 2, 28, 28, 2},
    {"Operators", "CompareObjectGreaterEqual", Operation::GreaterEqual, 28, 28, 28, 2},
    {"Operators", "ConditionalCompareObjectGreaterEqual", Operation::GreaterEqual, 2, 28, 28, 2},
    {"Operators", "CompareObjectLess", Operation::Less, 28, 28, 28, 2},
    {"Operators", "ConditionalCompareObjectLess", Operation::Less, 2, 28, 28, 2},
    {"Operators", "CompareObjectLessEqual", Operation::LessEqual, 28, 28, 28, 2},
    {"Operators", "ConditionalCompareObjectLessEqual", Operation::LessEqual, 2, 28, 28, 2},
    {"ObjectType", "ObjTst", Operation::Cmp, 8, 28, 28, 2},
    {"ObjectType", "XorObj", Operation::Xor, 28, 28, 28},
    {"ObjectType", "GetObjectValuePrimitive", Operation::Copy, 28, 28},
    {"Financial", "FV", Operation::Financial, 13, 13, 13, 13, 13, due_tag},
    {"Financial", "PV", Operation::Financial, 13, 13, 13, 13, 13, due_tag},
    {"Financial", "Pmt", Operation::Financial, 13, 13, 13, 13, 13, due_tag},
    {"Financial", "IPmt", Operation::Financial, 13, 13, 13, 13, 13, 13, due_tag},
    {"Financial", "PPmt", Operation::Financial, 13, 13, 13, 13, 13, 13, due_tag},
    {"Financial", "Rate", Operation::Financial, 13, 13, 13, 13, 13, due_tag, 13},
    {"Financial", "NPer", Operation::Financial, 13, 13, 13, 13, 13, due_tag},
    {"Financial", "SLN", Operation::Financial, 13, 13, 13, 13},
    {"Financial", "SYD", Operation::Financial, 13, 13, 13, 13, 13},
    {"Financial", "DDB", Operation::Financial, 13, 13, 13, 13, 13, 13},
    {"Conversion", "Val", Operation::Val, 13, 14},
    {"Conversion", "Val", Operation::Val, 13, 28},
    {"Information", "LBound", Operation::LowerBound, 8, array_tag, 8},
    {"Information", "UBound", Operation::UpperBound, 8, array_tag, 8},
    {"Information", "IsDate", Operation::IsDate, 2, 28},
    {"Conversions", "ToDate", Operation::ConvertDate, date_tag, 28},
    {"Conversions", "ToDate", Operation::ConvertDate, date_tag, 14},
    {"Conversions", "ToString", Operation::DateString, 14, date_tag},
    {"DateType", "FromObject", Operation::ConvertDate, date_tag, 28},
    {"DateType", "FromString", Operation::ConvertDate, date_tag, 14},
    {"DateType", "FromString", Operation::ConvertDate, date_tag, 14, culture_tag},
    {"StringType", "FromDate", Operation::DateString, 14, date_tag},
    {"StringType", "StrLike", Operation::Like, 2, 14, 14, compare_tag},
    {"StringType", "StrLikeBinary", Operation::Like, 2, 14, 14},
    {"StringType", "StrLikeText", Operation::Like, 2, 14, 14},
    {"ObjectType", "LikeObj", Operation::Like, 2, 28, 28, compare_tag},
    {"LikeOperator", "LikeString", Operation::Like, 2, 14, 14, compare_tag},
    {"LikeOperator", "LikeObject", Operation::Like, 28, 28, 28, compare_tag},
    {"Strings", "Format", Operation::NumericFormat, 14, 28, 14},
    {"Strings", "FormatDateTime", Operation::DateFormat, 14, date_tag, date_format_tag},
    {"Strings", "FormatNumber", Operation::NumericFormat, 14, 28, 8, tri_tag, tri_tag, tri_tag},
    {"Strings", "FormatCurrency", Operation::NumericFormat, 14, 28, 8, tri_tag, tri_tag, tri_tag},
    {"Strings", "FormatPercent", Operation::NumericFormat, 14, 28, 8, tri_tag, tri_tag, tri_tag},
};

Type stack_type(uint8_t tag) {
    switch (tag) {
    case object_array_tag: return {Kind::ObjectArray};
    case string_array_tag: return {Kind::StringArray};
    case date_tag: return {Kind::DateTime};
    case array_tag: return {Kind::SystemArray};
    case culture_tag: return {Kind::InvariantCulture};
    case decimal_tag: return {Kind::Decimal};
    case object_tag: return {Kind::Object};
    case chars_tag: return {Kind::CharArray};
    case provider_tag: return {Kind::Null}; // Only the implicit invariant provider.
    default: return basic_type(tag);
    }
}

bool parameter(const Module& module, Shape& shape, uint8_t tag) {
    uint32_t token = 0;
    switch (tag) {
    case object_array_tag: return shape.take({0x1d, 0x1c});
    case string_array_tag: return shape.take({0x1d, 14});
    case array_tag: return shape.take({0x12}) && shape.runtime("Array");
    case culture_tag: return shape.take({0x12}) && shape.runtime("CultureInfo", "System.Globalization");
    case date_format_tag: case tri_tag:
        return shape.take({0x11}) && shape.type_ref(token) &&
               assembly_type_ref(module, token & 0xffffffu, tag == tri_tag ? "TriState" : "DateFormat",
                                 "Microsoft.VisualBasic", assembly);
    case due_tag:
        return shape.take({0x11}) && shape.type_ref(token) &&
               assembly_type_ref(module, token & 0xffffffu, "DueDate", "Microsoft.VisualBasic", assembly);
    case compare_tag:
        return shape.take({0x11}) && shape.type_ref(token) &&
               assembly_type_ref(module, token & 0xffffffu, "CompareMethod", "Microsoft.VisualBasic", assembly);
    case date_tag: return shape.take({0x11}) && shape.runtime("DateTime");
    case decimal_tag: return shape.take({0x11}) && shape.runtime("Decimal");
    case chars_tag: return shape.take({0x1d, 3});
    case provider_tag:
        return shape.take({0x12}) && shape.runtime("NumberFormatInfo", "System.Globalization");
    case variant_tag:
        return shape.take({0x11}) && shape.type_ref(token) &&
               assembly_type_ref(module, token & 0xffffffu, "VariantType", "Microsoft.VisualBasic", assembly);
    default: return shape.take({tag});
    }
}

bool bind(const BindingRequest& request, Call& result) {
    const auto rid = request.parent >> 3;
    const auto& tables = request.module.tables;
    if (!rid || rid > tables.count(1)) return false;
    const auto space = tables.string(tables.get(1, rid, 2));
    if (space != ns && space != "Microsoft.VisualBasic") return false;
    const auto owner = tables.string(tables.get(1, rid, 1));
    for (uint32_t i = 0; i < std::size(methods); ++i) {
        const auto& m = methods[i];
        if (request.name != m.name || owner != m.owner) continue;
        auto shape = request.shape;
        const uint8_t tags[] = {m.first, m.second, m.third, m.fourth, m.fifth, m.sixth};
        uint8_t count = 0;
        while (count < std::size(tags) && tags[count]) ++count;
        if (!shape.take({0, count}) || !parameter(request.module, shape, m.result)) continue;
        Signature signature{stack_type(m.result), {}, false};
        for (uint8_t n = 0; n < count; ++n) {
            if (!parameter(request.module, shape, tags[n])) break;
            signature.parameters.push_back(stack_type(tags[n]));
        }
        if (signature.parameters.size() != count || !shape.end()) continue;
        const auto expected = m.owner == "Information" || m.owner == "Conversion" || m.owner == "Financial" ||
                              m.owner == "Interaction" || m.owner == "Strings" ? "Microsoft.VisualBasic" : ns;
        if (!assembly_type_ref(request.module, rid, m.owner, expected, assembly)) continue;
        result = {std::move(signature), {}, request.token, Builtin::LateBinding, base + i};
        return true;
    }
    return false;
}


// Object arguments retain the actual box tag, including distinctions lost on
// the evaluation stack. A string is a string-pool identity, never a box ID.
constexpr Kind box_kinds[] = {
    Kind::Null, Kind::Null, Kind::Boolean, Kind::Character, Kind::I8, Kind::U8,
    Kind::I16, Kind::U16, Kind::I32, Kind::U32, Kind::I64, Kind::U64, Kind::F32, Kind::F64
};
struct Scalar {
    uint8_t tag;
    uint64_t bits;
    uint32_t low() const { return static_cast<uint32_t>(bits); }
};

[[noreturn]] void bad_cast() { throw StorageError{6, "System.InvalidCastException"}; }
[[noreturn]] void overflow() { throw StorageError{6, "System.OverflowException"}; }
[[noreturn]] void argument_error() { throw StorageError{6, "System.ArgumentException"}; }
[[noreturn]] void null_argument() { throw StorageError{6, "System.ArgumentNullException"}; }
Number integer(uint32_t bits) { return {Kind::I32, bits}; }

bool equal_ascii(std::u16string_view a, std::u16string_view b) {
    if (a.size() != b.size()) return false;
    const auto fold = [](char16_t c) { return c >= u'A' && c <= u'Z' ? c + 32 : c; };
    for (size_t i = 0; i < a.size(); ++i)
        if (fold(a[i]) != fold(b[i])) return false;
    return true;
}

struct TypeName {
    std::u16string_view system;
    std::u16string_view basic;
    uint32_t variant;
};
constexpr TypeName names[] = {
    {u"", u"Nothing", 9}, {u"System.Object", u"Object", 9},
    {u"System.Boolean", u"Boolean", 11}, {u"System.Char", u"Char", 18},
    {u"System.SByte", u"SByte", 36}, {u"System.Byte", u"Byte", 17},
    {u"System.Int16", u"Short", 2}, {u"System.UInt16", u"UShort", 36},
    {u"System.Int32", u"Integer", 3}, {u"System.UInt32", u"UInteger", 36},
    {u"System.Int64", u"Long", 20}, {u"System.UInt64", u"ULong", 36},
    {u"System.Single", u"Single", 4}, {u"System.Double", u"Double", 5},
    {u"System.String", u"String", 8}, {u"System.Decimal", u"Decimal", 14},
    {u"System.DateTime", u"Date", 7},
};

struct Context {
    Storage& storage;
    StringPool& strings;
    Bytes& bytes;
    Chars& chars;
    DecimalValues& decimals;

    Number text(std::u16string_view s) { return {Kind::String, strings.create(s)}; }

    Scalar unbox(Number arg) const {
        if (!arg.bits) return {0, 0};
        const auto id = static_cast<uint32_t>(arg.bits);
        if (arg.kind == Kind::String) return {14, id};
        if (arg.kind == Kind::CharArray) return {chars_tag, id};
        if (arg.kind != Kind::Object) unsupported();
        if (storage.is_db_null(id)) bad_cast();
        for (uint8_t tag = 2; tag < std::size(box_kinds); ++tag) {
            const auto kind = box_kinds[tag];
            if (!storage.boxed(id, kind)) continue;
            const auto bits = tag >= 10 ? storage.unbox_i64(id, kind) :
                                        static_cast<uint32_t>(storage.unbox(id, kind));
            return {tag, bits};
        }
        unsupported();
    }

    Number box(Scalar value) {
        if (!value.tag) return {Kind::Object, 0};
        if (value.tag == 14) return {Kind::String, value.low()};
        if (value.tag < 2 || value.tag >= std::size(box_kinds)) unsupported();
        const auto kind = box_kinds[value.tag];
        const auto ref = value.tag >= 10 ? storage.box_i64(value.bits, kind)
                                         : storage.box(interp::signed_bits(value.low()), kind);
        return {Kind::Object, ref};
    }

    // Use the same checked primitive conversion, midpoint rounding, decimal
    // pool and invariant formatting as System.Convert after applying VB rules.
    Number change(Scalar input, uint8_t target) {
        if (input.tag == target) return {stack_type(target).kind, input.bits};
        Call conversion{};
        conversion.id = input.tag | (static_cast<uint32_t>(target) << 8);
        const ConvertArgument arg{{stack_type(input.tag).kind, input.bits}, 0, 0};
        auto bits = convert_value(conversion, &arg, strings, bytes, chars, storage, decimals).bits;
        const auto kind = stack_type(target).kind;
        if (kind == Kind::I32 || kind == Kind::F32) bits &= UINT32_MAX;
        return {kind, bits};
    }

    // VB accepts an unsigned 64-bit pattern after &H or &O. Except when
    // converting directly to ULong, the pattern is first interpreted as Long.
    Number radix(std::u16string_view digits, unsigned radix_value, uint8_t target) {
        if (digits.empty()) bad_cast();
        uint64_t bits = 0;
        for (const auto c : digits) {
            const auto digit = c >= u'0' && c <= u'9' ? c - u'0' :
                               c >= u'a' && c <= u'f' ? c - u'a' + 10 :
                               c >= u'A' && c <= u'F' ? c - u'A' + 10 : 16;
            const auto n = static_cast<unsigned>(digit);
            if (n >= radix_value) bad_cast();
            if (bits > (UINT64_MAX - n) / radix_value) overflow();
            bits = bits * radix_value + n;
        }
        if (target == 11) return {Kind::I64, bits};
        return change({10, bits}, target);
    }

    Number parse(uint32_t id, uint8_t target, bool strict) {
        if (!id) {
            if (strict) null_argument();
            if (target == 2) bad_cast();
            return {stack_type(target).kind, 0};
        }
        const std::u16string_view s = strings.text(id);
        if (target == 3) return integer(s.empty() ? 0 : s.front());
        if (target == 2) {
            if (equal_ascii(s, u"true")) return integer(1);
            if (equal_ascii(s, u"false")) return integer(0);
        }
        if (!strict) {
            const auto pos = s.find_first_not_of(u" \u3000");
            if (pos != s.npos && s.size() - pos >= 2 && s[pos] == u'&') {
                const auto c = s[pos + 1];
                if (c == u'h' || c == u'H') return radix(s.substr(pos + 2), 16, target);
                if (c == u'o' || c == u'O') return radix(s.substr(pos + 2), 8, target);
            }
        }
        try {
            // VB uses Decimal for wide integers so large values never round
            // through a 53-bit binary mantissa. Smaller targets go via Double.
            if (target == decimal_tag || target == 10 || target == 11) {
                const auto value = decimals.parse(s, 511);
                return change({decimal_tag, value.bits}, target);
            }
            const auto value = scalar_parse(s, 511, 13);
            return change({13, value.bits}, target);
        } catch (const StorageError& e) {
            if (!strict && e.status == 6 && std::string_view(e.reason) == "System.FormatException") bad_cast();
            throw;
        }
    }

    Number convert(Scalar input, uint8_t target) {
        if (!input.tag) return {stack_type(target).kind, 0};
        if (input.tag == chars_tag && target == 14) return text(chars.array(input.low()));
        if (input.tag == 14 && target != 14) return parse(input.low(), target, false);
        if (input.tag == 3 && target != 3 && target != 14) bad_cast();
        if (target == 3 && input.tag != 3) bad_cast();
        if (input.tag == chars_tag) bad_cast();
        if (input.tag == 2 && target != 2 && target != 14) {
            // True widens to -1 for signed or floating targets and to all
            // bits set at the destination width for unsigned targets.
            if (target == 5 || target == 7 || target == 9 || target == 11) {
                const unsigned width = 8u << ((target - 5) / 2);
                return {stack_type(target).kind, input.bits ? UINT64_MAX >> (64 - width) : 0};
            }
            input = {8, input.bits ? UINT32_MAX : 0u};
        }
        return change(input, target);
    }

    Number translate_name(uint32_t id, bool system, bool versioned) {
        if (!id) return {Kind::String, 0};
        std::u16string_view input = strings.text(id);
        while (!input.empty() && input.front() == u' ') input.remove_prefix(1);
        while (!input.empty() && input.back() == u' ') input.remove_suffix(1);
        for (size_t i = 1; i < std::size(names); ++i) {
            const auto& name = names[i];
            if (!versioned && name.variant == 36) continue;
            if (system && equal_ascii(input, name.basic)) return text(name.system);
            if (!system && (equal_ascii(input, name.system) || equal_ascii(input, name.system.substr(7))))
                return text(name.basic);
        }
        return {Kind::String, 0};
    }

    Number information(Operation op, Number arg, bool versioned) {
        if (arg.kind == Kind::DateTime) return op == Operation::TypeName ? text(u"Date") : integer(7);
        const bool array = arg.kind == Kind::Array || arg.kind == Kind::ObjectArray ||
                           arg.kind == Kind::StringArray || arg.kind == Kind::CharArray ||
                           arg.kind == Kind::ByteArray || arg.kind == Kind::BooleanArray;
        if (op == Operation::IsNothing) return integer(!arg.bits);
        if (op == Operation::IsArray) return integer(array && arg.bits);
        if (op == Operation::IsError) return integer(arg.kind == Kind::Exception && arg.bits);
        const bool db_null = arg.kind == Kind::Object && storage.is_db_null(static_cast<uint32_t>(arg.bits));
        if (op == Operation::IsDBNull) return integer(db_null);
        if (db_null) {
            if (op == Operation::TypeName) return text(u"DBNull");
            if (op == Operation::VarType) return integer(1); // VariantType.Null
            return integer(op == Operation::IsReference);
        }
        if (array && arg.bits) {
            if (op == Operation::IsReference) return integer(1);
            if (op == Operation::IsNumeric) return integer(0);
            const auto index = arg.kind == Kind::Array ? 8 : arg.kind == Kind::CharArray ? 3 :
                arg.kind == Kind::ByteArray ? 5 : arg.kind == Kind::BooleanArray ? 2 :
                arg.kind == Kind::StringArray ? 14 : 1;
            if (op == Operation::VarType) return integer(8192u | names[index].variant);
            return text(std::u16string(names[index].basic) + u"()");
        }
        const auto value = unbox(arg);
        if (op == Operation::IsReference) return integer(!value.tag || value.tag == 14);
        if (op == Operation::VarType) return integer(names[value.tag].variant);
        if (op == Operation::TypeName) {
            const auto& name = names[value.tag];
            return text(!versioned && name.variant == 36 ? name.system.substr(7) : name.basic);
        }
        if (value.tag == 14) {
            try {
                parse(value.low(), 13, false);
                return integer(1);
            } catch (const StorageError& e) {
                if (e.status != 6) throw;
                return integer(0);
            }
        }
        return integer(value.tag && value.tag != 3);
    }

    static int64_t signed64(uint64_t n) noexcept {
        return n <= INT64_MAX ? static_cast<int64_t>(n) : -1 - static_cast<int64_t>(~n);
    }

    int64_t integral(Scalar input) {
        return signed64(convert(input, 10).bits);
    }

    double floating(Scalar input) {
        const auto bits = convert(input, 13).bits;
        double result;
        std::memcpy(&result, &bits, sizeof(result));
        return result;
    }

    Number real(double value, bool single = false) {
        uint64_t bits = 0;
        std::memcpy(&bits, &value, sizeof(value));
        return box({static_cast<uint8_t>(single ? 12 : 13), single ? change({13, bits}, 12).bits : bits});
    }

    std::u16string_view as_text(Scalar input) {
        const auto id = static_cast<uint32_t>(convert(input, 14).bits);
        return id ? std::u16string_view(strings.text(id)) : std::u16string_view{};
    }

    Number formatted(Operation op, Scalar input, Number original) {
        if (!input.tag) null_argument();
        if (op == Operation::Fix || op == Operation::Int) {
            if (input.tag == 2) return box({8, input.bits});
            if (input.tag == 3 || input.tag == chars_tag) argument_error();
            if (input.tag == 14) input = {13, convert(input, 13).bits};
            if (input.tag < 12) return original;
            const auto d = floating(input);
            return real(op == Operation::Fix ? std::trunc(d) : std::floor(d), input.tag == 12);
        }
        if (op == Operation::Str) {
            if (input.tag == 2) return convert(input, 14);
            if (input.tag == 3 || input.tag == chars_tag) bad_cast();
            if (input.tag == 14) input = {13, convert(input, 13).bits};
            auto s = std::u16string(as_text(input));
            if (s.empty() || s.front() != u'-') s.insert(s.begin(), u' ');
            if (s.size() >= 3 && s[1] == u'0' && s[2] == u'.') s.erase(1, 1);
            return text(s);
        }
        if (input.tag == 2 || input.tag == 3 || input.tag == chars_tag) argument_error();
        auto bits = input.bits;
        if (input.tag >= 12) bits = convert(input, 10).bits;
        if (input.tag <= 5) bits &= 0xff;
        else if (input.tag <= 7) bits &= 0xffff;
        else if (input.tag <= 9 || ((input.tag == 10 || input.tag >= 12) && signed64(bits) >= INT32_MIN &&
                                    signed64(bits) <= INT32_MAX)) bits &= UINT32_MAX;
        const unsigned radix_value = op == Operation::Hex ? 16 : 8;
        char16_t digits[22];
        auto cursor = std::end(digits);
        do {
            *--cursor = u"0123456789ABCDEF"[bits % radix_value];
            bits /= radix_value;
        } while (bits);
        return text({cursor, static_cast<size_t>(std::end(digits) - cursor)});
    }

    static int compare(std::u16string_view a, std::u16string_view b, bool insensitive) {
        // Text comparison needs linguistic collation outside the invariant
        // ASCII letter/digit subset. Binary comparison is ordinal UTF-16.
        if (insensitive) {
            const auto safe = [](char16_t c) {
                return (c >= u'a' && c <= u'z') || (c >= u'A' && c <= u'Z') ||
                       (c >= u'0' && c <= u'9') || c == u' ';
            };
            if (!std::all_of(a.begin(), a.end(), safe) || !std::all_of(b.begin(), b.end(), safe)) unsupported();
        }
        const auto result = compare_char_text(a, b, insensitive);
        return (result > 0) - (result < 0);
    }

    Number relation(const Method& m, Scalar a, Scalar b, bool insensitive) {
        int order = 0;
        bool unordered = false;
        const auto string_like = [](uint8_t tag) { return tag == 14 || tag == 3 || !tag; };
        if (string_like(a.tag) && string_like(b.tag)) {
            if (m.op == Operation::Cmp && !insensitive && a.tag == 14 && b.tag == 14)
                return integer(strings.invoke(Builtin::StringCompare, 0, {a.low(), b.low(), 4}));
            order = compare(as_text(a), as_text(b), insensitive);
        } else if (a.tag == 3 || b.tag == 3) {
            bad_cast();
        } else if ((a.tag == 2 && b.tag == 14) || (a.tag == 14 && b.tag == 2)) {
            const auto x = convert(a, 2).bits;
            const auto y = convert(b, 2).bits;
            order = (x < y) - (x > y);
        } else if (a.tag >= 12 || b.tag >= 12) {
            const auto x = floating(a), y = floating(b);
            unordered = std::isnan(x) || std::isnan(y);
            order = (x > y) - (x < y);
        } else {
            const auto x = integral(a), y = integral(b);
            order = (x > y) - (x < y);
        }
        if (m.op == Operation::Cmp) return integer(static_cast<uint32_t>(order));
        bool result = false;
        switch (m.op) {
        case Operation::Equal: result = !unordered && order == 0; break;
        case Operation::NotEqual: result = unordered || order != 0; break;
        case Operation::Less: result = order < 0; break;
        case Operation::LessEqual: result = !unordered && order <= 0; break;
        case Operation::Greater: result = order > 0; break;
        case Operation::GreaterEqual: result = !unordered && order >= 0; break;
        default: unsupported();
        }
        return m.result == 2 ? integer(result) : box({2, result});
    }

    // A widening step occurs only on overflow. Signed 32-bit products fit
    // into Int64, including Int32.MinValue squared. Large Long operations
    // that require Decimal promotion are explicitly refused.
    Number signed_result(int64_t n, uint8_t tag) {
        if (tag == 5 && (n < 0 || n > UINT8_MAX)) tag = 6;
        if (tag == 6 && (n < INT16_MIN || n > INT16_MAX)) tag = 8;
        if (tag == 8 && (n < INT32_MIN || n > INT32_MAX)) tag = 10;
        return box({tag, static_cast<uint64_t>(n)});
    }

    static uint8_t signed_tag(uint8_t tag) {
        if (tag == 2) return 6;
        if (tag == 5 || tag == 6 || tag == 8 || tag == 10) return tag;
        if (tag >= 12 && tag <= 14) return 10;
        if (!tag) return 8;
        unsupported();
    }

    Number calculate(const Method& m, const std::vector<Number>& args) {
        const auto op = m.op;
        const auto a = unbox(args[0]);
        const Scalar b = m.second == 8 ? Scalar{8, args.at(1).bits} :
                         m.second ? unbox(args.at(1)) : Scalar{0, 0};
        if (op == Operation::Copy) return box(a);
        if (op >= Operation::Equal && op <= Operation::Cmp)
            return relation(m, a, b, args.at(2).bits != 0);
        if (op == Operation::Cat || (op == Operation::Add &&
            (a.tag == 14 || a.tag == 3 || !a.tag) && (b.tag == 14 || b.tag == 3 || !b.tag) &&
            (a.tag || b.tag))) {
            std::u16string value(as_text(a));
            value.append(as_text(b));
            return text(value);
        }
        if (a.tag == 3 || b.tag == 3) bad_cast();
        if (m.owner == "ObjectType" && m.name == "XorObj")
            return box({2, convert(a, 2).bits != convert(b, 2).bits});
        if ((op == Operation::And || op == Operation::Or || op == Operation::Xor) &&
            ((a.tag == 2 && b.tag == 14) || (a.tag == 14 && b.tag == 2))) {
            const auto x = convert(a, 2).bits, y = convert(b, 2).bits;
            return box({2, op == Operation::And ? x & y : op == Operation::Or ? x | y : x ^ y});
        }
        if (op == Operation::Plus || op == Operation::Minus) {
            if (a.tag >= 12) {
                const auto n = floating(a);
                return real(op == Operation::Minus ? -n : n, a.tag == 12);
            }
            const auto x = integral(a);
            if (op == Operation::Minus && x == INT64_MIN) unsupported();
            const auto tag = signed_tag(a.tag);
            return signed_result(op == Operation::Minus ? -x : x, tag == 5 && op == Operation::Minus ? 6 : tag);
        }
        if (op == Operation::Div || op == Operation::Pow ||
            ((a.tag >= 12 || b.tag >= 12) && (op == Operation::Add || op == Operation::Sub ||
             op == Operation::Mul || op == Operation::Mod))) {
            const auto x = floating(a), y = floating(b);
            const bool single = std::max(a.tag, b.tag) == 12;
            switch (op) {
            case Operation::Add: return real(x + y, single);
            case Operation::Sub: return real(x - y, single);
            case Operation::Mul: return real(x * y, single);
            case Operation::Div: return real(x / y, single);
            case Operation::Mod: return real(std::fmod(x, y), single);
            case Operation::Pow: return real(std::pow(x, y));
            default: unsupported();
            }
        }
        const auto x = integral(a);
        if (op == Operation::Not) {
            if (a.tag == 2) return box({2, !x});
            return box({signed_tag(a.tag), ~static_cast<uint64_t>(x)});
        }
        if (op == Operation::ShiftLeft || op == Operation::ShiftRight) {
            const auto tag = signed_tag(a.tag);
            const unsigned width = tag == 10 ? 64 : tag == 8 ? 32 : tag == 6 ? 16 : 8;
            const auto count = static_cast<unsigned>(convert(b, 8).bits) & (width - 1);
            const auto bits = static_cast<uint64_t>(x);
            const auto right = x < 0 ? ~(~bits >> count) : bits >> count;
            return box({tag, op == Operation::ShiftLeft ? bits << count : right});
        }
        const auto y = integral(b);
        const auto tag = std::max(signed_tag(a.tag ? a.tag : b.tag), signed_tag(b.tag ? b.tag : a.tag));
        if (op == Operation::And || op == Operation::Or || op == Operation::Xor) {
            const auto result = op == Operation::And ? (x & y) : op == Operation::Or ? (x | y) : (x ^ y);
            if ((a.tag == 2 || b.tag == 2) && (!a.tag || a.tag == 2) && (!b.tag || b.tag == 2))
                return box({2, result != 0});
            return box({tag, static_cast<uint64_t>(result)});
        }
        if (op == Operation::IDiv || op == Operation::Mod) {
            if (!y) throw StorageError{6, "System.DivideByZeroException"};
            if (x == INT64_MIN && y == -1) {
                if (op == Operation::Mod) return box({tag, 0});
                overflow();
            }
            if (m.owner == "ObjectType" && op == Operation::IDiv && tag == 8 && x == INT32_MIN && y == -1)
                overflow();
            return signed_result(op == Operation::IDiv ? x / y : x % y, tag);
        }
        if (op == Operation::Add) {
            if ((y > 0 && x > INT64_MAX - y) || (y < 0 && x < INT64_MIN - y)) unsupported();
            return signed_result(x + y, tag);
        }
        if (op == Operation::Sub) {
            if ((y > 0 && x < INT64_MIN + y) || (y < 0 && x > INT64_MAX + y)) unsupported();
            return signed_result(x - y, tag);
        }
        if (op == Operation::Mul) {
            const auto magnitude = [](int64_t n) {
                return n < 0 ? 0u - static_cast<uint64_t>(n) : static_cast<uint64_t>(n);
            };
            const auto limit = static_cast<uint64_t>(INT64_MAX) + ((x < 0) != (y < 0));
            if (x && magnitude(y) > limit / magnitude(x)) unsupported();
            return signed_result(x * y, tag);
        }
        unsupported();
    }

#include "basic_strings.inc"
#include "basic_financial.inc"
#include "basic_numeric.inc"
#include "basic_format.inc"
#include "basic_like.inc"

    Number invoke(uint32_t index, const std::vector<Number>& args) {
        if (index >= std::size(methods)) unsupported();
        const auto& m = methods[index];
        if (m.second == provider_tag && args.at(1).bits) unsupported();
        const auto first = args.at(0);
        const auto id = static_cast<uint32_t>(first.bits);
        const auto op = m.op;
        switch (op) {
        case Operation::Like: return like(m, args);
        case Operation::ConvertDate:
            if (first.kind == Kind::DateTime) return first;
            if (!id && m.first == object_tag) return {Kind::DateTime, 0};
            if (!id || first.kind != Kind::String) bad_cast();
            return vb_date_time(strings.text(id));
        case Operation::IsDate:
            if (first.kind == Kind::DateTime) return integer(1);
            if (!id || first.kind != Kind::String) return integer(0);
            try {
                vb_date_time(strings.text(id));
                return integer(1);
            } catch (const StorageError& e) {
                if (e.status != 6) throw;
                return integer(0);
            }
        case Operation::DateString: return format_date(first, 0, true);
        case Operation::NumericFormat: return format_number(m, args);
        case Operation::DateFormat: return format_date(first, args.at(1).bits);
        case Operation::Financial: return financial(m, args);
        case Operation::LowerBound: case Operation::UpperBound:
            return bounds(first, args.at(1), op == Operation::UpperBound);
        case Operation::Val: return val(first);
        case Operation::Convert:
            if (first.kind == Kind::DateTime && m.result == 14) return format_date(first, 0, true);
            return convert(m.first == object_tag ? unbox(first) : Scalar{m.first, first.bits}, m.result);
        case Operation::Parse:
            return parse(id, m.result, true);
        case Operation::Text: {
            if (!id) {
                if (m.second) null_argument();
                return text(u"");
            }
            auto input = chars.array(id);
            if (!m.second) return text(input);
            const auto start = static_cast<uint32_t>(args.at(1).bits);
            const auto length = static_cast<uint32_t>(args.at(2).bits);
            if (start > input.size() || length > input.size() - start)
                throw StorageError{6, "System.ArgumentOutOfRangeException"};
            return text(input.substr(start, length));
        }
        case Operation::Chars:
            if (first.kind == Kind::CharArray && id) return first;
            if (id && first.kind != Kind::String) bad_cast();
            return {Kind::CharArray, id ? chars.create(strings.text(id)) : chars.create(0)};
        case Operation::SystemTypeName: case Operation::VbTypeName:
            return translate_name(id, op == Operation::SystemTypeName, m.owner == "Versioned");
        case Operation::IsNothing: case Operation::IsReference: case Operation::IsArray:
        case Operation::IsDBNull: case Operation::IsError: case Operation::VarType:
        case Operation::IsNumeric: case Operation::TypeName:
            return information(op, first, m.owner == "Versioned");
        case Operation::Color: {
            // QBColor encodes the 16-color DOS palette as a COLORREF.
            constexpr uint32_t palette[] = {
                0, 0x800000, 0x008000, 0x808000, 0x000080, 0x800080, 0x008080, 0xc0c0c0,
                0x808080, 0xff0000, 0x00ff00, 0xffff00, 0x0000ff, 0xff00ff, 0x00ffff, 0xffffff
            };
            if (id >= std::size(palette)) argument_error();
            return integer(palette[id]);
        }
        case Operation::Fix: case Operation::Int: case Operation::Str: case Operation::Hex: case Operation::Oct:
            return formatted(op, unbox(first), first);
        case Operation::CmpString: {
            // The older StrCmp exposes the raw ordinal difference, while
            // Operators.CompareString returns only its sign.
            if (m.owner == "StringType" && !args[2].bits && id && args[1].bits)
                return integer(strings.invoke(Builtin::StringCompare, 0,
                                               {id, static_cast<uint32_t>(args[1].bits), 4}));
            const auto left = id ? std::u16string_view(strings.text(id)) : std::u16string_view{};
            const auto right = args.at(1).bits ? std::u16string_view(strings.text(static_cast<uint32_t>(args[1].bits)))
                                               : std::u16string_view{};
            return integer(static_cast<uint32_t>(compare(left, right, args.at(2).bits != 0)));
        }
        case Operation::Choose: case Operation::IIf: case Operation::Switch: case Operation::Partition:
            return select(m, args);
        default: return op >= Operation::Asc ? string_function(m, args) : calculate(m, args);
        }
    }
};

}  // namespace vb
