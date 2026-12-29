#pragma warning disable SYSLIB0003, SYSLIB0004, CS0618
using System;
using System.ComponentModel.DataAnnotations.Schema;
using System.Data.Common;
using System.Resources;
using System.Runtime.CompilerServices;
using System.Runtime.InteropServices;
using System.Runtime.InteropServices.Marshalling;
using System.Runtime.Versioning;
using System.Security;
using System.Text.Json;
using System.Text.Json.Serialization;
using System.Text.RegularExpressions;

public static class Reflection28Cases
{
    public static int JsonDefaults(int x)
    {
        var a = new JsonSourceGenerationOptionsAttribute(x < 0 ? JsonSerializerDefaults.Web : JsonSerializerDefaults.General);
        var b = new JsonSourceGenerationOptionsAttribute();
        if (x > 0)
        {
            a.PropertyNamingPolicy = JsonKnownNamingPolicy.SnakeCaseLower;
            a.NumberHandling = JsonNumberHandling.WriteAsString;
            a.PropertyNameCaseInsensitive = true;
        }
        return x ^ (a.PropertyNameCaseInsensitive ? 1 : 0) ^ ((int)a.PropertyNamingPolicy << 3)
                 ^ ((int)a.NumberHandling << 7) ^ (b.PropertyNameCaseInsensitive ? 2048 : 0)
                 ^ ((int)b.PropertyNamingPolicy << 14) ^ ((int)b.NumberHandling << 18);
    }

    public static int InvalidDefaults(int x)
    {
        try
        {
            var a = new JsonSourceGenerationOptionsAttribute((JsonSerializerDefaults)x);
            return x ^ (a.PropertyNameCaseInsensitive ? 3 : 1);
        }
        catch (ArgumentOutOfRangeException) { return x ^ 42; }
    }

    public static int JsonLayout(int x)
    {
        var a = new JsonSourceGenerationOptionsAttribute();
        if (x != 0)
        {
            a.WriteIndented = x < 0;
            a.DefaultBufferSize = x;
            a.MaxDepth = x & 127;
            a.IndentCharacter = '\t';
            a.IndentSize = 3;
            a.NewLine = "\n";
        }
        return x ^ (a.WriteIndented ? 1 : 0) ^ (a.DefaultBufferSize << 1) ^ (a.MaxDepth << 5)
                 ^ (a.IndentCharacter << 12) ^ (a.IndentSize << 19) ^ (a.NewLine == "\n" ? 0x400000 : 0);
    }

    public static int JsonSwitches(int x)
    {
        var a = new JsonSourceGenerationOptionsAttribute();
        if (x <= 0)
        {
            a.AllowDuplicateProperties = x == 0;
            a.AllowOutOfOrderMetadataProperties = true;
            a.AllowTrailingCommas = x < 0;
            a.IgnoreReadOnlyFields = true;
            a.IgnoreReadOnlyProperties = x != -1;
            a.IncludeFields = x == -1;
            a.RespectNullableAnnotations = true;
            a.RespectRequiredConstructorParameters = x != 0;
            a.UseStringEnumConverter = true;
        }
        return x ^ (a.AllowDuplicateProperties ? 1 : 0) ^ (a.AllowOutOfOrderMetadataProperties ? 2 : 0)
                 ^ (a.AllowTrailingCommas ? 4 : 0) ^ (a.IgnoreReadOnlyFields ? 8 : 0)
                 ^ (a.IgnoreReadOnlyProperties ? 16 : 0) ^ (a.IncludeFields ? 32 : 0)
                 ^ (a.RespectNullableAnnotations ? 64 : 0) ^ (a.RespectRequiredConstructorParameters ? 128 : 0)
                 ^ (a.UseStringEnumConverter ? 256 : 0);
    }

    public static int JsonPolicies(int x)
    {
        var a = new JsonSourceGenerationOptionsAttribute();
        if (x != 0)
        {
            a.DefaultIgnoreCondition = JsonIgnoreCondition.WhenWritingNull;
            a.DictionaryKeyPolicy = JsonKnownNamingPolicy.CamelCase;
            a.GenerationMode = JsonSourceGenerationMode.Metadata;
            a.PreferredObjectCreationHandling = JsonObjectCreationHandling.Populate;
            a.ReadCommentHandling = JsonCommentHandling.Skip;
            a.ReferenceHandler = JsonKnownReferenceHandler.Preserve;
            a.UnknownTypeHandling = JsonUnknownTypeHandling.JsonNode;
            a.UnmappedMemberHandling = JsonUnmappedMemberHandling.Disallow;
        }
        return x ^ (int)a.DefaultIgnoreCondition ^ ((int)a.DictionaryKeyPolicy << 4)
                 ^ ((int)a.GenerationMode << 8) ^ ((int)a.PreferredObjectCreationHandling << 12)
                 ^ ((int)a.ReadCommentHandling << 16) ^ ((int)a.ReferenceHandler << 20)
                 ^ ((int)a.UnknownTypeHandling << 24) ^ ((int)a.UnmappedMemberHandling << 28);
    }

    public static int JsonType(int x)
    {
        var a = new JsonSerializableAttribute(typeof(int));
        if (x > 0) { a.TypeInfoPropertyName = "number"; a.GenerationMode = JsonSourceGenerationMode.Serialization; }
        return x ^ (int)a.GenerationMode ^ (a.TypeInfoPropertyName == "number" ? 8 : 0);
    }

    public static int Pattern(int x)
    {
        var a = new GeneratedRegexAttribute("a");
        var b = new GeneratedRegexAttribute("b", RegexOptions.IgnoreCase);
        var c = new GeneratedRegexAttribute("c", RegexOptions.Multiline, x);
        var d = new GeneratedRegexAttribute("d", RegexOptions.Compiled, x < 0 ? null : "tr");
        var e = new GeneratedRegexAttribute("e", RegexOptions.ECMAScript, 13, "en");
        return x ^ (a.Pattern == "a" ? 1 : 0) ^ (a.CultureName == "" ? 2 : 0)
                 ^ ((int)b.Options << 3) ^ (b.MatchTimeoutMilliseconds << 8)
                 ^ (c.MatchTimeoutMilliseconds << 9) ^ (d.CultureName == "tr" ? 16 : 0)
                 ^ (d.MatchTimeoutMilliseconds << 13) ^ (e.CultureName == "en" ? 32 : 0);
    }

    public static int Resources(int x)
    {
        var a = new NeutralResourcesLanguageAttribute("en");
        var b = new NeutralResourcesLanguageAttribute("es", UltimateResourceFallbackLocation.Satellite);
        var c = new SatelliteContractVersionAttribute("1.0");
        var d = new TargetFrameworkAttribute("net10.0");
        if (x != 0) d.FrameworkDisplayName = "title";
        return x ^ (a.CultureName == "en" ? 1 : 0) ^ ((int)a.Location << 1) ^ ((int)b.Location << 2)
                 ^ (c.Version == "1.0" ? 8 : 0) ^ (d.FrameworkName == "net10.0" ? 16 : 0)
                 ^ (d.FrameworkDisplayName == "title" ? 32 : 0);
    }

    public static int ResourceScopeFlags(int x)
    {
        var a = new ResourceConsumptionAttribute(ResourceScope.Library);
        var b = new ResourceConsumptionAttribute(ResourceScope.Process, ResourceScope.Machine);
        var c = new ResourceExposureAttribute(ResourceScope.AppDomain);
        var d = new ComponentGuaranteesAttribute(ComponentGuaranteesOptions.Stable);
        return x ^ (int)a.ResourceScope ^ ((int)a.ConsumptionScope << 4)
                 ^ ((int)b.ResourceScope << 8) ^ ((int)b.ConsumptionScope << 12)
                 ^ ((int)c.ResourceExposureLevel << 16) ^ ((int)d.Guarantees << 22);
    }

    public static int CompilerMetadata(int x)
    {
        _ = new EnumeratorCancellationAttribute();
        var a = new AsyncMethodBuilderAttribute(x < 0 ? typeof(string) : typeof(int));
        var b = new CustomMarshallerAttribute(typeof(int), MarshalMode.ManagedToUnmanagedIn, typeof(string));
        return x ^ (a.BuilderType == typeof(int) ? 1 : 0) ^ (b.ManagedType == typeof(int) ? 2 : 0)
                 ^ (b.MarshallerType == typeof(string) ? 4 : 0) ^ ((int)b.MarshalMode << 4);
    }

    public static int ComMetadata(int x)
    {
        var a = new GeneratedComInterfaceAttribute();
        return x ^ (int)a.Options ^ ((int)a.StringMarshalling << 4)
                 ^ (a.StringMarshallingCustomType == null ? 16 : 0)
                 ^ (a.ExceptionToUnmanagedMarshaller == null ? 32 : 0);
    }

    public static int DatabaseMetadata(int x)
    {
        _ = new ComplexTypeAttribute();
        _ = new NotMappedAttribute();
        var a = new DbProviderSpecificTypePropertyAttribute(x < 0);
        try
        {
            var b = new DatabaseGeneratedAttribute((DatabaseGeneratedOption)x);
            return x ^ (int)b.DatabaseGeneratedOption ^ (a.IsProviderSpecificTypeProperty ? 4 : 0);
        }
        catch (ArgumentOutOfRangeException) { return x ^ 17; }
    }

    public static int LegacyMetadata(int x)
    {
        _ = new SecurityTransparentAttribute();
        _ = new SecuritySafeCriticalAttribute();
        _ = new SecurityTreatAsSafeAttribute();
        _ = new SuppressUnmanagedCodeSecurityAttribute();
        _ = new UnverifiableCodeAttribute();
        var a = new SecurityCriticalAttribute();
        var b = new SecurityCriticalAttribute(SecurityCriticalScope.Everything);
        var c = new SecurityRulesAttribute(SecurityRuleSet.Level2) { SkipVerificationInFullTrust = x < 0 };
        var d = new AllowPartiallyTrustedCallersAttribute();
        if (x > 0) d.PartialTrustVisibilityLevel = PartialTrustVisibilityLevel.NotVisibleByDefault;
        return x ^ (int)a.Scope ^ ((int)b.Scope << 1) ^ ((int)c.RuleSet << 3)
                 ^ (c.SkipVerificationInFullTrust ? 32 : 0) ^ ((int)d.PartialTrustVisibilityLevel << 6);
    }
}
