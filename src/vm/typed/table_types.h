#ifndef NOVACLR_VM_TYPED_TABLE_TYPES_H
#define NOVACLR_VM_TYPED_TABLE_TYPES_H

#include "vm/typed/metadata_handle.h"

namespace novaclr::vm::typed::table_types {

constexpr uint32_t row_base = 0x100, collection_base = 0x200, iterator_base = 0x300;
constexpr Type row(uint32_t table) { return {Kind::SymbolValue, row_base + table}; }
constexpr Type collection(uint32_t table) { return {Kind::SymbolValue, collection_base + table}; }
constexpr Type iterator(uint32_t table) { return {Kind::SymbolValue, iterator_base + table}; }
constexpr Type child_iterator{Kind::SymbolValue, iterator_base + 64};
constexpr Type points{Kind::SymbolValue, iterator_base + 65}, imports{Kind::SymbolValue, iterator_base + 66};
constexpr Type point{Kind::SymbolValue, iterator_base + 67}, import_row{Kind::SymbolValue, iterator_base + 68};
constexpr Type point_iterator{Kind::SymbolValue, iterator_base + 69}, import_iterator{Kind::SymbolValue, iterator_base + 70};

struct Entry {
    uint32_t table;
    std::string_view name;
    std::string_view getter;
    std::string_view collection;
    std::string_view property;
};
inline constexpr Entry entries[]{
    {1, "TypeReference", "GetTypeReference", "TypeReferenceHandleCollection", "get_TypeReferences"},
    {2, "TypeDefinition", "GetTypeDefinition", "TypeDefinitionHandleCollection", "get_TypeDefinitions"},
    {4, "FieldDefinition", "GetFieldDefinition", "FieldDefinitionHandleCollection", "get_FieldDefinitions"},
    {6, "MethodDefinition", "GetMethodDefinition", "MethodDefinitionHandleCollection", "get_MethodDefinitions"},
    {8, "Parameter", "GetParameter", "ParameterHandleCollection", ""},
    {9, "InterfaceImplementation", "GetInterfaceImplementation", "InterfaceImplementationHandleCollection", ""},
    {10, "MemberReference", "GetMemberReference", "MemberReferenceHandleCollection", "get_MemberReferences"},
    {11, "Constant", "GetConstant", "", ""},
    {12, "CustomAttribute", "GetCustomAttribute", "CustomAttributeHandleCollection", "get_CustomAttributes"},
    {14, "DeclarativeSecurityAttribute", "GetDeclarativeSecurityAttribute", "DeclarativeSecurityAttributeHandleCollection", "get_DeclarativeSecurityAttributes"},
    {17, "StandaloneSignature", "GetStandaloneSignature", "", ""},
    {20, "EventDefinition", "GetEventDefinition", "EventDefinitionHandleCollection", "get_EventDefinitions"},
    {23, "PropertyDefinition", "GetPropertyDefinition", "PropertyDefinitionHandleCollection", "get_PropertyDefinitions"},
    {25, "MethodImplementation", "GetMethodImplementation", "MethodImplementationHandleCollection", ""},
    {26, "ModuleReference", "GetModuleReference", "", ""},
    {27, "TypeSpecification", "GetTypeSpecification", "", ""},
    {35, "AssemblyReference", "GetAssemblyReference", "AssemblyReferenceHandleCollection", "get_AssemblyReferences"},
    {38, "AssemblyFile", "GetAssemblyFile", "AssemblyFileHandleCollection", "get_AssemblyFiles"},
    {39, "ExportedType", "GetExportedType", "ExportedTypeHandleCollection", "get_ExportedTypes"},
    {40, "ManifestResource", "GetManifestResource", "ManifestResourceHandleCollection", "get_ManifestResources"},
    {42, "GenericParameter", "GetGenericParameter", "GenericParameterHandleCollection", ""},
    {43, "MethodSpecification", "GetMethodSpecification", "", ""},
    {44, "GenericParameterConstraint", "GetGenericParameterConstraint", "GenericParameterConstraintHandleCollection", ""},
    {48, "Document", "GetDocument", "DocumentHandleCollection", "get_Documents"},
    {49, "MethodDebugInformation", "GetMethodDebugInformation", "MethodDebugInformationHandleCollection", "get_MethodDebugInformation"},
    {50, "LocalScope", "GetLocalScope", "LocalScopeHandleCollection", "get_LocalScopes"},
    {51, "LocalVariable", "GetLocalVariable", "LocalVariableHandleCollection", "get_LocalVariables"},
    {52, "LocalConstant", "GetLocalConstant", "LocalConstantHandleCollection", "get_LocalConstants"},
    {53, "ImportScope", "GetImportScope", "ImportScopeCollection", "get_ImportScopes"},
    {55, "CustomDebugInformation", "GetCustomDebugInformation", "CustomDebugInformationHandleCollection", "get_CustomDebugInformation"},
};
constexpr bool valid(uint32_t tag) {
    if (tag >= child_iterator.token && tag <= import_iterator.token) return true;
    for (const auto& entry : entries) {
        if (tag == row_base + entry.table) return true;
        if (!entry.collection.empty() &&
            (tag == collection_base + entry.table || tag == iterator_base + entry.table)) return true;
    }
    return false;
}

inline Type projected(const Module& module, uint32_t rid, std::string_view name) {
    if (name == "Enumerator" || name == "ChildrenEnumerator") {
        const auto& t = module.tables;
        const auto parent = t.get(1, rid, 0);
        if ((parent & 3u) != 3 || !t.string(t.get(1, rid, 2)).empty()) return {};
        if (name == "ChildrenEnumerator")
            return metadata_handle::reference(module, parent >> 2, "LocalScopeHandleCollection") ? child_iterator : Type{};
        if (metadata_handle::reference(module, parent >> 2, "SequencePointCollection")) return point_iterator;
        if (metadata_handle::reference(module, parent >> 2, "ImportDefinitionCollection")) return import_iterator;
        for (const auto& entry : entries)
            if (!entry.collection.empty() && metadata_handle::reference(module, parent >> 2, entry.collection))
                return iterator(entry.table);
        return {};
    }
    if (name.empty()) return {};
    if (name == "SequencePoint" && metadata_handle::reference(module, rid, name)) return point;
    if (name == "ImportDefinition" && metadata_handle::reference(module, rid, name)) return import_row;
    if (name == "SequencePointCollection" && metadata_handle::reference(module, rid, name)) return points;
    if (name == "ImportDefinitionCollection" && metadata_handle::reference(module, rid, name)) return imports;
    for (const auto& entry : entries) {
        if (entry.name == name && metadata_handle::reference(module, rid, name)) return row(entry.table);
        if (entry.collection == name && metadata_handle::reference(module, rid, name)) return collection(entry.table);
    }
    return {};
}
}  // namespace novaclr::vm::typed::table_types
#endif
