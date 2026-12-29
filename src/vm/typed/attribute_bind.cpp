#include "vm/typed/attribute_bind.h"

#include "vm/typed/binary.h"
#include "vm/typed/char_bind.h"
#include "vm/typed/strings.h"
#include "vm/typed/reflection_property.h"

#include <iterator>
#include <utility>

namespace novaclr::vm::typed {
namespace {

using attribute_detail::Family;
using attribute_detail::services;
constexpr Type integer{Kind::I32};
constexpr Type text{Kind::String};
constexpr Type type_object{Kind::RuntimeType};
enum class Slot : uint32_t { First, Second, Third, Fourth };

// Members are in constructor argument order. Remaining members get CLR defaults
// unless their owning attribute specifies a different initial value.
struct MemberType {
    uint8_t code;
    std::string_view name = {};
    std::string_view space = {};
    std::string_view assembly = {};
};

// Tracked setters expose Is<Name>SetExplicitly, even for null and false.
enum class Access { Read, Write, Tracked, EmptyText, Order, Field };

constexpr bool writable(Access access) {
    return access == Access::Write || access == Access::Tracked ||
           access == Access::EmptyText || access == Access::Order;
}
struct Member {
    std::string_view name;
    MemberType type;
    Access access;
};
struct Record {
    Family family;
    std::string_view arities;
    Member members[10];
    MemberType alternate = {};
};

constexpr Record records[] = {
    {Family::Designer, "12", {
        {"DesignerTypeName", {0x0e}, Access::Read},
        {"DesignerBaseTypeName", {0x0e}, Access::Read},
    }},
    {Family::Editor, "02", {
        {"EditorTypeName", {0x0e}, Access::Read},
        {"EditorBaseTypeName", {0x0e}, Access::Read},
    }},
    {Family::Provider, "12", {
        {"TypeName", {0x0e}, Access::Read},
        {"PropertyName", {0x0e}, Access::Read},
    }},
    {Family::ToolboxFilter, "12", {
        {"FilterString", {0x0e}, Access::EmptyText},
        {"FilterType", {0x11, "ToolboxItemFilterType", "System.ComponentModel",
                        attribute_detail::assemblyTypeConverter}, Access::Read},
    }},
    {Family::ComponentGuarantees, "1", {
        {"Guarantees", {0x11, "ComponentGuaranteesOptions", "System.Runtime.Versioning", {}}, Access::Read},
    }},
    {Family::ResourceConsumption, "12", {
        {"ResourceScope", {0x11, "ResourceScope", "System.Runtime.Versioning", {}}, Access::Read},
        {"ConsumptionScope", {0x11, "ResourceScope", "System.Runtime.Versioning", {}}, Access::Read},
    }},
    {Family::ResourceExposure, "1", {
        {"ResourceExposureLevel", {0x11, "ResourceScope", "System.Runtime.Versioning", {}}, Access::Read},
    }},
    {Family::TargetFramework, "1", {
        {"FrameworkName", {0x0e}, Access::Read},
        {"FrameworkDisplayName", {0x0e}, Access::Write},
    }},
    {Family::NeutralResourcesLanguage, "12", {
        {"CultureName", {0x0e}, Access::Read},
        {"Location", {0x11, "UltimateResourceFallbackLocation", "System.Resources", {}}, Access::Read},
    }},
    {Family::CustomMarshaller, "3", {
        {"ManagedType", {0x12}, Access::Read},
        {"MarshalMode", {0x11, "MarshalMode", "System.Runtime.InteropServices.Marshalling", {}}, Access::Read},
        {"MarshallerType", {0x12}, Access::Read},
    }},
    {Family::GeneratedComInterface, "0", {
        {"Options", {0x11, "ComInterfaceOptions", "System.Runtime.InteropServices.Marshalling", attribute_detail::assemblyInteropServices}, Access::Read},
        {"StringMarshalling", {0x11, "StringMarshalling", "System.Runtime.InteropServices", attribute_detail::assemblyInteropServices}, Access::Read},
        {"StringMarshallingCustomType", {0x12}, Access::Read},
        {"ExceptionToUnmanagedMarshaller", {0x12}, Access::Read},
    }},
    {Family::GeneratedRegex, "1234", {
        {"Pattern", {0x0e}, Access::Read},
        {"Options", {0x11, "RegexOptions", "System.Text.RegularExpressions", attribute_detail::assemblyRegex}, Access::Read},
        {"MatchTimeoutMilliseconds", {8}, Access::Read},
        {"CultureName", {0x0e}, Access::Read},
    }},
    {Family::JsonSerializable, "1", {
        {"", {0x12}, Access::Read},
        {"TypeInfoPropertyName", {0x0e}, Access::Write},
        {"GenerationMode", {0x11, "JsonSourceGenerationMode", "System.Text.Json.Serialization", attribute_detail::assemblyJson}, Access::Write},
    }},
    {Family::SchemaTable, "1", {
        {"Name", {0x0e}, Access::Read},
        {"Schema", {0x0e}, Access::Write},
    }},
    {Family::SchemaColumn, "01", {
        {"Name", {0x0e}, Access::Read},
        {"TypeName", {0x0e}, Access::Write},
        {"Order", {8}, Access::Order},
    }},
    {Family::ForeignKey, "1", {
        {"Name", {0x0e}, Access::Read},
    }},
    {Family::InverseProperty, "1", {
        {"Property", {0x0e}, Access::Read},
    }},
    {Family::JsonDerived, "12", {
        {"DerivedType", {0x12}, Access::Read},
        {"", {8}, Access::Read},  // Object-valued discriminator access is not projected.
    }},
    {Family::DatabaseGenerated, "1", {
        {"DatabaseGeneratedOption", {0x11, "DatabaseGeneratedOption", "System.ComponentModel.DataAnnotations.Schema", attribute_detail::assemblyAnnotations}, Access::Read},
    }},
    {Family::SecurityCritical, "01", {
        {"Scope", {0x11, "SecurityCriticalScope", "System.Security", {}}, Access::Read},
    }},
    {Family::SecurityRules, "1", {
        {"RuleSet", {0x11, "SecurityRuleSet", "System.Security", {}}, Access::Read},
        {"SkipVerificationInFullTrust", {2}, Access::Write},
    }},
    {Family::AllowPartiallyTrustedCallers, "0", {
        {"PartialTrustVisibilityLevel", {0x11, "PartialTrustVisibilityLevel", "System.Security", {}}, Access::Write},
    }},
    {Family::XmlAnyElement, "012", {
        {"Name", {0x0e}, Access::EmptyText},
        {"Namespace", {0x0e}, Access::Write},
        {"Order", {8}, Access::Order},
    }},
    {Family::XmlElement, "012", {
        {"ElementName", {0x0e}, Access::EmptyText},
        {"Type", {0x12}, Access::Write},
        {"Namespace", {0x0e}, Access::Write},
        {"DataType", {0x0e}, Access::EmptyText},
        {"IsNullable", {2}, Access::Write},
        {"Form", {0x11, "XmlSchemaForm", "System.Xml.Schema", attribute_detail::assemblyXmlReader}, Access::Write},
        {"Order", {8}, Access::Order},
    }, {0x12}},
    {Family::XmlAttribute, "012", {
        {"AttributeName", {0x0e}, Access::EmptyText},
        {"Type", {0x12}, Access::Write},
        {"Namespace", {0x0e}, Access::Write},
        {"DataType", {0x0e}, Access::EmptyText},
        {"Form", {0x11, "XmlSchemaForm", "System.Xml.Schema", attribute_detail::assemblyXmlReader}, Access::Write},
    }, {0x12}},
    {Family::XmlEnum, "01", {
        {"Name", {0x0e}, Access::Write},
    }},
    {Family::XmlRoot, "01", {
        {"ElementName", {0x0e}, Access::EmptyText},
        {"Namespace", {0x0e}, Access::Write},
        {"DataType", {0x0e}, Access::EmptyText},
        {"IsNullable", {2}, Access::Write},
    }},
    {Family::XmlSchemaProvider, "1", {
        {"MethodName", {0x0e}, Access::Read},
        {"IsAny", {2}, Access::Write},
    }},
    {Family::XmlText, "01", {
        {"Type", {0x12}, Access::Write},
        {"DataType", {0x0e}, Access::EmptyText},
    }},
    {Family::SoapAttribute, "01", {
        {"AttributeName", {0x0e}, Access::EmptyText},
        {"Namespace", {0x0e}, Access::Write},
        {"DataType", {0x0e}, Access::EmptyText},
    }},
    {Family::SoapElement, "01", {
        {"ElementName", {0x0e}, Access::EmptyText},
        {"DataType", {0x0e}, Access::EmptyText},
        {"IsNullable", {2}, Access::Write},
    }},
    {Family::SoapEnum, "01", {
        {"Name", {0x0e}, Access::EmptyText},
    }},
    {Family::SoapInclude, "1", {
        {"Type", {0x12}, Access::Write},
    }},
    {Family::SoapType, "012", {
        {"TypeName", {0x0e}, Access::EmptyText},
        {"Namespace", {0x0e}, Access::Write},
        {"IncludeInSchema", {2}, Access::Write},
    }},
    {Family::XmlArray, "01", {
        {"ElementName", {0x0e}, Access::EmptyText},
        {"Namespace", {0x0e}, Access::Write},
        {"IsNullable", {2}, Access::Write},
        {"Form", {0x11, "XmlSchemaForm", "System.Xml.Schema", attribute_detail::assemblyXmlReader}, Access::Write},
        {"Order", {8}, Access::Order},
    }},
    {Family::XmlArrayItem, "012", {
        {"ElementName", {0x0e}, Access::EmptyText},
        {"Type", {0x12}, Access::Write},
        {"Namespace", {0x0e}, Access::Write},
        {"DataType", {0x0e}, Access::EmptyText},
        {"IsNullable", {2}, Access::Write},
        {"Form", {0x11, "XmlSchemaForm", "System.Xml.Schema", attribute_detail::assemblyXmlReader}, Access::Write},
        {"NestingLevel", {8}, Access::Write},
    }, {0x12}},
    {Family::XmlChoiceIdentifier, "01", {
        {"MemberName", {0x0e}, Access::EmptyText},
    }},
    {Family::XmlInclude, "1", {
        {"Type", {0x12}, Access::Write},
    }},
    {Family::XmlSerializerAssembly, "012", {
        {"AssemblyName", {0x0e}, Access::Write},
        {"CodeBase", {0x0e}, Access::Write},
    }},
    {Family::XmlSerializerVersion, "01", {
        {"Type", {0x12}, Access::Write},
        {"Namespace", {0x0e}, Access::Write},
        {"ParentAssemblyId", {0x0e}, Access::Write},
        {"Version", {0x0e}, Access::Write},
    }},
    {Family::XmlType, "01", {
        {"TypeName", {0x0e}, Access::EmptyText},
        {"Namespace", {0x0e}, Access::Write},
        {"AnonymousType", {2}, Access::Write},
        {"IncludeInSchema", {2}, Access::Write},
    }},
    {Family::DataContract, "0", {
        {"Name", {0x0e}, Access::Tracked},
        {"Namespace", {0x0e}, Access::Tracked},
        {"IsReference", {2}, Access::Tracked},
    }},
    {Family::CollectionDataContract, "0", {
        {"Name", {0x0e}, Access::Tracked},
        {"Namespace", {0x0e}, Access::Tracked},
        {"IsReference", {2}, Access::Tracked},
        {"ItemName", {0x0e}, Access::Tracked},
        {"KeyName", {0x0e}, Access::Tracked},
        {"ValueName", {0x0e}, Access::Tracked},
    }},
    {Family::DataMember, "0", {
        {"Name", {0x0e}, Access::Tracked},
        {"Order", {8}, Access::Write},
        {"IsRequired", {2}, Access::Write},
        {"EmitDefaultValue", {2}, Access::Write},
    }},
    {Family::EnumMember, "0", {
        {"Value", {0x0e}, Access::Tracked},
    }},
    {Family::ContractNamespace, "1", {
        {"ContractNamespace", {0x0e}, Access::Read},
        {"ClrNamespace", {0x0e}, Access::Write},
    }},
    {Family::KnownType, "1", {
        {"Type", {0x12}, Access::Read},
        {"MethodName", {0x0e}, Access::Read},
    }, {0x0e}},
    {Family::OptionalField, "0", {
        {"VersionAdded", {8}, Access::Write},
    }},
    {Family::JsonIgnore, "0", {
        {"Condition", {0x11, "JsonIgnoreCondition", "System.Text.Json.Serialization", attribute_detail::assemblyJson}, Access::Write},
    }},
    {Family::JsonPolymorphic, "0", {
        {"IgnoreUnrecognizedTypeDiscriminators", {2}, Access::Write},
        {"TypeDiscriminatorPropertyName", {0x0e}, Access::Write},
        {"UnknownDerivedTypeHandling", {0x11, "JsonUnknownDerivedTypeHandling", "System.Text.Json.Serialization", attribute_detail::assemblyJson}, Access::Write},
    }},
    {Family::JsonNumberHandling, "1", {
        {"Handling", {0x11, "JsonNumberHandling", "System.Text.Json.Serialization", attribute_detail::assemblyJson}, Access::Read},
    }},
    {Family::JsonObjectCreationHandling, "1", {
        {"Handling", {0x11, "JsonObjectCreationHandling", "System.Text.Json.Serialization", attribute_detail::assemblyJson}, Access::Read},
    }},
    {Family::JsonUnmappedMemberHandling, "1", {
        {"UnmappedMemberHandling", {0x11, "JsonUnmappedMemberHandling", "System.Text.Json.Serialization", attribute_detail::assemblyJson}, Access::Read},
    }},
    {Family::DebuggerBrowsable, "1", {
        {"State", {0x11, "DebuggerBrowsableState", "System.Diagnostics", {}}, Access::Read},
    }},
    {Family::ExcludeFromCodeCoverage, "0", {
        {"Justification", {0x0e}, Access::Write},
    }},
    {Family::Experimental, "1", {
        {"DiagnosticId", {0x0e}, Access::Read},
        {"Message", {0x0e}, Access::Write},
        {"UrlFormat", {0x0e}, Access::Write},
    }},
    {Family::DynamicallyAccessedMembers, "1", {
        {"MemberTypes", {0x11, "DynamicallyAccessedMemberTypes", "System.Diagnostics.CodeAnalysis", {}}, Access::Read},
    }},
    {Family::RequiresAssemblyFiles, "01", {
        {"Message", {0x0e}, Access::Read},
        {"Url", {0x0e}, Access::Write},
    }},
    {Family::RequiresPreviewFeatures, "01", {
        {"Message", {0x0e}, Access::Read},
        {"Url", {0x0e}, Access::Write},
    }},
    {Family::RequiresDynamicCode, "1", {
        {"Message", {0x0e}, Access::Read},
        {"Url", {0x0e}, Access::Write},
        {"ExcludeStatics", {2}, Access::Read},
    }},
    {Family::RequiresUnreferencedCode, "1", {
        {"Message", {0x0e}, Access::Read},
        {"Url", {0x0e}, Access::Write},
        {"ExcludeStatics", {2}, Access::Read},
    }},
    {Family::SuppressMessage, "2", {
        {"Category", {0x0e}, Access::Read},
        {"CheckId", {0x0e}, Access::Read},
        {"Scope", {0x0e}, Access::Write},
        {"Target", {0x0e}, Access::Write},
        {"Justification", {0x0e}, Access::Write},
        {"MessageId", {0x0e}, Access::Write},
    }},
    {Family::UnconditionalSuppressMessage, "2", {
        {"Category", {0x0e}, Access::Read},
        {"CheckId", {0x0e}, Access::Read},
        {"Scope", {0x0e}, Access::Write},
        {"Target", {0x0e}, Access::Write},
        {"Justification", {0x0e}, Access::Write},
        {"MessageId", {0x0e}, Access::Write},
    }},
    {Family::EventData, "0", {
        {"Name", {0x0e}, Access::Write},
    }},
    {Family::EventSource, "0", {
        {"Name", {0x0e}, Access::Write},
        {"Guid", {0x0e}, Access::Write},
        {"LocalizationResources", {0x0e}, Access::Write},
    }},
    {Family::AttributeUsage, "1", {
        {"ValidOn", {0x11, "AttributeTargets", "System", {}}, Access::Read},
        {"AllowMultiple", {2}, Access::Write},
        {"Inherited", {2}, Access::Write},
    }},
    {Family::AssemblyAlgorithmId, "1", {
        {"AlgorithmId", {9}, Access::Read},
    }, {0x11, "AssemblyHashAlgorithm", "System.Configuration.Assemblies", {}}},
    {Family::AssemblyFlags, "1", {
        {"AssemblyFlags", {8}, Access::Read},
        {"Flags", {9}, Access::Read},
    }, {0x11, "AssemblyNameFlags", "System.Reflection", {}}},
    {Family::Obfuscation, "0", {
        {"ApplyToMembers", {2}, Access::Write},
        {"Exclude", {2}, Access::Write},
        {"Feature", {0x0e}, Access::Write},
        {"StripAfterObfuscation", {2}, Access::Write},
    }},
    {Family::UnsafeAccessor, "1", {
        {"Kind", {0x11, "UnsafeAccessorKind", "System.Runtime.CompilerServices", {}}, Access::Read},
        {"Name", {0x0e}, Access::Write},
    }},
    {Family::StructLayout, "1", {
        {"Value", {0x11, "LayoutKind", "System.Runtime.InteropServices", {}}, Access::Read},
        {"CharSet", {0x11, "CharSet", "System.Runtime.InteropServices", {}}, Access::Field},
        {"Pack", {8}, Access::Field},
        {"Size", {8}, Access::Field},
    }, {6}},
    {Family::BestFitMapping, "1", {
        {"BestFitMapping", {2}, Access::Read},
        {"ThrowOnUnmappableChar", {2}, Access::Field},
    }},
    {Family::ClassInterface, "1", {
        {"Value", {0x11, "ClassInterfaceType", "System.Runtime.InteropServices", attribute_detail::assemblyInteropServices}, Access::Read},
    }, {6}},
    {Family::ComCompatibleVersion, "4", {
        {"MajorVersion", {8}, Access::Read},
        {"MinorVersion", {8}, Access::Read},
        {"BuildNumber", {8}, Access::Read},
        {"RevisionNumber", {8}, Access::Read},
    }},
    {Family::ComEventInterface, "2", {
        {"SourceInterface", {0x12}, Access::Read},
        {"EventProvider", {0x12}, Access::Read},
    }},
    {Family::DefaultCharSet, "1", {
        {"CharSet", {0x11, "CharSet", "System.Runtime.InteropServices", {}}, Access::Read},
    }},
    {Family::DefaultDllImportSearchPaths, "1", {
        {"Paths", {0x11, "DllImportSearchPath", "System.Runtime.InteropServices", attribute_detail::assemblyInteropServices}, Access::Read},
    }},
    {Family::DllImport, "1", {
        {"Value", {0x0e}, Access::Read},
        {"BestFitMapping", {2}, Access::Field},
        {"CallingConvention", {0x11, "CallingConvention", "System.Runtime.InteropServices", attribute_detail::assemblyInteropServices}, Access::Field},
        {"CharSet", {0x11, "CharSet", "System.Runtime.InteropServices", {}}, Access::Field},
        {"EntryPoint", {0x0e}, Access::Field},
        {"ExactSpelling", {2}, Access::Field},
        {"PreserveSig", {2}, Access::Field},
        {"SetLastError", {2}, Access::Field},
        {"ThrowOnUnmappableChar", {2}, Access::Field},
    }},
    {Family::InterfaceType, "1", {
        {"Value", {0x11, "ComInterfaceType", "System.Runtime.InteropServices", attribute_detail::assemblyInteropServices}, Access::Read},
    }, {6}},
    {Family::LibraryImport, "1", {
        {"LibraryName", {0x0e}, Access::Read},
        {"EntryPoint", {0x0e}, Access::Write},
        {"SetLastError", {2}, Access::Write},
        {"StringMarshalling", {0x11, "StringMarshalling", "System.Runtime.InteropServices", attribute_detail::assemblyInteropServices}, Access::Write},
        {"StringMarshallingCustomType", {0x12}, Access::Write},
    }},
    {Family::ManagedToNativeComInteropStub, "2", {
        {"ClassType", {0x12}, Access::Read},
        {"MethodName", {0x0e}, Access::Read},
    }},
    {Family::MarshalAs, "1", {
        {"Value", {0x11, "UnmanagedType", "System.Runtime.InteropServices", {}}, Access::Read},
        {"ArraySubType", {0x11, "UnmanagedType", "System.Runtime.InteropServices", {}}, Access::Field},
        {"IidParameterIndex", {8}, Access::Field},
        {"MarshalCookie", {0x0e}, Access::Field},
        {"MarshalType", {0x0e}, Access::Field},
        {"SafeArraySubType", {0x11, "VarEnum", "System.Runtime.InteropServices", attribute_detail::assemblyInteropServices}, Access::Field},
        {"SizeConst", {8}, Access::Field},
        {"SizeParamIndex", {6}, Access::Field},
    }, {6}},
    {Family::MarshalUsing, "01", {
        {"NativeType", {0x12}, Access::Read},
        {"ConstantElementCount", {8}, Access::Write},
        {"CountElementName", {0x0e}, Access::Write},
        {"ElementIndirectionDepth", {8}, Access::Write},
    }},
    {Family::TypeLibFunc, "1", {
        {"Value", {0x11, "TypeLibFuncFlags", "System.Runtime.InteropServices", attribute_detail::assemblyInteropServices}, Access::Read},
    }, {6}},
    {Family::TypeLibType, "1", {
        {"Value", {0x11, "TypeLibTypeFlags", "System.Runtime.InteropServices", attribute_detail::assemblyInteropServices}, Access::Read},
    }, {6}},
    {Family::TypeLibVar, "1", {
        {"Value", {0x11, "TypeLibVarFlags", "System.Runtime.InteropServices", attribute_detail::assemblyInteropServices}, Access::Read},
    }, {6}},
    {Family::UnmanagedFunctionPointer, "1", {
        {"CallingConvention", {0x11, "CallingConvention", "System.Runtime.InteropServices", attribute_detail::assemblyInteropServices}, Access::Read},
        {"BestFitMapping", {2}, Access::Field},
        {"CharSet", {0x11, "CharSet", "System.Runtime.InteropServices", {}}, Access::Field},
        {"SetLastError", {2}, Access::Field},
        {"ThrowOnUnmappableChar", {2}, Access::Field},
    }},
    {Family::ComClass, "0123", {
        {"ClassID", {0x0e}, Access::Read},
        {"InterfaceID", {0x0e}, Access::Read},
        {"EventID", {0x0e}, Access::Read},
        {"InterfaceShadows", {2}, Access::Write},
    }},
    {Family::DataObjectField, "1234", {
        {"PrimaryKey", {2}, Access::Read},
        {"IsIdentity", {2}, Access::Read},
        {"IsNullable", {2}, Access::Read},
        {"Length", {8}, Access::Read},
    }},
    {Family::DataObjectMethod, "12", {
        {"MethodType", {0x11, "DataObjectMethodType", "System.ComponentModel", attribute_detail::assemblyTypeConverter}, Access::Read},
        {"IsDefault", {2}, Access::Read},
    }},
    {Family::LookupBindingProperties, "04", {
        {"DataSource", {0x0e}, Access::Read},
        {"DisplayMember", {0x0e}, Access::Read},
        {"ValueMember", {0x0e}, Access::Read},
        {"LookupMember", {0x0e}, Access::Read},
    }},
    {Family::DesignerSerializationVisibility, "1", {
        {"Visibility", {0x11, "DesignerSerializationVisibility", "System.ComponentModel", attribute_detail::assemblyPrimitives}, Access::Read},
    }},
    {Family::RefreshProperties, "1", {
        {"RefreshProperties", {0x11, "RefreshProperties", "System.ComponentModel", attribute_detail::assemblyPrimitives}, Access::Read},
    }},
    {Family::Inheritance, "01", {
        {"InheritanceLevel", {0x11, "InheritanceLevel", "System.ComponentModel", attribute_detail::assemblyTypeConverter}, Access::Read},
    }},
    {Family::EditorBrowsable, "01", {
        {"State", {0x11, "EditorBrowsableState", "System.ComponentModel", {}}, Access::Read},
    }},
    {Family::DesignerSerializer, "2", {
        {"SerializerTypeName", {0x0e}, Access::Read},
        {"SerializerBaseTypeName", {0x0e}, Access::Read},
    }},
    {Family::RootDesignerSerializer, "3", {
        {"SerializerTypeName", {0x0e}, Access::Read},
        {"SerializerBaseTypeName", {0x0e}, Access::Read},
        {"Reloadable", {2}, Access::Read},
    }},
    {Family::Association, "3", {
        {"Name", {0x0e}, Access::Read},
        {"ThisKey", {0x0e}, Access::Read},
        {"OtherKey", {0x0e}, Access::Read},
        {"IsForeignKey", {2}, Access::Write},
    }},
    {Family::Display, "0", {
        {"Description", {0x0e}, Access::Write},
        {"GroupName", {0x0e}, Access::Write},
        {"Name", {0x0e}, Access::Write},
        {"Prompt", {0x0e}, Access::Write},
        {"ShortName", {0x0e}, Access::Write},
        {"Order", {8}, Access::Write},
        {"AutoGenerateField", {2}, Access::Write},
        {"AutoGenerateFilter", {2}, Access::Write},
    }},
    {Family::DisplayColumn, "123", {
        {"DisplayColumn", {0x0e}, Access::Read},
        {"SortColumn", {0x0e}, Access::Read},
        {"SortDescending", {2}, Access::Read},
    }},
    {Family::DisplayFormat, "0", {
        {"ApplyFormatInEditMode", {2}, Access::Write},
        {"ConvertEmptyStringToNull", {2}, Access::Write},
        {"DataFormatString", {0x0e}, Access::Write},
        {"HtmlEncode", {2}, Access::Write},
        {"NullDisplayText", {0x0e}, Access::Write},
    }},
    {Family::Compare, "1", {
        {"OtherProperty", {0x0e}, Access::Read},
        {"OtherPropertyDisplayName", {0x0e}, Access::Read},
        {"RequiresValidationContext", {2}, Access::Read},
    }},
    {Family::CustomValidation, "2", {
        {"ValidatorType", {0x12}, Access::Read},
        {"Method", {0x0e}, Access::Read},
    }},
    {Family::EnumDataType, "1", {
        {"EnumType", {0x12}, Access::Read},
    }},
    {Family::RegularExpression, "1", {
        {"Pattern", {0x0e}, Access::Read},
        {"MatchTimeoutInMilliseconds", {8}, Access::Write},
    }},
    {Family::ReliabilityContract, "2", {
        {"ConsistencyGuarantee", {0x11, "Consistency", "System.Runtime.ConstrainedExecution", {}}, Access::Read},
        {"Cer", {0x11, "Cer", "System.Runtime.ConstrainedExecution", {}}, Access::Read},
    }},
    {Family::MyGroupCollection, "4", {
        {"MyGroupName", {0x0e}, Access::Read},
        {"CreateMethod", {0x0e}, Access::Read},
        {"DisposeMethod", {0x0e}, Access::Read},
        {"DefaultInstanceAlias", {0x0e}, Access::Read},
    }},
};

const Record* record(Family family) {
    if (family < Family::AttributeUsage) return nullptr;
    for (const auto& item : records) {
        if (item.family == family) return &item;
    }
    return nullptr;
}

Type stack_type(MemberType type) {
    if (type.code == 0x0e) return text;
    if (type.code == 0x12) return type_object;
    return integer;
}

bool take_member(const Module& module, Shape& shape, MemberType type) {
    if (!shape.take({type.code})) return false;
    if (type.code == 0x12) return shape.runtime("Type");
    if (type.code != 0x11) return true;
    if (type.assembly.empty()) return shape.runtime(type.name, type.space);
    uint32_t token = 0;
    if (!shape.type_ref(token)) return false;
    const auto rid = token & 0x00ffffffu;
    const auto& tables = module.tables;
    const auto scope = tables.get(1, rid, 0);
    return (scope & 3u) == 2 && (scope >> 2) && (scope >> 2) <= tables.count(35) &&
           tables.string(tables.get(1, rid, 1)) == type.name &&
           tables.string(tables.get(1, rid, 2)) == type.space &&
           metadata::read_assembly_ref(module.pe, tables, scope >> 2) == type.assembly;
}

// Keep the large JSON option set out of the fixed slots of ordinary attributes.
// The first three properties carry the Web defaults.
constexpr Member json_options[] = {
    {"PropertyNameCaseInsensitive", {2}, Access::Write},
    {"PropertyNamingPolicy", {0x11, "JsonKnownNamingPolicy", "System.Text.Json.Serialization", attribute_detail::assemblyJson}, Access::Write},
    {"NumberHandling", {0x11, "JsonNumberHandling", "System.Text.Json.Serialization", attribute_detail::assemblyJson}, Access::Write},
    {"AllowDuplicateProperties", {2}, Access::Write},
    {"AllowOutOfOrderMetadataProperties", {2}, Access::Write},
    {"AllowTrailingCommas", {2}, Access::Write},
    {"DefaultBufferSize", {8}, Access::Write},
    {"DefaultIgnoreCondition", {0x11, "JsonIgnoreCondition", "System.Text.Json.Serialization", attribute_detail::assemblyJson}, Access::Write},
    {"DictionaryKeyPolicy", {0x11, "JsonKnownNamingPolicy", "System.Text.Json.Serialization", attribute_detail::assemblyJson}, Access::Write},
    {"GenerationMode", {0x11, "JsonSourceGenerationMode", "System.Text.Json.Serialization", attribute_detail::assemblyJson}, Access::Write},
    {"IgnoreReadOnlyFields", {2}, Access::Write},
    {"IgnoreReadOnlyProperties", {2}, Access::Write},
    {"IncludeFields", {2}, Access::Write},
    {"IndentCharacter", {3}, Access::Write},
    {"IndentSize", {8}, Access::Write},
    {"MaxDepth", {8}, Access::Write},
    {"NewLine", {0x0e}, Access::Write},
    {"PreferredObjectCreationHandling", {0x11, "JsonObjectCreationHandling", "System.Text.Json.Serialization", attribute_detail::assemblyJson}, Access::Write},
    {"ReadCommentHandling", {0x11, "JsonCommentHandling", "System.Text.Json", attribute_detail::assemblyJson}, Access::Write},
    {"ReferenceHandler", {0x11, "JsonKnownReferenceHandler", "System.Text.Json.Serialization", attribute_detail::assemblyJson}, Access::Write},
    {"RespectNullableAnnotations", {2}, Access::Write},
    {"RespectRequiredConstructorParameters", {2}, Access::Write},
    {"UnknownTypeHandling", {0x11, "JsonUnknownTypeHandling", "System.Text.Json.Serialization", attribute_detail::assemblyJson}, Access::Write},
    {"UnmappedMemberHandling", {0x11, "JsonUnmappedMemberHandling", "System.Text.Json.Serialization", attribute_detail::assemblyJson}, Access::Write},
    {"UseStringEnumConverter", {2}, Access::Write},
    {"WriteIndented", {2}, Access::Write},
};

bool bind_json_options(const BindingRequest& request, Type owner, Call& result) {
    auto shape = request.shape;
    if (request.name == ".ctor") {
        std::vector<Type> parameters;
        if (!shape.end({0x20, 0, 1})) {
            const MemberType defaults{0x11, "JsonSerializerDefaults", "System.Text.Json",
                                      attribute_detail::assemblyJson};
            if (!shape.take({0x20, 1, 1}) || !take_member(request.module, shape, defaults) || !shape.end())
                return false;
            parameters.push_back(integer);
        }
        result = {{{}, std::move(parameters), true}, owner, request.token, Builtin::AttributeCtor,
                  static_cast<uint32_t>(Family::JsonGenerationOptions)};
        return true;
    }
    const bool setter = request.name.substr(0, 4) == "set_";
    if ((!setter && request.name.substr(0, 4) != "get_") ||
        !(setter ? shape.take({0x20, 1, 1}) : shape.take({0x20, 0}))) return false;
    for (uint32_t i = 0; i < std::size(json_options); ++i) {
        const auto& member = json_options[i];
        if (member.name != request.name.substr(4)) continue;
        if (!take_member(request.module, shape, member.type) || !shape.end()) return false;
        const auto type = stack_type(member.type);
        if (setter) result = {{{}, {type}, true}, owner, request.token, Builtin::AttributeSet, i};
        else result = {{type, {}, true}, owner, request.token, Builtin::AttributeGet, i};
        return true;
    }
    return false;
}

constexpr uint32_t explicit_flag = 0x100;
constexpr uint32_t short_name = 0x200;

bool bind_record(const BindingRequest& request, Type owner, const Record& info, Call& result) {
    if (request.name == ".ctor") {
        for (const auto digit : info.arities) {
            const auto count = static_cast<uint8_t>(digit - '0');
            auto shape = request.shape;
            if (!shape.take({0x20, count, 1})) continue;
            std::vector<Type> arguments;
            for (uint8_t i = 0; i < count; ++i) {
                if (info.family == Family::JsonDerived && i == 1 && shape.take({0x0e})) {
                    arguments.push_back(text);
                    break;
                }
                if (info.family == Family::GeneratedRegex && i == 2 && count == 3 && shape.take({0x0e})) {
                    arguments.push_back(text);
                    break;
                }
                const auto type = info.members[i].type;
                if (!take_member(request.module, shape, type)) break;
                arguments.push_back(stack_type(type));
            }
            if (arguments.size() != count || !shape.end()) {
                auto alternate = request.shape;
                if (count != 1 || !alternate.take({0x20, 1, 1})) return false;
                if (info.family == Family::AssemblyFlags && alternate.end({9})) {
                    arguments = {integer};
                } else {
                    if (!info.alternate.code || !take_member(request.module, alternate, info.alternate) ||
                        !alternate.end()) return false;
                    arguments = {stack_type(info.alternate)};
                }
            }
            result = {{{}, std::move(arguments), true}, owner, request.token, Builtin::AttributeCtor,
                      static_cast<uint32_t>(info.family)};
            return true;
        }
        return false;
    }
    const bool setter = request.name.substr(0, 4) == "set_";
    if (request.name.substr(0, 3) == "Get" && request.shape.end({0x20, 0, 0x0e}) &&
        (info.family == Family::Display || info.family == Family::DisplayFormat)) {
        for (uint32_t i = 0; i < std::size(info.members); ++i) {
            const auto& member = info.members[i];
            if (member.type.code != 0x0e || member.name != request.name.substr(3)) continue;
            if (info.family == Family::DisplayFormat && member.name != "NullDisplayText") return false;
            result = {{text, {}, true}, owner, request.token, Builtin::AttributeGet,
                      member.name == "ShortName" ? short_name : i};
            return true;
        }
    }
    if (!setter && request.name.substr(0, 4) != "get_") return false;
    for (uint32_t i = 0; i < std::size(info.members); ++i) {
        const auto& member = info.members[i];
        if (member.access == Access::Tracked && request.name.substr(0, 6) == "get_Is") {
            const auto suffix = member.name.substr(member.name.substr(0, 2) == "Is" ? 2 : 0);
            if (request.name.substr(6, suffix.size()) == suffix &&
                request.name.substr(6 + suffix.size()) == "SetExplicitly" && request.shape.end({0x20, 0, 2})) {
                result = {{integer, {}, true}, owner, request.token, Builtin::AttributeGet, explicit_flag + i};
                return true;
            }
        }
        if (member.name.empty() || member.name != request.name.substr(4) || member.access == Access::Field)
            continue;
        auto shape = request.shape;
        if (setter) {
            if (!writable(member.access) || !shape.take({0x20, 1, 1})) return false;
        } else if (!shape.take({0x20, 0})) return false;
        if (!take_member(request.module, shape, member.type) || !shape.end()) return false;
        const auto type = stack_type(member.type);
        if (setter) result = {{{}, {type}, true}, owner, request.token, Builtin::AttributeSet, i};
        else result = {{type, {}, true}, owner, request.token, Builtin::AttributeGet, i};
        return true;
    }
    return false;
}

uint32_t normalized(MemberType type, uint32_t value) {
    if (type.code == 2) return value & 0xffu;
    if (type.code == 3) return value & 0xffffu;
    if (type.code == 6) return value & 0x8000u ? value | 0xffff0000u : value & 0xffffu;
    return value;
}

void validate_schema_name(StringPool* strings, uint32_t value) {
    if (!value) throw StorageError{6, "System.ArgumentNullException"};
    if (!strings) throw StorageError{3, "missing attribute string pool"};
    for (const auto unit : strings->text(value)) {
        if (!char_value(CharOp::IsWhiteSpace, unit)) return;
    }
    throw StorageError{6, "System.ArgumentException"};
}

void initialize_record(Family family, uint32_t* slots, size_t count, StringPool* strings) {
    switch (family) {
        case Family::Designer:
            if (count == 1) {
                if (!strings) throw StorageError{3, "missing attribute string pool"};
                slots[1] = strings->create(u"System.ComponentModel.Design.IDesigner, System, Version=4.0.0.0, "
                                            u"Culture=neutral, PublicKeyToken=b77a5c561934e089");
            }
            break;
        case Family::Editor:
            if (!count) {
                if (!strings) throw StorageError{3, "missing attribute string pool"};
                slots[0] = slots[1] = strings->create(u"");
            }
            break;
        case Family::TargetFramework:
        case Family::NeutralResourcesLanguage:
            if (!slots[0]) throw StorageError{6, "System.ArgumentNullException"};
            if (family == Family::NeutralResourcesLanguage && slots[1] > 1)
                throw StorageError{6, "System.ArgumentException"};
            break;
        case Family::SchemaColumn: case Family::SchemaTable:
        case Family::ForeignKey: case Family::InverseProperty:
            if (count) validate_schema_name(strings, slots[0]);
            break;
        case Family::DatabaseGenerated:
            if (slots[0] > 2) throw StorageError{6, "System.ArgumentOutOfRangeException"};
            break;
        case Family::ResourceConsumption:
            if (count == 1) slots[1] = slots[0];
            break;
        case Family::GeneratedComInterface:
            slots[0] = 3;
            break;
        case Family::XmlRoot: slots[3] = 1; break;
        case Family::XmlType: slots[3] = 1; break;
        case Family::SoapType: slots[2] = 1; break;
        case Family::OptionalField:
        case Family::JsonIgnore: slots[0] = 1; break;
        case Family::DataMember:
            slots[1] = 0xffffffffu;
            slots[3] = 1;
            break;
        case Family::JsonNumberHandling:
            if (slots[0] > 7) throw StorageError{6, "System.ArgumentOutOfRangeException"};
            break;
        case Family::JsonObjectCreationHandling:
            if (slots[0] > 1) throw StorageError{6, "System.ArgumentOutOfRangeException"};
            break;
        case Family::DebuggerBrowsable:
            if (slots[0] > 3) throw StorageError{6, "System.ArgumentOutOfRangeException"};
            break;
        case Family::AttributeUsage: slots[2] = 1; break;
        case Family::AssemblyFlags: slots[1] = slots[0]; break;
        case Family::Obfuscation:
            if (!strings) throw StorageError{3, "missing attribute string pool"};
            slots[0] = slots[1] = slots[3] = 1;
            slots[2] = strings->create(u"all");
            break;
        case Family::DataObjectField:
            if (count < 4) slots[3] = 0xffffffffu;
            break;
        case Family::Inheritance:
            if (!count) slots[0] = 3;
            break;
        case Family::DisplayFormat: slots[1] = slots[3] = 1; break;
        case Family::Compare:
            if (!slots[0]) throw StorageError{6, "System.ArgumentNullException"};
            slots[2] = 1;
            break;
        case Family::MarshalUsing:
            if (!strings) throw StorageError{3, "missing attribute string pool"};
            slots[2] = strings->create(u"");
            break;
        case Family::RegularExpression:
            slots[1] = 2000;
            break;
        default: break;
    }
}

bool enum_type(Shape shape, std::initializer_list<uint8_t> prefix, std::string_view name,
               std::string_view space = "System") {
    return shape.take(prefix) && shape.take({0x11}) && shape.runtime(name, space) && shape.end();
}

}  // namespace

#include "vm/typed/component_attributes.inc"

bool bind_attribute(const BindingRequest& request, Call& result) {
    if (request.instantiated || request.method_arity) return false;
    if ((request.parent & 7u) == 4) {
        const auto rid = request.parent >> 3;
        const auto& tables = request.module.tables;
        if (!rid || rid > tables.count(27)) return false;
        Shape type(request.module, tables.blob(tables.get(27, rid, 0)));
        if (!type.take({0x15, 0x12})) return false;
        auto names = type;
        auto collection = type;
        const auto bind_names = [&](FlagListOp op, Type output, std::vector<Type> args) {
            result = {{output, std::move(args), true}, {Kind::StringList}, request.token,
                      Builtin::StringList, static_cast<uint32_t>(op)};
            return true;
        };
        if (names.runtime("IList`1", "System.Collections.Generic") && names.end({1, 0x0e})) {
            if (request.name == "get_Item" && request.shape.end({0x20, 1, 0x13, 0, 8}))
                return bind_names(FlagListOp::Item, text, {integer});
            if (request.name == "set_Item" && request.shape.end({0x20, 2, 1, 8, 0x13, 0}))
                return bind_names(FlagListOp::SetItem, {}, {integer, text});
            if (request.name == "IndexOf" && request.shape.end({0x20, 1, 8, 0x13, 0}))
                return bind_names(FlagListOp::IndexOfString, integer, {text});
            if (request.name == "Insert" && request.shape.end({0x20, 2, 1, 8, 0x13, 0}))
                return bind_names(FlagListOp::InsertString, {}, {integer, text});
            if (request.name == "RemoveAt" && request.shape.end({0x20, 1, 1, 8}))
                return bind_names(FlagListOp::RemoveAtString, {}, {integer});
        }
        if (collection.runtime("ICollection`1", "System.Collections.Generic") && collection.end({1, 0x0e})) {
            if (request.name == "Add" && request.shape.end({0x20, 1, 1, 0x13, 0}))
                return bind_names(FlagListOp::AddString, {}, {{Kind::String}});
            if ((request.name == "Contains" || request.name == "Remove") && request.shape.end({0x20, 1, 2, 0x13, 0}))
                return bind_names(request.name == "Contains" ? FlagListOp::ContainsString : FlagListOp::RemoveString,
                                  integer, {{Kind::String}});
            if (request.name == "Clear" && request.shape.end({0x20, 0, 1}))
                return bind_names(FlagListOp::ClearStrings, {}, {});
            if (request.name == "CopyTo" && request.shape.end({0x20, 2, 1, 0x1d, 0x13, 0, 8}))
                return bind_names(FlagListOp::CopyStrings, {}, {{Kind::StringArray}, integer});
            if (request.name == "get_Count" && request.shape.end({0x20, 0, 8}))
                return bind_names(FlagListOp::Count, integer, {});
            if (request.name == "get_IsReadOnly" && request.shape.end({0x20, 0, 2}))
                return bind_names(FlagListOp::IsReadOnly, integer, {});
        }
        auto list = type;
        const auto bind = [&](FlagListOp op, Type output, std::vector<Type> args) {
            result = {{output, std::move(args), true}, {Kind::BooleanList}, request.token,
                      Builtin::BooleanList, static_cast<uint32_t>(op)};
            return true;
        };
        if (list.runtime("IList`1", "System.Collections.Generic") && list.end({1, 2})) {
            if (request.name == "get_Item" && request.shape.end({0x20, 1, 0x13, 0, 8}))
                return bind(FlagListOp::Item, integer, {integer});
            if (request.name == "set_Item" && request.shape.end({0x20, 2, 1, 8, 0x13, 0}))
                return bind(FlagListOp::SetItem, {}, {integer, integer});
        }
        if (type.runtime("ICollection`1", "System.Collections.Generic") && type.end({1, 2})) {
            if (request.name == "get_Count" && request.shape.end({0x20, 0, 8}))
                return bind(FlagListOp::Count, integer, {});
            if (request.name == "get_IsReadOnly" && request.shape.end({0x20, 0, 2}))
                return bind(FlagListOp::IsReadOnly, integer, {});
        }
        return false;
    }
    if ((request.parent & 7u) != 1 || (request.parent >> 3) > 0x00ffffffu) {
        return false;
    }
    const Type owner{Kind::Attribute, 0x01000000u | (request.parent >> 3)};
    if (request.runtime_owner("EventArgs") && request.name == ".ctor" && request.shape.end({0x20, 0, 1})) {
        result = {{{}, {}, true}, {Kind::Object, owner.token}, request.token, Builtin::EventArgsCtor};
        return true;
    }
    if (request.runtime_owner("MemberInfo", "System.Reflection")) {
        using properties::Id;
        const auto property = [&](Id id, Type type) {
            result = {{type, {}, true}, {Kind::ExceptionMethod}, request.token,
                      Builtin::TypeProperty, static_cast<uint32_t>(id)};
            return true;
        };
        if (request.name == "get_MetadataToken" && request.shape.end({0x20, 0, 8}))
            return property(Id::MetadataToken, integer);
        if (request.name == "get_IsCollectible" && request.shape.end({0x20, 0, 2}))
            return property(Id::IsCollectible, integer);
        if (request.name == "get_MemberType" &&
            enum_type(request.shape, {0x20, 0}, "MemberTypes", "System.Reflection"))
            return property(Id::MemberType, integer);
        auto shape = request.shape;
        if (shape.take({0x20, 0, 0x12}) && shape.runtime("Type") && shape.end()) {
            if (request.name == "get_DeclaringType") return property(Id::DeclaringType, type_object);
            if (request.name == "get_ReflectedType") return property(Id::ReflectedType, type_object);
        }
        return false;
    }
    const auto* descriptor = attribute_detail::lookup(request.module, owner.token);
    if (!descriptor) {
        return false;
    }
    const auto constructor = [&](std::initializer_list<Type> parameters) {
        result = {{{}, parameters, true}, owner, request.token, Builtin::AttributeCtor,
                  static_cast<uint32_t>(descriptor->family)};
        return true;
    };
    const auto getter = [&](Type type, Slot slot = Slot::First) {
        result = {{type, {}, true}, owner, request.token, Builtin::AttributeGet,
                  static_cast<uint32_t>(slot)};
        return true;
    };
    const auto setter = [&](Type type, Slot slot) {
        result = {{{}, {type}, true}, owner, request.token, Builtin::AttributeSet,
                  static_cast<uint32_t>(slot)};
        return true;
    };
    const auto name = request.name;
    const auto shape = request.shape;
    const bool ctor = name == ".ctor";
    const auto flag = [&](std::string_view read, std::string_view write, bool init_only = false) {
        if (name == read && shape.end({0x20, 0, 2})) return getter(integer, Slot::Second);
        if (name != write) return false;
        auto signature = shape;
        if (!signature.take({0x20, 1})) return false;
        if (init_only && !(signature.take({0x1f}) && signature.runtime("IsExternalInit", services))) return false;
        if (!signature.end({1, 2})) return false;
        return setter(integer, Slot::Second);
    };
    switch (descriptor->family) {
        case Family::JsonGenerationOptions:
            return bind_json_options(request, owner, result);
        case Family::Validation:
            if (name != "get_RequiresValidationContext" || !shape.end({0x20, 0, 2})) return false;
            result = {{integer, {}, true}, owner, request.token, Builtin::AttributeGet,
                      attribute_detail::validation_context};
            return true;
        case Family::Implementation:
            if (ctor && shape.end({0x20, 0, 1})) return constructor({});
            if (ctor && (shape.end({0x20, 1, 1, 6}) ||
                         enum_type(shape, {0x20, 1, 1}, "MethodImplOptions", services)))
                return constructor({integer});
            return name == "get_Value" && enum_type(shape, {0x20, 0}, "MethodImplOptions", services) &&
                   getter(integer);
        case Family::Relaxations:
            if (ctor && (shape.end({0x20, 1, 1, 8}) ||
                         enum_type(shape, {0x20, 1, 1}, "CompilationRelaxations", services)))
                return constructor({integer});
            return name == "get_CompilationRelaxations" && shape.end({0x20, 0, 8}) && getter(integer);
        case Family::FixedBuffer: {
            auto type = shape;
            if (ctor && type.take({0x20, 2, 1, 0x12}) && type.runtime("Type") && type.end({8}))
                return constructor({type_object, integer});
            if (name == "get_Length" && shape.end({0x20, 0, 8})) return getter(integer, Slot::Second);
            return name == "get_ElementType" && type.take({0x20, 0, 0x12}) &&
                   type.runtime("Type") && type.end() && getter(type_object);
        }
        case Family::FixedString:
        case Family::FixedArray:
            if (ctor && shape.end({0x20, 1, 1, 8})) return constructor({integer});
            if (descriptor->family == Family::FixedArray && ctor && shape.end({0x20, 2, 1, 8, 8}))
                return constructor({integer, integer});
            return name == "get_Length" && shape.end({0x20, 0, 8}) && getter(integer);
        case Family::Bindable:
        case Family::ListBindable: {
            constexpr MemberType direction{0x11, "BindingDirection", "System.ComponentModel",
                                           attribute_detail::assemblyTypeConverter};
            constexpr MemberType support{0x11, "BindableSupport", "System.ComponentModel",
                                         attribute_detail::assemblyTypeConverter};
            const bool list = descriptor->family == Family::ListBindable;
            auto sig = shape;
            if (!list && name == "get_Direction" && sig.take({0x20, 0}) &&
                take_member(request.module, sig, direction) && sig.end()) return getter(integer, Slot::Second);
            if (!ctor) return name == descriptor->getter && shape.end({0x20, 0, 2}) && getter(integer);
            const bool pair = !list && sig.take({0x20, 2, 1});
            if (!pair && !sig.take({0x20, 1, 1})) return false;
            const bool boolean = sig.take({2});
            if (!boolean && !take_member(request.module, sig, support)) return false;
            if ((pair && !take_member(request.module, sig, direction)) || !sig.end()) return false;
            if (pair) constructor({integer, integer});
            else constructor({integer});
            // An enum outside the declared range still uses the full Int32.
            if (!boolean) result.id = static_cast<uint32_t>(Family::SupportFlag);
            return true;
        }
        case Family::OptionalFlag:
        case Family::DefaultTrue:
            if (ctor && shape.end({0x20, 0, 1})) return constructor({});
            [[fallthrough]];
        case Family::AnalysisFlag:
            if (ctor && shape.end({0x20, 1, 1, 2})) return constructor({integer});
            return name == descriptor->getter && shape.end({0x20, 0, 2}) && getter(integer);
        case Family::MetadataType:
        case Family::TypeArgument: {
            auto type = shape;
            if (ctor && type.take({0x20, 1, 1, 0x12}) && type.runtime("Type") && type.end())
                return constructor({type_object});
            return name == descriptor->getter && type.take({0x20, 0, 0x12}) &&
                   type.runtime("Type") && type.end() && getter(type_object);
        }
        case Family::Integer:
        case Family::StringLength:
        case Family::MaxLength:
            if (descriptor->family == Family::MaxLength && ctor && shape.end({0x20, 0, 1}))
                return constructor({});
            if (ctor && shape.end({0x20, 1, 1, 8})) return constructor({integer});
            if (descriptor->family == Family::StringLength) {
                if (name == "set_MinimumLength" && shape.end({0x20, 1, 1, 8}))
                    return setter(integer, Slot::Second);
                if (name == "get_MinimumLength" && shape.end({0x20, 0, 8}))
                    return getter(integer, Slot::Second);
                return name == "get_MaximumLength" && shape.end({0x20, 0, 8}) && getter(integer);
            }
            return name == (descriptor->family == Family::MaxLength ? "get_Length" : descriptor->getter) &&
                   shape.end({0x20, 0, 8}) && getter(integer);
        case Family::PairInteger:
            if (ctor && shape.end({0x20, 2, 1, 8, 8})) return constructor({integer, integer});
            if (!shape.end({0x20, 0, 8})) return false;
            if (name == descriptor->getter) return getter(integer);
            return name == descriptor->second && getter(integer, Slot::Second);
        case Family::OptionalPair:
        case Family::Binding:
        case Family::OneOrTwo:
        case Family::PairText:
            if (ctor && shape.end({0x20, 0, 1}) &&
                (descriptor->family == Family::Binding || descriptor->family == Family::OptionalPair))
                return constructor({});
            if (ctor && shape.end({0x20, 1, 1, 0x0e}) &&
                (descriptor->family == Family::Binding || descriptor->family == Family::OneOrTwo))
                return constructor({text});
            if (ctor && shape.end({0x20, 2, 1, 0x0e, 0x0e})) return constructor({text, text});
            if (!shape.end({0x20, 0, 0x0e})) return false;
            if (name == descriptor->getter) return getter(text);
            return name == descriptor->second && getter(text, Slot::Second);
        case Family::Required:
            if (ctor && shape.end({0x20, 0, 1})) return constructor({});
            return flag("get_AllowEmptyStrings", "set_AllowEmptyStrings");
        case Family::Editable:
        case Family::Obfuscate:
            if (ctor && shape.end({0x20, 1, 1, 2})) return constructor({integer});
            if (descriptor->family == Family::Editable) {
                if (flag("get_AllowInitialValue", "set_AllowInitialValue")) return true;
                return name == "get_AllowEdit" && shape.end({0x20, 0, 2}) && getter(integer);
            }
            if (flag("get_StripAfterObfuscation", "set_StripAfterObfuscation")) return true;
            return name == "get_AssemblyIsPrivate" && shape.end({0x20, 0, 2}) && getter(integer);
        case Family::Obsolete:
            if (ctor && shape.end({0x20, 0, 1})) return constructor({});
            if (ctor && shape.end({0x20, 1, 1, 0x0e})) return constructor({text});
            if (ctor && shape.end({0x20, 2, 1, 0x0e, 2})) return constructor({text, integer});
            if (name == "get_IsError" && shape.end({0x20, 0, 2})) return getter(integer, Slot::Second);
            if (shape.end({0x20, 0, 0x0e})) {
                if (name == "get_Message") return getter(text);
                if (name == "get_DiagnosticId") return getter(text, Slot::Third);
                if (name == "get_UrlFormat") return getter(text, Slot::Fourth);
            }
            if (!shape.end({0x20, 1, 1, 0x0e})) return false;
            if (name == "set_DiagnosticId") return setter(text, Slot::Third);
            return name == "set_UrlFormat" && setter(text, Slot::Fourth);
        case Family::Category:
            if (name.substr(0, 4) == "get_" && name != descriptor->getter)
                return bind_shared(shape, owner, request.token, *descriptor, name.substr(4), true, result);
            [[fallthrough]];
        case Family::ComponentLabel:
        case Family::Converter:
        case Family::HelpKeyword:
        case Family::OptionalText:
            if (ctor && shape.end({0x20, 0, 1})) return constructor({});
            [[fallthrough]];
        case Family::Toolbox:
            if (descriptor->family == Family::Toolbox && ctor && shape.end({0x20, 1, 1, 2}))
                return constructor({integer});
            [[fallthrough]];
        case Family::RequiredText:
        case Family::Text:
            if (ctor && shape.end({0x20, 1, 1, 0x0e})) return constructor({text});
            return name == descriptor->getter && shape.end({0x20, 0, 0x0e}) && getter(text);
        case Family::Metadata:
            if (ctor && shape.end({0x20, 2, 1, 0x0e, 0x0e})) return constructor({text, text});
            if (!shape.end({0x20, 0, 0x0e})) return false;
            return (name == "get_Key" && getter(text)) || (name == "get_Value" && getter(text, Slot::Second));
        case Family::Dynamic: {
            if (ctor && shape.end({0x20, 0, 1})) return constructor({});
            if (ctor && shape.end({0x20, 1, 1, 0x1d, 2})) return constructor({{Kind::BooleanArray}});
            auto flags = shape;
            return name == "get_TransformFlags" && flags.take({0x20, 0, 0x15, 0x12}) &&
                   flags.runtime("IList`1", "System.Collections.Generic") && flags.end({1, 2}) &&
                   getter({Kind::BooleanList});
        }
        case Family::Marker:
            return ctor && shape.end({0x20, 0, 1}) && constructor({});
        case Family::HandlerArgument:
            if (ctor && shape.end({0x20, 1, 1, 0x0e})) return constructor({text});
            if (ctor && shape.end({0x20, 1, 1, 0x1d, 0x0e})) return constructor({{Kind::StringArray}});
            return name == "get_Arguments" && shape.end({0x20, 0, 0x1d, 0x0e}) && getter({Kind::StringArray});
        case Family::TupleNames: {
            if (ctor && shape.end({0x20, 1, 1, 0x1d, 0x0e})) return constructor({{Kind::StringArray}});
            auto names = shape;
            return name == "get_TransformNames" && names.take({0x20, 0, 0x15, 0x12}) &&
                   names.runtime("IList`1", "System.Collections.Generic") && names.end({1, 0x0e}) &&
                   getter({Kind::StringList});
        }
        case Family::DecimalConstant: {
            if (ctor && (shape.end({0x20, 5, 1, 5, 5, 8, 8, 8}) ||
                         shape.end({0x20, 5, 1, 5, 5, 9, 9, 9})))
                return constructor({integer, integer, integer, integer, integer});
            auto number = shape;
            return name == "get_Value" && number.take({0x20, 0, 0x11}) &&
                   number.runtime("Decimal") && number.end() && getter({Kind::Decimal});
        }
        case Family::DateConstant:
            if (ctor && shape.end({0x20, 1, 1, 0x0a})) return constructor({{Kind::I64}});
            [[fallthrough]];
        case Family::CustomConstant:
            if (ctor && descriptor->family == Family::CustomConstant && shape.end({0x20, 0, 1})) {
                result = {{{}, {}, true}, {Kind::Object, owner.token}, request.token, Builtin::CustomConstantCtor};
                return true;
            }
            if (name == "get_Value" && shape.end({0x20, 0, 0x1c})) {
                result = {{{Kind::Object}, {}, true}, owner, request.token, Builtin::CustomConstantValue};
                return true;
            }
            return false;
        case Family::Compatibility:
            if (ctor && shape.end({0x20, 0, 1})) return constructor({});
            return flag("get_WrapNonExceptionThrows", "set_WrapNonExceptionThrows");
        case Family::Nullable:
            if (ctor && shape.end({0x20, 1, 1, 0x1d, 5})) return constructor({{Kind::ByteArray}});
            return ctor && shape.end({0x20, 1, 1, 5}) && constructor({integer});
        case Family::Context:
            return ctor && shape.end({0x20, 1, 1, 5}) && constructor({integer});
        case Family::PublicOnly:
            return ctor && shape.end({0x20, 1, 1, 2}) && constructor({integer});
        case Family::Priority:
        case Family::Safety:
        case Family::InlineArray:
            if (ctor && shape.end({0x20, 1, 1, 0x08})) {
                return constructor({integer});
            }
            if (!shape.end({0x20, 0, 0x08})) return false;
            return name == (descriptor->family == Family::Priority ? "get_Priority" :
                            descriptor->family == Family::Safety ? "get_Version" : "get_Length") &&
                   getter(integer);
        case Family::Loader:
            if (ctor && (shape.end({0x20, 1, 1, 5}) ||
                         enum_type(shape, {0x20, 1, 1}, "LoaderOptimization"))) {
                return constructor({integer});
            }
            return name == "get_Value" && enum_type(shape, {0x20, 0}, "LoaderOptimization") &&
                   getter(integer);
        case Family::DefaultDependency:
            if (ctor && enum_type(shape, {0x20, 1, 1}, "LoadHint", services)) {
                return constructor({integer});
            }
            return name == "get_LoadHint" && enum_type(shape, {0x20, 0}, "LoadHint", services) &&
                   getter(integer);
        case Family::Dependency:
            if (ctor && enum_type(shape, {0x20, 2, 1, 0x0e}, "LoadHint", services)) {
                return constructor({text, integer});
            }
            if (name == "get_DependentAssembly" && shape.end({0x20, 0, 0x0e})) {
                return getter(text);
            }
            return name == "get_LoadHint" && enum_type(shape, {0x20, 0}, "LoadHint", services) &&
                   getter(integer, Slot::Second);
        case Family::Reference:
            if (ctor && shape.end({0x20, 0, 1})) {
                return constructor({});
            }
            if (ctor && shape.end({0x20, 1, 1, 0x0e})) {
                return constructor({text});
            }
            return name == "get_Description" && shape.end({0x20, 0, 0x0e}) && getter(text);
        case Family::Builder: {
            auto type = shape;
            if (ctor && type.take({0x20, 2, 1, 0x12}) && type.runtime("Type") && type.end({0x0e})) {
                return constructor({type_object, text});
            }
            if (name == "get_MethodName" && shape.end({0x20, 0, 0x0e})) return getter(text, Slot::Second);
            return name == "get_BuilderType" && type.take({0x20, 0, 0x12}) &&
                   type.runtime("Type") && type.end() && getter(type_object);
        }
        case Family::Iterator:
        case Family::State:
        case Family::ForwardedTo: {
            auto type = shape;
            if (ctor && type.take({0x20, 1, 1, 0x12}) && type.runtime("Type") && type.end()) {
                return constructor({type_object});
            }
            if (descriptor->family == Family::Iterator) return false;
            return name == (descriptor->family == Family::State ? "get_StateMachineType" : "get_Destination") &&
                   type.take({0x20, 0, 0x12}) &&
                   type.runtime("Type") && type.end() && getter(type_object);
        }
        case Family::IndexerName:
        case Family::Property:
        case Family::Caller:
        case Family::ExtensionMarker:
        case Family::Feature:
        case Family::Friend: {
            if (ctor && shape.end({0x20, 1, 1, 0x0e})) return constructor({text});
            const auto family = descriptor->family;
            if (family == Family::IndexerName) return false;
            if (family == Family::Feature && flag("get_IsOptional", "set_IsOptional", true)) return true;
            if (family == Family::Friend && flag("get_AllInternalsVisible", "set_AllInternalsVisible")) return true;
            if (!shape.end({0x20, 0, 0x0e})) return false;
            const auto property = family == Family::Property ? "get_PropertyName" :
                                  family == Family::Caller ? "get_ParameterName" :
                                  family == Family::ExtensionMarker ? "get_Name" :
                                  family == Family::Friend ? "get_AssemblyName" : "get_FeatureName";
            return name == property && getter(text);
        }
        case Family::InitializationEvent:
        case Family::DefaultEvent:
        case Family::ForwardedFrom: {
            if (ctor && shape.end({0x20, 1, 1, 0x0e})) {
                return constructor({text});
            }
            if (descriptor->family == Family::DefaultEvent) {
                if (name == "Equals" && shape.end({0x20, 1, 2, 0x1c})) {
                    result = {{integer, {{Kind::Object}}, true}, owner, request.token, Builtin::AttributeEquals};
                    return true;
                }
                if (name == "GetHashCode" && shape.end({0x20, 0, 8})) {
                    result = {{integer, {}, true}, owner, request.token, Builtin::AttributeHash};
                    return true;
                }
            }
            const auto property = descriptor->family == Family::InitializationEvent ? "get_EventName" :
                                  descriptor->family == Family::DefaultEvent ? "get_Name" :
                                  "get_AssemblyFullName";
            return name == property && shape.end({0x20, 0, 0x0e}) && getter(text);
        }
        default:
            if (const auto* info = record(descriptor->family)) return bind_record(request, owner, *info, result);
            return false;
    }
}

bool bind_attribute_field(const Module& module, uint32_t token, Call& result) {
    const auto& tables = module.tables;
    const auto row = token & 0xffffffu;
    if ((token >> 24) != 10 || !row || row > tables.count(10)) return false;
    const auto parent = tables.get(10, row, 0);
    if ((parent & 7) != 1 || (parent >> 3) > 0xffffffu) return false;
    const Type owner{Kind::Attribute, 0x01000000u | (parent >> 3)};
    const auto* attr = attribute_detail::lookup(module, owner.token);
    const auto name = tables.string(tables.get(10, row, 1));
    const Shape shape(module, tables.blob(tables.get(10, row, 2)));
    const bool event = name == "Empty" && runtime_type(module, parent >> 3, "EventArgs");
    if (event || (attr && attr->family == Family::DefaultEvent && name == "Default")) {
        auto sig = shape;
        uint32_t field_type = 0;
        if (!sig.take({6, 0x12}) || !sig.type_ref(field_type) || field_type != owner.token || !sig.end()) return false;
        const Type type = event ? Type{Kind::Object, owner.token} : owner;
        result = {{type, {}, false}, type, token, Builtin::AttributeStatic};
        return true;
    }
    if (!attr) return false;
    if (bind_shared(shape, owner, token, *attr, name, false, result)) return true;
    if (const auto* info = record(attr->family)) {
        for (uint32_t i = 0; i < std::size(info->members); ++i) {
            const auto& member = info->members[i];
            if (member.access != Access::Field || member.name != name) continue;
            auto field = shape;
            if (!field.take({6}) || !take_member(module, field, member.type) || !field.end()) return false;
            result = {{stack_type(member.type), {}, true}, owner, token, Builtin::AttributeField, i};
            return true;
        }
        return false;
    }
    if (attr->family == Family::Implementation && name == "MethodCodeType" &&
        enum_type(shape, {6}, "MethodCodeType", services)) {
        result = {{integer, {}, true}, owner, token, Builtin::AttributeField, static_cast<uint32_t>(Slot::Second)};
        return true;
    }
    Type field = integer;
    if (attr->family == Family::Nullable && name == "NullableFlags" && shape.end({6, 0x1d, 5})) {
        field = {Kind::ByteArray};
    } else if (!(attr->family == Family::Context && name == "Flag" && shape.end({6, 5})) &&
               !(attr->family == Family::PublicOnly && name == "IncludesInternals" && shape.end({6, 2}))) {
        return false;
    }
    result = {{field, {}, true}, owner, token, Builtin::AttributeField, static_cast<uint32_t>(Slot::First)};
    return true;
}

bool writable_attribute_field(const Module& module, const Call& field) {
    const auto* info = attribute_detail::lookup(module, field.owner.token);
    if (info && field.builtin == Builtin::AttributeField) {
        if (const auto* layout = record(info->family))
            return field.id < std::size(layout->members) && layout->members[field.id].access == Access::Field;
    }
    return field.builtin == Builtin::AttributeField && info && info->family == Family::Implementation &&
           field.id == static_cast<uint32_t>(Slot::Second);
}

uint32_t Attributes::create(const Call& call, uint32_t first, uint32_t second, StringPool* strings,
                            Bytes* bytes, uint32_t third, uint32_t fourth) {
    if (call.builtin != Builtin::AttributeCtor || call.owner.kind != Kind::Attribute ||
        call.id >= static_cast<uint32_t>(Family::Count)) {
        throw StorageError{3, "invalid attribute constructor"};
    }
    const auto family = static_cast<Family>(call.id);
    if (family == Family::HandlerArgument && call.signature.parameters.at(0) == text) {
        if (!strings) throw StorageError{3, "missing attribute string array pool"};
        const auto id = strings->new_array(1);
        strings->set_element(id, 0, first);
        first = id;
    } else if (family == Family::Nullable && call.signature.parameters.at(0) == integer) {
        if (!bytes) throw StorageError{3, "missing attribute byte array pool"};
        const auto id = bytes->create(1);
        bytes->write(id, 0, static_cast<uint8_t>(first));
        first = id;
    } else if (family == Family::Dynamic) {
        if (call.signature.parameters.empty()) {
            if (!bytes) throw StorageError{3, "missing transform flag array pool"};
            first = bytes->create(1);
            bytes->write(first, 0, 1);
        } else if (!first) {
            throw StorageError{6, "System.ArgumentNullException"};
        }
    } else if (family == Family::DateConstant) {
        if (((static_cast<uint64_t>(second) << 32) | first) > 3155378975999999999ull)
            throw StorageError{6, "System.ArgumentOutOfRangeException"};
    } else if ((family == Family::TupleNames || family == Family::RequiredText) && !first) {
        throw StorageError{6, "System.ArgumentNullException"};
    } else if (family == Family::Loader || family == Family::Context || family == Family::PublicOnly ||
               family == Family::AnalysisFlag || family == Family::OptionalFlag ||
               family == Family::DefaultTrue || family == Family::Editable || family == Family::Obfuscate) {
        // These constructors store a single byte.
        first &= 0xffu;
    } else if (family == Family::ForwardedFrom) {
        if (!first) {
            throw StorageError{6, "System.ArgumentNullException"};
        }
        if (!strings) {
            throw StorageError{3, "missing attribute string pool"};
        }
        if (strings->text(first).empty()) {
            throw StorageError{6, "System.ArgumentException"};
        }
    }
    const size_t extra_options = family == Family::JsonGenerationOptions ? std::size(json_options) : 0;
    if ((instances_.size() + 1) * sizeof(Instance) +
            (json_options_.size() + extra_options) * sizeof(uint32_t) > 16u * 1024 * 1024) {
        throw StorageError{7, "attribute storage limit"};
    }
    if (family == Family::Obsolete) second &= 0xffu;
    if (family == Family::SupportFlag) first = first != 0;
    if (family == Family::Bindable || family == Family::ListBindable) first &= 0xffu;
    if (family == Family::FixedString && (!first || first > 32767u))
        throw StorageError{6, "System.ArgumentException"};
    if (family == Family::FixedArray &&
        (first > 0x7fffffffu || (call.signature.parameters.size() == 2 && second > 0x7fffffffu)))
        throw StorageError{6, "System.ArgumentException"};
    const auto value = family == Family::Dynamic || !call.signature.parameters.empty() ? first :
                       family == Family::DefaultTrue ? 1u : family == Family::MaxLength ? 0xffffffffu : 0u;
    const auto extra = family == Family::Friend || family == Family::Obfuscate ? 1u :
                       family == Family::Editable ? value :
                       family == Family::DateConstant || call.signature.parameters.size() >= 2 ? second : 0u;
    Instance entry{call.owner.token, family, {value, extra}};
    if (family == Family::Category || family == Family::Toolbox ||
        family == Family::ComponentLabel || family == Family::Converter) {
        if (!strings) throw StorageError{3, "missing attribute string pool"};
        if (family == Family::Category)
            entry.slots[0] = category_name(*strings, first, call.signature.parameters.empty());
        else if (family == Family::Toolbox && call.signature.parameters.at(0) == integer)
            entry.slots[0] = strings->create(first ? toolbox_item : u"");
        else if (call.signature.parameters.empty())
            entry.slots[0] = strings->create(u"");
    }
    if (family == Family::JsonGenerationOptions) {
        if (value > 1) throw StorageError{6, "System.ArgumentOutOfRangeException"};
        const auto offset = json_options_.size();
        json_options_.resize(offset + extra_options);
        entry.slots[0] = static_cast<uint32_t>(offset);
        if (value == 1) {
            json_options_[offset] = 1;     // PropertyNameCaseInsensitive
            json_options_[offset + 1] = 1; // CamelCase
            json_options_[offset + 2] = 1; // AllowReadingFromString
        }
    }
    if (const auto* layout = record(family)) {
        const uint32_t values[] = {first, second, third, fourth};
        const auto count = call.signature.parameters.size();
        if (count > std::size(values)) throw StorageError{3, "invalid attribute arity"};
        for (size_t i = 0; i < count; ++i)
            entry.slots[i] = normalized(layout->members[i].type, values[i]);
        if (family == Family::KnownType && call.signature.parameters.at(0) == text)
            std::swap(entry.slots[0], entry.slots[1]);
        if (family == Family::GeneratedRegex) {
            const bool culture_only = count == 3 && call.signature.parameters[2] == text;
            if (culture_only) entry.slots[3] = entry.slots[2];
            if (count < 3 || culture_only) entry.slots[2] = 0xffffffffu;
            if (count < 4 && !culture_only) {
                if (!strings) throw StorageError{3, "missing attribute string pool"};
                entry.slots[3] = strings->create(u"");
            }
        }
        // XmlElement, XmlAttribute and XmlArrayItem take either a name or
        // a type in their single-argument overloads, and (name, type) together.
        if (count == 1 && layout->alternate.code == 0x12 && call.signature.parameters[0] == type_object)
            std::swap(entry.slots[0], entry.slots[1]);
        for (size_t i = 0; i < std::size(layout->members); ++i) {
            const auto access = layout->members[i].access;
            if (access == Access::Order) entry.slots[i] = 0xffffffffu;
            if (access == Access::EmptyText && !empty_text_) {
                if (!strings) throw StorageError{3, "missing attribute string pool"};
                empty_text_ = strings->create(u"");
            }
        }
        initialize_record(family, entry.slots, count, strings);
    }
    instances_.push_back(entry);
    return static_cast<uint32_t>(instances_.size());
}

uint64_t Attributes::date_ticks(uint32_t handle) const {
    if (!handle) throw StorageError{6, "System.NullReferenceException"};
    if (handle > instances_.size() || instances_[handle - 1].family != Family::DateConstant)
        throw StorageError{5, "unsupported constant attribute receiver"};
    const auto& item = instances_[handle - 1];
    return (static_cast<uint64_t>(item.slots[1]) << 32) | item.slots[0];
}

uint32_t Storage::event_args(const Module& module, uint32_t type_ref) {
    if ((type_ref >> 24) != 1 || !runtime_type(module, type_ref & 0xffffffu, "EventArgs")) {
        throw StorageError{3, "invalid EventArgs type"};
    }
    const auto id = object(0);
    objects_.at(id) = type_ref;
    return id;
}

uint32_t Attributes::default_event(const Call& call) {
    if (!default_event_) {
        Call ctor{{{}, {text}, true}, call.owner, call.method, Builtin::AttributeCtor,
                  static_cast<uint32_t>(Family::DefaultEvent)};
        default_event_ = create(ctor, 0, 0);
    }
    return default_event_;
}

bool Attributes::event_equal(uint32_t left, uint32_t right, const StringPool& strings) const {
    const auto& a = instances_.at(left - 1);
    const auto& b = instances_.at(right - 1);
    return a.family == Family::DefaultEvent && b.family == Family::DefaultEvent && strings.equal(a.slots[0], b.slots[0]);
}

uint32_t Attributes::event_hash(uint32_t handle, const StringPool& strings) const {
    const auto& item = instances_.at(handle - 1);
    if (item.family != Family::DefaultEvent) throw StorageError{5, "unsupported attribute hash"};
    // Attribute hashes its first non-null field, falling back to the type for a null name.
    if (!item.slots[0]) return ordinal_string_hash(u"System.ComponentModel.DefaultEventAttribute", false);
    return ordinal_string_hash(strings.text(item.slots[0]), false);
}

uint32_t Attributes::get(const Call& call, uint32_t handle) const {
    if (!handle) {
        throw StorageError{6, "System.NullReferenceException"};
    }
    if ((call.builtin != Builtin::AttributeGet && call.builtin != Builtin::AttributeField) ||
        call.owner.kind != Kind::Attribute ||
        handle > instances_.size()) {
        throw StorageError{3, "invalid attribute access"};
    }
    const auto& entry = instances_[handle - 1];
    if (call.builtin == Builtin::AttributeGet && call.id == attribute_detail::validation_context &&
        attribute_detail::validation_receiver(entry.family)) return entry.family == Family::Compare;
    if (entry.family == Family::JsonGenerationOptions) {
        if (call.builtin != Builtin::AttributeGet || entry.owner != call.owner.token ||
            call.id >= std::size(json_options)) throw StorageError{3, "invalid JSON option getter"};
        return json_options_.at(entry.slots[0] + call.id);
    }
    if (call.builtin == Builtin::AttributeGet && entry.owner == call.owner.token && call.id >= explicit_flag) {
        if (entry.family == Family::Display && call.id == short_name)
            return entry.slots[4] ? entry.slots[4] : entry.slots[2];
        const auto index = call.id - explicit_flag;
        const auto* layout = record(entry.family);
        if (layout && index < std::size(layout->members) && layout->members[index].access == Access::Tracked)
            return (entry.assigned >> index) & 1u;
    }
    if (entry.owner != call.owner.token || call.id >= std::size(entry.slots)) {
        throw StorageError{3, "attribute receiver type mismatch"};
    }
    if (const auto* layout = record(entry.family)) {
        if (layout->members[call.id].name.empty()) throw StorageError{3, "invalid attribute slot"};
        if (layout->members[call.id].access == Access::EmptyText && !entry.slots[call.id]) return empty_text_;
        if (entry.family == Family::Display && call.id >= 5 && !(entry.assigned & (1u << call.id)))
            throw StorageError{6, "System.InvalidOperationException"};
        return entry.slots[call.id];
    }
    if (call.id > static_cast<uint32_t>(Slot::Fourth)) throw StorageError{3, "invalid attribute slot"};
    if (entry.family == Family::FixedArray) {
        // Bounds are inclusive. The constructor accepts large bounds and
        // checked arithmetic fails only when Length is requested.
        const auto length = (uint64_t{1} + entry.slots[0]) * (uint64_t{1} + entry.slots[1]);
        if (length > 0x7fffffffu) throw StorageError{6, "System.OverflowException"};
        return static_cast<uint32_t>(length);
    }
    if (entry.family == Family::MetadataType && !entry.slots[0])
        throw StorageError{6, "System.InvalidOperationException"};
    if (call.id == static_cast<uint32_t>(Slot::First)) return entry.slots[0];
    if (call.id == static_cast<uint32_t>(Slot::Second)) return entry.slots[1];
    if (entry.family != Family::Obsolete) throw StorageError{3, "invalid attribute slot"};
    return call.id == static_cast<uint32_t>(Slot::Third) ? entry.slots[2] : entry.slots[3];
}

void Attributes::set(const Call& call, uint32_t handle, uint32_t value, StringPool* strings) {
    if (!handle) throw StorageError{6, "System.NullReferenceException"};
    if (call.owner.kind != Kind::Attribute ||
        handle > instances_.size() || instances_[handle - 1].owner != call.owner.token) {
        throw StorageError{3, "invalid attribute setter"};
    }
    auto& item = instances_[handle - 1];
    if (item.family == Family::JsonGenerationOptions) {
        if (call.builtin != Builtin::AttributeSet || call.id >= std::size(json_options))
            throw StorageError{3, "invalid JSON option setter"};
        json_options_.at(item.slots[0] + call.id) = normalized(json_options[call.id].type, value);
        return;
    }
    if (const auto* layout = record(item.family)) {
        if (call.id >= std::size(layout->members)) throw StorageError{3, "invalid attribute slot"};
        const auto& member = layout->members[call.id];
        if (!((call.builtin == Builtin::AttributeSet && writable(member.access)) ||
              (call.builtin == Builtin::AttributeField && member.access == Access::Field)))
            throw StorageError{3, "invalid attribute setter"};
        if ((item.family == Family::SchemaColumn || item.family == Family::SchemaTable) && call.id == 1)
            validate_schema_name(strings, value);
        if (item.family == Family::SchemaColumn && call.id == 2 && value > 0x7fffffffu)
            throw StorageError{6, "System.ArgumentOutOfRangeException"};
        // The initial order is -1, but explicit negative assignments fail.
        if (member.access == Access::Order && value > 0x7fffffffu)
            throw StorageError{6, "System.ArgumentException"};
        if (item.family == Family::DataMember && call.id == 1 && value > 0x7fffffffu)
            throw StorageError{6, "System.Runtime.Serialization.InvalidDataContractException"};
        if (item.family == Family::OptionalField && (value == 0 || value > 0x7fffffffu))
            throw StorageError{6, "System.ArgumentException"};
        item.slots[call.id] = normalized(member.type, value);
        item.assigned |= 1u << call.id;
        return;
    }
    if (call.builtin == Builtin::AttributeSet && item.family == Family::Obsolete) {
        if (call.id == static_cast<uint32_t>(Slot::Third)) item.slots[2] = value;
        else if (call.id == static_cast<uint32_t>(Slot::Fourth)) item.slots[3] = value;
        else throw StorageError{3, "invalid attribute text setter"};
        return;
    }
    if (call.id != static_cast<uint32_t>(Slot::Second)) throw StorageError{3, "invalid attribute setter"};
    if (call.builtin == Builtin::AttributeField && item.family == Family::Implementation) {
        item.slots[1] = value;
    } else if (call.builtin == Builtin::AttributeSet) {
        item.slots[1] = item.family == Family::StringLength ? value : value & 0xffu;
    } else {
        throw StorageError{3, "invalid attribute field store"};
    }
}

}  // namespace novaclr::vm::typed
