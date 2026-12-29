#ifndef NOVACLR_VM_TYPED_SERIALIZATION_FIELDS_H
#define NOVACLR_VM_TYPED_SERIALIZATION_FIELDS_H

#include "vm/typed/bind_extension.h"
#include "vm/typed/exception_extra.h"

namespace novaclr::vm::typed::serialization {

// Retain each exact signature even where IL collapses several widths into I4.
// The converter tag covers its supported source/destination types, not DateTime.
struct Scalar {
    uint8_t tag;
    Kind kind;
    Kind stack;
    std::string_view getter;
    std::u16string_view full_name;
    ExceptionOp add;
    ExceptionOp get;
};
using Op = ExceptionOp;
inline constexpr Scalar fields[] = {
    {2, Kind::Boolean, Kind::I32, "GetBoolean", u"System.Boolean", Op::AddBool, Op::InfoBool},
    {3, Kind::Character, Kind::I32, "GetChar", u"System.Char", Op::AddChar, Op::InfoChar},
    {4, Kind::I8, Kind::I32, "GetSByte", u"System.SByte", Op::AddI8, Op::InfoI8},
    {5, Kind::U8, Kind::I32, "GetByte", u"System.Byte", Op::AddU8, Op::InfoU8},
    {6, Kind::I16, Kind::I32, "GetInt16", u"System.Int16", Op::AddI16, Op::InfoI16},
    {7, Kind::U16, Kind::I32, "GetUInt16", u"System.UInt16", Op::AddU16, Op::InfoU16},
    {8, Kind::I32, Kind::I32, "GetInt32", u"System.Int32", Op::AddI32, Op::InfoI32},
    {9, Kind::U32, Kind::I32, "GetUInt32", u"System.UInt32", Op::AddU32, Op::InfoU32},
    {10, Kind::I64, Kind::I64, "GetInt64", u"System.Int64", Op::AddI64, Op::InfoI64},
    {11, Kind::U64, Kind::I64, "GetUInt64", u"System.UInt64", Op::AddU64, Op::InfoU64},
    {12, Kind::F32, Kind::F32, "GetSingle", u"System.Single", Op::AddSingle, Op::InfoSingle},
    {13, Kind::F64, Kind::F64, "GetDouble", u"System.Double", Op::AddDouble, Op::InfoDouble},
    {14, Kind::String, Kind::String, "GetString", u"System.String", Op::AddObject, Op::InfoText},
    {15, Kind::Decimal, Kind::Decimal, "GetDecimal", u"System.Decimal", Op::AddDecimal, Op::InfoDecimal},
    {0, Kind::DateTime, Kind::DateTime, "GetDateTime", u"System.DateTime", Op::AddDate, Op::InfoDate},
};

inline const Scalar* field(Kind kind) {
    for (const auto& f : fields) if (f.kind == kind) return &f;
    return nullptr;
}

inline bool scalar_type(Shape& shape, const Scalar& f) {
    if (f.kind == Kind::Decimal || f.kind == Kind::DateTime)
        return shape.take({0x11}) && shape.runtime(f.kind == Kind::Decimal ? "Decimal" : "DateTime");
    return shape.take({f.tag});
}

inline bool bind_converter(const BindingRequest& request, Type owner, Call& result) {
    constexpr Type object{Kind::Object};
    const auto project = [&](Op op, Type returned, std::initializer_list<Type> args) {
        result = {{returned, args, true}, owner, request.token, Builtin::ExceptionExtra, static_cast<uint32_t>(op)};
        return true;
    };
    auto shape = request.shape;
    if (request.name == "Convert") {
        if (shape.take({0x20, 2, 0x1c, 0x1c, 0x12}) && shape.runtime("Type") && shape.end())
            return project(Op::InfoConvert, object, {object, {Kind::RuntimeType}});
        if (shape.take({0x20, 2, 0x1c, 0x1c, 0x11}) && shape.runtime("TypeCode") && shape.end())
            return project(Op::InfoConvertCode, object, {object, {Kind::I32}});
        return false;
    }
    if (request.name.substr(0, 2) != "To" || !shape.take({0x20, 1})) return false;
    for (const auto& f : fields)
        if (request.name.substr(2) == f.getter.substr(3) && scalar_type(shape, f) && shape.end({0x1c}))
            return project(f.get, {f.stack}, {object});
    return false;
}

inline constexpr Type iterator{Kind::SerializationInfo, 1};

inline bool bind_iterator(const BindingRequest& request, Call& result) {
    const auto project = [&](Op op, Type returned) {
        result = {{returned, {}, true}, iterator, request.token, Builtin::ExceptionExtra, static_cast<uint32_t>(op)};
        return true;
    };
    auto shape = request.shape;
    const auto name = request.name;
    if (name == "MoveNext" && shape.end({0x20, 0, 2})) return project(Op::InfoMoveNext, {Kind::I32});
    if (name == "Reset" && shape.end({0x20, 0, 1})) return project(Op::InfoReset, {});
    if (name == "get_Name" && shape.end({0x20, 0, 14})) return project(Op::InfoCurrentName, {Kind::String});
    if (name == "get_Value" && shape.end({0x20, 0, 0x1c})) return project(Op::InfoCurrentValue, {Kind::Object});
    if (name == "get_ObjectType" && shape.take({0x20, 0, 0x12}) && shape.runtime("Type") && shape.end())
        return project(Op::InfoCurrentType, {Kind::RuntimeType});
    return false;
}

inline bool bind(const BindingRequest& request, Call& result) {
    constexpr Type info{Kind::SerializationInfo}, runtime{Kind::RuntimeType};
    constexpr Type text{Kind::String}, object{Kind::Object}, integer{Kind::I32};
    const auto project = [&](Op op, Type returned, std::initializer_list<Type> args = {}) {
        result = {{returned, args, true}, info, request.token, Builtin::ExceptionExtra, static_cast<uint32_t>(op)};
        return true;
    };
    auto shape = request.shape;
    const auto name = request.name;
    if (name == "GetEnumerator" && shape.take({0x20, 0, 0x12}) &&
        shape.runtime("SerializationInfoEnumerator", "System.Runtime.Serialization") && shape.end())
        return project(Op::InfoEnumerate, iterator);
    if (name == "get_MemberCount" && shape.end({0x20, 0, 8})) return project(Op::InfoCount, integer);
    if (name == "get_ObjectType" && shape.take({0x20, 0, 0x12}) && shape.runtime("Type") && shape.end())
        return project(Op::InfoType, runtime);
    if (name == "SetType" && shape.take({0x20, 1, 1, 0x12}) && shape.runtime("Type") && shape.end())
        return project(Op::InfoSetType, {}, {runtime});
    if (shape.end({0x20, 0, 2})) {
        if (name == "get_IsFullTypeNameSetExplicit") return project(Op::InfoNamed, integer);
        if (name == "get_IsAssemblyNameSetExplicit") return project(Op::InfoAssemblyNamed, integer);
    }
    if (shape.end({0x20, 0, 14})) {
        if (name == "get_FullTypeName") return project(Op::InfoName, text);
        if (name == "get_AssemblyName") return project(Op::InfoAssembly, text);
    }
    if (shape.end({0x20, 1, 1, 14})) {
        if (name == "set_FullTypeName") return project(Op::InfoSetName, {}, {text});
        if (name == "set_AssemblyName") return project(Op::InfoSetAssembly, {}, {text});
    }
    if (name == "GetValue" && shape.take({0x20, 2, 0x1c, 14, 0x12}) && shape.runtime("Type") && shape.end())
        return project(Op::InfoValue, object, {text, runtime});
    if (name == "AddValue") {
        if (shape.take({0x20, 3, 1, 14, 0x1c, 0x12}) && shape.runtime("Type") && shape.end())
            return project(Op::AddTypedObject, {}, {text, object, runtime});
        if (!shape.take({0x20, 2, 1, 14})) return false;
        if (shape.end({0x1c})) return project(Op::AddObject, {}, {text, object});
        for (const auto& f : fields) {
            auto copy = shape;
            if (f.kind != Kind::String && scalar_type(copy, f) && copy.end())
                return project(f.add, {}, {text, {f.stack}});
        }
    } else if (shape.take({0x20, 1})) {
        for (const auto& f : fields)
            if (name == f.getter && scalar_type(shape, f) && shape.end({14})) return project(f.get, {f.stack}, {text});
    }
    return false;
}

} // namespace novaclr::vm::typed::serialization

#endif
