#ifndef NOVACLR_VM_TYPED_SYMBOL_BIND_H
#define NOVACLR_VM_TYPED_SYMBOL_BIND_H

#include "vm/typed/bind_extension.h"
#include "vm/typed/metadata_handle.h"
#include "vm/typed/table_types.h"

#include <iterator>

namespace novaclr::vm::typed::symbols {

constexpr std::string_view assembly =
    "System.Reflection.Metadata, Version=10.0.0.0, Culture=neutral, PublicKeyToken=b03f5f7f11d50a3a, Flags=0";
constexpr std::string_view space = "System.Reflection.Metadata";
constexpr std::string_view ecma = "System.Reflection.Metadata.Ecma335";
enum Tag : uint32_t {
    None, Writer, Blob, Encoder, Signature, Field, Locals, Variable, GenericArgs, Return, Parameter,
    Modifiers, Method, Parameters, Reader, ModuleRow, AssemblyRow, StringComparison,
    TypeLayout, MethodImport, PropertyAccessors, EventAccessors
};
constexpr std::string_view types[] = {
    "", "BlobWriter", "Blob", "BlobEncoder", "SignatureTypeEncoder", "FieldTypeEncoder", "LocalVariablesEncoder",
    "LocalVariableTypeEncoder", "GenericTypeArgumentsEncoder", "ReturnTypeEncoder", "ParameterTypeEncoder",
    "CustomModifiersEncoder", "MethodSignatureEncoder", "ParametersEncoder", "BlobReader", "ModuleDefinition",
    "AssemblyDefinition", "MetadataStringComparer", "TypeLayout", "MethodImport", "PropertyAccessors", "EventAccessors"
};
constexpr Type stream_reader{Kind::SymbolMetadata};
constexpr Type builder{Kind::SymbolBuilder}, integer{Kind::I32}, array{Kind::ByteArray}, text{Kind::String};
constexpr Type value(Tag tag) { return {Kind::SymbolValue, tag}; }
constexpr bool valid(uint32_t tag) { return (tag > 0 && tag < std::size(types)) || table_types::valid(tag); }

inline bool frame_only(Type type) {
    return (type.kind == Kind::SymbolValue && type.token >= Reader) || type == stream_reader;
}
inline Type projected(const Module& module, uint32_t rid) {
    if (!rid || rid > module.tables.count(1)) return {};
    const auto name = module.tables.string(module.tables.get(1, rid, 1));
    if (name == "MetadataReader" && assembly_type_ref(module, rid, name, space, assembly)) return stream_reader;
    if (name == "BlobBuilder" && assembly_type_ref(module, rid, name, space, assembly)) return builder;
    for (uint32_t i = 1; i < std::size(types); ++i)
        if (name == types[i] && assembly_type_ref(module, rid, name, (i <= Blob || i >= Reader) ? space : ecma, assembly))
            return value(static_cast<Tag>(i));
    return table_types::projected(module, rid, name);
}

inline bool take(Shape& sig, Type t) {
    uint32_t token = 0;
    return sig.take({static_cast<uint8_t>(t == builder || t == stream_reader ? 0x12 : 0x11)}) && sig.type_ref(token) &&
           projected(sig.module(), token & 0xffffffu) == t;
}

inline bool enumeration(Shape& sig, std::string_view name) {
    uint32_t token = 0;
    return sig.take({0x11}) && sig.type_ref(token) &&
           assembly_type_ref(sig.module(), token & 0xffffffu, name, space, assembly);
}

enum class Op : uint32_t {
    Create, Length, Offset, SetOffset, Remaining, View, IsDefault, GetBytes, Reserve, Clear, Align, Pad,
    Copy, Equal, Prefix, Suffix, WriteInto, WriteBuilder, WriteArray, Repeat, Boolean, Byte, Short, ShortBE,
    Int, IntBE, Long, Date, Decimal, Guid, Reference, Unsigned, Signed, Utf16, Utf8, Serialized, UserString,
    GetBuilder, FieldStart, MethodSpec, LocalStart, SignatureStart, MethodStart, PropertyStart, VariableType,
    Add, Type, Array, Pointer, VoidPointer, GenericMethod, GenericType, VarArgs, StartVarArgs, Primitive, ParameterList, WriteCursor, Constant, EncodedType, Instantiation, Modifier, CodeBase
};

inline bool ctor(const Call& call) {
    return call.builtin == Builtin::SymbolData && call.id == static_cast<uint32_t>(Op::Create);
}

enum class ReadOp : uint32_t {
    Create = static_cast<uint32_t>(Op::Create),
    Length = 0x100, Remaining, Offset, SetOffset, Reset, Align, Index, Boolean, I8, U8, Char,
    I16, U16, I32, U32, I64, U64, Single, Double, Date, Guid, Decimal, Array, Copy, Utf8,
    Utf16, Serialized, Unsigned, Signed, TryUnsigned, TrySigned, SignatureCode, SerializationCode, Constant, TypeHandle, BlobHandle, SignatureHeader
};

inline bool bind_reader(const BindingRequest& request, Call& result) {
    auto sig = request.shape;
    const auto name = request.name;
    const auto add = [&](ReadOp op, Type output, std::initializer_list<Type> inputs = {}) {
        result = {{output, inputs, true}, value(Reader), request.token, Builtin::SymbolData, static_cast<uint32_t>(op)};
        return true;
    };
    if (name == ".ctor")
        return sig.end({0x20, 2, 1, 0x0f, 5, 8}) && add(ReadOp::Create, {}, {{Kind::StackPtr}, integer});
    if (name == "set_Offset") return sig.end({0x20, 1, 1, 8}) && add(ReadOp::SetOffset, {}, {integer});
    if (name == "Align") return sig.end({0x20, 1, 1, 5}) && add(ReadOp::Align, {}, {integer});
    if (name == "IndexOf") return sig.end({0x20, 1, 8, 5}) && add(ReadOp::Index, integer, {integer});
    if (name == "Reset") return sig.end({0x20, 0, 1}) && add(ReadOp::Reset, {});
    if (name == "ReadBytes") {
        if (sig.end({0x20, 1, 0x1d, 5, 8})) return add(ReadOp::Array, array, {integer});
        return sig.end({0x20, 3, 1, 8, 0x1d, 5, 8}) && add(ReadOp::Copy, {}, {integer, array, integer});
    }
    if (name == "ReadUTF8" || name == "ReadUTF16")
        return sig.end({0x20, 1, 14, 8}) && add(name == "ReadUTF8" ? ReadOp::Utf8 : ReadOp::Utf16, text, {integer});
    if (name == "ReadConstant")
        return sig.take({0x20, 1, 0x1c}) && enumeration(sig, "ConstantTypeCode") && sig.end() &&
               add(ReadOp::Constant, {Kind::Object}, {integer});
    if (name == "TryReadCompressedInteger" || name == "TryReadCompressedSignedInteger")
        return sig.end({0x20, 1, 2, 0x10, 8}) &&
               add(name == "TryReadCompressedInteger" ? ReadOp::TryUnsigned : ReadOp::TrySigned, integer, {{Kind::ByRef}});
    if (!sig.take({0x20, 0})) return false;
    if (name == "ReadSignatureHeader" || name == "ReadBlobHandle" || name == "ReadTypeHandle") {
        const auto op = name == "ReadSignatureHeader" ? ReadOp::SignatureHeader :
                        name == "ReadBlobHandle" ? ReadOp::BlobHandle : ReadOp::TypeHandle;
        const auto tag = op == ReadOp::SignatureHeader ? metadata_handle::header :
                         op == ReadOp::BlobHandle ? metadata_handle::blob : metadata_handle::entity;
        return metadata_handle::take_type(sig) == tag && sig.end() && add(op, metadata_handle::value(tag));
    }
    if (name == "ReadSignatureTypeCode")
        return enumeration(sig, "SignatureTypeCode") && sig.end() && add(ReadOp::SignatureCode, integer);
    if (name == "ReadSerializationTypeCode")
        return enumeration(sig, "SerializationTypeCode") && sig.end() && add(ReadOp::SerializationCode, integer);
    if (sig.take({0x11})) {
        if (name == "ReadDateTime" && sig.runtime("DateTime") && sig.end()) return add(ReadOp::Date, {Kind::DateTime});
        if (name == "ReadDecimal" && sig.runtime("Decimal") && sig.end()) return add(ReadOp::Decimal, {Kind::Decimal});
        if (name == "ReadGuid" && sig.runtime("Guid") && sig.end()) return add(ReadOp::Guid, {Kind::GuidValue});
        return false;
    }
    struct Entry { std::string_view name; uint8_t code; ReadOp op; };
    constexpr Entry entries[] = {
        {"get_Length", 8, ReadOp::Length}, {"get_Offset", 8, ReadOp::Offset}, {"get_RemainingBytes", 8, ReadOp::Remaining},
        {"ReadBoolean", 2, ReadOp::Boolean}, {"ReadSByte", 4, ReadOp::I8}, {"ReadByte", 5, ReadOp::U8},
        {"ReadChar", 3, ReadOp::Char}, {"ReadInt16", 6, ReadOp::I16}, {"ReadUInt16", 7, ReadOp::U16},
        {"ReadInt32", 8, ReadOp::I32}, {"ReadUInt32", 9, ReadOp::U32}, {"ReadInt64", 10, ReadOp::I64},
        {"ReadUInt64", 11, ReadOp::U64}, {"ReadSingle", 12, ReadOp::Single}, {"ReadDouble", 13, ReadOp::Double},
        {"ReadCompressedInteger", 8, ReadOp::Unsigned}, {"ReadCompressedSignedInteger", 8, ReadOp::Signed},
        {"ReadSerializedString", 14, ReadOp::Serialized}
    };
    for (const auto& item : entries) {
        if (item.name != name || !sig.end({item.code})) continue;
        const auto type = item.code == 14 ? text : item.code == 13 ? Type{Kind::F64} : item.code == 12 ?
                          Type{Kind::F32} : item.code >= 10 ? Type{Kind::I64} : integer;
        return add(item.op, type);
    }
    return false;
}

inline bool bind(const BindingRequest& request, Call& result) {
    if (request.instantiated || request.method_arity || (request.parent & 7u) != 1 ||
        request.forwarding_exception || request.int_comparer) return false;
    const auto owner = projected(request.module, request.parent >> 3);
    if (owner.kind == Kind::Void) return false;
    if (owner == value(Reader)) return bind_reader(request, result);
    if (owner == value(TypeLayout) && request.name == ".ctor") {
        auto sig = request.shape;
        if (!sig.end({0x20, 2, 1, 8, 8})) return false;
        result = {{{}, {integer, integer}, true}, owner, request.token, Builtin::SymbolData, static_cast<uint32_t>(Op::Create)};
        return true;
    }
    if (frame_only(owner)) return false;
    auto sig = request.shape;
    const auto name = request.name;
    const auto add = [&](Op op, Type output, std::initializer_list<Type> inputs = {}) {
        result = {{output, inputs, true}, owner, request.token, Builtin::SymbolData, static_cast<uint32_t>(op)};
        return true;
    };
    const bool build = owner == builder, writer = owner == value(Writer);
    if (owner == value(Blob)) {
        if (name == "get_IsDefault" && sig.end({0x20, 0, 2})) return add(Op::IsDefault, integer);
        if (name == "get_Length" && sig.end({0x20, 0, 8})) return add(Op::Length, integer);
        return name == "GetBytes" && sig.take({0x20, 0, 0x15, 0x11}) && sig.runtime("ArraySegment`1") &&
               sig.end({1, 5}) && add(Op::GetBytes, {Kind::ByteSegment});
    }
    if (!build && !writer) {
        const auto tag = static_cast<Tag>(owner.token);
        if (name == ".ctor") {
            if (tag == Method || tag == Parameters)
                return sig.take({0x20, 2, 1}) && take(sig, builder) && sig.end({2}) && add(Op::Create, {}, {builder, integer});
            return sig.take({0x20, 1, 1}) && take(sig, builder) && sig.end() && add(Op::Create, {}, {builder});
        }
        if (name == "get_Builder")
            return sig.take({0x20, 0}) && take(sig, builder) && sig.end() && add(Op::GetBuilder, builder);
        const auto output = [&](Tag target, Op op) {
            return sig.take({0x20, 0}) && take(sig, value(target)) && sig.end() && add(op, value(target));
        };
        if (tag == Encoder) {
            if (name == "Field") return output(Field, Op::FieldStart);
            if (name == "FieldSignature") return output(Signature, Op::FieldStart);
            if (name == "TypeSpecificationSignature") return output(Signature, Op::SignatureStart);
            if (name == "LocalVariableSignature")
                return sig.take({0x20, 1}) && take(sig, value(Locals)) && sig.end({8}) &&
                       add(Op::LocalStart, value(Locals), {integer});
            if (name == "MethodSpecificationSignature")
                return sig.take({0x20, 1}) && take(sig, value(GenericArgs)) && sig.end({8}) &&
                       add(Op::MethodSpec, value(GenericArgs), {integer});
            if (name == "PropertySignature")
                return sig.take({0x20, 1}) && take(sig, value(Method)) && sig.end({2}) &&
                       add(Op::PropertyStart, value(Method), {integer});
            if (name == "MethodSignature")
                return sig.take({0x20, 3}) && take(sig, value(Method)) &&
                       enumeration(sig, "SignatureCallingConvention") && sig.end({8, 2}) &&
                       add(Op::MethodStart, value(Method), {integer, integer, integer});
        }
        if (tag == Method && name == "Parameters")
            return sig.take({0x20, 3, 1, 8, 0x10}) && take(sig, value(Return)) && sig.take({0x10}) &&
                   take(sig, value(Parameters)) && sig.end() &&
                   add(Op::ParameterList, {}, {integer, {Kind::SymbolAddress, Return}, {Kind::SymbolAddress, Parameters}});
        if (tag == Locals && name == "AddVariable") return output(Variable, Op::Add);
        if (tag == GenericArgs && name == "AddArgument") return output(Signature, Op::Add);
        if (tag == Parameters && name == "AddParameter") return output(Parameter, Op::Add);
        if (tag == Parameters && name == "StartVarArgs") return output(Parameters, Op::StartVarArgs);
        if ((tag == Method || tag == Parameters) && name == "get_HasVarArgs" && sig.end({0x20, 0, 2}))
            return add(Op::VarArgs, integer);
        if (tag == Field || tag == Variable || tag == Parameter || tag == Return || tag == Signature) {
            if (name == "CustomModifiers") return output(Modifiers, Op::Add);
            if (name == "TypedReference" && sig.end({0x20, 0, 1}))
                return add(static_cast<Op>(static_cast<uint32_t>(Op::CodeBase) + 0x16), {});
            if (name == "Type" && tag != Signature) {
                if (tag == Variable)
                    return sig.take({0x20, 2}) && take(sig, value(Signature)) && sig.end({2, 2}) &&
                           add(Op::VariableType, value(Signature), {integer, integer});
                return sig.take({0x20, 1}) && take(sig, value(Signature)) && sig.end({2}) &&
                       add(Op::Type, value(Signature), {integer});
            }
        }
        if (tag == Return && name == "Void" && sig.end({0x20, 0, 1}))
            return add(static_cast<Op>(static_cast<uint32_t>(Op::CodeBase) + 1), {});
        constexpr auto entity = metadata_handle::value(metadata_handle::entity);
        if (tag == Modifiers && name == "AddModifier")
            return sig.take({0x20, 2}) && take(sig, value(Modifiers)) &&
                   metadata_handle::take_type(sig) == entity.token && sig.end({2}) &&
                   add(Op::Modifier, owner, {entity, integer});
        if (tag != Signature) return false;
        if (name == "Type")
            return sig.take({0x20, 2, 1}) && metadata_handle::take_type(sig) == entity.token && sig.end({2}) &&
                   add(Op::EncodedType, {}, {entity, integer});
        if (name == "GenericInstantiation")
            return sig.take({0x20, 3}) && take(sig, value(GenericArgs)) &&
                   metadata_handle::take_type(sig) == entity.token && sig.end({8, 2}) &&
                   add(Op::Instantiation, value(GenericArgs), {entity, integer, integer});
        if (name == "SZArray") return output(Signature, Op::Array);
        if (name == "Pointer") return output(Signature, Op::Pointer);
        if (name == "VoidPointer" && sig.end({0x20, 0, 1})) return add(Op::VoidPointer, {});
        if (name == "GenericMethodTypeParameter" && sig.end({0x20, 1, 1, 8})) return add(Op::GenericMethod, {}, {integer});
        if (name == "GenericTypeParameter" && sig.end({0x20, 1, 1, 8})) return add(Op::GenericType, {}, {integer});
        if (name == "PrimitiveType")
            return sig.take({0x20, 1, 1}) && enumeration(sig, "PrimitiveTypeCode") && sig.end() &&
                   add(Op::Primitive, {}, {integer});
        constexpr std::string_view codes[] = {
            "", "", "Boolean", "Char", "SByte", "Byte", "Int16", "UInt16", "Int32", "UInt32",
            "Int64", "UInt64", "Single", "Double", "String", "", "", "", "", "", "", "", "", "",
            "IntPtr", "UIntPtr", "", "", "Object"
        };
        if (!name.empty() && sig.end({0x20, 0, 1}))
            for (uint32_t i = 2; i < std::size(codes); ++i)
                if (codes[i] == name) return add(static_cast<Op>(static_cast<uint32_t>(Op::CodeBase) + i), {});
        return false;
    }
    if (name == ".ctor") {
        if (sig.end({0x20, 1, 1, 8})) return add(Op::Create, {}, {integer});
        if (!writer) return false;
        if (sig.end({0x20, 1, 1, 0x1d, 5})) return add(Op::Create, {}, {array});
        if (sig.end({0x20, 3, 1, 0x1d, 5, 8, 8})) return add(Op::Create, {}, {array, integer, integer});
        return sig.take({0x20, 1, 1}) && take(sig, value(Blob)) && sig.end() && add(Op::Create, {}, {value(Blob)});
    }
    if (name == (build ? "get_Count" : "get_Length") && sig.end({0x20, 0, 8})) return add(Op::Length, integer);
    if (name == "Clear" && sig.end({0x20, 0, 1})) return add(Op::Clear, {});
    if (name == "ContentEquals") return sig.take({0x20, 1, 2}) && take(sig, owner) && sig.end() &&
                                        add(Op::Equal, integer, {owner});
    if (name == "ToArray") {
        if (sig.end({0x20, 0, 0x1d, 5})) return add(Op::Copy, array);
        return sig.end({0x20, 2, 0x1d, 5, 8, 8}) && add(Op::Copy, array, {integer, integer});
    }
    if (writer) {
        if (name == "get_Offset" && sig.end({0x20, 0, 8})) return add(Op::Offset, integer);
        if (name == "set_Offset" && sig.end({0x20, 1, 1, 8})) return add(Op::SetOffset, {}, {integer});
        if (name == "get_RemainingBytes" && sig.end({0x20, 0, 8})) return add(Op::Remaining, integer);
        if (name == "get_Blob") return sig.take({0x20, 0}) && take(sig, value(Blob)) && sig.end() &&
                                      add(Op::View, value(Blob));
    } else {
        if (name == "ReserveBytes") return sig.take({0x20, 1}) && take(sig, value(Blob)) && sig.end({8}) &&
                                           add(Op::Reserve, value(Blob), {integer});
        if (name == "WriteContentTo") {
            auto ref = sig;
            if (ref.take({0x20, 1, 1, 0x10}) && take(ref, value(Writer)) && ref.end())
                return add(Op::WriteCursor, {}, {{Kind::SymbolAddress, Writer}});
        }
        if (name == "LinkPrefix" || name == "LinkSuffix" || name == "WriteContentTo")
            return sig.take({0x20, 1, 1}) && take(sig, builder) && sig.end() &&
                   add(name == "LinkPrefix" ? Op::Prefix : name == "LinkSuffix" ? Op::Suffix : Op::WriteInto, {}, {builder});
    }
    if (name == "WriteConstant" && sig.end({0x20, 1, 1, 0x1c})) return add(Op::Constant, {}, {{Kind::Object}});
    if (name == "WriteReference" && sig.end({0x20, 2, 1, 8, 2})) return add(Op::Reference, {}, {integer, integer});
    if (name == "WriteUTF8" && sig.end({0x20, 2, 1, 0x0e, 2})) return add(Op::Utf8, {}, {text, integer});
    if (name == "WriteUTF16" && sig.end({0x20, 1, 1, 0x1d, 3})) return add(Op::Utf16, {}, {{Kind::CharArray}});
    if (name == "WriteBytes") {
        if (sig.end({0x20, 2, 1, 5, 8})) return add(Op::Repeat, {}, {integer, integer});
        if (sig.end({0x20, 1, 1, 0x1d, 5})) return add(Op::WriteArray, {}, {array});
        if (sig.end({0x20, 3, 1, 0x1d, 5, 8, 8})) return add(Op::WriteArray, {}, {array, integer, integer});
        return writer && sig.take({0x20, 1, 1}) && take(sig, builder) && sig.end() && add(Op::WriteBuilder, {}, {builder});
    }
    if (!sig.take({0x20, 1, 1})) return false;
    if (sig.take({0x11})) {
        if (name == "WriteDecimal" && sig.runtime("Decimal") && sig.end()) return add(Op::Decimal, {}, {{Kind::Decimal}});
        if (name == "WriteGuid" && sig.runtime("Guid") && sig.end()) return add(Op::Guid, {}, {{Kind::GuidValue}});
        if (name == "WriteDateTime" && sig.runtime("DateTime") && sig.end()) return add(Op::Date, {}, {{Kind::DateTime}});
        return false;
    }
    struct Entry { std::string_view name; uint8_t type; Op op; };
    constexpr Entry entries[] = {
        {"Align", 8, Op::Align}, {"PadTo", 8, Op::Pad}, {"WriteBoolean", 2, Op::Boolean},
        {"WriteByte", 5, Op::Byte}, {"WriteSByte", 4, Op::Byte}, {"WriteInt16", 6, Op::Short},
        {"WriteUInt16", 7, Op::Short}, {"WriteInt16BE", 6, Op::ShortBE}, {"WriteUInt16BE", 7, Op::ShortBE},
        {"WriteInt32", 8, Op::Int}, {"WriteUInt32", 9, Op::Int}, {"WriteInt32BE", 8, Op::IntBE},
        {"WriteUInt32BE", 9, Op::IntBE}, {"WriteInt64", 10, Op::Long}, {"WriteUInt64", 11, Op::Long},
        {"WriteSingle", 12, Op::Int}, {"WriteDouble", 13, Op::Long}, {"WriteUTF16", 14, Op::Utf16},
        {"WriteSerializedString", 14, Op::Serialized}, {"WriteUserString", 14, Op::UserString},
        {"WriteCompressedSignedInteger", 8, Op::Signed}, {"WriteCompressedInteger", 8, Op::Unsigned},
    };
    for (const auto& item : entries) {
        if (name != item.name || !sig.end({item.type})) continue;
        const auto type = item.type == 14 ? text : item.type == 13 ? Type{Kind::F64} : item.type == 12 ?
                          Type{Kind::F32} : item.type >= 10 ? Type{Kind::I64} : integer;
        return add(item.op, {}, {type});
    }
    return false;
}

}  // namespace novaclr::vm::typed::symbols
#endif
