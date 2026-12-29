#ifndef NOVACLR_VM_TYPED_COMPONENT_CONVERT_H
#define NOVACLR_VM_TYPED_COMPONENT_CONVERT_H

#include "vm/typed/bind_extension.h"
#include "vm/typed/numbers.h"

namespace novaclr::vm::typed {

class StringPool;
class Bytes;
class Chars;
class DecimalValues;
class GuidValues;
class OffsetValues;

namespace component_convert {

// Primitive converter tags line up with CLI element codes. The static
// receiver type and the concrete object held in the local store differ
// after an upcast to TypeConverter or BaseNumberConverter.
enum class Family : uint32_t {
    Base, Number, Boolean, Character, SByte, Byte, Int16, UInt16, Int32, UInt32,
    Int64, UInt64, Single, Double, String, Guid, Multiline, Collection, Array,
    Expandable, Date, TimeSpan, DateOnly, TimeOnly, Offset, Nullable, Last
};
enum class Operation : uint32_t {
    Create, CanFrom, CanTo, From, To, ToText, Valid, PropertiesSupported, Properties,
    CreationSupported, Instance, ValuesSupported, Exclusive, Values, Count, Item,
    ConvertByType, NullableType, UnderlyingType, UnderlyingConverter
};

inline bool numeric(Family type) {
    return type >= Family::SByte && type <= Family::Double;
}

inline bool accepts(Type expected, Type actual) {
    if (expected.kind != Kind::TypeConverter || actual.kind != Kind::TypeConverter) return false;
    return !expected.token || (expected.token == 1 && numeric(static_cast<Family>(actual.token)));
}

inline bool calendar(Kind kind) {
    return kind == Kind::DateTime || kind == Kind::DateTimeOffset || kind == Kind::DateOnly ||
           kind == Kind::TimeOnly;
}

Number parse_component_date(std::u16string_view input, Kind kind, OffsetValues& offsets);
Number parse_component_time_span(std::u16string_view input);
Type reference(const Module& module, uint32_t row);
bool bind(const BindingRequest& request, Call& result);

class Converters final {
public:
    Number invoke(const Plan& plan, Storage& storage, StringPool& strings, OffsetValues& offsets,
                  DecimalValues& decimals, GuidValues& guids, const Call& call,
                  uint32_t receiver, const std::vector<Number>& args);
private:
    std::vector<Family> instances_;
    std::map<uint32_t, uint32_t> defaults_;
};

}  // namespace component_convert
}  // namespace novaclr::vm::typed

#endif
