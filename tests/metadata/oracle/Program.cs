using System.Globalization;
using System.Reflection;
using System.Reflection.Metadata;
using System.Reflection.Metadata.Ecma335;
using System.Reflection.PortableExecutable;
using System.Runtime.InteropServices;
using System.Security.Cryptography;

// Only inspect fixtures from fixtures.py. Never load the candidate assembly.
CultureInfo.CurrentCulture = CultureInfo.InvariantCulture;
Console.WriteLine($"System.Reflection.Metadata on {RuntimeInformation.FrameworkDescription}");
if (args.Length != 1)
    throw new ArgumentException("Expected the fixture root directory");

var original = Inspect("original", "Clamp", 2);
var before = Inspect("before", "Clamp", 1, 2);
var after = Inspect("after", "Clamp", 2, 1);
var renamed = Inspect("renamed", "Rebound", 2);
var modules = new[] { original, before, after, renamed };
if (modules.Select(m => m.Identity).Distinct().Count() != 1 ||
    modules.Select(m => m.Mvid).Distinct().Count() != modules.Length)
    throw new InvalidDataException("Expected the same assembly identity and four distinct modules");
if (before.Tokens[2] == after.Tokens[2])
    throw new InvalidDataException("Reordering did not move the two-argument MethodDef");

Observation Inspect(string variant, string expectedName, params int[] expectedCounts)
{
    string folder = Path.Combine(args[0], variant);
    byte[] image = File.ReadAllBytes(Path.Combine(folder, "Probe.dll"));
    using var pe = new PEReader(new MemoryStream(image));
    var md = pe.GetMetadataReader();
    var assembly = md.GetAssemblyDefinition();
    var module = md.GetModuleDefinition();
    if (assembly.Flags != 0)
        throw new InvalidDataException("Unexpected Probe assembly flags");
    string culture = md.GetString(assembly.Culture);
    string publicKey = Convert.ToHexString(md.GetBlobBytes(assembly.PublicKey));
    string identity = string.Join('\t', md.GetString(assembly.Name), assembly.Version.ToString(),
        culture.Length == 0 ? "-" : culture, publicKey.Length == 0 ? "-" : publicKey);
    string moduleName = md.GetString(module.Name);
    var mvid = md.GetGuid(module.Mvid);
    string digest = Convert.ToHexString(SHA256.HashData(image));
    Console.WriteLine($"{variant} SHA256={digest} MVID={mvid}");
    var rows = new List<string>();
    var tokens = new Dictionary<int, int>();
    foreach (var handle in md.MethodDefinitions)
    {
        var method = md.GetMethodDefinition(handle);
        string name = md.GetString(method.Name);
        if (name is not ("Clamp" or "Rebound"))
            continue;
        var type = md.GetTypeDefinition(method.GetDeclaringType());
        string typeName = md.GetString(type.Name);
        if (type.IsNested || !type.Namespace.IsNil || typeName != "Probe")
            continue;

        var reader = md.GetBlobReader(method.Signature);
        var header = reader.ReadSignatureHeader();
        int arity = header.IsGeneric ? reader.ReadCompressedInteger() : 0;
        int count = reader.ReadCompressedInteger();
        bool isStatic = method.Attributes.HasFlag(MethodAttributes.Static);
        if (name != expectedName || !isStatic || header.Kind != SignatureKind.Method ||
            header.CallingConvention != SignatureCallingConvention.Default || header.IsInstance ||
            header.IsGeneric || arity != 0 || count is not (1 or 2))
            throw new InvalidDataException($"Unexpected {variant} declaration for {name}");
        string result = ReadScalar(ref reader);
        var parameters = new string[count];
        for (int i = 0; i < count; ++i)
            parameters[i] = ReadScalar(ref reader);
        if (reader.RemainingBytes != 0)
            throw new InvalidDataException($"Trailing signature data for {name}");
        string signature = $"{result}({string.Join(',', parameters)})";
        int token = MetadataTokens.GetToken(handle);
        if (rows.Count >= expectedCounts.Length || expectedCounts[rows.Count] != count)
            throw new InvalidDataException($"Unexpected overload order in {variant}");
        tokens.Add(count, token);

        int rva = method.RelativeVirtualAddress;
        var body = pe.GetMethodBody(rva);
        var il = body.GetILContent();
        if (il.IsEmpty || !body.ExceptionRegions.IsEmpty ||
            !pe.PEHeaders.TryGetDirectoryOffset(new DirectoryEntry(rva, body.Size), out int bodyOffset))
            throw new InvalidDataException($"Unexpected body layout for {name}");
        // For these section-free methods the final IL byte ends the method body.
        int ilOffset = checked(bodyOffset + body.Size - il.Length);
        if (!image.AsSpan(ilOffset, il.Length).SequenceEqual(il.AsSpan()))
            throw new InvalidDataException($"IL bytes disagree at file offset {ilOffset}");

        rows.Add(string.Join("\t", identity, moduleName, Convert.ToHexString(mvid.ToByteArray()),
            typeName, name, isStatic ? 1 : 0, header.RawValue, arity, signature,
            Convert.ToHexString(md.GetBlobBytes(method.Signature)), token, rva, bodyOffset,
            body.Size, ilOffset, Convert.ToHexString(il.AsSpan()), digest));
        Console.WriteLine($"  {name} {signature} token=0x{token:X8} RVA=0x{rva:X} IL_0000={ilOffset}");
    }
    if (mvid == Guid.Empty || rows.Count != expectedCounts.Length)
        throw new InvalidDataException($"Missing MVID or method in {variant}");
    File.WriteAllLines(Path.Combine(folder, "expected.tsv"), rows);
    return new Observation(identity, mvid, tokens);
}

static string ReadScalar(ref BlobReader reader)
{
    return reader.ReadSignatureTypeCode() == SignatureTypeCode.Int32
        ? "i32" : throw new InvalidDataException("Non-Int32 fixture type");
}

record Observation(string Identity, Guid Mvid, Dictionary<int, int> Tokens);
