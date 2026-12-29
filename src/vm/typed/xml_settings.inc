// Included in xml_value.cpp. These objects only hold configuration. They do
// not resolve resources, create readers or enable execution of XSLT scripts.
namespace xml_settings {

constexpr auto xml_scope = exception_catalog::Scope::XmlReaderWriter;
constexpr auto data_scope = "System.Runtime.Serialization.Xml, Version=10.0.0.0, Culture=neutral, "
                            "PublicKeyToken=b03f5f7f11d50a3a, Flags=0";
constexpr auto common_scope = "System.Data.Common, Version=10.0.0.0, Culture=neutral, "
                              "PublicKeyToken=b03f5f7f11d50a3a, Flags=0";
constexpr auto json_scope = "System.Text.Json, Version=10.0.0.0, Culture=neutral, "
                            "PublicKeyToken=cc7b13ffcd2ddd51, Flags=0";
constexpr auto data_json_scope = "System.Runtime.Serialization.Json, Version=10.0.0.0, Culture=neutral, "
                                 "PublicKeyToken=b03f5f7f11d50a3a, Flags=0";
constexpr auto document_scope = "System.Xml.XDocument, Version=10.0.0.0, Culture=neutral, "
                                "PublicKeyToken=b03f5f7f11d50a3a, Flags=0";
constexpr auto serializer_scope = "System.Xml.XmlSerializer, Version=10.0.0.0, Culture=neutral, "
                                  "PublicKeyToken=b03f5f7f11d50a3a, Flags=0";
constexpr auto xpath_linq_scope = "System.Xml.XPath.XDocument, Version=10.0.0.0, Culture=neutral, "
                                  "PublicKeyToken=b03f5f7f11d50a3a, Flags=0";
enum Owner : uint32_t {
    Reader, Writer, Schema, Xslt, Quotas,
    DataColumnMapping, DataTableMapping, Xsd, XsdAnnotated,
    XsdAnnotation, XsdAny, XsdAnyAttribute, XsdAppInfo,
    XsdAttribute, XsdAttributeGroup, XsdComplexContent, XsdComplexType,
    XsdDocumentation, XsdElement, XsdGroup, XsdIdentityConstraint,
    XsdImport, XsdInfo, XsdNotation, XsdType,
    XsdXPath, DataContract, JsonContract, JsonOptions, JsonPolymorphism,
    XmlDictionary, DictionaryString, Qualified, XText, XComment, XmlAttributes,
    SoapAttributes, XmlReflectionMember, SoapSchemaMember,
    XName, XNamespace, XElement, XAttribute, XCData, XProcessingInstruction,
    XObject, XNode, XContainer, XDocument,
    NameTable, XmlNameTable, XmlNamespaceManager, XmlReader, XmlTextReader, XDeclaration, XmlWriter, XmlTextWriter,
    XPathDocument, XPathNavigator, XPathItem, XPathExpression, XPathNodeIterator,
    XPathExtensions, IXPathNavigable, XDocumentExtensions, IXmlNamespaceResolver,
    DomDocument, DomNode, DomElement, DomAttribute, DomCharacterData, DomText, DomComment, DomCDataSection,
    DomWhitespace, DomSignificantWhitespace, DomProcessingInstruction, DomDeclaration, DomDocumentFragment,
    DomAttributeCollection, DomNamedNodeMap, DomNodeList, DomLinkedNode, DomImplementation, DomNodeReader,
    DictionaryReader, DictionaryWriter,
};
struct OwnerInfo { std::string_view name, ns, assembly; };
constexpr OwnerInfo owners[] = {
    {"XmlReaderSettings", "System.Xml", xml_scope},
    {"XmlWriterSettings", "System.Xml", xml_scope},
    {"XmlSchemaCompilationSettings", "System.Xml.Schema", xml_scope},
    {"XsltSettings", "System.Xml.Xsl", xml_scope},
    {"XmlDictionaryReaderQuotas", "System.Xml", data_scope},
    {"DataColumnMapping", "System.Data.Common", common_scope},
    {"DataTableMapping", "System.Data.Common", common_scope},
    {"XmlSchema", "System.Xml.Schema", xml_scope},
    {"XmlSchemaAnnotated", "System.Xml.Schema", xml_scope},
    {"XmlSchemaAnnotation", "System.Xml.Schema", xml_scope},
    {"XmlSchemaAny", "System.Xml.Schema", xml_scope},
    {"XmlSchemaAnyAttribute", "System.Xml.Schema", xml_scope},
    {"XmlSchemaAppInfo", "System.Xml.Schema", xml_scope},
    {"XmlSchemaAttribute", "System.Xml.Schema", xml_scope},
    {"XmlSchemaAttributeGroup", "System.Xml.Schema", xml_scope},
    {"XmlSchemaComplexContent", "System.Xml.Schema", xml_scope},
    {"XmlSchemaComplexType", "System.Xml.Schema", xml_scope},
    {"XmlSchemaDocumentation", "System.Xml.Schema", xml_scope},
    {"XmlSchemaElement", "System.Xml.Schema", xml_scope},
    {"XmlSchemaGroup", "System.Xml.Schema", xml_scope},
    {"XmlSchemaIdentityConstraint", "System.Xml.Schema", xml_scope},
    {"XmlSchemaImport", "System.Xml.Schema", xml_scope},
    {"XmlSchemaInfo", "System.Xml.Schema", xml_scope},
    {"XmlSchemaNotation", "System.Xml.Schema", xml_scope},
    {"XmlSchemaType", "System.Xml.Schema", xml_scope},
    {"XmlSchemaXPath", "System.Xml.Schema", xml_scope},
    {"DataContractSerializerSettings", "System.Runtime.Serialization", data_scope},
    {"DataContractJsonSerializerSettings", "System.Runtime.Serialization.Json", data_json_scope},
    {"JsonSerializerOptions", "System.Text.Json", json_scope},
    {"JsonPolymorphismOptions", "System.Text.Json.Serialization.Metadata", json_scope},
    {"XmlDictionary", "System.Xml", data_scope},
    {"XmlDictionaryString", "System.Xml", data_scope},
    {"XmlQualifiedName", "System.Xml", xml_scope},
    {"XText", "System.Xml.Linq", document_scope},
    {"XComment", "System.Xml.Linq", document_scope},
    {"XmlAttributes", "System.Xml.Serialization", serializer_scope},
    {"SoapAttributes", "System.Xml.Serialization", serializer_scope},
    {"XmlReflectionMember", "System.Xml.Serialization", serializer_scope},
    {"SoapSchemaMember", "System.Xml.Serialization", serializer_scope},
    {"XName", "System.Xml.Linq", document_scope},
    {"XNamespace", "System.Xml.Linq", document_scope},
    {"XElement", "System.Xml.Linq", document_scope},
    {"XAttribute", "System.Xml.Linq", document_scope},
    {"XCData", "System.Xml.Linq", document_scope},
    {"XProcessingInstruction", "System.Xml.Linq", document_scope},
    {"XObject", "System.Xml.Linq", document_scope},
    {"XNode", "System.Xml.Linq", document_scope},
    {"XContainer", "System.Xml.Linq", document_scope},
    {"XDocument", "System.Xml.Linq", document_scope},
    {"NameTable", "System.Xml", xml_scope},
    {"XmlNameTable", "System.Xml", xml_scope},
    {"XmlNamespaceManager", "System.Xml", xml_scope},
    {"XmlReader", "System.Xml", xml_scope},
    {"XmlTextReader", "System.Xml", xml_scope},
    {"XDeclaration", "System.Xml.Linq", document_scope},
    {"XmlWriter", "System.Xml", xml_scope},
    {"XmlTextWriter", "System.Xml", xml_scope},
    {"XPathDocument", "System.Xml.XPath", exception_catalog::Scope::XmlXPath},
    {"XPathNavigator", "System.Xml.XPath", xml_scope},
    {"XPathItem", "System.Xml.XPath", xml_scope},
    {"XPathExpression", "System.Xml.XPath", xml_scope},
    {"XPathNodeIterator", "System.Xml.XPath", xml_scope},
    {"Extensions", "System.Xml.XPath", xpath_linq_scope},
    {"IXPathNavigable", "System.Xml.XPath", xml_scope},
    {"XDocumentExtensions", "System.Xml.XPath", xpath_linq_scope},
    {"IXmlNamespaceResolver", "System.Xml", xml_scope},
    {"XmlDocument", "System.Xml", xml_scope},
    {"XmlNode", "System.Xml", xml_scope},
    {"XmlElement", "System.Xml", xml_scope},
    {"XmlAttribute", "System.Xml", xml_scope},
    {"XmlCharacterData", "System.Xml", xml_scope},
    {"XmlText", "System.Xml", xml_scope},
    {"XmlComment", "System.Xml", xml_scope},
    {"XmlCDataSection", "System.Xml", xml_scope},
    {"XmlWhitespace", "System.Xml", xml_scope},
    {"XmlSignificantWhitespace", "System.Xml", xml_scope},
    {"XmlProcessingInstruction", "System.Xml", xml_scope},
    {"XmlDeclaration", "System.Xml", xml_scope},
    {"XmlDocumentFragment", "System.Xml", xml_scope},
    {"XmlAttributeCollection", "System.Xml", xml_scope},
    {"XmlNamedNodeMap", "System.Xml", xml_scope},
    {"XmlNodeList", "System.Xml", xml_scope},
    {"XmlLinkedNode", "System.Xml", xml_scope},
    {"XmlImplementation", "System.Xml", xml_scope},
    {"XmlNodeReader", "System.Xml", xml_scope},
    {"XmlDictionaryReader", "System.Xml", data_scope},
    {"XmlDictionaryWriter", "System.Xml", data_scope},
};
static_assert(std::size(owners) == xml_settings_count);

enum class OptionKind {
    Boolean, Integer, Limit, String, Encoding, Enum, Prohibit, Quota, Modified, Output,
    OptionalText, MappedText, ReadBoolean, SchemaEnum, ReadEnum, Character, ReadText, ReadInteger, DictionaryReference, NameTableReference
};
struct Property {
    uint32_t owner;
    uint32_t slot;
    std::string_view name;
    OptionKind field;
    std::string_view enum_name = {};
    uint32_t maximum = 0;
    uint32_t initial = 0;
};
constexpr uint32_t dtd_slot = 7, modified_slot = 5;
constexpr Property properties[] = {
    {Reader, 0, "Async", OptionKind::Boolean},
    {Reader, 14, "NameTable", OptionKind::NameTableReference},
    {Reader, 1, "CheckCharacters", OptionKind::Boolean, {}, 0, 1},
    {Reader, 2, "CloseInput", OptionKind::Boolean},
    {Reader, 3, "IgnoreComments", OptionKind::Boolean},
    {Reader, 4, "IgnoreProcessingInstructions", OptionKind::Boolean},
    {Reader, 5, "IgnoreWhitespace", OptionKind::Boolean},
    {Reader, 6, "ConformanceLevel", OptionKind::Enum, "ConformanceLevel", 2, 2},
    {Reader, dtd_slot, "DtdProcessing", OptionKind::Enum, "DtdProcessing", 2},
    {Reader, dtd_slot, "ProhibitDtd", OptionKind::Prohibit},
    {Reader, 8, "LineNumberOffset", OptionKind::Integer},
    {Reader, 9, "LinePositionOffset", OptionKind::Integer},
    {Reader, 10, "MaxCharactersFromEntities", OptionKind::Limit, {}, 0, 10000000},
    {Reader, 11, "MaxCharactersInDocument", OptionKind::Limit},
    {Reader, 12, "ValidationType", OptionKind::Enum, "ValidationType", 4},
    {Reader, 13, "ValidationFlags", OptionKind::Enum, "XmlSchemaValidationFlags", 31, 24},
    {Writer, 0, "Async", OptionKind::Boolean},
    {Writer, 1, "CheckCharacters", OptionKind::Boolean, {}, 0, 1},
    {Writer, 2, "CloseOutput", OptionKind::Boolean},
    {Writer, 3, "DoNotEscapeUriAttributes", OptionKind::Boolean},
    {Writer, 4, "Indent", OptionKind::Boolean},
    {Writer, 5, "NewLineOnAttributes", OptionKind::Boolean},
    {Writer, 6, "OmitXmlDeclaration", OptionKind::Boolean},
    {Writer, 7, "WriteEndDocumentOnClose", OptionKind::Boolean, {}, 0, 1},
    {Writer, 8, "ConformanceLevel", OptionKind::Enum, "ConformanceLevel", 2, 2},
    {Writer, 9, "NamespaceHandling", OptionKind::Enum, "NamespaceHandling", 1},
    {Writer, 10, "NewLineHandling", OptionKind::Enum, "NewLineHandling", 2},
    {Writer, 11, "OutputMethod", OptionKind::Output, "XmlOutputMethod"},
    {Writer, 12, "IndentChars", OptionKind::String},
    {Writer, 13, "NewLineChars", OptionKind::String},
    {Writer, 14, "Encoding", OptionKind::Encoding},
    {Schema, 0, "EnableUpaCheck", OptionKind::Boolean, {}, 0, 1},
    {Xslt, 0, "EnableDocumentFunction", OptionKind::Boolean},
    {Xslt, 1, "EnableScript", OptionKind::Boolean},
    {Quotas, 0, "MaxDepth", OptionKind::Quota, {}, 0, 32},
    {Quotas, 1, "MaxStringContentLength", OptionKind::Quota, {}, 0, 8192},
    {Quotas, 2, "MaxArrayLength", OptionKind::Quota, {}, 0, 16384},
    {Quotas, 3, "MaxBytesPerRead", OptionKind::Quota, {}, 0, 4096},
    {Quotas, 4, "MaxNameTableCharCount", OptionKind::Quota, {}, 0, 16384},
    {Quotas, modified_slot, "ModifiedQuotas", OptionKind::Modified, "XmlDictionaryReaderQuotaTypes"},
    // Detached schema declarations store raw enum values until schema compilation.
    {DataColumnMapping, 0, "SourceColumn", OptionKind::MappedText},
    {DataColumnMapping, 1, "DataSetColumn", OptionKind::MappedText},
    {DataTableMapping, 0, "SourceTable", OptionKind::MappedText},
    {DataTableMapping, 1, "DataSetTable", OptionKind::MappedText},
    {Xsd, 0, "AttributeFormDefault", OptionKind::SchemaEnum, "XmlSchemaForm"},
    {Xsd, 1, "BlockDefault", OptionKind::SchemaEnum, "XmlSchemaDerivationMethod", 0, 256},
    {Xsd, 2, "FinalDefault", OptionKind::SchemaEnum, "XmlSchemaDerivationMethod", 0, 256},
    {Xsd, 3, "ElementFormDefault", OptionKind::SchemaEnum, "XmlSchemaForm"},
    {Xsd, 4, "TargetNamespace", OptionKind::OptionalText},
    {Xsd, 5, "Version", OptionKind::OptionalText},
    {Xsd, 6, "Id", OptionKind::OptionalText},
    {Xsd, 7, "IsCompiled", OptionKind::ReadBoolean},
    {XsdAnnotated, 0, "Id", OptionKind::OptionalText},
    {XsdAnnotation, 0, "Id", OptionKind::OptionalText},
    {XsdAny, 0, "Namespace", OptionKind::OptionalText},
    {XsdAny, 1, "ProcessContents", OptionKind::SchemaEnum, "XmlSchemaContentProcessing"},
    {XsdAnyAttribute, 0, "Namespace", OptionKind::OptionalText},
    {XsdAnyAttribute, 1, "ProcessContents", OptionKind::SchemaEnum, "XmlSchemaContentProcessing"},
    {XsdAppInfo, 0, "Source", OptionKind::OptionalText},
    {XsdAttribute, 0, "DefaultValue", OptionKind::OptionalText},
    {XsdAttribute, 1, "FixedValue", OptionKind::OptionalText},
    {XsdAttribute, 2, "Form", OptionKind::SchemaEnum, "XmlSchemaForm"},
    {XsdAttribute, 3, "Name", OptionKind::OptionalText},
    {XsdAttribute, 4, "Use", OptionKind::SchemaEnum, "XmlSchemaUse"},
    {XsdAttributeGroup, 0, "Name", OptionKind::OptionalText},
    {XsdComplexContent, 0, "IsMixed", OptionKind::Boolean},
    {XsdComplexType, 0, "IsAbstract", OptionKind::Boolean},
    {XsdComplexType, 1, "Block", OptionKind::SchemaEnum, "XmlSchemaDerivationMethod", 0, 256},
    {XsdComplexType, 2, "ContentType", OptionKind::ReadEnum, "XmlSchemaContentType"},
    {XsdComplexType, 3, "BlockResolved", OptionKind::ReadEnum, "XmlSchemaDerivationMethod"},
    {XsdDocumentation, 0, "Source", OptionKind::OptionalText},
    {XsdElement, 0, "IsAbstract", OptionKind::Boolean},
    {XsdElement, 1, "Block", OptionKind::SchemaEnum, "XmlSchemaDerivationMethod", 0, 256},
    {XsdElement, 2, "DefaultValue", OptionKind::OptionalText},
    {XsdElement, 3, "Final", OptionKind::SchemaEnum, "XmlSchemaDerivationMethod", 0, 256},
    {XsdElement, 4, "FixedValue", OptionKind::OptionalText},
    {XsdElement, 5, "Form", OptionKind::SchemaEnum, "XmlSchemaForm"},
    {XsdElement, 6, "Name", OptionKind::OptionalText},
    {XsdElement, 7, "IsNillable", OptionKind::Boolean},
    {XsdElement, 8, "BlockResolved", OptionKind::ReadEnum, "XmlSchemaDerivationMethod"},
    {XsdElement, 9, "FinalResolved", OptionKind::ReadEnum, "XmlSchemaDerivationMethod"},
    {XsdGroup, 0, "Name", OptionKind::OptionalText},
    {XsdIdentityConstraint, 0, "Name", OptionKind::OptionalText},
    {XsdImport, 0, "Namespace", OptionKind::OptionalText},
    {XsdInfo, 0, "Validity", OptionKind::SchemaEnum, "XmlSchemaValidity"},
    {XsdInfo, 1, "IsDefault", OptionKind::Boolean},
    {XsdInfo, 2, "IsNil", OptionKind::Boolean},
    {XsdInfo, 3, "ContentType", OptionKind::SchemaEnum, "XmlSchemaContentType", 0, 1},
    {XsdNotation, 0, "Name", OptionKind::OptionalText},
    {XsdNotation, 1, "Public", OptionKind::OptionalText},
    {XsdNotation, 2, "System", OptionKind::OptionalText},
    {XsdType, 0, "Name", OptionKind::OptionalText},
    {XsdType, 1, "Final", OptionKind::SchemaEnum, "XmlSchemaDerivationMethod", 0, 256},
    {XsdType, 2, "FinalResolved", OptionKind::ReadEnum, "XmlSchemaDerivationMethod"},
    {XsdType, 3, "DerivedBy", OptionKind::ReadEnum, "XmlSchemaDerivationMethod"},
    {XsdXPath, 0, "XPath", OptionKind::OptionalText},
    {DataContract, 0, "MaxItemsInObjectGraph", OptionKind::Integer, {}, 0, INT32_MAX},
    {DataContract, 1, "IgnoreExtensionDataObject", OptionKind::Boolean},
    {DataContract, 2, "SerializeReadOnlyTypes", OptionKind::Boolean},
    {DataContract, 3, "PreserveObjectReferences", OptionKind::Boolean},
    {JsonContract, 0, "MaxItemsInObjectGraph", OptionKind::Integer, {}, 0, INT32_MAX},
    {JsonContract, 1, "IgnoreExtensionDataObject", OptionKind::Boolean},
    {JsonContract, 2, "SerializeReadOnlyTypes", OptionKind::Boolean},
    {JsonContract, 3, "UseSimpleDictionaryFormat", OptionKind::Boolean},
    {JsonContract, 4, "RootName", OptionKind::OptionalText},
    {JsonContract, 5, "EmitTypeInformation", OptionKind::SchemaEnum, "EmitTypeInformation"},
    {JsonPolymorphism, 0, "IgnoreUnrecognizedTypeDiscriminators", OptionKind::Boolean},
    {JsonPolymorphism, 1, "TypeDiscriminatorPropertyName", OptionKind::OptionalText},
    {JsonPolymorphism, 2, "UnknownDerivedTypeHandling", OptionKind::SchemaEnum, "JsonUnknownDerivedTypeHandling"},
    {JsonOptions, 0, "AllowDuplicateProperties", OptionKind::Boolean, {}, 0, 1},
    {JsonOptions, 1, "AllowOutOfOrderMetadataProperties", OptionKind::Boolean},
    {JsonOptions, 2, "AllowTrailingCommas", OptionKind::Boolean},
    {JsonOptions, 3, "DefaultBufferSize", OptionKind::Integer, {}, 0, 16384},
    {JsonOptions, 4, "DefaultIgnoreCondition", OptionKind::SchemaEnum, "JsonIgnoreCondition"},
    {JsonOptions, 5, "IgnoreNullValues", OptionKind::Boolean},
    {JsonOptions, 6, "IgnoreReadOnlyFields", OptionKind::Boolean},
    {JsonOptions, 7, "IgnoreReadOnlyProperties", OptionKind::Boolean},
    {JsonOptions, 8, "IncludeFields", OptionKind::Boolean},
    {JsonOptions, 9, "IndentCharacter", OptionKind::Character, {}, 0, 32},
    {JsonOptions, 10, "IndentSize", OptionKind::Integer, {}, 0, 2},
    {JsonOptions, 11, "IsReadOnly", OptionKind::ReadBoolean},
    {JsonOptions, 12, "MaxDepth", OptionKind::Integer},
    {JsonOptions, 13, "NewLine", OptionKind::String},
    {JsonOptions, 14, "NumberHandling", OptionKind::Enum, "JsonNumberHandling", 7},
    {JsonOptions, 15, "PreferredObjectCreationHandling", OptionKind::Enum, "JsonObjectCreationHandling", 1},
    {JsonOptions, 16, "PropertyNameCaseInsensitive", OptionKind::Boolean},
    {JsonOptions, 17, "ReadCommentHandling", OptionKind::Enum, "JsonCommentHandling", 1},
    {JsonOptions, 18, "RespectNullableAnnotations", OptionKind::Boolean},
    {JsonOptions, 19, "RespectRequiredConstructorParameters", OptionKind::Boolean},
    {JsonOptions, 20, "UnknownTypeHandling", OptionKind::SchemaEnum, "JsonUnknownTypeHandling"},
    {JsonOptions, 21, "UnmappedMemberHandling", OptionKind::SchemaEnum, "JsonUnmappedMemberHandling"},
    {JsonOptions, 22, "WriteIndented", OptionKind::Boolean},
    {DataContract, 4, "RootName", OptionKind::DictionaryReference},
    {DataContract, 5, "RootNamespace", OptionKind::DictionaryReference},
    {DictionaryString, 0, "Value", OptionKind::ReadText},
    {DictionaryString, 1, "Key", OptionKind::ReadInteger},
    {Qualified, 0, "Name", OptionKind::ReadText},
    {Qualified, 1, "Namespace", OptionKind::ReadText},
    {Qualified, 2, "IsEmpty", OptionKind::ReadBoolean},
    {XmlAttributes, 0, "XmlIgnore", OptionKind::Boolean},
    {XmlAttributes, 1, "Xmlns", OptionKind::Boolean},
    {SoapAttributes, 0, "SoapIgnore", OptionKind::Boolean},
    {XmlReflectionMember, 0, "MemberName", OptionKind::MappedText},
    {XmlReflectionMember, 1, "OverrideIsNullable", OptionKind::Boolean},
    {XmlReflectionMember, 2, "IsReturnValue", OptionKind::Boolean},
    {SoapSchemaMember, 0, "MemberName", OptionKind::MappedText},
};
enum Operation : uint32_t {
    Create, Clone, Reset, Copy, Default, Trusted, Max, Lock, JsonDefault, JsonWeb, JsonStrict,
    AddWord, EmptyWord, EqualNames, DifferentNames, AddAtom, FindAtom, PushNamespace, PopNamespace,
    ManagerTable, ManagerDefault, ManagerHas, ManagerLookup, ManagerPrefix, ManagerAdd, ManagerRemove, Access
};

bool same_owner(Shape& shape, const Module& module, Type owner) {
    uint32_t token = 0;
    return shape.take({0x12}) && shape.type_ref(token) && shape.end() &&
           xml_settings_type(module, token & 0xffffffu) == owner;
}

bool property_type(const Property& property, const Module& module, Shape shape, Type& type) {
    type = {Kind::I32};
    switch (property.field) {
    case OptionKind::NameTableReference:
        type = {Kind::XmlSettings, XmlNameTable};
        return same_owner(shape, module, type);
    case OptionKind::DictionaryReference:
        type = {Kind::XmlSettings, DictionaryString};
        return same_owner(shape, module, type);
    case OptionKind::ReadText: type = {Kind::String}; return shape.end({14});
    case OptionKind::ReadInteger: return shape.end({8});
    case OptionKind::Character: return shape.end({3});
    case OptionKind::ReadBoolean:
    case OptionKind::Boolean: case OptionKind::Prohibit: return shape.end({2});
    case OptionKind::Integer: case OptionKind::Quota: return shape.end({8});
    case OptionKind::Limit: type = {Kind::I64}; return shape.end({10});
    case OptionKind::OptionalText: case OptionKind::MappedText:
    case OptionKind::String: type = {Kind::String}; return shape.end({14});
    case OptionKind::Encoding:
        type = {Kind::Encoding};
        return shape.take({0x12}) && shape.runtime("Encoding", "System.Text") && shape.end();
    default:
        uint32_t token = 0;
        auto ns = property.enum_name.substr(0, 9) == "XmlSchema" ? "System.Xml.Schema" : "System.Xml";
        if (property.owner == JsonContract) ns = "System.Runtime.Serialization";
        if (property.owner == JsonOptions || property.owner == JsonPolymorphism)
            ns = property.enum_name == "JsonCommentHandling" ? "System.Text.Json" : "System.Text.Json.Serialization";
        return shape.take({0x11}) && shape.type_ref(token) && shape.end() &&
               assembly_type_ref(module, token & 0xffffffu, property.enum_name, ns, owners[property.owner].assembly);
    }
}

}  // namespace xml_settings

Type xml_settings_type(const Module& module, uint32_t row) {
    const auto& tables = module.tables;
    if (!row || row > tables.count(1)) return {};
    const auto name = tables.string(tables.get(1, row, 1));
    if (name != "Extensions" && name != "IXPathNavigable" && name != "IXmlNamespaceResolver" &&
        name != "NameTable" && name.substr(0, 1) != "X" && name.substr(0, 4) != "Soap" &&
        name.substr(0, 4) != "Data" && name.substr(0, 4) != "Json") return {};
    for (uint32_t i = 0; i < xml_settings_count; ++i) {
        const auto& entry = xml_settings::owners[i];
        if (entry.name == name && assembly_type_ref(module, row, entry.name, entry.ns, entry.assembly))
            return {Kind::XmlSettings, i};
    }
    return {};
}

#include "vm/typed/xml_tree.inc"
#include "vm/typed/xml_writer_bind.inc"
#include "vm/typed/xml_writer.inc"
#include "vm/typed/xml_navigation_output.inc"
#include "vm/typed/xml_namespace.inc"
#include "vm/typed/xml_dictionary_bind.inc"
#include "vm/typed/xml_dictionary.inc"

static bool bind_settings(const BindingRequest& request, Type owner, Call& result) {
    using namespace xml_settings;
    auto shape = request.shape;
    auto bind = [&](uint32_t op, Signature sig) {
        result = {std::move(sig), owner, request.token, Builtin::XmlSettings, op};
        return true;
    };
    const auto tag = owner.token;
    const auto name = request.name;
    if (tag == DictionaryReader || tag == DictionaryWriter) return xml_dictionary::bind(request, owner, result);
    if ((tag == XmlReader || tag == XmlTextReader || tag == XmlWriter || tag == XmlTextWriter) &&
        xml_dictionary::bind(request, owner, result)) return true;
    if (tag == DomNodeReader && name != ".ctor")
        return xml_cursor::bind_cursor(request, {Kind::XmlSettings, XmlReader}, result);
    if (tag >= DomDocument) return xml_dom::bind(request, owner, result);
    if (tag >= XPathDocument) return xml_navigation::bind(request, owner, result);
    if (tag == XmlWriter || tag == XmlTextWriter || (tag == XNode && name == "WriteTo") ||
        ((tag == XElement || tag == XDocument) && name == "Save"))
        return xml_output::bind_writer(request, owner, result);
    if (tag == XmlReader || tag == XmlTextReader || (tag == XNode && name == "CreateReader"))
        return xml_cursor::bind_cursor(request, owner, result);
    if (xml_tree::projected(tag)) return xml_tree::bind_tree(request, owner, result);
    if (tag == NameTable || tag == XmlNameTable) {
        if (tag == NameTable && name == ".ctor" && shape.end({0x20, 0, 1}))
            return bind(Create, {{}, {}, true});
        if ((name == "Add" || name == "Get") && shape.end({0x20, 1, 14, 14}))
            return bind(name == "Add" ? AddAtom : FindAtom, {{Kind::String}, {{Kind::String}}, true});
        return false;
    }
    if (tag == XmlNamespaceManager) {
        const Type table{Kind::XmlSettings, XmlNameTable};
        if (name == ".ctor" && shape.take({0x20, 1, 1}) && same_owner(shape, request.module, table))
            return bind(Create, {{}, {table}, true});
        if (name == "get_NameTable" && shape.take({0x20, 0}) && same_owner(shape, request.module, table))
            return bind(ManagerTable, {table, {}, true});
        if (name == "get_DefaultNamespace" && shape.end({0x20, 0, 14}))
            return bind(ManagerDefault, {{Kind::String}, {}, true});
        if (name == "HasNamespace" && shape.end({0x20, 1, 2, 14}))
            return bind(ManagerHas, {{Kind::I32}, {{Kind::String}}, true});
        if (name == "PushScope" && shape.end({0x20, 0, 1})) return bind(PushNamespace, {{}, {}, true});
        if (name == "PopScope" && shape.end({0x20, 0, 2})) return bind(PopNamespace, {{Kind::I32}, {}, true});
        if ((name == "AddNamespace" || name == "RemoveNamespace") && shape.end({0x20, 2, 1, 14, 14}))
            return bind(name == "AddNamespace" ? ManagerAdd : ManagerRemove,
                        {{}, {{Kind::String}, {Kind::String}}, true});
        if ((name == "LookupPrefix" || name == "LookupNamespace") && shape.end({0x20, 1, 14, 14}))
            return bind(name == "LookupPrefix" ? ManagerPrefix : ManagerLookup,
                        {{Kind::String}, {{Kind::String}}, true});
        return false;
    }
    if (tag == Qualified && (name == "op_Equality" || name == "op_Inequality")) {
        uint32_t token = 0;
        if (!shape.take({0, 2, 2, 0x12}) || !shape.type_ref(token) ||
            !(xml_settings_type(request.module, token & 0xffffffu) == owner) ||
            !same_owner(shape, request.module, owner)) return false;
        return bind(name == "op_Equality" ? EqualNames : DifferentNames,
                    {{Kind::I32}, {owner, owner}, false});
    }
    if (tag == XmlDictionary && name == "Add") {
        const Type word{Kind::XmlSettings, DictionaryString};
        if (shape.take({0x20, 1, 0x12})) {
            uint32_t token = 0;
            if (shape.type_ref(token) && shape.end({14}) &&
                xml_settings_type(request.module, token & 0xffffffu) == word)
                return bind(AddWord, {word, {{Kind::String}}, true});
        }
        return false;
    }
    if (tag == DictionaryString && name == "get_Empty" && shape.take({0, 0}) &&
        same_owner(shape, request.module, owner)) return bind(EmptyWord, {owner, {}, false});
    if (name == ".ctor") {
        if (tag == DictionaryString) return false;
        if (tag == XmlDictionary && shape.end({0x20, 1, 1, 8}))
            return bind(Create, {{}, {{Kind::I32}}, true});
        if (tag == Qualified && shape.end({0x20, 1, 1, 14}))
            return bind(Create, {{}, {{Kind::String}}, true});
        if (shape.end({0x20, 0, 1})) return bind(Create, {{}, {}, true});
        if ((tag == DataColumnMapping || tag == DataTableMapping || tag == Qualified) && shape.end({0x20, 2, 1, 14, 14}))
            return bind(Create, {{}, {{Kind::String}, {Kind::String}}, true});
        if (tag == JsonOptions && shape.take({0x20, 1, 1})) {
            if (same_owner(shape, request.module, owner)) return bind(Create, {{}, {owner}, true});
            uint32_t token = 0;
            if (shape.take({0x11}) && shape.type_ref(token) && shape.end() &&
                assembly_type_ref(request.module, token & 0xffffffu, "JsonSerializerDefaults",
                                  "System.Text.Json", json_scope))
                return bind(Create, {{}, {{Kind::I32}}, true});
            return false;
        }
        if (tag == Xslt && shape.end({0x20, 2, 1, 2, 2}))
            return bind(Create, {{}, {{Kind::I32}, {Kind::I32}}, true});
        return false;
    }
    if (tag == JsonOptions && name == "MakeReadOnly") {
        if (shape.end({0x20, 0, 1})) return bind(Lock, {{}, {}, true});
        if (shape.end({0x20, 1, 1, 2})) return bind(Lock, {{}, {{Kind::I32}}, true});
        return false;
    }
    if (tag == JsonOptions && (name == "get_Default" || name == "get_Web" || name == "get_Strict")) {
        if (!shape.take({0, 0}) || !same_owner(shape, request.module, owner)) return false;
        return bind(name == "get_Web" ? JsonWeb : name == "get_Strict" ? JsonStrict : JsonDefault, {owner, {}, false});
    }
    if (tag == Reader || tag == Writer) {
        if (name == "Reset" && shape.end({0x20, 0, 1})) return bind(Reset, {{}, {}, true});
        if (name == "Clone" && shape.take({0x20, 0}) && same_owner(shape, request.module, owner))
            return bind(Clone, {owner, {}, true});
    }
    if (tag == Quotas && name == "CopyTo" && shape.take({0x20, 1, 1}) && same_owner(shape, request.module, owner))
        return bind(Copy, {{}, {owner}, true});
    if ((tag == Xslt && (name == "get_Default" || name == "get_TrustedXslt")) ||
        (tag == Quotas && name == "get_Max")) {
        if (!shape.take({0, 0}) || !same_owner(shape, request.module, owner)) return false;
        return bind(tag == Quotas ? Max : name == "get_Default" ? Default : Trusted, {owner, {}, false});
    }
    const bool setter = name.substr(0, 4) == "set_";
    if (!setter && name.substr(0, 4) != "get_") return false;
    if (setter ? !shape.take({0x20, 1, 1}) : !shape.take({0x20, 0})) return false;
    for (uint32_t i = 0; i < std::size(properties); ++i) {
        const auto& item = properties[i];
        if (item.owner != tag || item.name != name.substr(4)) continue;
        if (setter && (item.field == OptionKind::ReadText || item.field == OptionKind::ReadInteger ||
                       item.field == OptionKind::Modified || item.field == OptionKind::Output ||
                       item.field == OptionKind::ReadBoolean || item.field == OptionKind::ReadEnum)) return false;
        Type type;
        if (!property_type(item, request.module, shape, type)) return false;
        return bind(Access + i, setter ? Signature{{}, {type}, true} : Signature{type, {}, true});
    }
    return false;
}

XmlSettingsValues::Record XmlSettingsValues::defaults(uint32_t owner, StringPool& strings) const {
    using namespace xml_settings;
    Record record{owner};
    for (const auto& property : properties) {
        if (property.owner == owner) record.fields[property.slot] = property.initial;
    }
    if (owner == Writer || owner == JsonOptions) {
#if defined(_WIN32)
        record.fields[13] = strings.create(u"\r\n");
#else
        record.fields[13] = strings.create(u"\n");
#endif
        if (owner == Writer) {
            record.fields[12] = strings.create(u"  ");
            record.fields[14] = shared_utf8_encoding();
        }
    }
    return record;
}

XmlSettingsValues::Record& XmlSettingsValues::get(uint32_t id, uint32_t owner) {
    if (!id) throw StorageError{6, "System.NullReferenceException"};
    if (id > values_.size() || values_[id - 1].owner != owner)
        throw StorageError{3, "invalid XML settings handle"};
    return values_[id - 1];
}

uint32_t XmlSettingsValues::add(Record value) {
    if (values_.size() >= 4096) throw StorageError{7, "XML settings object limit"};
    values_.push_back(value);
    return static_cast<uint32_t>(values_.size());
}

XmlSettingsValues::JsonConfig XmlSettingsValues::json_config(uint32_t id, bool freeze) {
    if (!id) return {};
    auto& fields = get(id, xml_settings::JsonOptions).fields;
    if (freeze) fields[11] = 1; // Direct JsonNode formatting leaves the options writable.
    return {static_cast<uint32_t>(fields[12]), static_cast<uint32_t>(fields[14]),
            fields[2] != 0, fields[0] != 0, fields[17] != 0, fields[22] != 0,
            static_cast<char16_t>(fields[9]), static_cast<uint32_t>(fields[10]), static_cast<uint32_t>(fields[13])};
}

uint32_t XmlSettingsValues::json_policy(uint32_t id, bool dictionary, bool write, uint32_t policy) {
    auto& record = get(id, xml_settings::JsonOptions);
    auto& slot = record.naming[dictionary ? 1 : 0];
    if (write) {
        if (record.fields[11]) throw StorageError{6, "System.InvalidOperationException"};
        if (policy > 5) throw StorageError{3, "invalid JSON naming policy"};
        slot = policy;
    }
    return slot;
}

uint64_t XmlSettingsValues::invoke(const Call& call, uint32_t receiver, uint64_t first,
                                   uint64_t second, StringPool& strings, uint32_t third, uint32_t fourth,
                                   XmlInput input) {
    using namespace xml_settings;
    const auto tag = call.owner.token;
    const auto op = call.id;
    if (tag >= xml_settings_count) throw StorageError{3, "invalid XML settings type"};
    if (tag == DictionaryReader || tag == DictionaryWriter || xml_dictionary::stream_call(call))
        return dictionary(call, receiver, first, static_cast<uint32_t>(second), third, fourth, strings, input);
    if (tag >= DomDocument)
        return Tree(*this, strings).dom(call, receiver, static_cast<uint32_t>(first),
                                       static_cast<uint32_t>(second), third, fourth, input);
    if (tag >= XPathDocument)
        return Tree(*this, strings).navigate(call, receiver, static_cast<uint32_t>(first),
                                             static_cast<uint32_t>(second), third, fourth, input);
    if (tag == JsonOptions && (op == Create || (op >= JsonDefault && op <= JsonStrict))) {
        constexpr uint32_t readonly_slot = 11;
        if (op == Create && !call.signature.parameters.empty() &&
            call.signature.parameters.front().kind == Kind::XmlSettings) {
            if (!first) throw StorageError{6, "System.ArgumentNullException"};
            auto copy = get(static_cast<uint32_t>(first), tag);
            copy.fields[readonly_slot] = 0;
            return add(copy);
        }
        const auto preset = op == Create ? first : op - JsonDefault;
        if (preset > 2) throw StorageError{6, "System.ArgumentOutOfRangeException"};
        auto& cached = json_presets_[static_cast<size_t>(preset)];
        if (op != Create && cached) return cached;
        auto config = defaults(tag, strings);
        if (preset == 1) {
            config.naming[0] = 1; // CamelCase
            config.fields[14] = 1; // AllowReadingFromString
            config.fields[16] = 1; // PropertyNameCaseInsensitive
        } else if (preset == 2) {
            config.fields[0] = 0;
            config.fields[18] = config.fields[19] = 1;
            config.fields[21] = 1; // Disallow unmapped members
        }
        if (op == Create) return add(config);
        config.fields[readonly_slot] = 1;
        cached = add(config);
        return cached;
    }
    if (tag == XmlWriter || tag == XmlTextWriter || op == xml_output::TreeWrite || op == xml_output::TreeSave)
        return Output(*this, strings, input).invoke(call, receiver, first, static_cast<uint32_t>(second),
                                                   third, fourth);
    if (tag == NameTable || tag == XmlNameTable || tag == XmlNamespaceManager)
        return namespace_operation(call, receiver, static_cast<uint32_t>(first),
                                   static_cast<uint32_t>(second), strings);
    if (tag == XmlReader || tag == XmlTextReader || (tag == XNode && op == xml_cursor::FromNode))
        return Tree(*this, strings).reader(call, receiver, static_cast<uint32_t>(first),
                                           static_cast<uint32_t>(second), third, input);
    if (xml_tree::projected(tag))
        return Tree(*this, strings).invoke(call, receiver, static_cast<uint32_t>(first),
                                          static_cast<uint32_t>(second), third);
    if (op == EqualNames || op == DifferentNames) {
        bool equal = first == second;
        if (!equal && first && second) {
            const auto& left = get(static_cast<uint32_t>(first), Qualified).fields;
            const auto& right = get(static_cast<uint32_t>(second), Qualified).fields;
            equal = strings.equal(static_cast<uint32_t>(left[0]), static_cast<uint32_t>(right[0])) &&
                    strings.equal(static_cast<uint32_t>(left[1]), static_cast<uint32_t>(right[1]));
        }
        return op == EqualNames ? equal : !equal;
    }
    if (op == EmptyWord) {
        if (!empty_word_) empty_word_ = add({DictionaryString, {strings.create(u""), 0, 0}});
        return empty_word_;
    }
    if (op == Create || op == Default || op == Trusted) {
        auto record = defaults(tag, strings);
        if (tag == XmlDictionary && first > INT32_MAX)
            throw StorageError{6, "System.ArgumentOutOfRangeException"};
        if (tag == Qualified) {
            const auto local = first ? static_cast<uint32_t>(first) : strings.create(u"");
            const auto ns = second ? static_cast<uint32_t>(second) : strings.create(u"");
            record.fields[0] = local;
            record.fields[1] = ns;
            record.fields[2] = strings.text(local).empty() && strings.text(ns).empty();
        }
        if (tag == DataColumnMapping || tag == DataTableMapping) {
            record.fields[0] = first;
            record.fields[1] = second;
        }
        if (tag == Xslt) {
            record.fields[0] = op == Trusted || (first & 0xffu);
            record.fields[1] = op == Trusted || (second & 0xffu);
        }
        return add(record);
    }
    if (op == Max) {
        if (!max_quotas_) {
            auto record = defaults(Quotas, strings);
            for (size_t i = 0; i < modified_slot; ++i) record.fields[i] = INT32_MAX;
            record.fields[modified_slot] = 31;
            max_quotas_ = add(record);
        }
        return max_quotas_;
    }
    auto& record = get(receiver, tag);
    if (op == AddWord) {
        if (!first) throw StorageError{6, "System.ArgumentNullException"};
        // Dictionary capacity is a storage hint. Keys are dense and local to each
        // dictionary. Compare text, not pool handles, within the bounded arena.
        uint32_t key = 0;
        for (size_t i = 0; i < values_.size(); ++i) {
            const auto& word = values_[i];
            if (word.owner != DictionaryString || word.fields[2] != receiver) continue;
            if (strings.equal(static_cast<uint32_t>(first), static_cast<uint32_t>(word.fields[0])))
                return i + 1;
            ++key;
        }
        return add({DictionaryString, {first, key, receiver}});
    }
    if (op == Lock) {
        if (!record.fields[11] && !(first & 0xffu)) throw StorageError{6, "System.InvalidOperationException"};
        record.fields[11] = 1;
        return 0;
    }
    if (op == Clone) {
        auto copy = record;
        if (tag == Reader || tag == Writer) copy.fields[23] = 0;
        return add(copy);
    }
    if ((tag == Reader || tag == Writer) && record.fields[23] &&
        (op == Reset || !call.signature.parameters.empty()))
        throw StorageError{6, "System.Xml.XmlException"};
    if (op == Reset) {
        record = defaults(tag, strings);
        return 0;
    }
    if (op == Copy) {
        if (!first) throw StorageError{6, "System.ArgumentNullException"};
        if (first == max_quotas_ || get(static_cast<uint32_t>(first), Quotas).fields[23]) throw StorageError{6, "System.InvalidOperationException"};
        get(static_cast<uint32_t>(first), tag) = record;
        return 0;
    }
    if (op < Access || op - Access >= std::size(properties) || properties[op - Access].owner != tag)
        throw StorageError{3, "invalid XML settings property"};
    const auto& property = properties[op - Access];
    auto& field = record.fields[property.slot];
    if (call.signature.parameters.empty()) {
        if (tag == JsonPolymorphism && property.slot == 1 && !field) field = strings.create(u"$type");
        if (property.field == OptionKind::MappedText && !field) return strings.create(u"");
        return property.field == OptionKind::Prohibit ? field == 0 : field;
    }
    if (receiver == max_quotas_ || (tag == Quotas && record.fields[23])) throw StorageError{6, "System.InvalidOperationException"};
    const StorageError outside{6, "System.ArgumentOutOfRangeException"};
    if (tag == JsonOptions) {
        // Formatting constraints are checked before mutability, unlike depth and enum ranges.
        const auto slot = property.slot;
        if (slot == 9 && first != 32 && first != 9) throw outside;
        if (slot == 10 && first > 127) throw outside;
        if (slot == 13) {
            if (!first) throw StorageError{6, "System.ArgumentNullException"};
            const auto& newline = strings.text(static_cast<uint32_t>(first));
            if (newline != u"\n" && newline != u"\r\n") throw outside;
        }
        if (record.fields[11]) throw StorageError{6, "System.InvalidOperationException"};
        if (slot == 12 && first > INT32_MAX) throw outside;
        if ((slot == 3 && (!first || first > INT32_MAX)) || (slot == 4 && first == 1))
            throw StorageError{6, "System.ArgumentException"};
        if ((slot == 4 && first && record.fields[5]) || (slot == 5 && (first & 0xffu) && record.fields[4]))
            throw StorageError{6, "System.InvalidOperationException"};
    }
    switch (property.field) {
    case OptionKind::NameTableReference:
        if (first) get(static_cast<uint32_t>(first), NameTable);
        break;
    case OptionKind::DictionaryReference:
        if (first) get(static_cast<uint32_t>(first), DictionaryString);
        break;
    case OptionKind::Character: break;
    case OptionKind::Enum: if (first > property.maximum) throw outside; break;
    case OptionKind::Limit: if (first > INT64_MAX) throw outside; break;
    case OptionKind::String: if (!first) throw StorageError{6, "System.ArgumentNullException"}; break;
    case OptionKind::Boolean: first &= 0xffu; break;
    case OptionKind::Prohibit: first = (first & 0xffu) ? 0 : 2; break;
    case OptionKind::Quota:
        if (!first || first > INT32_MAX) throw outside;
        record.fields[modified_slot] |= uint64_t{1} << property.slot;
        break;
    case OptionKind::OptionalText: case OptionKind::MappedText: case OptionKind::SchemaEnum:
    case OptionKind::Integer: case OptionKind::Encoding: break;
    default: throw StorageError{3, "read-only XML settings property"};
    }
    field = first;
    return 0;
}
