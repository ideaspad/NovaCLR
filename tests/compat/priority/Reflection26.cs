#pragma warning disable SYSLIB0050
using System;
using System.Diagnostics;
using System.Diagnostics.CodeAnalysis;
using System.Diagnostics.Contracts;
using System.Diagnostics.Tracing;
using System.Runtime.CompilerServices;
using System.Runtime.Serialization;
using System.Runtime.Versioning;
using System.Text.Json.Serialization;

public static class Reflection26Cases
{
    [Serializable]
    private sealed class Saved { }
    private sealed class Plain { }
    private enum Mode { First, Second }

    public static int LocalFlags(int x)
    {
        Type type = x < 0 ? typeof(Saved) : x == 0 ? typeof(Mode) : typeof(Plain);
        return x ^ (type.IsSerializable ? 1 : 0) ^ (type.IsCOMObject ? 2 : 0)
                 ^ (type.IsContextful ? 4 : 0) ^ (type.IsMarshalByRef ? 8 : 0)
                 ^ (type.IsSecurityCritical ? 16 : 0) ^ (type.IsSecuritySafeCritical ? 32 : 0)
                 ^ (type.IsSecurityTransparent ? 64 : 0);
    }

    public static int SystemFlags(int x)
    {
        Type type = x < 0 ? typeof(int) : x == 0 ? typeof(string) : typeof(object);
        return x ^ (type.IsSerializable ? 1 : 0) ^ (type.IsCOMObject ? 2 : 0)
                 ^ (type.IsContextful ? 4 : 0) ^ (type.IsMarshalByRef ? 8 : 0)
                 ^ (type.IsSecurityCritical ? 16 : 0) ^ (type.IsSecuritySafeCritical ? 32 : 0)
                 ^ (type.IsSecurityTransparent ? 64 : 0);
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static void Throw(Exception error) => throw error;

    public static int MethodFlags(int x)
    {
        try { Throw(new Exception()); }
        catch (Exception e)
        {
            var m = e.TargetSite!;
            return x ^ (m.IsSecurityCritical ? 1 : 0) ^ (m.IsSecuritySafeCritical ? 2 : 0)
                     ^ (m.IsSecurityTransparent ? 4 : 0);
        }
        return -1;
    }

    public static int Contracts(int x)
    {
        var a = new DataContractAttribute();
        var b = new DataContractAttribute();
        if (x != 0) a.IsReference = x > 0;
        if (x != 1) a.Name = x == 0 ? null : "abc";
        if (x != -1) a.Namespace = "ns";
        return x ^ (a.IsReference ? 1 : 0) ^ (a.IsReferenceSetExplicitly ? 2 : 0)
                 ^ (a.IsNameSetExplicitly ? 4 : 0) ^ (a.IsNamespaceSetExplicitly ? 8 : 0)
                 ^ (a.Name == "abc" ? 16 : 0) ^ (a.Namespace == "ns" ? 32 : 0)
                 ^ (b.IsNameSetExplicitly ? 64 : 0);
    }

    public static int Collections(int x)
    {
        var a = new CollectionDataContractAttribute();
        if (x != 0) { a.IsReference = x == 1; a.Namespace = "ns"; }
        if (x < 0) { a.Name = "N"; a.ValueName = null; }
        if (x > 0) { a.ItemName = "item"; a.KeyName = "key"; }
        return x ^ (a.IsReference ? 1 : 0) ^ (a.IsReferenceSetExplicitly ? 2 : 0)
                 ^ (a.IsNameSetExplicitly ? 4 : 0) ^ (a.IsNamespaceSetExplicitly ? 8 : 0)
                 ^ (a.IsItemNameSetExplicitly ? 16 : 0) ^ (a.IsKeyNameSetExplicitly ? 32 : 0)
                 ^ (a.IsValueNameSetExplicitly ? 64 : 0) ^ (a.Name == "N" ? 128 : 0)
                 ^ (a.Namespace == "ns" ? 256 : 0) ^ (a.ItemName == "item" ? 512 : 0)
                 ^ (a.KeyName == "key" ? 1024 : 0) ^ (a.ValueName == null ? 2048 : 0);
    }

    public static int Members(int x)
    {
        var a = new DataMemberAttribute();
        var field = new EnumMemberAttribute();
        if (x != 0) { a.Name = "name"; field.Value = x > 0 ? "item" : null; }
        if (x >= 0) { a.Order = x; a.IsRequired = true; a.EmitDefaultValue = false; }
        return x ^ a.Order ^ (a.Name == "name" ? 1 : 0) ^ (a.IsNameSetExplicitly ? 2 : 0)
                 ^ (a.IsRequired ? 4 : 0) ^ (a.EmitDefaultValue ? 8 : 0)
                 ^ (field.IsValueSetExplicitly ? 16 : 0) ^ (field.Value == "item" ? 32 : 0);
    }

    public static int InvalidOrder(int x)
    {
        var a = new DataMemberAttribute { Order = 3 };
        try { a.Order = x; }
        catch (System.Runtime.Serialization.InvalidDataContractException) { return a.Order; }
        return a.Order;
    }

    public static int ContractsNamespace(int x)
    {
        var a = new ContractNamespaceAttribute("urn") { ClrNamespace = x < 0 ? "ns" : null };
        var b = new KnownTypeAttribute(typeof(int));
        var c = new KnownTypeAttribute("Name");
        return x ^ (a.ClrNamespace == "ns" ? 1 : 0) ^ (a.ContractNamespace == "urn" ? 2 : 0)
                 ^ (b.Type == typeof(int) ? 4 : 0) ^ (b.MethodName == null ? 8 : 0)
                 ^ (c.Type == null ? 16 : 0) ^ (c.MethodName == "Name" ? 32 : 0);
    }

    public static int Serializers(int x)
    {
        var a = new OptionalFieldAttribute();
        if (x > 0) a.VersionAdded = x;
        _ = new NonSerializedAttribute();
        _ = new SerializableAttribute();
        _ = new OnDeserializedAttribute();
        _ = new OnDeserializingAttribute();
        _ = new OnSerializedAttribute();
        _ = new OnSerializingAttribute();
        _ = new IgnoreDataMemberAttribute();
        return x ^ a.VersionAdded;
    }

    public static int JsonFields(int x)
    {
        var a = new JsonPropertyNameAttribute("name");
        var b = new JsonPropertyOrderAttribute(x);
        var c = new JsonIgnoreAttribute();
        if (x > 0) c.Condition = JsonIgnoreCondition.WhenWritingDefault;
        var d = new JsonStringEnumMemberNameAttribute("serialized");
        return x ^ (a.Name == "name" ? 1 : 0) ^ (b.Order << 1)
                 ^ ((int)c.Condition << 6) ^ (d.Name == "serialized" ? 1024 : 0);
    }

    public static int JsonStructure(int x)
    {
        var a = new JsonPolymorphicAttribute();
        if (x != 0)
        {
            a.IgnoreUnrecognizedTypeDiscriminators = x > 0;
            a.TypeDiscriminatorPropertyName = "kind";
            a.UnknownDerivedTypeHandling = JsonUnknownDerivedTypeHandling.FallBackToBaseType;
        }
        _ = new JsonConstructorAttribute();
        _ = new JsonIncludeAttribute();
        _ = new JsonRequiredAttribute();
        _ = new JsonExtensionDataAttribute();
        return x ^ (a.IgnoreUnrecognizedTypeDiscriminators ? 16 : 0)
                 ^ (a.TypeDiscriminatorPropertyName == "kind" ? 32 : 0) ^ (int)a.UnknownDerivedTypeHandling;
    }

    public static int JsonOptions(int x)
    {
        var a = new JsonNumberHandlingAttribute(x < 0 ? JsonNumberHandling.WriteAsString :
            JsonNumberHandling.AllowReadingFromString);
        var b = new JsonObjectCreationHandlingAttribute(x > 0 ? JsonObjectCreationHandling.Populate :
            JsonObjectCreationHandling.Replace);
        var c = new JsonUnmappedMemberHandlingAttribute(x == 0 ? JsonUnmappedMemberHandling.Disallow :
            JsonUnmappedMemberHandling.Skip);
        return x ^ (int)a.Handling ^ ((int)b.Handling << 5) ^ ((int)c.UnmappedMemberHandling << 10);
    }

    public static int Diagnostics(int x)
    {
        _ = new DebuggerHiddenAttribute();
        _ = new DebuggerStepThroughAttribute();
        _ = new DebuggerNonUserCodeAttribute();
        _ = new DebuggerStepperBoundaryAttribute();
        _ = new DebuggerDisableUserUnhandledExceptionsAttribute();
        _ = new StackTraceHiddenAttribute();
        var a = new ConditionalAttribute("DEBUG");
        var b = new DebuggerBrowsableAttribute(x < 0 ? DebuggerBrowsableState.Never : DebuggerBrowsableState.RootHidden);
        return x ^ (a.ConditionString == "DEBUG" ? 16 : 0) ^ (int)b.State;
    }

    public static int Coverage(int x)
    {
        var a = new ExcludeFromCodeCoverageAttribute();
        var b = new ExperimentalAttribute("ABC");
        var c = new DynamicallyAccessedMembersAttribute(DynamicallyAccessedMemberTypes.PublicFields);
        var d = new FeatureGuardAttribute(typeof(int));
        if (x > 0) { a.Justification = "test"; b.Message = "why"; b.UrlFormat = "url"; }
        return x ^ (a.Justification == "test" ? 1 : 0) ^ (b.Message == "why" ? 2 : 0)
                 ^ (b.DiagnosticId == "ABC" ? 4 : 0) ^ (b.UrlFormat == "url" ? 8 : 0)
                 ^ ((int)c.MemberTypes << 6) ^ (d.FeatureType == typeof(int) ? 32 : 0);
    }

    public static int Requirements(int x)
    {
        var a = new RequiresAssemblyFilesAttribute();
        var b = new RequiresAssemblyFilesAttribute("files");
        var c = new RequiresPreviewFeaturesAttribute();
        var d = new RequiresPreviewFeaturesAttribute("api");
        if (x < 0) { a.Url = "path"; c.Url = "web"; }
        return x ^ (a.Url == "path" ? 1 : 0) ^ (b.Message == "files" ? 2 : 0)
                 ^ (c.Url == "web" ? 4 : 0) ^ (d.Message == "api" ? 8 : 0)
                 ^ (a.Message == null ? 16 : 0) ^ (c.Message == null ? 32 : 0);
    }

    public static int CodeRequirements(int x)
    {
        var a = new RequiresDynamicCodeAttribute("dynamic");
        var b = new RequiresUnreferencedCodeAttribute("trim");
        if (x < 0) { a.Url = "why"; b.Url = "how"; }
        return x ^ (a.Url == "why" ? 1 : 0) ^ (b.Url == "how" ? 2 : 0)
                 ^ (a.Message == "dynamic" ? 4 : 0) ^ (b.Message == "trim" ? 8 : 0)
                 ^ (a.ExcludeStatics ? 16 : 0) ^ (b.ExcludeStatics ? 32 : 0);
    }

    public static int SuppressMessage(int x)
    {
        var a = new SuppressMessageAttribute("group", "id");
        if (x < 0) { a.Scope = "type"; a.Target = "T"; }
        if (x > 0) { a.Justification = "why"; a.MessageId = "msg"; }
        return x ^ (a.Category == "group" ? 1 : 0) ^ (a.CheckId == "id" ? 2 : 0)
                 ^ (a.Scope == "type" ? 4 : 0) ^ (a.Target == "T" ? 8 : 0)
                 ^ (a.Justification == "why" ? 16 : 0) ^ (a.MessageId == "msg" ? 32 : 0);
    }

    public static int UnconditionalSuppressMessage(int x)
    {
        var a = new UnconditionalSuppressMessageAttribute("group", "id");
        if (x < 0) { a.Scope = "type"; a.Target = "T"; }
        if (x > 0) { a.Justification = "why"; a.MessageId = "msg"; }
        return x ^ (a.Category == "group" ? 1 : 0) ^ (a.CheckId == "id" ? 2 : 0)
                 ^ (a.Scope == "type" ? 4 : 0) ^ (a.Target == "T" ? 8 : 0)
                 ^ (a.Justification == "why" ? 16 : 0) ^ (a.MessageId == "msg" ? 32 : 0);
    }

    public static int CodeContracts(int x)
    {
        _ = new ContractAbbreviatorAttribute();
        _ = new ContractArgumentValidatorAttribute();
        _ = new ContractInvariantMethodAttribute();
        _ = new ContractReferenceAssemblyAttribute();
        _ = new ContractRuntimeIgnoredAttribute();
        _ = new PureAttribute();
        var a = new ContractVerificationAttribute(x < 0);
        var b = new ContractPublicPropertyNameAttribute("code");
        var c = new ContractClassAttribute(typeof(int));
        var d = new ContractClassForAttribute(typeof(string));
        return x ^ (a.Value ? 1 : 0) ^ (b.Name == "code" ? 2 : 0)
                 ^ (c.TypeContainingContracts == typeof(int) ? 4 : 0)
                 ^ (d.TypeContractsAreFor == typeof(string) ? 8 : 0);
    }

    public static int EventData(int x)
    {
        _ = new EventIgnoreAttribute();
        _ = new NonEventAttribute();
        var a = new EventDataAttribute();
        var b = new EventSourceAttribute();
        if (x > 0)
        {
            a.Name = "data";
            b.Name = "source";
            b.Guid = "id";
            b.LocalizationResources = "resource";
        }
        return x ^ (a.Name == "data" ? 1 : 0) ^ (b.Name == "source" ? 2 : 0)
                 ^ (b.Guid == "id" ? 4 : 0) ^ (b.LocalizationResources == "resource" ? 8 : 0);
    }

    public static int OptionalVersion(int x)
    {
        var field = new OptionalFieldAttribute { VersionAdded = 2 };
        try { field.VersionAdded = x; }
        catch (ArgumentException) { return x ^ field.VersionAdded; }
        return field.VersionAdded;
    }

    public static int InvalidJsonHandling(int x)
    {
        try
        {
            var a = new JsonNumberHandlingAttribute((JsonNumberHandling)x);
            return x ^ ((int)a.Handling << 1);
        }
        catch (ArgumentOutOfRangeException) { return x ^ 73; }
    }

    public static int InvalidCreation(int x)
    {
        try
        {
            var a = new JsonObjectCreationHandlingAttribute((JsonObjectCreationHandling)x);
            return x ^ ((int)a.Handling << 2);
        }
        catch (ArgumentOutOfRangeException) { return x ^ 41; }
    }

    public static int InvalidBrowserState(int x)
    {
        try
        {
            var a = new DebuggerBrowsableAttribute((DebuggerBrowsableState)x);
            return x ^ ((int)a.State << 2);
        }
        catch (ArgumentOutOfRangeException) { return x ^ 57; }
    }
}
