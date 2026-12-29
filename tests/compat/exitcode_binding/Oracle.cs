using System.Buffers.Binary;
using System.Reflection;
using System.Reflection.Metadata;
using System.Reflection.Metadata.Ecma335;
using System.Reflection.PortableExecutable;
using System.Runtime.Loader;
using System.Security.Cryptography;

// Only this metadata reader runs. Neither the wrappers nor the resolved methods are invoked.
sealed class Image : IDisposable
{
    private readonly PEReader pe;
    public readonly MetadataReader Reader;
    public readonly string Name;
    public readonly string Identity;
    public readonly Guid Mvid;
    public readonly string Hash;
    public string GuidBytes => Convert.ToHexString(Mvid.ToByteArray());

    public Image(string path)
    {
        using var input = File.OpenRead(path);
        Hash = Convert.ToHexString(SHA256.HashData(input));
        input.Position = 0;
        pe = new PEReader(input, PEStreamOptions.PrefetchEntireImage);
        Reader = pe.GetMetadataReader();
        var assembly = Reader.GetAssemblyDefinition();
        Name = Reader.GetString(assembly.Name);
        Identity = AssemblyName.GetAssemblyName(path).FullName + ", Flags=" + ((int)assembly.Flags & ~1);
        Mvid = Reader.GetGuid(Reader.GetModuleDefinition().Mvid);
        Console.WriteLine($"image\t{Identity}\t{GuidBytes}\t{Hash}");
    }

    public string Scope(AssemblyReferenceHandle handle)
    {
        var reference = Reader.GetAssemblyReference(handle);
        return reference.GetAssemblyName().FullName + ", Flags=" + (int)reference.Flags;
    }

    public string Signature(BlobHandle signature) => Convert.ToHexString(Reader.GetBlobBytes(signature));
    public void Dispose() => pe.Dispose();
}

static class Program
{
    private static string Token(EntityHandle handle) => MetadataTokens.GetToken(handle).ToString("X8");

    private static void Site(Image source, Type entry, string name, int il, Image[] facades, Image core)
    {
        var caller = entry.GetMethod(name, BindingFlags.Public | BindingFlags.Static)
            ?? throw new MissingMethodException(name);
        byte[] body = caller.GetMethodBody()?.GetILAsByteArray() ?? throw new InvalidDataException(name);
        if (caller.Module.ModuleVersionId != source.Mvid || body[il] != 0x28)
            throw new InvalidDataException("Unexpected caller or opcode");
        int operand = BinaryPrimitives.ReadInt32LittleEndian(body.AsSpan(il + 1));
        var md = source.Reader;
        var member = md.GetMemberReference((MemberReferenceHandle)MetadataTokens.Handle(operand));
        var owner = md.GetTypeReference((TypeReferenceHandle)member.Parent);
        string scope = source.Scope((AssemblyReferenceHandle)owner.ResolutionScope);
        string type = md.GetString(owner.Namespace) + "." + md.GetString(owner.Name);
        string method = md.GetString(member.Name);
        string signature = source.Signature(member.Signature);
        var facade = facades.Single(item => item.Identity == scope);
        var export = facade.Reader.ExportedTypes.Single(handle =>
        {
            var row = facade.Reader.GetExportedType(handle);
            return row.IsForwarder &&
                facade.Reader.GetString(row.Namespace) + "." + facade.Reader.GetString(row.Name) == type;
        });
        var target = facade.Reader.GetExportedType(export).Implementation;
        string destination = facade.Scope((AssemblyReferenceHandle)target);
        MethodBase actual = caller.Module.ResolveMethod(operand) ?? throw new MissingMethodException(method);
        var definition = core.Reader.GetMethodDefinition((MethodDefinitionHandle)MetadataTokens.Handle(actual.MetadataToken));
        string defined = core.Signature(definition.Signature);
        if (destination != core.Identity || actual.Module != typeof(object).Module ||
            actual.Module.ModuleVersionId != core.Mvid || !actual.IsPublic || !actual.IsStatic ||
            actual.DeclaringType?.FullName != type || actual.Name != method || signature != defined ||
            actual.DeclaringType.MetadataToken != MetadataTokens.GetToken(definition.GetDeclaringType()) ||
            definition.ImplAttributes != MethodImplAttributes.InternalCall || definition.RelativeVirtualAddress != 0)
            throw new InvalidDataException("Unexpected target " + method);
        Console.WriteLine(string.Join("\t", "site", source.Name, name, $"{caller.MetadataToken:X8}",
            Convert.ToHexString(caller.Module.ResolveSignature(caller.MetadataToken)), $"IL_{il:X4}",
            $"{operand:X8}", Token(member.Parent), Token(owner.ResolutionScope), scope, type, method,
            signature, Token(export), Token(target), destination, Token(definition.GetDeclaringType()),
            $"{actual.MetadataToken:X8}", defined, $"{(int)definition.Attributes:X4}",
            $"{(int)definition.ImplAttributes:X4}", core.GuidBytes));
    }

    public static void Main(string[] args)
    {
        using var original = new Image(args[0]);
        using var renamed = new Image(args[1]);
        using var runtime = new Image(args[2]);
        using var interop = new Image(args[3]);
        using var core = new Image(args[4]);
        Image[] inputs = [original, renamed, runtime, interop, core];
        var platform = inputs.SelectMany(item => item.Reader.AssemblyReferences.Select(item.Scope))
            .Except(inputs.Select(item => item.Identity)).Order(StringComparer.Ordinal);
        File.WriteAllLines(args[5], platform);

        var left = new AssemblyLoadContext("original", isCollectible: true);
        var right = new AssemblyLoadContext("renamed", isCollectible: true);
        try
        {
            using var one = File.OpenRead(args[0]);
            using var two = File.OpenRead(args[1]);
            Type a = left.LoadFromStream(one).GetType("Entry", throwOnError: true)!;
            Type b = right.LoadFromStream(two).GetType("Entry", throwOnError: true)!;
            if (a == b || AssemblyLoadContext.GetLoadContext(a.Assembly) != left ||
                AssemblyLoadContext.GetLoadContext(b.Assembly) != right)
                throw new InvalidDataException("Caller isolation");
            foreach (string request in args.Skip(6))
            {
                var fields = request.Split(',');
                bool first = fields[0] == "0";
                Site(first ? original : renamed, first ? a : b, fields[1], int.Parse(fields[2]),
                    [runtime, interop], core);
            }
        }
        finally
        {
            left.Unload();
            right.Unload();
        }
    }
}
