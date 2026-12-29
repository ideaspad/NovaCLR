#ifndef NOVACLR_VM_TYPED_TABLE_BIND_H
#define NOVACLR_VM_TYPED_TABLE_BIND_H

#include "vm/typed/symbol_bind.h"

namespace novaclr::vm::typed::table_types {

namespace mh = metadata_handle;
enum class Form {
    Integer, Long, RuntimeEnum, ReflectionEnum, MetadataEnum, Blob, String, Namespace, Document, Guid, Handle, Coded, File, Nested, Forwarder
};
struct Field {
    uint32_t table;
    std::string_view getter;
    uint32_t column;
    Form form;
    std::string_view name{};
    uint32_t target = 0;
};

// The column is the physical ECMA-335 column. A coded index names the
// same tag map used by System.Reflection.Metadata.Ecma335.CodedIndex.
inline constexpr Field fields[]{
    {1, "get_ResolutionScope", 0, Form::Coded, "ResolutionScope"},
    {1, "get_Name", 1, Form::String},
    {1, "get_Namespace", 2, Form::String},
    {2, "get_Attributes", 0, Form::RuntimeEnum, "TypeAttributes"},
    {2, "get_Name", 1, Form::String},
    {2, "get_Namespace", 2, Form::String},
    {2, "get_BaseType", 3, Form::Coded, "TypeDefOrRefOrSpec"},
    {4, "get_Attributes", 0, Form::RuntimeEnum, "FieldAttributes"},
    {4, "get_Name", 1, Form::String},
    {4, "get_Signature", 2, Form::Blob},
    {6, "get_RelativeVirtualAddress", 0, Form::Integer},
    {6, "get_ImplAttributes", 1, Form::RuntimeEnum, "MethodImplAttributes"},
    {6, "get_Attributes", 2, Form::RuntimeEnum, "MethodAttributes"},
    {6, "get_Name", 3, Form::String},
    {6, "get_Signature", 4, Form::Blob},
    {8, "get_Attributes", 0, Form::RuntimeEnum, "ParameterAttributes"},
    {8, "get_SequenceNumber", 1, Form::Integer},
    {8, "get_Name", 2, Form::String},
    {9, "get_Interface", 1, Form::Coded, "TypeDefOrRefOrSpec"},
    {10, "get_Parent", 0, Form::Coded, "MemberRefParent"},
    {10, "get_Name", 1, Form::String},
    {10, "get_Signature", 2, Form::Blob},
    {11, "get_TypeCode", 0, Form::MetadataEnum, "ConstantTypeCode"},
    {11, "get_Parent", 1, Form::Coded, "HasConstant"},
    {11, "get_Value", 2, Form::Blob},
    {12, "get_Parent", 0, Form::Coded, "HasCustomAttribute"},
    {12, "get_Constructor", 1, Form::Coded, "CustomAttributeType"},
    {12, "get_Value", 2, Form::Blob},
    {14, "get_Action", 0, Form::ReflectionEnum, "DeclarativeSecurityAction"},
    {14, "get_Parent", 1, Form::Coded, "HasDeclSecurity"},
    {14, "get_PermissionSet", 2, Form::Blob},
    {17, "get_Signature", 0, Form::Blob},
    {20, "get_Attributes", 0, Form::RuntimeEnum, "EventAttributes"},
    {20, "get_Name", 1, Form::String},
    {20, "get_Type", 2, Form::Coded, "TypeDefOrRefOrSpec"},
    {23, "get_Attributes", 0, Form::RuntimeEnum, "PropertyAttributes"},
    {23, "get_Name", 1, Form::String},
    {23, "get_Signature", 2, Form::Blob},
    {25, "get_Type", 0, Form::Handle, "", 2},
    {25, "get_MethodBody", 1, Form::Coded, "MethodDefOrRef"},
    {25, "get_MethodDeclaration", 2, Form::Coded, "MethodDefOrRef"},
    {26, "get_Name", 0, Form::String},
    {27, "get_Signature", 0, Form::Blob},
    {28, "get_Attributes", 0, Form::ReflectionEnum, "MethodImportAttributes"},
    {28, "get_Name", 2, Form::String},
    {28, "get_Module", 3, Form::Handle, "", 26},
    {35, "get_Flags", 4, Form::ReflectionEnum, "AssemblyFlags"},
    {35, "get_PublicKeyOrToken", 5, Form::Blob},
    {35, "get_Name", 6, Form::String},
    {35, "get_Culture", 7, Form::String},
    {35, "get_HashValue", 8, Form::Blob},
    {38, "get_ContainsMetadata", 0, Form::File},
    {38, "get_Name", 1, Form::String},
    {38, "get_HashValue", 2, Form::Blob},
    {39, "get_Attributes", 0, Form::RuntimeEnum, "TypeAttributes"},
    {39, "get_Name", 2, Form::String},
    {39, "get_Namespace", 3, Form::String},
    {39, "get_Implementation", 4, Form::Coded, "Implementation"},
    {40, "get_Offset", 0, Form::Long},
    {40, "get_Attributes", 1, Form::ReflectionEnum, "ManifestResourceAttributes"},
    {40, "get_Name", 2, Form::String},
    {40, "get_Implementation", 3, Form::Coded, "Implementation"},
    {42, "get_Index", 0, Form::Integer},
    {42, "get_Attributes", 1, Form::RuntimeEnum, "GenericParameterAttributes"},
    {42, "get_Parent", 2, Form::Coded, "TypeOrMethodDef"},
    {42, "get_Name", 3, Form::String},
    {43, "get_Method", 0, Form::Coded, "MethodDefOrRef"},
    {43, "get_Signature", 1, Form::Blob},
    {44, "get_Parameter", 0, Form::Handle, "", 42},
    {44, "get_Type", 1, Form::Coded, "TypeDefOrRefOrSpec"},
    {2, "get_NamespaceDefinition", 2, Form::Namespace},
    {2, "get_IsNested", 0, Form::Nested},
    {39, "get_NamespaceDefinition", 3, Form::Namespace},
    {39, "get_IsForwarder", 0, Form::Forwarder},
    {48, "get_Name", 0, Form::Document},
    {48, "get_HashAlgorithm", 1, Form::Guid},
    {48, "get_Hash", 2, Form::Blob},
    {48, "get_Language", 3, Form::Guid},
    {49, "get_Document", 0, Form::Handle, "", 48},
    {49, "get_SequencePointsBlob", 1, Form::Blob},
    {50, "get_Method", 0, Form::Handle, "", 6},
    {50, "get_ImportScope", 1, Form::Handle, "", 53},
    {50, "get_StartOffset", 4, Form::Integer},
    {50, "get_Length", 5, Form::Integer},
    {51, "get_Attributes", 0, Form::MetadataEnum, "LocalVariableAttributes"},
    {51, "get_Index", 1, Form::Integer},
    {51, "get_Name", 2, Form::String},
    {52, "get_Name", 0, Form::String},
    {52, "get_Signature", 1, Form::Blob},
    {53, "get_Parent", 0, Form::Handle, "", 53},
    {53, "get_ImportsBlob", 1, Form::Blob},
    {55, "get_Parent", 0, Form::Coded, "HasCustomDebugInformation"},
    {55, "get_Kind", 1, Form::Guid},
    {55, "get_Value", 2, Form::Blob},
};

enum class Op : uint32_t {
    Row = 0x300, All, Count, Enumerator, Current, Move, Item, Size, Offset, Kind, Declaring, Default,
    Marshal, FieldOffset, Rva, Import, Layout, LayoutSize, Packing, LayoutDefault, Accessors, Accessor = 0x380,
    Children = 0x340, Attributes, Security, AttrByHandle, Dispose,
    LocalScopes, DebugAttributes, EndOffset, LocalSignature, Kickoff, ScopeChildren, ChildCurrent, ChildMove,
    FieldBase = 0x400,
    DebugBlob = 0x500, DebugIterate, DebugMove, DebugReset, DebugCurrent, DebugEqual,
    PointDocument, PointOffset, PointStartLine, PointEndLine, PointStartColumn, PointEndColumn, PointHidden,
    ImportKind, ImportAlias, ImportAssembly, ImportNamespace, ImportType
};

inline bool field_type(Shape& sig, const Field& field, Type& result) {
    result = {Kind::I32};
    switch (field.form) {
    case Form::Integer: return sig.end({8});
    case Form::Long: result = {Kind::I64}; return sig.end({10});
    case Form::File: case Form::Nested: case Form::Forwarder: return sig.end({2});
    case Form::RuntimeEnum: return sig.take({0x11}) && sig.runtime(field.name, "System.Reflection") && sig.end();
    case Form::ReflectionEnum: case Form::MetadataEnum:
        return mh::enumeration(sig, field.name, field.form == Form::MetadataEnum ? mh::space : "System.Reflection") && sig.end();
    case Form::Coded: result = mh::value(mh::entity); break;
    case Form::String: result = mh::value(mh::string); break;
    case Form::Namespace: result = mh::value(mh::name_space); break;
    case Form::Document: result = mh::value(mh::document_name); break;
    case Form::Guid: result = mh::value(mh::guid); break;
    case Form::Blob: result = mh::value(mh::blob); break;
    case Form::Handle: result = mh::value(field.target); break;
    }
    return mh::take_type(sig) == result.token && sig.end();
}

inline bool dispose(const Module& module, uint32_t token, uint32_t constraint, Call& result) {
    const auto rid = token & 0xffffffu;
    const auto& t = module.tables;
    if ((token >> 24) != 10 || !rid || rid > t.count(10) || (constraint >> 24) != 1) return false;
    const auto parent = t.get(10, rid, 0);
    if ((parent & 7u) != 1 || !runtime_type(module, parent >> 3, "IDisposable") ||
        t.string(t.get(10, rid, 1)) != "Dispose") return false;
    const auto owner = symbols::projected(module, constraint & 0xffffffu);
    if (owner.kind != Kind::SymbolValue || owner.token < iterator_base ||
        (owner.token > child_iterator.token && owner != point_iterator && owner != import_iterator) ||
        !Shape(module, t.blob(t.get(10, rid, 2))).end({0x20, 0, 1})) return false;
    result = {{{}, {}, true}, owner, token, Builtin::SymbolData, static_cast<uint32_t>(Op::Dispose)};
    return true;
}

inline bool bind(const BindingRequest& request, Call& result) {
    if (request.instantiated || request.method_arity || (request.parent & 7u) != 1 ||
        request.forwarding_exception || request.int_comparer) return false;
    const auto rid = request.parent >> 3;
    const auto owner = symbols::projected(request.module, rid);
    const auto name = request.name;
    auto sig = request.shape;
    constexpr Type integer{Kind::I32};
    const auto add = [&](Op op, Type output, std::initializer_list<Type> inputs = {}) {
        result = {{output, inputs, owner.kind != Kind::Void}, owner, request.token, Builtin::SymbolData, static_cast<uint32_t>(op)};
        return true;
    };
    if (owner == symbols::stream_reader) {
        if (name == "GetCustomDebugInformation" || name == "GetMethodDebugInformation" || name == "GetLocalScopes") {
            if (!sig.take({0x20, 1})) return false;
            const bool scopes = name == "GetLocalScopes";
            const bool custom = name == "GetCustomDebugInformation";
            Type output;
            if (scopes) output = collection(50);
            else if (custom) {
                auto copy = sig;
                output = symbols::take(copy, row(55)) ? row(55) : collection(55);
            } else output = row(49);
            if (!symbols::take(sig, output)) return false;
            const auto arg = mh::take_type(sig);
            if (!sig.end()) return false;
            if (custom) {
                if (output == row(55)) return arg == 55 && add(Op::Row, output, {mh::value(arg)});
                return arg == mh::entity && add(Op::DebugAttributes, output, {mh::value(arg)});
            }
            return (arg == 6 || arg == 49) && add(scopes ? Op::LocalScopes : Op::Row, output, {mh::value(arg)});
        }
        if (name == "GetCustomAttributes")
            return sig.take({0x20, 1}) && symbols::take(sig, collection(12)) &&
                   mh::take_type(sig) == mh::entity && sig.end() &&
                   add(Op::AttrByHandle, collection(12), {mh::value(mh::entity)});
        for (const auto& entry : entries) {
            if (name == entry.getter)
                return sig.take({0x20, 1}) && symbols::take(sig, row(entry.table)) &&
                       mh::take_type(sig) == entry.table && sig.end() &&
                       add(Op::Row, row(entry.table), {mh::value(entry.table)});
            if (!name.empty() && name == entry.property)
                return sig.take({0x20, 0}) && symbols::take(sig, collection(entry.table)) && sig.end() &&
                       add(Op::All, collection(entry.table));
        }
        return false;
    }
    if (owner.kind == Kind::Void) {
        if ((name != "GetTableRowSize" && name != "GetTableMetadataOffset") ||
            !mh::reference(request.module, rid, "MetadataReaderExtensions", mh::ecma)) return false;
        return sig.take({0, 2, 8}) && symbols::take(sig, symbols::stream_reader) &&
               mh::enumeration(sig, "TableIndex", mh::ecma) && sig.end() &&
               add(name == "GetTableRowSize" ? Op::Size : Op::Offset, integer, {symbols::stream_reader, integer});
    }
    if (owner.kind != Kind::SymbolValue) return false;
    const auto tag = owner.token;
    if (owner == point && name == "Equals")
        return sig.take({0x20, 1, 2}) && symbols::take(sig, point) && sig.end() &&
               add(Op::DebugEqual, integer, {point});
    if (owner == points || owner == imports || owner == point_iterator || owner == import_iterator ||
        owner == point || owner == import_row) {
        if (!sig.take({0x20, 0})) return false;
        if (owner == points || owner == imports) {
            const auto iter = owner == points ? point_iterator : import_iterator;
            return name == "GetEnumerator" && symbols::take(sig, iter) && sig.end() && add(Op::DebugIterate, iter);
        }
        if (owner == point_iterator || owner == import_iterator) {
            const auto current = owner == point_iterator ? point : import_row;
            if (name == "MoveNext" && sig.end({2})) return add(Op::DebugMove, integer);
            if (name == "Reset" && sig.end({1})) return add(Op::DebugReset, {});
            return name == "get_Current" && symbols::take(sig, current) && sig.end() && add(Op::DebugCurrent, current);
        }
        if (owner == point) {
            if (name == "get_Document")
                return mh::take_type(sig) == 48 && sig.end() && add(Op::PointDocument, mh::value(48));
            if (name == "get_IsHidden") return sig.end({2}) && add(Op::PointHidden, integer);
            if (!sig.end({8})) return false;
            if (name == "get_Offset") return add(Op::PointOffset, integer);
            if (name == "get_StartLine") return add(Op::PointStartLine, integer);
            if (name == "get_EndLine") return add(Op::PointEndLine, integer);
            if (name == "get_StartColumn") return add(Op::PointStartColumn, integer);
            return name == "get_EndColumn" && add(Op::PointEndColumn, integer);
        }
        if (name == "get_Kind")
            return mh::enumeration(sig, "ImportDefinitionKind", mh::space) && sig.end() && add(Op::ImportKind, integer);
        const auto handle = mh::take_type(sig);
        if (!sig.end()) return false;
        if (name == "get_Alias" && handle == mh::blob) return add(Op::ImportAlias, mh::value(handle));
        if (name == "get_TargetNamespace" && handle == mh::blob) return add(Op::ImportNamespace, mh::value(handle));
        if (name == "get_TargetType" && handle == mh::entity) return add(Op::ImportType, mh::value(handle));
        return name == "get_TargetAssembly" && handle == 35 && add(Op::ImportAssembly, mh::value(handle));
    }
    if (owner == child_iterator) {
        if (name == "MoveNext" && sig.end({0x20, 0, 2})) return add(Op::ChildMove, integer);
        return name == "get_Current" && sig.take({0x20, 0}) && mh::take_type(sig) == 50 &&
               sig.end() && add(Op::ChildCurrent, mh::value(50));
    }
    if (tag >= iterator_base) {
        if (name == "MoveNext" && sig.end({0x20, 0, 2})) return add(Op::Move, integer);
        const auto table = tag - iterator_base;
        return name == "get_Current" && sig.take({0x20, 0}) && mh::take_type(sig) == table &&
               sig.end() && add(Op::Current, mh::value(table));
    }
    if (tag >= collection_base) {
        const auto table = tag - collection_base;
        if (name == "get_Count" && sig.end({0x20, 0, 8})) return add(Op::Count, integer);
        if (name == "get_Item" && (table == 42 || table == 44))
            return sig.take({0x20, 1}) && mh::take_type(sig) == table && sig.end({8}) &&
                   add(Op::Item, mh::value(table), {integer});
        return name == "GetEnumerator" && sig.take({0x20, 0}) && symbols::take(sig, iterator(table)) &&
               sig.end() && add(Op::Enumerator, iterator(table));
    }
    if (!sig.take({0x20, 0})) return false;
    if (tag == symbols::TypeLayout) {
        if (name == "get_IsDefault" && sig.end({2})) return add(Op::LayoutDefault, integer);
        if (name == "get_PackingSize" && sig.end({8})) return add(Op::Packing, integer);
        return name == "get_Size" && sig.end({8}) && add(Op::LayoutSize, integer);
    }
    if (tag == symbols::PropertyAccessors || tag == symbols::EventAccessors) {
        const bool property = tag == symbols::PropertyAccessors;
        if (property ? (name != "get_Getter" && name != "get_Setter") :
                       (name != "get_Adder" && name != "get_Remover" && name != "get_Raiser")) return false;
        const auto selector = name == "get_Getter" ? 2u : name == "get_Setter" ? 1u :
                              name == "get_Adder" ? 8u : name == "get_Remover" ? 16u : 32u;
        return mh::take_type(sig) == 6 && sig.end() &&
               add(static_cast<Op>(static_cast<uint32_t>(Op::Accessor) + selector), mh::value(6));
    }
    uint32_t table;
    if (tag == symbols::MethodImport) table = 28;
    else if (tag == symbols::ModuleRow) table = 0;
    else if (tag == symbols::AssemblyRow) table = 32;
    else if (tag >= row_base) table = tag - row_base;
    else return false;
    for (uint32_t i = 0; i < std::size(fields); ++i) {
        if (fields[i].table == table && fields[i].getter == name) {
            Type output;
            return field_type(sig, fields[i], output) &&
                   add(static_cast<Op>(static_cast<uint32_t>(Op::FieldBase) + i), output);
        }
    }
    const auto symbol = [&](Op op, Type type) {
        return symbols::take(sig, type) && sig.end() && add(op, type);
    };
    const auto handle = [&](Op op, uint32_t target) {
        return mh::take_type(sig) == target && sig.end() && add(op, mh::value(target));
    };
    if (table == 53 && name == "GetImports") return symbol(Op::DebugBlob, imports);
    if (table == 49) {
        if (name == "GetSequencePoints") return symbol(Op::DebugBlob, points);
        if (name == "get_LocalSignature") return handle(Op::LocalSignature, 17);
        if (name == "GetStateMachineKickoffMethod") return handle(Op::Kickoff, 6);
    }
    if (table == 50) {
        if (name == "get_EndOffset" && sig.end({8})) return add(Op::EndOffset, integer);
        if (name == "GetLocalVariables") return symbol(Op::Children, collection(51));
        if (name == "GetLocalConstants") return symbol(Op::Children, collection(52));
        if (name == "GetChildren") return symbol(Op::ScopeChildren, child_iterator);
    }
    if (name == "GetCustomAttributes" && table < 45 && table != 1 && table != 11 && table != 12 && table != 14 && table != 28)
        return symbol(Op::Attributes, collection(12));
    if (name == "GetDeclarativeSecurityAttributes" && (table == 2 || table == 6 || table == 32))
        return symbol(Op::Security, collection(14));
    if (name == "GetDeclaringType" && (table == 2 || table == 4 || table == 6 || table == 20 || table == 23))
        return handle(Op::Declaring, 2);
    if (name == "GetDefaultValue" && (table == 4 || table == 8 || table == 23)) return handle(Op::Default, 11);
    if (name == "GetMarshallingDescriptor" && (table == 4 || table == 8)) return handle(Op::Marshal, mh::blob);
    if (name == "GetOffset" && table == 4 && sig.end({8})) return add(Op::FieldOffset, integer);
    if (name == "GetRelativeVirtualAddress" && table == 4 && sig.end({8})) return add(Op::Rva, integer);
    if (name == "GetLayout" && table == 2) return symbol(Op::Layout, symbols::value(symbols::TypeLayout));
    if (name == "GetImport" && table == 6) return symbol(Op::Import, symbols::value(symbols::MethodImport));
    if (name == "GetAccessors" && (table == 20 || table == 23))
        return symbol(Op::Accessors, symbols::value(table == 20 ? symbols::EventAccessors : symbols::PropertyAccessors));
    if (name == "GetKind" && (table == 10 || table == 17))
        return mh::enumeration(sig, table == 10 ? "MemberReferenceKind" : "StandaloneSignatureKind", mh::space) &&
               sig.end() && add(Op::Kind, integer);
    if (name == "GetGenericParameters" && (table == 2 || table == 6)) return symbol(Op::Children, collection(42));
    if (name == "GetConstraints" && table == 42) return symbol(Op::Children, collection(44));
    if (name == "GetParameters" && table == 6) return symbol(Op::Children, collection(8));
    if (table == 2) {
        if (name == "GetMethods") return symbol(Op::Children, collection(6));
        if (name == "GetFields") return symbol(Op::Children, collection(4));
        if (name == "GetProperties") return symbol(Op::Children, collection(23));
        if (name == "GetEvents") return symbol(Op::Children, collection(20));
        if (name == "GetInterfaceImplementations") return symbol(Op::Children, collection(9));
        if (name == "GetMethodImplementations") return symbol(Op::Children, collection(25));
    }
    return false;
}

}  // namespace novaclr::vm::typed::table_types
#endif
