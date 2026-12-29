using System;
using System.Runtime.Serialization;
using System.Runtime.Serialization.Json;
using System.Text.Json;
using System.Text.Json.Serialization;
using System.Text.Json.Serialization.Metadata;

public static class Xml29Cases
{
    public static int ContractSettings(int x)
    {
        var a = new DataContractSerializerSettings();
        var b = new DataContractJsonSerializerSettings();
        if (a.MaxItemsInObjectGraph != b.MaxItemsInObjectGraph || b.RootName != null ||
            b.UseSimpleDictionaryFormat || a.PreserveObjectReferences) return -1;
        a.IgnoreExtensionDataObject = x < 0;
        a.SerializeReadOnlyTypes = true;
        a.PreserveObjectReferences = x != 0;
        b.IgnoreExtensionDataObject = !a.IgnoreExtensionDataObject;
        b.SerializeReadOnlyTypes = !a.SerializeReadOnlyTypes;
        b.UseSimpleDictionaryFormat = a.PreserveObjectReferences;
        b.RootName = x == 0 ? "" : "r";
        b.EmitTypeInformation = (EmitTypeInformation)x;
        int max = b.MaxItemsInObjectGraph;
        b.MaxItemsInObjectGraph = x;
        a.MaxItemsInObjectGraph = ~x;
        return unchecked(max + a.MaxItemsInObjectGraph + 3 * b.MaxItemsInObjectGraph +
            (b.IgnoreExtensionDataObject ? 7 : 13) + (b.SerializeReadOnlyTypes ? 2 : 17) +
            (b.UseSimpleDictionaryFormat ? 19 : 3) + b.RootName.Length + 5 * (int)b.EmitTypeInformation);
    }

    public static int Polymorphism(int x)
    {
        var p = new JsonPolymorphismOptions();
        int initial = p.TypeDiscriminatorPropertyName.Length;
        p.IgnoreUnrecognizedTypeDiscriminators = x < 0;
        p.UnknownDerivedTypeHandling = (JsonUnknownDerivedTypeHandling)x;
        p.TypeDiscriminatorPropertyName = x == 0 ? null : "kind";
        return unchecked(initial + (int)p.UnknownDerivedTypeHandling * 7 +
            (p.IgnoreUnrecognizedTypeDiscriminators ? 11 : 2) + p.TypeDiscriminatorPropertyName.Length);
    }

    public static int Defaults(int x)
    {
        var d = JsonSerializerOptions.Default;
        var s = JsonSerializerOptions.Strict;
        var w = JsonSerializerOptions.Web;
        if (!d.IsReadOnly || !s.IsReadOnly || !w.IsReadOnly ||
            !s.RespectNullableAnnotations || !s.RespectRequiredConstructorParameters ||
            s.AllowDuplicateProperties || !w.PropertyNameCaseInsensitive) return -1;
        var a = new JsonSerializerOptions(x < 0 ? JsonSerializerDefaults.Strict : JsonSerializerDefaults.Web);
        var b = new JsonSerializerOptions(s);
        b.AllowDuplicateProperties = true;
        b.RespectNullableAnnotations = false;
        b.RespectRequiredConstructorParameters = false;
        b.UnmappedMemberHandling = JsonUnmappedMemberHandling.Skip;
        return unchecked(d.DefaultBufferSize + d.IndentSize + d.IndentCharacter +
            (int)w.NumberHandling + 3 * (int)s.UnmappedMemberHandling +
            (a.AllowDuplicateProperties ? 11 : 13) + (int)a.NumberHandling +
            (b.IsReadOnly || s.AllowDuplicateProperties ? 77 : 111) + x);
    }

    public static int Fields(int x)
    {
        var p = new JsonSerializerOptions();
        p.AllowOutOfOrderMetadataProperties = x > 0;
        p.AllowTrailingCommas = x != 0;
        p.IgnoreReadOnlyFields = x <= 0;
        p.IgnoreReadOnlyProperties = x == 0;
        p.IncludeFields = true;
        p.WriteIndented = true;
        p.DefaultBufferSize = (x & 31) + 1;
        p.MaxDepth = x & int.MaxValue;
        p.IndentCharacter = '\t';
        p.IndentSize = x & 127;
        p.NewLine = x > 0 ? "\n" : "\r\n";
        p.NumberHandling = (JsonNumberHandling)(x & 7);
        p.PropertyNameCaseInsensitive = x < 0;
        p.ReadCommentHandling = JsonCommentHandling.Skip;
        p.PreferredObjectCreationHandling = JsonObjectCreationHandling.Populate;
        p.UnknownTypeHandling = (JsonUnknownTypeHandling)x;
        p.DefaultIgnoreCondition = JsonIgnoreCondition.WhenWritingNull;
        var b = new JsonSerializerOptions(p);
        p.MaxDepth = 5;
        if (!b.WriteIndented || !b.IncludeFields || b.AllowOutOfOrderMetadataProperties == b.IgnoreReadOnlyFields ||
            b.AllowTrailingCommas == b.IgnoreReadOnlyProperties) return -5;
        return unchecked(b.DefaultBufferSize + 3 * b.MaxDepth + b.IndentCharacter + b.IndentSize +
            7 * b.NewLine.Length + 13 * (int)b.NumberHandling + (b.PropertyNameCaseInsensitive ? 101 : 11) +
            (int)b.ReadCommentHandling + 5 * (int)b.PreferredObjectCreationHandling +
            (int)b.UnknownTypeHandling + 17 * (int)b.DefaultIgnoreCondition);
    }

    public static int Rejection(int x)
    {
        var p = new JsonSerializerOptions();
        int status = 0;
        try { p.MaxDepth = x; }
        catch (ArgumentOutOfRangeException) { status |= 1; }
        try { p.DefaultBufferSize = x; }
        catch (ArgumentException) { status |= 2; }
        try { p.IndentSize = x; }
        catch (ArgumentOutOfRangeException) { status |= 4; }
        try { p.NewLine = "\r"; }
        catch (ArgumentOutOfRangeException) { status |= 8; }
        try { p.ReadCommentHandling = JsonCommentHandling.Allow; }
        catch (ArgumentOutOfRangeException) { status |= 16; }
        try { p.MakeReadOnly(); }
        catch (InvalidOperationException) { status |= 32; }
        try { JsonSerializerOptions.Default.WriteIndented = true; }
        catch (InvalidOperationException) { status |= 64; }
        return unchecked(status + p.DefaultBufferSize + p.MaxDepth + p.IndentSize + (p.IsReadOnly ? 250 : 0));
    }

    [Obsolete("Exercise legacy IgnoreNullValues interaction with DefaultIgnoreCondition.")]
    public static int Freeze(int x)
    {
        var p = new JsonSerializerOptions();
        p.IgnoreNullValues = x < 0;
        int status = 0;
        try { p.DefaultIgnoreCondition = JsonIgnoreCondition.WhenWritingDefault; }
        catch (InvalidOperationException) { status += 1; }
        try { p.MakeReadOnly(x != 0); }
        catch (InvalidOperationException) { status += 2; }
        try { p.IndentCharacter = 'x'; }
        catch (ArgumentOutOfRangeException) { status += 4; }
        try { p.DefaultBufferSize = -1; }
        catch (InvalidOperationException) { status += 8; }
        catch (ArgumentException) { status += 16; }
        return status + (p.IsReadOnly ? 32 : 0) + (p.IgnoreNullValues ? 64 : 0);
    }
}
