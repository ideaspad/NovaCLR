// Included in convert_value.cpp so component converters and System.Convert
// share the same scalar parsing/formatting rules and boxed-width tags.
namespace component_convert {

namespace {
constexpr auto ns = "System.ComponentModel";
constexpr auto identity =
    "System.ComponentModel.TypeConverter, Version=10.0.0.0, Culture=neutral, PublicKeyToken=b03f5f7f11d50a3a, Flags=0";
constexpr std::string_view converter_names[] = {
    "TypeConverter", "BaseNumberConverter", "BooleanConverter", "CharConverter", "SByteConverter",
    "ByteConverter", "Int16Converter", "UInt16Converter", "Int32Converter", "UInt32Converter",
    "Int64Converter", "UInt64Converter", "SingleConverter", "DoubleConverter", "StringConverter",
    "GuidConverter", "MultilineStringConverter", "CollectionConverter", "ArrayConverter",
    "ExpandableObjectConverter", "DateTimeConverter", "TimeSpanConverter",
    "DateOnlyConverter", "TimeOnlyConverter", "DateTimeOffsetConverter", "NullableConverter"
};
static_assert(std::size(converter_names) == static_cast<uint32_t>(Family::Last));

bool named(const Module& module, uint32_t row, std::string_view name) {
    return assembly_type_ref(module, row, name, ns, identity);
}

bool values_type(const Module& module, uint32_t row) {
    const auto& t = module.tables;
    if (!row || row > t.count(1)) return false;
    const auto parent = t.get(1, row, 0);
    return (parent & 3u) == 3 && t.string(t.get(1, row, 1)) == "StandardValuesCollection" &&
           t.string(t.get(1, row, 2)).empty() && named(module, parent >> 2, "TypeConverter");
}

using Op = Operation;
struct Method {
    std::string_view name;
    Op action;
    char result;
    std::string_view arguments;
};
constexpr Method methods[] = {
    {".ctor", Op::Create, 'V', ""},
    {"CanConvertFrom", Op::CanFrom, 'B', "T"},
    {"CanConvertFrom", Op::CanFrom, 'B', "XT"},
    {"CanConvertTo", Op::CanTo, 'B', "T"},
    {"CanConvertTo", Op::CanTo, 'B', "XT"},
    {"ConvertFrom", Op::From, 'O', "O"},
    {"ConvertFrom", Op::From, 'O', "XCO"},
    {"ConvertFromInvariantString", Op::From, 'O', "S"},
    {"ConvertFromInvariantString", Op::From, 'O', "XS"},
    {"ConvertFromString", Op::From, 'O', "S"},
    {"ConvertFromString", Op::From, 'O', "XS"},
    {"ConvertFromString", Op::From, 'O', "XCS"},
    {"ConvertTo", Op::To, 'O', "OT"},
    {"ConvertTo", Op::To, 'O', "XCOT"},
    {"ConvertToInvariantString", Op::ToText, 'S', "O"},
    {"ConvertToInvariantString", Op::ToText, 'S', "XO"},
    {"ConvertToString", Op::ToText, 'S', "O"},
    {"ConvertToString", Op::ToText, 'S', "XO"},
    {"ConvertToString", Op::ToText, 'S', "XCO"},
    {"IsValid", Op::Valid, 'B', "O"},
    {"IsValid", Op::Valid, 'B', "XO"},
    {"GetPropertiesSupported", Op::PropertiesSupported, 'B', ""},
    {"GetPropertiesSupported", Op::PropertiesSupported, 'B', "X"},
    {"GetProperties", Op::Properties, 'P', "O"},
    {"GetProperties", Op::Properties, 'P', "XO"},
    {"GetProperties", Op::Properties, 'P', "XOA"},
    {"GetCreateInstanceSupported", Op::CreationSupported, 'B', ""},
    {"GetCreateInstanceSupported", Op::CreationSupported, 'B', "X"},
    {"CreateInstance", Op::Instance, 'O', "D"},
    {"CreateInstance", Op::Instance, 'O', "XD"},
    {"GetStandardValuesSupported", Op::ValuesSupported, 'B', ""},
    {"GetStandardValuesSupported", Op::ValuesSupported, 'B', "X"},
    {"GetStandardValuesExclusive", Op::Exclusive, 'B', ""},
    {"GetStandardValuesExclusive", Op::Exclusive, 'B', "X"},
    {"GetStandardValues", Op::Values, 'L', ""},
    {"GetStandardValues", Op::Values, 'E', "X"},
};
constexpr Method nullable_methods[] = {
    {".ctor", Op::Create, 'V', "T"},
    {"get_NullableType", Op::NullableType, 'T', ""},
    {"get_UnderlyingType", Op::UnderlyingType, 'T', ""},
    {"get_UnderlyingTypeConverter", Op::UnderlyingConverter, 'R', ""}
};
constexpr Method collection_methods[] = {
    {"get_Count", Op::Count, 'I', ""},
    {"get_Item", Op::Item, 'O', "I"}
};
constexpr Method descriptor_methods[] = {
    {"GetConverter", Op::ConvertByType, 'R', "T"},
    {"GetConverter", Op::ConvertByType, 'R', "O"},
    {"GetConverter", Op::ConvertByType, 'R', "OB"}
};

bool match(const Module& module, Shape& s, Type& type, char tag) {
    uint32_t token = 0;
    switch (tag) {
    case 'V': return s.take({1});
    case 'B': type = {Kind::I32}; return s.take({2});
    case 'I': type = {Kind::I32}; return s.take({8});
    case 'S': type = {Kind::String}; return s.take({14});
    case 'O': type = {Kind::Object}; return s.take({0x1c});
    case 'A': type = {Kind::Null}; return s.take({0x1d, 0x12}) && s.runtime("Attribute");
    }
    if (!s.take({0x12})) return false;
    switch (tag) {
    case 'D': type = {Kind::Null}; return s.runtime("IDictionary", "System.Collections");
    case 'T': type = {Kind::RuntimeType}; return s.runtime("Type");
    case 'C': type = {Kind::InvariantCulture}; return s.runtime("CultureInfo", "System.Globalization");
    case 'L': type = {Kind::ConverterValues}; return s.runtime("ICollection", "System.Collections");
    }
    if (!s.type_ref(token)) return false;
    const auto row = token & 0xffffffu;
    switch (tag) {
    case 'X': type = {Kind::Null}; return named(module, row, "ITypeDescriptorContext");
    case 'P': type = component_model::type(component_model::Role::Properties); return named(module, row, "PropertyDescriptorCollection");
    case 'E': type = {Kind::ConverterValues}; return values_type(module, row);
    case 'R': type = {Kind::TypeConverter}; return named(module, row, "TypeConverter");
    default: return false;
    }
}

}  // namespace

Type reference(const Module& module, uint32_t row) {
    const auto& t = module.tables;
    if (!row || row > t.count(1)) return {};
    const auto name = t.string(t.get(1, row, 1));
    if (name == "StandardValuesCollection" && values_type(module, row)) return {Kind::ConverterValues};
    if (t.string(t.get(1, row, 2)) != ns) return {};
    for (uint32_t n = 0; n < std::size(converter_names); ++n)
        if (converter_names[n] == name && named(module, row, name)) return {Kind::TypeConverter, n};
    return {};
}

bool bind(const BindingRequest& request, Call& result) {
    if ((request.parent & 7u) != 1 || request.instantiated || request.method_arity ||
        request.forwarding_exception || request.int_comparer) return false;
    const auto row = request.parent >> 3;
    const auto& module = request.module;
    const bool descriptor = named(module, row, "TypeDescriptor");
    const auto owner = descriptor ? Type{} : reference(module, row);
    const auto find = [&](const auto& specs) {
        for (const auto& spec : specs) {
            if (spec.name != request.name) continue;
            auto shape = request.shape;
            Signature sig{{}, {}, !descriptor};
            if (!shape.take({static_cast<uint8_t>(descriptor ? 0 : 0x20),
                             static_cast<uint8_t>(spec.arguments.size())}) ||
                !match(module, shape, sig.result, spec.result)) continue;
            for (const auto tag : spec.arguments) {
                Type type;
                if (!match(module, shape, type, tag)) break;
                sig.parameters.push_back(type);
            }
            if (!shape.end() || sig.parameters.size() != spec.arguments.size()) continue;
            result = {std::move(sig), owner, request.token, Builtin::TypeConverter,
                      static_cast<uint32_t>(spec.action)};
            return true;
        }
        return false;
    };
    if (descriptor) return find(descriptor_methods);
    if (owner.kind == Kind::ConverterValues) return find(collection_methods);
    if (owner.kind != Kind::TypeConverter ||
        (owner.token == static_cast<uint32_t>(Family::Number) && request.name == ".ctor")) return false;
    if (owner.token == static_cast<uint32_t>(Family::Nullable) &&
        (request.name == ".ctor" || request.name.substr(0, 4) == "get_")) return find(nullable_methods);
    return find(methods);
}

#include "component_values.inc"

}  // namespace component_convert
