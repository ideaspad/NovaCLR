using System.Collections.Immutable;
using System.Reflection.Metadata;

// Assembly simple names are unique in the pinned inventory. The assembly rows
// retain their full identities, while each member also retains its original blob.
internal sealed class Signatures(MetadataReader metadata, string assembly)
    : ISignatureTypeProvider<string, int>
{
    internal static string Qualified(string ns, string name) => ns == "" ? name : ns + "." + name;

    internal string Name(TypeDefinitionHandle handle)
    {
        var type = metadata.GetTypeDefinition(handle);
        string name = metadata.GetString(type.Name);
        return type.IsNested ? Name(type.GetDeclaringType()) + "+" + name
            : Qualified(metadata.GetString(type.Namespace), name);
    }

    private string Reference(TypeReferenceHandle handle)
    {
        var type = metadata.GetTypeReference(handle);
        string name = metadata.GetString(type.Name);
        var scope = type.ResolutionScope;
        if (scope.Kind == HandleKind.TypeReference)
            return Reference((TypeReferenceHandle)scope) + "+" + name;
        string target = scope.Kind switch
        {
            HandleKind.AssemblyReference =>
                metadata.GetString(metadata.GetAssemblyReference((AssemblyReferenceHandle)scope).Name),
            HandleKind.ModuleDefinition => assembly,
            _ => throw new InvalidDataException("Unexpected TypeRef scope")
        };
        return $"[{target}]" + Qualified(metadata.GetString(type.Namespace), name);
    }

    internal string Type(EntityHandle handle) => handle.IsNil ? "" : handle.Kind switch
    {
        HandleKind.TypeDefinition => GetTypeFromDefinition(metadata, (TypeDefinitionHandle)handle, 0),
        HandleKind.TypeReference => Reference((TypeReferenceHandle)handle),
        HandleKind.TypeSpecification => GetTypeFromSpecification(metadata, 0, (TypeSpecificationHandle)handle, 0),
        _ => throw new InvalidDataException("Invalid type handle")
    };

    internal static string Method(MethodSignature<string> signature)
    {
        string parameters = string.Join(",", signature.ParameterTypes);
        return $"cc={signature.Header.RawValue:X2} arity={signature.GenericParameterCount} " +
               $"required={signature.RequiredParameterCount} ({parameters})->{signature.ReturnType}";
    }

    private static string Prefix(byte kind) => kind switch
    {
        0x11 => "valuetype ",
        0x12 => "class ",
        _ => ""
    };

    public string GetTypeFromDefinition(MetadataReader reader, TypeDefinitionHandle handle, byte kind)
        => Prefix(kind) + $"[{assembly}]" + Name(handle);
    public string GetTypeFromReference(MetadataReader reader, TypeReferenceHandle handle, byte kind)
        => Prefix(kind) + Reference(handle);
    public string GetTypeFromSpecification(MetadataReader reader, int context, TypeSpecificationHandle handle,
                                           byte kind)
        => reader.GetTypeSpecification(handle).DecodeSignature(this, context);
    public string GetPrimitiveType(PrimitiveTypeCode code) => code.ToString();
    public string GetArrayType(string element, ArrayShape shape)
        => $"{element}[rank={shape.Rank},sizes={string.Join(",", shape.Sizes)}," +
           $"bounds={string.Join(",", shape.LowerBounds)}]";
    public string GetSZArrayType(string element) => element + "[]";
    public string GetByReferenceType(string element) => element + "&";
    public string GetPointerType(string element) => element + "*";
    public string GetFunctionPointerType(MethodSignature<string> signature) => "fnptr " + Method(signature);
    public string GetGenericInstantiation(string type, ImmutableArray<string> arguments)
        => type + "<" + string.Join(",", arguments) + ">";
    public string GetGenericMethodParameter(int context, int index) => "!!" + index;
    public string GetGenericTypeParameter(int context, int index) => "!" + index;
    public string GetModifiedType(string modifier, string type, bool required)
        => (required ? "modreq(" : "modopt(") + modifier + ") " + type;
    public string GetPinnedType(string type) => "pinned " + type;
}
