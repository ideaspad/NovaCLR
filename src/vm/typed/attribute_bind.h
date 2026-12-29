#ifndef NOVACLR_VM_TYPED_ATTRIBUTE_BIND_H
#define NOVACLR_VM_TYPED_ATTRIBUTE_BIND_H

#include "metadata/assembly_refs.h"
#include "vm/typed/bind_extension.h"

namespace novaclr::vm::typed {

class StringPool;
class Bytes;

namespace attribute_detail {

enum class Family {
    Marker, Loader, DefaultDependency, Dependency, Reference, ForwardedFrom, ForwardedTo,
    InlineArray, InitializationEvent, DefaultEvent, Dynamic, HandlerArgument,
    Property, Caller, ExtensionMarker, IndexerName, Feature, Friend, Compatibility,
    Priority, Safety, Builder, State, Iterator, Nullable, Context, PublicOnly, TupleNames, DecimalConstant, DateConstant, CustomConstant,
    Implementation, Relaxations, FixedBuffer, AnalysisFlag, Text, RequiredText, Metadata,
    OptionalFlag, DefaultTrue, TypeArgument, MetadataType, Integer, StringLength, MaxLength, PairInteger,
    OptionalPair, Binding, OneOrTwo, PairText, Required, Editable, Obfuscate, Obsolete, OptionalText,
    AttributeUsage, AssemblyAlgorithmId, AssemblyFlags, Obfuscation, UnsafeAccessor,
    StructLayout, BestFitMapping, ClassInterface, ComCompatibleVersion, ComEventInterface,
    DefaultCharSet, DefaultDllImportSearchPaths, DllImport, InterfaceType, LibraryImport,
    ManagedToNativeComInteropStub, MarshalAs, MarshalUsing, TypeLibFunc, TypeLibType,
    TypeLibVar, UnmanagedFunctionPointer, ComClass, DataObjectField, DataObjectMethod,
    LookupBindingProperties, DesignerSerializationVisibility, RefreshProperties, Inheritance, EditorBrowsable,
    DesignerSerializer, RootDesignerSerializer, Association, Display, DisplayColumn,
    DisplayFormat, Compare, CustomValidation, EnumDataType, RegularExpression,
    ReliabilityContract, MyGroupCollection, Validation,
    DataContract, CollectionDataContract, DataMember, EnumMember, ContractNamespace, KnownType,
    OptionalField, JsonIgnore, JsonPolymorphic, JsonNumberHandling, JsonObjectCreationHandling,
    JsonUnmappedMemberHandling, DebuggerBrowsable, ExcludeFromCodeCoverage, Experimental,
    DynamicallyAccessedMembers, RequiresAssemblyFiles, RequiresPreviewFeatures,
    RequiresDynamicCode, RequiresUnreferencedCode, SuppressMessage, UnconditionalSuppressMessage,
    EventData, EventSource,
    XmlAnyElement, XmlElement, XmlAttribute, XmlEnum, XmlRoot, XmlSchemaProvider, XmlText,
    SoapAttribute, SoapElement, SoapEnum, SoapInclude, SoapType, XmlArray, XmlArrayItem,
    XmlChoiceIdentifier, XmlInclude, XmlSerializerAssembly, XmlSerializerVersion, XmlType,
    ComponentGuarantees, ResourceConsumption, ResourceExposure, TargetFramework,
    NeutralResourcesLanguage, CustomMarshaller, GeneratedComInterface, GeneratedRegex,
    JsonSerializable, DatabaseGenerated, SecurityCritical, SecurityRules,
    AllowPartiallyTrustedCallers,
    JsonGenerationOptions, SchemaTable, SchemaColumn, ForeignKey, InverseProperty, JsonDerived,
    Bindable, ListBindable, SupportFlag, FixedArray, FixedString,
    ComponentLabel, Category, Designer, Editor, Provider, Converter, HelpKeyword, Toolbox, ToolboxFilter,
    Count
};

struct Descriptor {
    std::string_view name;
    std::string_view space;
    Family family;
    std::string_view assembly = {}; // Empty selects the System.Runtime facade.
    std::string_view getter = {};
    std::string_view second = {};
};

inline constexpr std::string_view services = "System.Runtime.CompilerServices";
inline constexpr std::string_view analysis = "System.Diagnostics.CodeAnalysis";
inline constexpr std::string_view reflection = "System.Reflection";
inline constexpr std::string_view assemblyInteropServices =
    "System.Runtime.InteropServices, Version=10.0.0.0, Culture=neutral, PublicKeyToken=b03f5f7f11d50a3a, Flags=0";
inline constexpr std::string_view assemblyVisualC =
    "System.Runtime.CompilerServices.VisualC, Version=10.0.0.0, Culture=neutral, PublicKeyToken=b03f5f7f11d50a3a, Flags=0";
inline constexpr std::string_view assemblyLoader =
    "System.Runtime.Loader, Version=10.0.0.0, Culture=neutral, PublicKeyToken=b03f5f7f11d50a3a, Flags=0";
inline constexpr std::string_view assemblyAnnotations =
    "System.ComponentModel.Annotations, Version=10.0.0.0, Culture=neutral, PublicKeyToken=b03f5f7f11d50a3a, Flags=0";
inline constexpr std::string_view assemblyCore =
    "Microsoft.VisualBasic.Core, Version=15.0.0.0, Culture=neutral, PublicKeyToken=b03f5f7f11d50a3a, Flags=0";
inline constexpr std::string_view assemblyTypeConverter =
    "System.ComponentModel.TypeConverter, Version=10.0.0.0, Culture=neutral, PublicKeyToken=b03f5f7f11d50a3a, Flags=0";
inline constexpr std::string_view assemblyObjectModel =
    "System.ObjectModel, Version=10.0.0.0, Culture=neutral, PublicKeyToken=b03f5f7f11d50a3a, Flags=0";
inline constexpr std::string_view assemblyPrimitives =
    "System.ComponentModel.Primitives, Version=10.0.0.0, Culture=neutral, PublicKeyToken=b03f5f7f11d50a3a, Flags=0";
inline constexpr std::string_view assemblySerialization =
    "System.Runtime.Serialization.Primitives, Version=10.0.0.0, Culture=neutral, PublicKeyToken=b03f5f7f11d50a3a, Flags=0";
inline constexpr std::string_view assemblyJson =
    "System.Text.Json, Version=10.0.0.0, Culture=neutral, PublicKeyToken=cc7b13ffcd2ddd51, Flags=0";
inline constexpr std::string_view assemblyContracts =
    "System.Diagnostics.Contracts, Version=10.0.0.0, Culture=neutral, PublicKeyToken=b03f5f7f11d50a3a, Flags=0";
inline constexpr std::string_view assemblyTracing =
    "System.Diagnostics.Tracing, Version=10.0.0.0, Culture=neutral, PublicKeyToken=b03f5f7f11d50a3a, Flags=0";
inline constexpr std::string_view assemblyXmlReader =
    "System.Xml.ReaderWriter, Version=10.0.0.0, Culture=neutral, PublicKeyToken=b03f5f7f11d50a3a, Flags=0";
inline constexpr std::string_view assemblyXmlSerializer =
    "System.Xml.XmlSerializer, Version=10.0.0.0, Culture=neutral, PublicKeyToken=b03f5f7f11d50a3a, Flags=0";
inline constexpr std::string_view assemblyRegex =
    "System.Text.RegularExpressions, Version=10.0.0.0, Culture=neutral, PublicKeyToken=b03f5f7f11d50a3a, Flags=0";
inline constexpr std::string_view assemblyDataCommon =
    "System.Data.Common, Version=10.0.0.0, Culture=neutral, PublicKeyToken=b03f5f7f11d50a3a, Flags=0";
inline constexpr Descriptor supported[] = {
    {"AsyncStateMachineAttribute", services, Family::Iterator},
    {"AsyncIteratorStateMachineAttribute", services, Family::Iterator},
    {"CppInlineNamespaceAttribute", services, Family::IndexerName, assemblyVisualC},
    {"RequiredAttributeAttribute", services, Family::TypeArgument, assemblyVisualC, "get_RequiredContract"},
    {"UnmanagedCallConvAttribute", "System.Runtime.InteropServices", Family::Marker, assemblyInteropServices},
    {"UnmanagedCallersOnlyAttribute", "System.Runtime.InteropServices", Family::Marker, assemblyInteropServices},
    {"VBFixedArrayAttribute", "Microsoft.VisualBasic", Family::FixedArray, assemblyCore},
    {"VBFixedStringAttribute", "Microsoft.VisualBasic", Family::FixedString, assemblyCore},
    {"Base64StringAttribute", "System.ComponentModel.DataAnnotations", Family::Marker, assemblyAnnotations},
    {"CreditCardAttribute", "System.ComponentModel.DataAnnotations", Family::Marker, assemblyAnnotations},
    {"EmailAddressAttribute", "System.ComponentModel.DataAnnotations", Family::Marker, assemblyAnnotations},
    {"PhoneAttribute", "System.ComponentModel.DataAnnotations", Family::Marker, assemblyAnnotations},
    {"UrlAttribute", "System.ComponentModel.DataAnnotations", Family::Marker, assemblyAnnotations},
    {"JsonSourceGenerationOptionsAttribute", "System.Text.Json.Serialization", Family::JsonGenerationOptions, assemblyJson},
    {"ComponentGuaranteesAttribute", "System.Runtime.Versioning", Family::ComponentGuarantees, {}},
    {"ResourceConsumptionAttribute", "System.Runtime.Versioning", Family::ResourceConsumption, {}},
    {"ResourceExposureAttribute", "System.Runtime.Versioning", Family::ResourceExposure, {}},
    {"TargetFrameworkAttribute", "System.Runtime.Versioning", Family::TargetFramework, {}},
    {"NeutralResourcesLanguageAttribute", "System.Resources", Family::NeutralResourcesLanguage, {}},
    {"SatelliteContractVersionAttribute", "System.Resources", Family::RequiredText, {}, "get_Version"},
    {"AsyncMethodBuilderAttribute", "System.Runtime.CompilerServices", Family::TypeArgument, {}, "get_BuilderType"},
    {"EnumeratorCancellationAttribute", "System.Runtime.CompilerServices", Family::Marker, {}},
    {"CustomMarshallerAttribute", "System.Runtime.InteropServices.Marshalling", Family::CustomMarshaller, {}},
    {"GeneratedComInterfaceAttribute", "System.Runtime.InteropServices.Marshalling", Family::GeneratedComInterface, assemblyInteropServices},
    {"GeneratedRegexAttribute", "System.Text.RegularExpressions", Family::GeneratedRegex, assemblyRegex},
    {"JsonSerializableAttribute", "System.Text.Json.Serialization", Family::JsonSerializable, assemblyJson},
    {"ComplexTypeAttribute", "System.ComponentModel.DataAnnotations.Schema", Family::Marker, assemblyAnnotations},
    {"NotMappedAttribute", "System.ComponentModel.DataAnnotations.Schema", Family::Marker, assemblyAnnotations},
    {"TableAttribute", "System.ComponentModel.DataAnnotations.Schema", Family::SchemaTable, assemblyAnnotations},
    {"ColumnAttribute", "System.ComponentModel.DataAnnotations.Schema", Family::SchemaColumn, assemblyAnnotations},
    {"ForeignKeyAttribute", "System.ComponentModel.DataAnnotations.Schema", Family::ForeignKey, assemblyAnnotations},
    {"InversePropertyAttribute", "System.ComponentModel.DataAnnotations.Schema", Family::InverseProperty, assemblyAnnotations},
    {"JsonConverterAttribute", "System.Text.Json.Serialization", Family::TypeArgument, assemblyJson, "get_ConverterType"},
    {"JsonDerivedTypeAttribute", "System.Text.Json.Serialization", Family::JsonDerived, assemblyJson},
    {"DatabaseGeneratedAttribute", "System.ComponentModel.DataAnnotations.Schema", Family::DatabaseGenerated, assemblyAnnotations},
    {"DbProviderSpecificTypePropertyAttribute", "System.Data.Common", Family::AnalysisFlag, assemblyDataCommon, "get_IsProviderSpecificTypeProperty"},
    {"SecuritySafeCriticalAttribute", "System.Security", Family::Marker, {}},
    {"SecurityTransparentAttribute", "System.Security", Family::Marker, {}},
    {"SecurityTreatAsSafeAttribute", "System.Security", Family::Marker, {}},
    {"SuppressUnmanagedCodeSecurityAttribute", "System.Security", Family::Marker, {}},
    {"UnverifiableCodeAttribute", "System.Security", Family::Marker, {}},
    {"SecurityCriticalAttribute", "System.Security", Family::SecurityCritical, {}},
    {"SecurityRulesAttribute", "System.Security", Family::SecurityRules, {}},
    {"AllowPartiallyTrustedCallersAttribute", "System.Security", Family::AllowPartiallyTrustedCallers, {}},
    {"XmlAnyAttributeAttribute", "System.Xml.Serialization", Family::Marker, assemblyXmlReader},
    {"XmlIgnoreAttribute", "System.Xml.Serialization", Family::Marker, assemblyXmlReader},
    {"XmlNamespaceDeclarationsAttribute", "System.Xml.Serialization", Family::Marker, assemblyXmlReader},
    {"XmlAnyElementAttribute", "System.Xml.Serialization", Family::XmlAnyElement, assemblyXmlReader},
    {"XmlElementAttribute", "System.Xml.Serialization", Family::XmlElement, assemblyXmlReader},
    {"XmlAttributeAttribute", "System.Xml.Serialization", Family::XmlAttribute, assemblyXmlReader},
    {"XmlEnumAttribute", "System.Xml.Serialization", Family::XmlEnum, assemblyXmlReader},
    {"XmlRootAttribute", "System.Xml.Serialization", Family::XmlRoot, assemblyXmlReader},
    {"XmlSchemaProviderAttribute", "System.Xml.Serialization", Family::XmlSchemaProvider, assemblyXmlReader},
    {"XmlTextAttribute", "System.Xml.Serialization", Family::XmlText, assemblyXmlReader},
    {"SoapAttributeAttribute", "System.Xml.Serialization", Family::SoapAttribute, assemblyXmlSerializer},
    {"SoapElementAttribute", "System.Xml.Serialization", Family::SoapElement, assemblyXmlSerializer},
    {"SoapEnumAttribute", "System.Xml.Serialization", Family::SoapEnum, assemblyXmlSerializer},
    {"SoapIgnoreAttribute", "System.Xml.Serialization", Family::Marker, assemblyXmlSerializer},
    {"SoapIncludeAttribute", "System.Xml.Serialization", Family::SoapInclude, assemblyXmlSerializer},
    {"SoapTypeAttribute", "System.Xml.Serialization", Family::SoapType, assemblyXmlSerializer},
    {"XmlArrayAttribute", "System.Xml.Serialization", Family::XmlArray, assemblyXmlSerializer},
    {"XmlArrayItemAttribute", "System.Xml.Serialization", Family::XmlArrayItem, assemblyXmlSerializer},
    {"XmlChoiceIdentifierAttribute", "System.Xml.Serialization", Family::XmlChoiceIdentifier, assemblyXmlSerializer},
    {"XmlIncludeAttribute", "System.Xml.Serialization", Family::XmlInclude, assemblyXmlSerializer},
    {"XmlSerializerAssemblyAttribute", "System.Xml.Serialization", Family::XmlSerializerAssembly, assemblyXmlSerializer},
    {"XmlSerializerVersionAttribute", "System.Xml.Serialization", Family::XmlSerializerVersion, assemblyXmlSerializer},
    {"XmlTypeAttribute", "System.Xml.Serialization", Family::XmlType, assemblyXmlSerializer},
    {"DataContractAttribute", "System.Runtime.Serialization", Family::DataContract, assemblySerialization},
    {"CollectionDataContractAttribute", "System.Runtime.Serialization", Family::CollectionDataContract, assemblySerialization},
    {"DataMemberAttribute", "System.Runtime.Serialization", Family::DataMember, assemblySerialization},
    {"EnumMemberAttribute", "System.Runtime.Serialization", Family::EnumMember, assemblySerialization},
    {"ContractNamespaceAttribute", "System.Runtime.Serialization", Family::ContractNamespace, assemblySerialization},
    {"KnownTypeAttribute", "System.Runtime.Serialization", Family::KnownType, assemblySerialization},
    {"IgnoreDataMemberAttribute", "System.Runtime.Serialization", Family::Marker, assemblySerialization},
    {"OnDeserializedAttribute", "System.Runtime.Serialization", Family::Marker, {}},
    {"OnDeserializingAttribute", "System.Runtime.Serialization", Family::Marker, {}},
    {"OnSerializedAttribute", "System.Runtime.Serialization", Family::Marker, {}},
    {"OnSerializingAttribute", "System.Runtime.Serialization", Family::Marker, {}},
    {"OptionalFieldAttribute", "System.Runtime.Serialization", Family::OptionalField, {}},
    {"SerializableAttribute", "System", Family::Marker, {}},
    {"NonSerializedAttribute", "System", Family::Marker, {}},
    {"JsonPropertyNameAttribute", "System.Text.Json.Serialization", Family::Text, assemblyJson, "get_Name"},
    {"JsonPropertyOrderAttribute", "System.Text.Json.Serialization", Family::Integer, assemblyJson, "get_Order"},
    {"JsonStringEnumMemberNameAttribute", "System.Text.Json.Serialization", Family::Text, assemblyJson, "get_Name"},
    {"JsonIgnoreAttribute", "System.Text.Json.Serialization", Family::JsonIgnore, assemblyJson},
    {"JsonPolymorphicAttribute", "System.Text.Json.Serialization", Family::JsonPolymorphic, assemblyJson},
    {"JsonNumberHandlingAttribute", "System.Text.Json.Serialization", Family::JsonNumberHandling, assemblyJson},
    {"JsonObjectCreationHandlingAttribute", "System.Text.Json.Serialization", Family::JsonObjectCreationHandling, assemblyJson},
    {"JsonUnmappedMemberHandlingAttribute", "System.Text.Json.Serialization", Family::JsonUnmappedMemberHandling, assemblyJson},
    {"JsonConstructorAttribute", "System.Text.Json.Serialization", Family::Marker, assemblyJson},
    {"JsonIncludeAttribute", "System.Text.Json.Serialization", Family::Marker, assemblyJson},
    {"JsonRequiredAttribute", "System.Text.Json.Serialization", Family::Marker, assemblyJson},
    {"JsonExtensionDataAttribute", "System.Text.Json.Serialization", Family::Marker, assemblyJson},
    {"DebuggerHiddenAttribute", "System.Diagnostics", Family::Marker, {}},
    {"DebuggerStepThroughAttribute", "System.Diagnostics", Family::Marker, {}},
    {"DebuggerNonUserCodeAttribute", "System.Diagnostics", Family::Marker, {}},
    {"DebuggerStepperBoundaryAttribute", "System.Diagnostics", Family::Marker, {}},
    {"DebuggerDisableUserUnhandledExceptionsAttribute", "System.Diagnostics", Family::Marker, {}},
    {"StackTraceHiddenAttribute", "System.Diagnostics", Family::Marker, {}},
    {"ConditionalAttribute", "System.Diagnostics", Family::Text, {}, "get_ConditionString"},
    {"DebuggerBrowsableAttribute", "System.Diagnostics", Family::DebuggerBrowsable, {}},
    {"ExcludeFromCodeCoverageAttribute", "System.Diagnostics.CodeAnalysis", Family::ExcludeFromCodeCoverage, {}},
    {"ExperimentalAttribute", "System.Diagnostics.CodeAnalysis", Family::Experimental, {}},
    {"DynamicallyAccessedMembersAttribute", "System.Diagnostics.CodeAnalysis", Family::DynamicallyAccessedMembers, {}},
    {"FeatureGuardAttribute", "System.Diagnostics.CodeAnalysis", Family::TypeArgument, {}, "get_FeatureType"},
    {"RequiresAssemblyFilesAttribute", "System.Diagnostics.CodeAnalysis", Family::RequiresAssemblyFiles, {}},
    {"RequiresPreviewFeaturesAttribute", "System.Runtime.Versioning", Family::RequiresPreviewFeatures, {}},
    {"RequiresDynamicCodeAttribute", "System.Diagnostics.CodeAnalysis", Family::RequiresDynamicCode, {}},
    {"RequiresUnreferencedCodeAttribute", "System.Diagnostics.CodeAnalysis", Family::RequiresUnreferencedCode, {}},
    {"SuppressMessageAttribute", "System.Diagnostics.CodeAnalysis", Family::SuppressMessage, {}},
    {"UnconditionalSuppressMessageAttribute", "System.Diagnostics.CodeAnalysis", Family::UnconditionalSuppressMessage, {}},
    {"ContractAbbreviatorAttribute", "System.Diagnostics.Contracts", Family::Marker, assemblyContracts},
    {"ContractArgumentValidatorAttribute", "System.Diagnostics.Contracts", Family::Marker, assemblyContracts},
    {"ContractInvariantMethodAttribute", "System.Diagnostics.Contracts", Family::Marker, assemblyContracts},
    {"ContractReferenceAssemblyAttribute", "System.Diagnostics.Contracts", Family::Marker, assemblyContracts},
    {"ContractRuntimeIgnoredAttribute", "System.Diagnostics.Contracts", Family::Marker, assemblyContracts},
    {"PureAttribute", "System.Diagnostics.Contracts", Family::Marker, assemblyContracts},
    {"ContractVerificationAttribute", "System.Diagnostics.Contracts", Family::AnalysisFlag, assemblyContracts, "get_Value"},
    {"ContractPublicPropertyNameAttribute", "System.Diagnostics.Contracts", Family::Text, assemblyContracts, "get_Name"},
    {"ContractClassAttribute", "System.Diagnostics.Contracts", Family::TypeArgument, assemblyContracts, "get_TypeContainingContracts"},
    {"ContractClassForAttribute", "System.Diagnostics.Contracts", Family::TypeArgument, assemblyContracts, "get_TypeContractsAreFor"},
    {"EventIgnoreAttribute", "System.Diagnostics.Tracing", Family::Marker, assemblyTracing},
    {"NonEventAttribute", "System.Diagnostics.Tracing", Family::Marker, assemblyTracing},
    {"EventDataAttribute", "System.Diagnostics.Tracing", Family::EventData, assemblyTracing},
    {"EventSourceAttribute", "System.Diagnostics.Tracing", Family::EventSource, assemblyTracing},
    {"ValidationAttribute", "System.ComponentModel.DataAnnotations", Family::Validation, assemblyAnnotations},
    {"FileExtensionsAttribute", "System.ComponentModel.DataAnnotations", Family::Validation, assemblyAnnotations},
    {"DataTypeAttribute", "System.ComponentModel.DataAnnotations", Family::Validation, assemblyAnnotations},
    {"AllowedValuesAttribute", "System.ComponentModel.DataAnnotations", Family::Validation, assemblyAnnotations},
    {"DeniedValuesAttribute", "System.ComponentModel.DataAnnotations", Family::Validation, assemblyAnnotations},
    {"RangeAttribute", "System.ComponentModel.DataAnnotations", Family::Validation, assemblyAnnotations},
    {"AttributeUsageAttribute", "System", Family::AttributeUsage, {}},
    {"AssemblyAlgorithmIdAttribute", "System.Reflection", Family::AssemblyAlgorithmId, {}},
    {"AssemblyFlagsAttribute", "System.Reflection", Family::AssemblyFlags, {}},
    {"ObfuscationAttribute", "System.Reflection", Family::Obfuscation, {}},
    {"UnsafeAccessorAttribute", "System.Runtime.CompilerServices", Family::UnsafeAccessor, {}},
    {"StructLayoutAttribute", "System.Runtime.InteropServices", Family::StructLayout, {}},
    {"BestFitMappingAttribute", "System.Runtime.InteropServices", Family::BestFitMapping, assemblyInteropServices},
    {"ClassInterfaceAttribute", "System.Runtime.InteropServices", Family::ClassInterface, assemblyInteropServices},
    {"ComCompatibleVersionAttribute", "System.Runtime.InteropServices", Family::ComCompatibleVersion, assemblyInteropServices},
    {"ComEventInterfaceAttribute", "System.Runtime.InteropServices", Family::ComEventInterface, assemblyInteropServices},
    {"DefaultCharSetAttribute", "System.Runtime.InteropServices", Family::DefaultCharSet, assemblyInteropServices},
    {"DefaultDllImportSearchPathsAttribute", "System.Runtime.InteropServices", Family::DefaultDllImportSearchPaths, assemblyInteropServices},
    {"DllImportAttribute", "System.Runtime.InteropServices", Family::DllImport, assemblyInteropServices},
    {"InterfaceTypeAttribute", "System.Runtime.InteropServices", Family::InterfaceType, assemblyInteropServices},
    {"LibraryImportAttribute", "System.Runtime.InteropServices", Family::LibraryImport, assemblyInteropServices},
    {"ManagedToNativeComInteropStubAttribute", "System.Runtime.InteropServices", Family::ManagedToNativeComInteropStub, assemblyInteropServices},
    {"MarshalAsAttribute", "System.Runtime.InteropServices", Family::MarshalAs, assemblyInteropServices},
    {"MarshalUsingAttribute", "System.Runtime.InteropServices.Marshalling", Family::MarshalUsing, assemblyInteropServices},
    {"TypeLibFuncAttribute", "System.Runtime.InteropServices", Family::TypeLibFunc, assemblyInteropServices},
    {"TypeLibTypeAttribute", "System.Runtime.InteropServices", Family::TypeLibType, assemblyInteropServices},
    {"TypeLibVarAttribute", "System.Runtime.InteropServices", Family::TypeLibVar, assemblyInteropServices},
    {"UnmanagedFunctionPointerAttribute", "System.Runtime.InteropServices", Family::UnmanagedFunctionPointer, assemblyInteropServices},
    {"ComClassAttribute", "Microsoft.VisualBasic", Family::ComClass, assemblyCore},
    {"DataObjectFieldAttribute", "System.ComponentModel", Family::DataObjectField, assemblyTypeConverter},
    {"DataObjectMethodAttribute", "System.ComponentModel", Family::DataObjectMethod, assemblyTypeConverter},
    {"LookupBindingPropertiesAttribute", "System.ComponentModel", Family::LookupBindingProperties, assemblyTypeConverter},
    {"DesignerSerializationVisibilityAttribute", "System.ComponentModel", Family::DesignerSerializationVisibility, assemblyPrimitives},
    {"RefreshPropertiesAttribute", "System.ComponentModel", Family::RefreshProperties, assemblyPrimitives},
    {"InheritanceAttribute", "System.ComponentModel", Family::Inheritance, assemblyTypeConverter},
    {"EditorBrowsableAttribute", "System.ComponentModel", Family::EditorBrowsable, {}},
    {"DesignerSerializerAttribute", "System.ComponentModel.Design.Serialization", Family::DesignerSerializer, assemblyPrimitives},
    {"RootDesignerSerializerAttribute", "System.ComponentModel.Design.Serialization", Family::RootDesignerSerializer, assemblyTypeConverter},
    {"AssociationAttribute", "System.ComponentModel.DataAnnotations", Family::Association, assemblyAnnotations},
    {"DisplayAttribute", "System.ComponentModel.DataAnnotations", Family::Display, assemblyAnnotations},
    {"DisplayColumnAttribute", "System.ComponentModel.DataAnnotations", Family::DisplayColumn, assemblyAnnotations},
    {"DisplayFormatAttribute", "System.ComponentModel.DataAnnotations", Family::DisplayFormat, assemblyAnnotations},
    {"CompareAttribute", "System.ComponentModel.DataAnnotations", Family::Compare, assemblyAnnotations},
    {"CustomValidationAttribute", "System.ComponentModel.DataAnnotations", Family::CustomValidation, assemblyAnnotations},
    {"EnumDataTypeAttribute", "System.ComponentModel.DataAnnotations", Family::EnumDataType, assemblyAnnotations},
    {"RegularExpressionAttribute", "System.ComponentModel.DataAnnotations", Family::RegularExpression, assemblyAnnotations},
    {"ReliabilityContractAttribute", "System.Runtime.ConstrainedExecution", Family::ReliabilityContract, {}},
    {"MyGroupCollectionAttribute", "Microsoft.VisualBasic", Family::MyGroupCollection, assemblyCore},
    {"ParamArrayAttribute", "System", Family::Marker, {}},
    {"InAttribute", "System.Runtime.InteropServices", Family::Marker, {}},
    {"ContiguousCollectionMarshallerAttribute", "System.Runtime.InteropServices.Marshalling", Family::Marker, {}},
    {"OutAttribute", "System.Runtime.InteropServices", Family::Marker, {}},
    {"SuppressGCTransitionAttribute", "System.Runtime.InteropServices", Family::Marker, {}},
    {"AllowReversePInvokeCallsAttribute", "System.Runtime.InteropServices", Family::Marker, assemblyInteropServices},
    {"ComConversionLossAttribute", "System.Runtime.InteropServices", Family::Marker, assemblyInteropServices},
    {"ComImportAttribute", "System.Runtime.InteropServices", Family::Marker, assemblyInteropServices},
    {"ComRegisterFunctionAttribute", "System.Runtime.InteropServices", Family::Marker, assemblyInteropServices},
    {"ComUnregisterFunctionAttribute", "System.Runtime.InteropServices", Family::Marker, assemblyInteropServices},
    {"DynamicInterfaceCastableImplementationAttribute", "System.Runtime.InteropServices", Family::Marker, assemblyInteropServices},
    {"GeneratedComClassAttribute", "System.Runtime.InteropServices.Marshalling", Family::Marker, assemblyInteropServices},
    {"ObjectiveCTrackedTypeAttribute", "System.Runtime.InteropServices.ObjectiveC", Family::Marker, assemblyInteropServices},
    {"OptionalAttribute", "System.Runtime.InteropServices", Family::Marker, assemblyInteropServices},
    {"PreserveSigAttribute", "System.Runtime.InteropServices", Family::Marker, assemblyInteropServices},
    {"WasmImportLinkageAttribute", "System.Runtime.InteropServices", Family::Marker, assemblyInteropServices},
    {"MTAThreadAttribute", "System", Family::Marker, {}},
    {"STAThreadAttribute", "System", Family::Marker, {}},
    {"HasCopySemanticsAttribute", "System.Runtime.CompilerServices", Family::Marker, assemblyVisualC},
    {"NativeCppClassAttribute", "System.Runtime.CompilerServices", Family::Marker, assemblyVisualC},
    {"ScopelessEnumAttribute", "System.Runtime.CompilerServices", Family::Marker, assemblyVisualC},
    {"CreateNewOnMetadataUpdateAttribute", "System.Runtime.CompilerServices", Family::Marker, assemblyLoader},
    {"MetadataUpdateDeletedAttribute", "System.Runtime.CompilerServices", Family::Marker, assemblyLoader},
    {"ConcurrencyCheckAttribute", "System.ComponentModel.DataAnnotations", Family::Marker, assemblyAnnotations},
    {"KeyAttribute", "System.ComponentModel.DataAnnotations", Family::Marker, assemblyAnnotations},
    {"TimestampAttribute", "System.ComponentModel.DataAnnotations", Family::Marker, assemblyAnnotations},
    {"PrePrepareMethodAttribute", "System.Runtime.ConstrainedExecution", Family::Marker, {}},
    {"DesignerGeneratedAttribute", "Microsoft.VisualBasic.CompilerServices", Family::Marker, assemblyCore},
    {"OptionCompareAttribute", "Microsoft.VisualBasic.CompilerServices", Family::Marker, assemblyCore},
    {"OptionTextAttribute", "Microsoft.VisualBasic.CompilerServices", Family::Marker, assemblyCore},
    {"StandardModuleAttribute", "Microsoft.VisualBasic.CompilerServices", Family::Marker, assemblyCore},
    {"HideModuleNameAttribute", "Microsoft.VisualBasic", Family::Marker, assemblyCore},
    {"AssemblyKeyFileAttribute", "System.Reflection", Family::Text, {}, "get_KeyFile"},
    {"AssemblyKeyNameAttribute", "System.Reflection", Family::Text, {}, "get_KeyName"},
    {"DefaultMemberAttribute", "System.Reflection", Family::Text, {}, "get_MemberName"},
    {"ComAliasNameAttribute", "System.Runtime.InteropServices", Family::Text, assemblyInteropServices, "get_Value"},
    {"ComSourceInterfacesAttribute", "System.Runtime.InteropServices", Family::Text, assemblyInteropServices, "get_Value"},
    {"GuidAttribute", "System.Runtime.InteropServices", Family::Text, assemblyInteropServices, "get_Value"},
    {"ImportedFromTypeLibAttribute", "System.Runtime.InteropServices", Family::Text, assemblyInteropServices, "get_Value"},
    {"ProgIdAttribute", "System.Runtime.InteropServices", Family::Text, assemblyInteropServices, "get_Value"},
    {"DefaultPropertyAttribute", "System.ComponentModel", Family::Text, assemblyTypeConverter, "get_Name"},
    {"DescriptionAttribute", "System.ComponentModel", Family::ComponentLabel, assemblyPrimitives, "get_Description"},
    {"CategoryAttribute", "System.ComponentModel", Family::Category, assemblyPrimitives, "get_Category"},
    {"DesignerAttribute", "System.ComponentModel", Family::Designer, assemblyPrimitives},
    {"EditorAttribute", "System.ComponentModel", Family::Editor, assemblyPrimitives},
    {"AttributeProviderAttribute", "System.ComponentModel", Family::Provider, assemblyTypeConverter},
    {"TypeConverterAttribute", "System.ComponentModel", Family::Converter, assemblyObjectModel, "get_ConverterTypeName"},
    {"TypeDescriptionProviderAttribute", "System.ComponentModel", Family::RequiredText, assemblyObjectModel, "get_TypeName"},
    {"ValueSerializerAttribute", "System.Windows.Markup", Family::Text, assemblyObjectModel, "get_ValueSerializerTypeName"},
    {"HelpKeywordAttribute", "System.ComponentModel.Design", Family::HelpKeyword, assemblyTypeConverter, "get_HelpKeyword"},
    {"ToolboxItemAttribute", "System.ComponentModel", Family::Toolbox, assemblyTypeConverter, "get_ToolboxItemTypeName"},
    {"ToolboxItemFilterAttribute", "System.ComponentModel", Family::ToolboxFilter, assemblyTypeConverter},
    {"DisplayNameAttribute", "System.ComponentModel", Family::ComponentLabel, assemblyPrimitives, "get_DisplayName"},
    {"DesignerCategoryAttribute", "System.ComponentModel", Family::ComponentLabel, assemblyPrimitives, "get_Category"},
    {"AssemblyTargetedPatchBandAttribute", "System.Runtime", Family::Text, {}, "get_TargetedPatchBand"},
    {"TargetedPatchingOptOutAttribute", "System.Runtime", Family::Text, {}, "get_Reason"},
    {"DefaultSerializationProviderAttribute", "System.ComponentModel.Design.Serialization", Family::RequiredText, assemblyTypeConverter, "get_ProviderTypeName"},
    {"CLSCompliantAttribute", "System", Family::AnalysisFlag, {}, "get_IsCompliant"},
    {"ComVisibleAttribute", "System.Runtime.InteropServices", Family::AnalysisFlag, {}, "get_Value"},
    {"AutomationProxyAttribute", "System.Runtime.InteropServices", Family::AnalysisFlag, assemblyInteropServices, "get_Value"},
    {"BindableAttribute", "System.ComponentModel", Family::Bindable, assemblyTypeConverter, "get_Bindable"},
    {"ListBindableAttribute", "System.ComponentModel", Family::ListBindable, assemblyTypeConverter, "get_ListBindable"},
    {"BrowsableAttribute", "System.ComponentModel", Family::AnalysisFlag, assemblyPrimitives, "get_Browsable"},
    {"DesignOnlyAttribute", "System.ComponentModel", Family::AnalysisFlag, assemblyPrimitives, "get_IsDesignOnly"},
    {"ImmutableObjectAttribute", "System.ComponentModel", Family::AnalysisFlag, assemblyPrimitives, "get_Immutable"},
    {"LocalizableAttribute", "System.ComponentModel", Family::AnalysisFlag, assemblyPrimitives, "get_IsLocalizable"},
    {"MergablePropertyAttribute", "System.ComponentModel", Family::AnalysisFlag, assemblyPrimitives, "get_AllowMerge"},
    {"NotifyParentPropertyAttribute", "System.ComponentModel", Family::AnalysisFlag, assemblyPrimitives, "get_NotifyParent"},
    {"ReadOnlyAttribute", "System.ComponentModel", Family::AnalysisFlag, assemblyPrimitives, "get_IsReadOnly"},
    {"RecommendedAsConfigurableAttribute", "System.ComponentModel", Family::AnalysisFlag, assemblyTypeConverter, "get_RecommendedAsConfigurable"},
    {"RunInstallerAttribute", "System.ComponentModel", Family::AnalysisFlag, assemblyTypeConverter, "get_RunInstaller"},
    {"SettingsBindableAttribute", "System.ComponentModel", Family::AnalysisFlag, assemblyTypeConverter, "get_Bindable"},
    {"ScaffoldColumnAttribute", "System.ComponentModel.DataAnnotations", Family::AnalysisFlag, assemblyAnnotations, "get_Scaffold"},
    {"DesignTimeVisibleAttribute", "System.ComponentModel", Family::OptionalFlag, assemblyTypeConverter, "get_Visible"},
    {"PasswordPropertyTextAttribute", "System.ComponentModel", Family::OptionalFlag, assemblyTypeConverter, "get_Password"},
    {"ParenthesizePropertyNameAttribute", "System.ComponentModel", Family::OptionalFlag, assemblyPrimitives, "get_NeedParenthesis"},
    {"DataObjectAttribute", "System.ComponentModel", Family::DefaultTrue, assemblyTypeConverter, "get_IsDataObject"},
    {"DefaultBindingPropertyAttribute", "System.ComponentModel", Family::OptionalText, assemblyTypeConverter, "get_Name"},
    {"FieldOffsetAttribute", "System.Runtime.InteropServices", Family::Integer, {}, "get_Value"},
    {"DispIdAttribute", "System.Runtime.InteropServices", Family::Integer, assemblyInteropServices, "get_Value"},
    {"LCIDConversionAttribute", "System.Runtime.InteropServices", Family::Integer, assemblyInteropServices, "get_Value"},
    {"MinLengthAttribute", "System.ComponentModel.DataAnnotations", Family::Integer, assemblyAnnotations, "get_Length"},
    {"MaxLengthAttribute", "System.ComponentModel.DataAnnotations", Family::MaxLength, assemblyAnnotations},
    {"MetadataUpdateHandlerAttribute", "System.Reflection.Metadata", Family::TypeArgument, assemblyLoader, "get_HandlerType"},
    {"NativeMarshallingAttribute", "System.Runtime.InteropServices.Marshalling", Family::TypeArgument, {}, "get_NativeType"},
    {"CoClassAttribute", "System.Runtime.InteropServices", Family::TypeArgument, assemblyInteropServices, "get_CoClass"},
    {"ComDefaultInterfaceAttribute", "System.Runtime.InteropServices", Family::TypeArgument, assemblyInteropServices, "get_Value"},
    {"MetadataUpdateOriginalTypeAttribute", "System.Runtime.CompilerServices", Family::TypeArgument, assemblyLoader, "get_OriginalType"},
    {"MetadataTypeAttribute", "System.ComponentModel.DataAnnotations", Family::MetadataType, assemblyAnnotations, "get_MetadataClassType"},
    {"AssemblySignatureKeyAttribute", "System.Reflection", Family::PairText, {}, "get_PublicKey", "get_Countersignature"},
    {"GeneratedCodeAttribute", "System.CodeDom.Compiler", Family::PairText, {}, "get_Tool", "get_Version"},
    {"ProvidePropertyAttribute", "System.ComponentModel", Family::PairText, assemblyTypeConverter, "get_PropertyName", "get_ReceiverTypeName"},
    {"TypeIdentifierAttribute", "System.Runtime.InteropServices", Family::OptionalPair, assemblyInteropServices, "get_Scope", "get_Identifier"},
    {"UIHintAttribute", "System.ComponentModel.DataAnnotations", Family::OneOrTwo, assemblyAnnotations, "get_UIHint", "get_PresentationLayer"},
    {"FilterUIHintAttribute", "System.ComponentModel.DataAnnotations", Family::OneOrTwo, assemblyAnnotations, "get_FilterUIHint", "get_PresentationLayer"},
    {"ComplexBindingPropertiesAttribute", "System.ComponentModel", Family::Binding, assemblyTypeConverter, "get_DataSource", "get_DataMember"},
    {"PrimaryInteropAssemblyAttribute", "System.Runtime.InteropServices", Family::PairInteger, assemblyInteropServices, "get_MajorVersion", "get_MinorVersion"},
    {"TypeLibVersionAttribute", "System.Runtime.InteropServices", Family::PairInteger, assemblyInteropServices, "get_MajorVersion", "get_MinorVersion"},
    {"LengthAttribute", "System.ComponentModel.DataAnnotations", Family::PairInteger, assemblyAnnotations, "get_MinimumLength", "get_MaximumLength"},
    {"StringLengthAttribute", "System.ComponentModel.DataAnnotations", Family::StringLength, assemblyAnnotations},
    {"EditableAttribute", "System.ComponentModel.DataAnnotations", Family::Editable, assemblyAnnotations},
    {"ObsoleteAttribute", "System", Family::Obsolete, {}},
    {"ObfuscateAssemblyAttribute", "System.Reflection", Family::Obfuscate, {}},
    {"RequiredAttribute", "System.ComponentModel.DataAnnotations", Family::Required, assemblyAnnotations},
    {"MethodImplAttribute", services, Family::Implementation},
    {"CompilationRelaxationsAttribute", services, Family::Relaxations},
    {"FixedBufferAttribute", services, Family::FixedBuffer},
    {"FixedAddressValueTypeAttribute", services, Family::Marker},
    {"UnsafeValueTypeAttribute", services, Family::Marker},
    {"DisableRuntimeMarshallingAttribute", services, Family::Marker},
    {"UnsafeAccessorTypeAttribute", services, Family::Text, {}, "get_TypeName"},
    {"AllowNullAttribute", analysis, Family::Marker},
    {"DisallowNullAttribute", analysis, Family::Marker},
    {"MaybeNullAttribute", analysis, Family::Marker},
    {"NotNullAttribute", analysis, Family::Marker},
    {"DoesNotReturnAttribute", analysis, Family::Marker},
    {"SetsRequiredMembersAttribute", analysis, Family::Marker},
    {"UnscopedRefAttribute", analysis, Family::Marker},
    {"NotNullIfNotNullAttribute", analysis, Family::Text, {}, "get_ParameterName"},
    {"FeatureSwitchDefinitionAttribute", analysis, Family::Text, {}, "get_SwitchName"},
    {"NotNullWhenAttribute", analysis, Family::AnalysisFlag, {}, "get_ReturnValue"},
    {"MaybeNullWhenAttribute", analysis, Family::AnalysisFlag, {}, "get_ReturnValue"},
    {"DoesNotReturnIfAttribute", analysis, Family::AnalysisFlag, {}, "get_ParameterValue"},
    {"AssemblyDelaySignAttribute", reflection, Family::AnalysisFlag, {}, "get_DelaySign"},
    {"AssemblyMetadataAttribute", reflection, Family::Metadata},
    {"AssemblyCompanyAttribute", reflection, Family::Text, {}, "get_Company"},
    {"AssemblyConfigurationAttribute", reflection, Family::Text, {}, "get_Configuration"},
    {"AssemblyCopyrightAttribute", reflection, Family::Text, {}, "get_Copyright"},
    {"AssemblyCultureAttribute", reflection, Family::Text, {}, "get_Culture"},
    {"AssemblyDefaultAliasAttribute", reflection, Family::Text, {}, "get_DefaultAlias"},
    {"AssemblyDescriptionAttribute", reflection, Family::Text, {}, "get_Description"},
    {"AssemblyFileVersionAttribute", reflection, Family::RequiredText, {}, "get_Version"},
    {"AssemblyInformationalVersionAttribute", reflection, Family::Text, {}, "get_InformationalVersion"},
    {"AssemblyProductAttribute", reflection, Family::Text, {}, "get_Product"},
    {"AssemblyTitleAttribute", reflection, Family::Text, {}, "get_Title"},
    {"AssemblyTrademarkAttribute", reflection, Family::Text, {}, "get_Trademark"},
    {"AssemblyVersionAttribute", reflection, Family::Text, {}, "get_Version"},
    {"CallerFilePathAttribute", services, Family::Marker},
    {"CallerLineNumberAttribute", services, Family::Marker},
    {"CallerMemberNameAttribute", services, Family::Marker},
    {"CompilerGeneratedAttribute", services, Family::Marker},
    {"CompilerGlobalScopeAttribute", services, Family::Marker},
    {"CompilerLoweringPreserveAttribute", services, Family::Marker},
    {"DisablePrivateReflectionAttribute", services, Family::Marker},
    {"DiscardableAttribute", services, Family::Marker},
    {"ExtensionAttribute", services, Family::Marker},
    {"IsByRefLikeAttribute", services, Family::Marker},
    {"IsReadOnlyAttribute", services, Family::Marker},
    {"IsUnmanagedAttribute", services, Family::Marker},
    {"ParamCollectionAttribute", services, Family::Marker},
    {"RequiredMemberAttribute", services, Family::Marker},
    {"RequiresLocationAttribute", services, Family::Marker},
    {"ScopedRefAttribute", services, Family::Marker},
    {"SkipLocalsInitAttribute", services, Family::Marker},
    {"SpecialNameAttribute", services, Family::Marker},
    {"StringFreezingAttribute", services, Family::Marker},
    {"SuppressIldasmAttribute", services, Family::Marker},
    {"AccessedThroughPropertyAttribute", services, Family::Property},
    {"CallerArgumentExpressionAttribute", services, Family::Caller},
    {"ExtensionMarkerAttribute", services, Family::ExtensionMarker},
    {"IndexerNameAttribute", services, Family::IndexerName},
    {"CompilerFeatureRequiredAttribute", services, Family::Feature},
    {"InternalsVisibleToAttribute", services, Family::Friend},
    {"RuntimeCompatibilityAttribute", services, Family::Compatibility},
    {"OverloadResolutionPriorityAttribute", services, Family::Priority},
    {"RefSafetyRulesAttribute", services, Family::Safety},
    {"CollectionBuilderAttribute", services, Family::Builder},
    {"StateMachineAttribute", services, Family::State},
    {"IteratorStateMachineAttribute", services, Family::Iterator},
    {"NullableAttribute", services, Family::Nullable},
    {"NullableContextAttribute", services, Family::Context},
    {"NullablePublicOnlyAttribute", services, Family::PublicOnly},
    {"TupleElementNamesAttribute", services, Family::TupleNames},
    {"DecimalConstantAttribute", services, Family::DecimalConstant},
    {"DateTimeConstantAttribute", services, Family::DateConstant},
    {"CustomConstantAttribute", services, Family::CustomConstant},
    {"ThreadStaticAttribute", "System", Family::Marker},
    {"ContextStaticAttribute", "System", Family::Marker},
    {"FlagsAttribute", "System", Family::Marker},
    {"HandleProcessCorruptedStateExceptionsAttribute", "System.Runtime.ExceptionServices", Family::Marker},
    {"InterpolatedStringHandlerAttribute", services, Family::Marker},
    {"InterpolatedStringHandlerArgumentAttribute", services, Family::HandlerArgument},
    {"DynamicAttribute", services, Family::Dynamic,
     "System.Linq.Expressions, Version=10.0.0.0, Culture=neutral, PublicKeyToken=b03f5f7f11d50a3a, Flags=0"},
    {"InlineArrayAttribute", services, Family::InlineArray},
    {"ModuleInitializerAttribute", services, Family::Marker},
    {"PreserveBaseOverridesAttribute", services, Family::Marker},
    {"LoaderOptimizationAttribute", "System", Family::Loader},
    {"DefaultDependencyAttribute", services, Family::DefaultDependency},
    {"DependencyAttribute", services, Family::Dependency},
    {"ReferenceAssemblyAttribute", services, Family::Reference},
    {"TypeForwardedFromAttribute", services, Family::ForwardedFrom},
    {"TypeForwardedToAttribute", services, Family::ForwardedTo},
    {"InitializationEventAttribute", "System.ComponentModel", Family::InitializationEvent,
     "System.ComponentModel.Primitives, Version=10.0.0.0, Culture=neutral, PublicKeyToken=b03f5f7f11d50a3a, Flags=0"},
    {"DefaultEventAttribute", "System.ComponentModel", Family::DefaultEvent,
     "System.ComponentModel.TypeConverter, Version=10.0.0.0, Culture=neutral, PublicKeyToken=b03f5f7f11d50a3a, Flags=0"}
};

inline const Descriptor* lookup(const Module& module, uint32_t token) {
    const auto rid = token & 0x00ffffffu;
    if ((token >> 24) != 1 || !rid || rid > module.tables.count(1)) {
        return nullptr;
    }
    const auto name = module.tables.string(module.tables.get(1, rid, 1));
    for (const auto& entry : supported) {
        if (name != entry.name) {
            continue;
        }
        if (entry.assembly.empty()) {
            return runtime_type(module, rid, entry.name, entry.space) ? &entry : nullptr;
        }
        const auto scope = module.tables.get(1, rid, 0);
        if ((scope & 3u) != 2 || !(scope >> 2) || (scope >> 2) > module.tables.count(35) ||
            module.tables.string(module.tables.get(1, rid, 2)) != entry.space) {
            return nullptr;
        }
        return metadata::read_assembly_ref(module.pe, module.tables, scope >> 2) == entry.assembly
            ? &entry : nullptr;
    }
    return nullptr;
}

// C# emits a virtual call to the base property, including for CompareAttribute.
inline constexpr uint32_t validation_context = 0xffffffffu;
inline bool validation_receiver(Family family) {
    return family == Family::Compare || family == Family::StringLength ||
           family == Family::MaxLength || family == Family::Required ||
           family == Family::RegularExpression || family == Family::EnumDataType;
}

const char16_t* null_argument(const Call& call, uint32_t first, uint32_t second);
}  // namespace attribute_detail

inline bool attribute_type(const Module& module, uint32_t type_ref_token) {
    return attribute_detail::lookup(module, type_ref_token) != nullptr;
}

inline bool custom_constant_type(const Module& module, uint32_t token) {
    const auto* info = attribute_detail::lookup(module, token);
    return info && info->family == attribute_detail::Family::CustomConstant;
}

inline bool date_constant_type(const Module& module, uint32_t token) {
    const auto* info = attribute_detail::lookup(module, token);
    return info && info->family == attribute_detail::Family::DateConstant;
}

inline bool default_event_type(const Module& module, uint32_t token) {
    const auto* attr = attribute_detail::lookup(module, token);
    return attr && attr->family == attribute_detail::Family::DefaultEvent;
}

enum class FlagListOp : uint32_t {
    Count, IsReadOnly, Item, SetItem, AddString, ContainsString, RemoveString, ClearStrings, CopyStrings,
    IndexOfString, InsertString, RemoveAtString
};
bool bind_attribute(const BindingRequest& request, Call& result);
bool bind_attribute_field(const Module& module, uint32_t token, Call& result);
bool writable_attribute_field(const Module& module, const Call& field);

// Call-local identities, not object heap IDs. Verified attribute references
// cannot escape their invocation. Slots retain I32 values, string IDs or runtime type IDs.
class Attributes final {
public:
    uint32_t create(const Call& call, uint32_t first, uint32_t second,
                    StringPool* strings = nullptr, Bytes* bytes = nullptr,
                    uint32_t third = 0, uint32_t fourth = 0);
    uint32_t get(const Call& call, uint32_t handle) const;
    uint32_t default_event(const Call& call);
    uint32_t shared_value(const Call& call, StringPool& strings);
    uint64_t date_ticks(uint32_t handle) const;
    bool event_equal(uint32_t left, uint32_t right, const StringPool& strings) const;
    uint32_t event_hash(uint32_t handle, const StringPool& strings) const;
    void set(const Call& call, uint32_t handle, uint32_t value, StringPool* strings = nullptr);
    uint32_t validation_inputs(uint32_t handle, uint32_t& first, uint32_t& second) const {
        const auto& entry = instances_.at(handle - 1);
        first = entry.slots[0];
        second = entry.slots[1];
        return entry.owner;
    }

private:
    struct Instance {
        uint32_t owner;
        attribute_detail::Family family;
        uint32_t slots[10] = {};
        uint32_t assigned = 0;
    };
    struct Shared {
        uint32_t token;
        uint32_t id;
        uint32_t handle;
    };
    std::vector<Shared> shared_;
    uint32_t default_event_ = 0;
    uint32_t empty_text_ = 0;
    std::vector<uint32_t> json_options_;
    std::vector<Instance> instances_;
};

}  // namespace novaclr::vm::typed

#endif
