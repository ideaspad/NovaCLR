using System;
using System.Collections.Immutable;
using System.Globalization;
using System.IO;
using System.Reflection.Metadata;
using System.Reflection.Metadata.Ecma335;
using System.Reflection.PortableExecutable;

// This assembly never references or executes Shapes.dll. SignatureDecoder
// determines the grammar; the provider only serializes its callbacks.
internal sealed class Oracle : ISignatureTypeProvider<string, object>
{
    public string GetPrimitiveType(PrimitiveTypeCode type) => $"p{(int)type}";
    public string GetArrayType(string type, ArrayShape shape) =>
        $"array({type};{shape.Rank};{string.Join(',', shape.Sizes)};{string.Join(',', shape.LowerBounds)})";
    public string GetSZArrayType(string type) => $"vector({type})";
    public string GetByReferenceType(string type) => $"byref({type})";
    public string GetPointerType(string type) => $"ptr({type})";
    // Only legal in local signatures, emitted by the method_signatures fixture.
    public string GetPinnedType(string type) => $"pinned({type})";
    public string GetModifiedType(string modifier, string type, bool required) =>
        $"{(required ? "req" : "opt")}({modifier};{type})";
    public string GetGenericTypeParameter(object context, int index) => $"!{index}";
    public string GetGenericMethodParameter(object context, int index) => $"!!{index}";
    public string GetGenericInstantiation(string type, ImmutableArray<string> arguments) =>
        $"inst({type};{string.Join(',', arguments)})";
    public string GetFunctionPointerType(MethodSignature<string> signature) =>
        $"fn({signature.Header.RawValue};{signature.RequiredParameterCount};" +
        $"{signature.ReturnType};{string.Join(',', signature.ParameterTypes)})";
    public string GetTypeFromDefinition(MetadataReader reader, TypeDefinitionHandle handle, byte kind) =>
        $"t{kind}:{MetadataTokens.GetToken(handle)}";
    public string GetTypeFromReference(MetadataReader reader, TypeReferenceHandle handle, byte kind) =>
        $"t{kind}:{MetadataTokens.GetToken(handle)}";
    public string GetTypeFromSpecification(MetadataReader reader, object context,
                                            TypeSpecificationHandle handle, byte kind) =>
        throw new InvalidDataException("Unexpected recursive specification");

    public static void Main(string[] args)
    {
        CultureInfo.CurrentCulture = CultureInfo.InvariantCulture;
        using var input = File.OpenRead(args[0]);
        using var pe = new PEReader(input);
        MetadataReader reader = pe.GetMetadataReader();
        using var output = File.CreateText(args[1]);
        var provider = new Oracle();
        int types = reader.GetTableRowCount(TableIndex.TypeSpec);
        int methods = reader.GetTableRowCount(TableIndex.MethodSpec);
        var mvid = reader.GetGuid(reader.GetModuleDefinition().Mvid);
        output.WriteLine($"{Convert.ToHexString(mvid.ToByteArray())} {types} {methods}");
        for (int row = 1; row <= types; ++row)
        {
            var handle = MetadataTokens.TypeSpecificationHandle(row);
            var spec = reader.GetTypeSpecification(handle);
            output.WriteLine($"{MetadataTokens.GetToken(handle)} 0 {spec.DecodeSignature(provider, null)}");
        }
        for (int row = 1; row <= methods; ++row)
        {
            var handle = MetadataTokens.MethodSpecificationHandle(row);
            var spec = reader.GetMethodSpecification(handle);
            output.WriteLine($"{MetadataTokens.GetToken(handle)} {MetadataTokens.GetToken(spec.Method)} " +
                             string.Join(',', spec.DecodeSignature(provider, null)));
        }
        Console.WriteLine($".NET {Environment.Version}: {types} TypeSpec, {methods} MethodSpec");
    }
}
