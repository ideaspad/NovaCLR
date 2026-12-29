#ifndef NOVACLR_VM_TYPED_METADATA_HANDLE_H
#define NOVACLR_VM_TYPED_METADATA_HANDLE_H

#include "vm/typed/bind_extension.h"

#include <iterator>

namespace novaclr::vm::typed::metadata_handle {

constexpr std::string_view assembly =
    "System.Reflection.Metadata, Version=10.0.0.0, Culture=neutral, PublicKeyToken=b03f5f7f11d50a3a, Flags=0";
constexpr std::string_view space = "System.Reflection.Metadata";
constexpr std::string_view ecma = "System.Reflection.Metadata.Ecma335";

// Closed type tags are independent of the referencing image's TypeRef row
// order. The individual table tags are the ECMA table numbers.
constexpr uint32_t user_string = 0x70, blob = 0x71, guid = 0x72, string = 0x78, name_space = 0x7c;
constexpr uint32_t entity = 0x100, handle = 0x101, document_name = 0x102, label = 0x103, header = 0x104;
constexpr uint32_t unknown = 0xffffffffu;
struct Descriptor { std::string_view name; uint32_t tag; };
inline constexpr Descriptor types[] = {
    {"ModuleDefinitionHandle", 0x00},
    {"TypeReferenceHandle", 0x01},
    {"TypeDefinitionHandle", 0x02},
    {"FieldDefinitionHandle", 0x04},
    {"MethodDefinitionHandle", 0x06},
    {"ParameterHandle", 0x08},
    {"InterfaceImplementationHandle", 0x09},
    {"MemberReferenceHandle", 0x0a},
    {"ConstantHandle", 0x0b},
    {"CustomAttributeHandle", 0x0c},
    {"DeclarativeSecurityAttributeHandle", 0x0e},
    {"StandaloneSignatureHandle", 0x11},
    {"EventDefinitionHandle", 0x14},
    {"PropertyDefinitionHandle", 0x17},
    {"MethodImplementationHandle", 0x19},
    {"ModuleReferenceHandle", 0x1a},
    {"TypeSpecificationHandle", 0x1b},
    {"AssemblyDefinitionHandle", 0x20},
    {"AssemblyReferenceHandle", 0x23},
    {"AssemblyFileHandle", 0x26},
    {"ExportedTypeHandle", 0x27},
    {"ManifestResourceHandle", 0x28},
    {"GenericParameterHandle", 0x2a},
    {"MethodSpecificationHandle", 0x2b},
    {"GenericParameterConstraintHandle", 0x2c},
    {"DocumentHandle", 0x30},
    {"MethodDebugInformationHandle", 0x31},
    {"LocalScopeHandle", 0x32},
    {"LocalVariableHandle", 0x33},
    {"LocalConstantHandle", 0x34},
    {"ImportScopeHandle", 0x35},
    {"CustomDebugInformationHandle", 0x37},
    {"UserStringHandle", 0x70},
    {"BlobHandle", 0x71},
    {"GuidHandle", 0x72},
    {"StringHandle", 0x78},
    {"NamespaceDefinitionHandle", 0x7c},
    {"EntityHandle", entity},
    {"Handle", handle},
    {"DocumentNameBlobHandle", document_name},
    {"LabelHandle", label},
    {"SignatureHeader", header},
};

constexpr Type value(uint32_t tag) { return {Kind::MetadataValue, tag}; }
constexpr Type comparer{Kind::MetadataComparer};
constexpr bool valid(uint32_t tag) {
    for (const auto& item : types) if (item.tag == tag) return true;
    return false;
}

inline bool reference(const Module& module, uint32_t rid, std::string_view name, std::string_view ns = space) {
    return assembly_type_ref(module, rid, name, ns, assembly);
}

inline Type projected(const Module& module, uint32_t rid) {
    if (!rid || rid > module.tables.count(1)) return {};
    const auto name = module.tables.string(module.tables.get(1, rid, 1));
    if (name == "HandleComparer" && reference(module, rid, name)) return comparer;
    for (const auto& item : types) {
        if (name == item.name && reference(module, rid, name, item.tag == label ? ecma : space))
            return value(item.tag);
    }
    return {};
}

inline bool local_enum(const Module& module, uint32_t token) {
    if (token >> 24 != 1) return false;
    const auto row = token & 0xffffffu;
    return reference(module, row, "HandleKind") || reference(module, row, "TableIndex", ecma) ||
           reference(module, row, "HeapIndex", ecma) || reference(module, row, "SignatureKind") ||
           reference(module, row, "SignatureCallingConvention") || reference(module, row, "SignatureAttributes");
}

inline uint32_t take_type(Shape& shape) {
    uint32_t token = 0;
    if (!shape.take({0x11}) || !shape.type_ref(token)) return unknown;
    const auto t = projected(shape.module(), token & 0xffffffu);
    return t.kind == Kind::MetadataValue ? t.token : unknown;
}

inline bool enumeration(Shape& shape, std::string_view name, std::string_view ns) {
    uint32_t token = 0;
    return shape.take({0x11}) && shape.type_ref(token) &&
           reference(shape.module(), token & 0xffffffu, name, ns);
}

// Tag order is significant. Unused CustomAttributeType slots are reserved.
// System.Reflection.Metadata adds portable-PDB handles to HasCustomDebugInformation.
struct Coded {
    std::string_view name;
    uint8_t shift;
    uint8_t size;
    uint8_t tags[27];
};
inline constexpr Coded coded[] = {
    {"HasCustomAttribute", 5, 22, {6, 4, 1, 2, 8, 9, 10, 0, 14, 23, 20, 17, 26, 27, 32, 35, 38, 39, 40, 42, 44, 43}},
    {"HasCustomDebugInformation", 5, 27, {6, 4, 1, 2, 8, 9, 10, 0, 14, 23, 20, 17, 26, 27, 32, 35, 38, 39, 40, 42, 44, 43, 48, 50, 51, 52, 53}},
    {"HasConstant", 2, 3, {4, 8, 23}},
    {"CustomAttributeType", 3, 4, {255, 255, 6, 10}},
    {"HasDeclSecurity", 2, 3, {2, 6, 32}},
    {"HasFieldMarshal", 1, 2, {4, 8}},
    {"HasSemantics", 1, 2, {20, 23}},
    {"Implementation", 2, 3, {38, 35, 39}},
    {"MemberForwarded", 1, 2, {4, 6}},
    {"MemberRefParent", 3, 5, {2, 1, 26, 6, 27}},
    {"MethodDefOrRef", 1, 2, {6, 10}},
    {"ResolutionScope", 2, 4, {0, 26, 35, 1}},
    {"TypeDefOrRef", 2, 2, {2, 1}},
    {"TypeDefOrRefOrSpec", 2, 3, {2, 1, 27}},
    {"TypeOrMethodDef", 1, 2, {2, 6}},
};

enum class Op : uint32_t {
    Create, Parse, Pair, ToToken, Row, Offset, Nil, KindOf, Id, Equal, Unequal, Hash, ObjectEqual,
    Convert, DebugMapping, DefaultComparer, Compare, ComparerHash, ComparerEqual, TryHeap, TryTable,
    HeaderInit, HeaderAttributes, HeaderKind, CallingConvention, ExplicitThis, Instance, Generic,
    RawValue, Format, CodedBase
};

constexpr bool constructor(const Call& call) {
    return call.builtin == Builtin::MetadataQuery && call.id == static_cast<uint32_t>(Op::HeaderInit);
}

inline bool field(const Module& module, uint32_t token, Call& result) {
    const auto row = token & 0xffffffu;
    const auto& t = module.tables;
    if (token >> 24 != 10 || !row || row > t.count(10)) return false;
    const auto parent = t.get(10, row, 0);
    if ((parent & 7u) != 1) return false;
    const auto rid = parent >> 3;
    Shape shape(module, t.blob(t.get(10, row, 2)));
    const auto name = t.string(t.get(10, row, 1));
    Type output;
    uint32_t data = 0;
    if (reference(module, rid, "MetadataTokens", ecma)) {
        if (!shape.end({6, 8}) || (name != "TableCount" && name != "HeapCount")) return false;
        output = {Kind::I32};
        data = name == "TableCount" ? 64u : 4u;
    } else {
        if (!reference(module, rid, "Handle") && !reference(module, rid, "EntityHandle")) return false;
        if (!shape.take({6})) return false;
        const auto tag = take_type(shape);
        if (!shape.end() || !((name == "AssemblyDefinition" && tag == 32) ||
                              (name == "ModuleDefinition" && tag == 0))) return false;
        output = value(tag);
        data = 1; // Both singleton definition rows have RID 1.
    }
    result = {{output, {}, false}, {}, token, Builtin::MetadataField, data};
    return true;
}

inline bool virtual_member(uint32_t token, std::string_view name, Shape sig, Type owner, Call& result) {
    if (owner.kind != Kind::MetadataValue) return false;
    if (owner.token == header && name == "ToString" && sig.end({0x20, 0, 0x0e})) {
        result = {{{Kind::String}, {}, true}, owner, token, Builtin::MetadataQuery, static_cast<uint32_t>(Op::Format)};
        return true;
    }
    if (name == "GetHashCode" && sig.end({0x20, 0, 8})) {
        result = {{{Kind::I32}, {}, true}, owner, token, Builtin::MetadataQuery, static_cast<uint32_t>(Op::Hash)};
        return true;
    }
    if (name == "Equals" && sig.end({0x20, 1, 2, 0x1c})) {
        result = {{{Kind::I32}, {{Kind::Object}}, true}, owner, token, Builtin::MetadataQuery,
                  static_cast<uint32_t>(Op::ObjectEqual)};
        return true;
    }
    return false;
}

inline bool constrained(const Module& module, uint32_t token, uint32_t constraint, Call& result) {
    const auto row = token & 0xffffffu;
    const auto& t = module.tables;
    if ((token >> 24) != 10 || !row || row > t.count(10) || (constraint >> 24) != 1) return false;
    const auto parent = t.get(10, row, 0);
    if ((parent & 7u) != 1 || !runtime_type(module, parent >> 3, "Object")) return false;
    return virtual_member(token, t.string(t.get(10, row, 1)), Shape(module, t.blob(t.get(10, row, 2))),
                          projected(module, constraint & 0xffffffu), result);
}

constexpr bool implicit(uint32_t from, uint32_t to) {
    if (from == document_name) return to == blob;
    if (from == entity) return to == handle;
    return from < entity && (to == handle || (from < user_string && to == entity));
}

inline bool bind(const BindingRequest& request, Call& result) {
    if (request.instantiated || request.method_arity || (request.parent & 7u) != 1 ||
        request.forwarding_exception || request.int_comparer) return false;
    const auto rid = request.parent >> 3;
    const auto name = request.name;
    auto sig = request.shape;
    constexpr Type integer{Kind::I32};
    const auto add = [&](Op op, Type output, std::initializer_list<Type> inputs, Type owner = {}) {
        result = {{output, inputs, owner.kind != Kind::Void}, owner, request.token, Builtin::MetadataQuery,
                  static_cast<uint32_t>(op)};
        return true;
    };
    if (reference(request.module, rid, "CodedIndex", ecma)) {
        if (!sig.take({0, 1, 8}) || take_type(sig) != entity || !sig.end()) return false;
        for (uint32_t i = 0; i < std::size(coded); ++i) {
            if (coded[i].name == name)
                return add(static_cast<Op>(static_cast<uint32_t>(Op::CodedBase) + i), integer, {value(entity)});
        }
        return false;
    }
    if (reference(request.module, rid, "MetadataTokens", ecma)) {
        if (name == "TryGetHeapIndex" || name == "TryGetTableIndex") {
            const bool heap = name == "TryGetHeapIndex";
            return sig.take({0, 2, 2}) && enumeration(sig, "HandleKind", space) && sig.take({0x10}) &&
                   enumeration(sig, heap ? "HeapIndex" : "TableIndex", ecma) && sig.end() &&
                   add(heap ? Op::TryHeap : Op::TryTable, integer, {integer, {Kind::ByRef}});
        }
        if (name == "GetToken" || name == "GetRowNumber" || name == "GetHeapOffset") {
            if (!sig.take({0, 1, 8})) return false;
            const auto input = take_type(sig);
            if (!sig.end()) return false;
            if (name == "GetToken" && (input == entity || input == handle))
                return add(Op::ToToken, integer, {value(input)});
            if (name == "GetRowNumber" && input == entity) return add(Op::Row, integer, {value(input)});
            if (name == "GetHeapOffset" && (input == blob || input == string || input == guid ||
                                            input == user_string || input == handle))
                return add(Op::Offset, integer, {value(input)});
            return false;
        }
        if (sig.take({0, 2})) {
            if ((name != "EntityHandle" && name != "Handle") || take_type(sig) != entity ||
                !enumeration(sig, "TableIndex", ecma) || !sig.end({8})) return false;
            return add(Op::Pair, value(entity), {integer, integer});
        }
        if (!sig.take({0, 1})) return false;
        const auto output = take_type(sig);
        if (!sig.end({8}) || output == 0 || output == 32 || output == name_space || output >= label) return false;
        for (const auto& item : types)
            if (item.tag == output && item.name == name)
                return add(output == entity || output == handle ? Op::Parse : Op::Create, value(output), {integer});
        return false;
    }
    const auto owner = projected(request.module, rid);
    if (owner == comparer) {
        if (name == "get_Default") {
            uint32_t ref = 0;
            return sig.take({0, 0, 0x12}) && sig.type_ref(ref) &&
                   projected(request.module, ref & 0xffffffu) == comparer && sig.end() &&
                   add(Op::DefaultComparer, comparer, {});
        }
        const bool hash = name == "GetHashCode";
        if (!hash && name != "Compare" && name != "Equals") return false;
        if (!sig.take({0x20, static_cast<uint8_t>(hash ? 1 : 2), static_cast<uint8_t>(name == "Equals" ? 2 : 8)}))
            return false;
        const auto tag = take_type(sig);
        if (tag != entity && tag != handle) return false;
        if (hash) return sig.end() && add(Op::ComparerHash, integer, {value(tag)}, owner);
        return take_type(sig) == tag && sig.end() && add(name == "Equals" ? Op::ComparerEqual : Op::Compare,
                                                        integer, {value(tag), value(tag)}, owner);
    }
    if (owner.kind != Kind::MetadataValue) return false;
    if (virtual_member(request.token, name, sig, owner, result)) return true;
    const auto tag = owner.token;
    if (tag == header) {
        if (name == ".ctor") {
            if (sig.end({0x20, 1, 1, 5})) return add(Op::HeaderInit, {}, {integer}, owner);
            return sig.take({0x20, 3, 1}) && enumeration(sig, "SignatureKind", space) &&
                   enumeration(sig, "SignatureCallingConvention", space) &&
                   enumeration(sig, "SignatureAttributes", space) && sig.end() &&
                   add(Op::HeaderInit, {}, {integer, integer, integer}, owner);
        }
        if (name == "get_RawValue" && sig.end({0x20, 0, 5})) return add(Op::RawValue, integer, {}, owner);
        if (name == "get_IsInstance" && sig.end({0x20, 0, 2})) return add(Op::Instance, integer, {}, owner);
        if (name == "get_HasExplicitThis" && sig.end({0x20, 0, 2})) return add(Op::ExplicitThis, integer, {}, owner);
        if (name == "get_IsGeneric" && sig.end({0x20, 0, 2})) return add(Op::Generic, integer, {}, owner);
        if (name == "get_Kind" && sig.take({0x20, 0}) && enumeration(sig, "SignatureKind", space) && sig.end())
            return add(Op::HeaderKind, integer, {}, owner);
        if (name == "get_Attributes" && sig.take({0x20, 0}) && enumeration(sig, "SignatureAttributes", space) && sig.end())
            return add(Op::HeaderAttributes, integer, {}, owner);
        if (name == "get_CallingConvention" && sig.take({0x20, 0}) &&
            enumeration(sig, "SignatureCallingConvention", space) && sig.end())
            return add(Op::CallingConvention, integer, {}, owner);
    } else if (name == "get_IsNil" && sig.end({0x20, 0, 2})) return add(Op::Nil, integer, {}, owner);
    if (tag == label && name == "get_Id" && sig.end({0x20, 0, 8})) return add(Op::Id, integer, {}, owner);
    if (name == "get_Kind" && (tag == entity || tag == handle) &&
        sig.take({0x20, 0}) && enumeration(sig, "HandleKind", space) && sig.end())
        return add(Op::KindOf, integer, {}, owner);
    if (name == "Equals" && sig.take({0x20, 1, 2}) && take_type(sig) == tag && sig.end())
        return add(Op::Equal, integer, {owner}, owner);
    if ((name == "op_Equality" || name == "op_Inequality") && sig.take({0, 2, 2}) &&
        take_type(sig) == tag && take_type(sig) == tag && sig.end())
        return add(name == "op_Equality" ? Op::Equal : Op::Unequal, integer, {owner, owner});
    if ((name == "op_Implicit" || name == "op_Explicit") && sig.take({0, 1})) {
        const auto to = take_type(sig), from = take_type(sig);
        const bool widen = name == "op_Implicit";
        if (!sig.end() || from == unknown || to == unknown || tag != (widen ? from : to) ||
            !(widen ? implicit(from, to) : implicit(to, from))) return false;
        return add(Op::Convert, value(to), {value(from)});
    }
    if ((tag == 6 && name == "ToDebugInformationHandle") || (tag == 49 && name == "ToDefinitionHandle")) {
        const auto target = tag == 6 ? 49u : 6u;
        return sig.take({0x20, 0}) && take_type(sig) == target && sig.end() &&
               add(Op::DebugMapping, value(target), {}, owner);
    }
    return false;
}

}  // namespace novaclr::vm::typed::metadata_handle
#endif
