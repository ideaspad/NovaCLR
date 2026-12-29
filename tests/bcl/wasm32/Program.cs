using System.Reflection;
using System.Reflection.Metadata;
using System.Reflection.Metadata.Ecma335;
using System.Reflection.PortableExecutable;
using System.Runtime.InteropServices;
using System.Security.Cryptography;

// Exact inputs: experimental runtime.browser-wasm.Microsoft.DotNet.ILCompiler.LLVM
// 10.0.0-rc.1.26357.1 (native-hidden), and Microsoft.NETCore.App.Ref 10.0.14.
const string WasmHash = "5788EF75682375C2B0AAE3BD0E6377086085D4D0CA385E72D0F3B7FB4AC8B1EE";
const string ReferenceHash = "83718200954ACB9052D8FF716053BCA0FB8F591CACD59D5FE821AE8A19565382";
const string Span = "System.ReadOnlySpan`1";
const string CoreName =
    "System.Private.CoreLib, Version=10.0.0.0, Culture=neutral, PublicKeyToken=7cec85d7bea7798e";
const string RefName =
    "System.Runtime, Version=10.0.0.0, Culture=neutral, PublicKeyToken=b03f5f7f11d50a3a";

if (args.Length != 3)
    throw new ArgumentException("Expected candidate, .NET 10 API reference and win-x64 negative");
byte[] candidate = File.ReadAllBytes(args[0]);
byte[] reference = File.ReadAllBytes(args[1]);
Require(Convert.ToHexString(SHA256.HashData(reference)) == ReferenceHash, "reference digest");
using var api = new ModuleReader(reference);
Require(api.Identity == RefName, "reference identity");
var approved = Verify(candidate, api, true);
Console.WriteLine($"Wasm32 implementation {WasmHash}\nPublic API reference {ReferenceHash}");
Reject(reference, "identity");
Reject(File.ReadAllBytes(args[2]), "target");
foreach (var (offset, value, stage) in approved)
{
    byte[] broken = (byte[])candidate.Clone();
    Require(broken[offset] != value, "ineffective mutation");
    broken[offset] = value;
    Reject(broken, stage);
}
Console.WriteLine("TASK-008 offline metadata oracle PASS");

void Reject(byte[] input, string stage)
{
    try
    {
        Verify(input, api, false);
    }
    catch (InvalidDataException ex) when (ex.Message == stage)
    {
        Console.WriteLine($"Rejected {stage}");
        return;
    }
    throw new InvalidDataException($"Unexpected acceptance at {stage}");
}

static void Require(bool test, string stage)
{
    if (!test)
        throw new InvalidDataException(stage);
}

static List<(int, byte, string)> Verify(byte[] bytes, ModuleReader api, bool report)
{
    using var impl = new ModuleReader(bytes);
    var pe = impl.Pe;
    var md = impl.Md;
    var tests = new List<(int, byte, string)>();
    Require(impl.Identity == CoreName, "identity");
    Require(pe.PEHeaders.PEHeader?.Magic == PEMagic.PE32 &&
            pe.PEHeaders.CoffHeader.Machine == Machine.I386 &&
            pe.PEHeaders.CorHeader?.Flags == (CorFlags.ILOnly | CorFlags.StrongNameSigned), "target");
    Guid mvid = md.GetGuid(md.GetModuleDefinition().Mvid);
    Require(mvid == Guid.Parse("89757c77-a571-43cf-8983-5cbf9e4a32bc"), "MVID");
    int heapStart = pe.PEHeaders.MetadataStartOffset;
    int guid = heapStart + md.GetHeapMetadataOffset(HeapIndex.Guid) +
               (MetadataTokens.GetHeapOffset(md.GetModuleDefinition().Mvid) - 1) * 16;
    tests.Add((guid, (byte)(bytes[guid] ^ 1), "MVID"));

    // PE32 + ILOnly alone also describes AnyCPU. Read the target-specific IL.
    void Marker(string type, string method, int expected, string stage)
    {
        var marker = impl.Methods(type, method).Single();
        var body = pe.GetMethodBody(marker.RelativeVirtualAddress);
        var il = body.GetILContent();
        Require(il.Length == 2 && il[0] == 0x16 + expected && il[1] == 0x2a, stage);
        Require(pe.PEHeaders.TryGetDirectoryOffset(
            new DirectoryEntry(marker.RelativeVirtualAddress, body.Size), out int start), stage);
        int offset = checked(start + body.Size - il.Length);
        Require(bytes[offset] == il[0], stage);
        tests.Add((offset, (byte)(0x16 + (expected == 4 ? 8 : 0)), stage));
    }
    Marker("System.IntPtr", "get_Size", 4, "native width");
    Marker("System.UIntPtr", "get_Size", 4, "unsigned native width");
    Marker("System.OperatingSystem", "IsBrowser", 1, "browser");
    Marker("System.Runtime.InteropServices.RuntimeInformation", "get_ProcessArchitecture",
           (int)Architecture.Wasm, "Wasm architecture");
    if (report)
        Console.WriteLine($"{impl.Identity}\nMVID={mvid} browser-wasm pointers=4");

    void Layout(string type, string parent, int size, string references, params string[] fields)
    {
        var def = impl.Type(type);
        Require(impl.Name(def.BaseType) == parent &&
                def.Attributes.HasFlag(TypeAttributes.BeforeFieldInit) == (parent != "System.Enum") &&
                !impl.Methods(type, ".cctor").Any(), "base or initializer");
        var instance = def.GetFields().Select(md.GetFieldDefinition)
            .Where(f => (f.Attributes & FieldAttributes.Static) == 0).ToArray();
        Require(instance.Length == fields.Length, "field count");
        int offset = 0;
        var slots = new List<int>();
        for (int i = 0; i < fields.Length; ++i)
        {
            var field = instance[i];
            var blob = md.GetBlobReader(field.Signature);
            Require(blob.ReadSignatureHeader().Kind == SignatureKind.Field, "field header");
            string signature = impl.Decode(ref blob);
            string name = md.GetString(field.Name);
            Require(blob.RemainingBytes == 0 && name + ":" + signature == fields[i], "field");
            if (name == "_numComponents")
                tests.Add((heapStart + md.GetHeapMetadataOffset(HeapIndex.String) +
                           MetadataTokens.GetHeapOffset(field.Name), (byte)'X', "field"));
            // Metadata does not specify physical offsets for these fields.
            // Use NovaCLR's 32-bit payload contract, excluding NativeAOT headers.
            Require(field.GetOffset() == -1, "explicit offset");
            if (name is "m_pEEType" or "_numComponents")
                continue;
            if (signature == "string" || signature.StartsWith("class ", StringComparison.Ordinal))
                slots.Add(offset);
            offset += 4;
        }
        Require(offset == size && string.Join(',', slots) == references, "payload");
        if (report)
            Console.WriteLine($"{type} [{string.Join(", ", fields)}] NovaCLR bytes={size} roots=[{references}]");
    }
    Layout("System.Object", "", 0, "", "m_pEEType:value Internal.Runtime.MethodTable*");
    Layout("System.Array", "System.Object", 0, "", "_numComponents:i32");
    Layout("System.ValueType", "System.Object", 0, "");
    Layout("System.Int32", "System.ValueType", 4, "", "m_value:i32");
    Layout("System.IntPtr", "System.ValueType", 4, "", "_value:native int");
    Layout("System.PlatformID", "System.Enum", 4, "", "value__:i32");
    Layout("System.Version", "System.Object", 16, "",
           "_Major:i32", "_Minor:i32", "_Build:i32", "_Revision:i32");
    Layout("System.OperatingSystem", "System.Object", 16, "0,8,12",
           "_version:class System.Version", "_platform:value System.PlatformID",
           "_servicePack:string", "_versionString:string");
    Layout(Span, "System.ValueType", 8, "", "_reference:!0&", "_length:i32");

    void Bind(string type, string name, string expected)
    {
        var reference = api.Methods(type, name).Single(m => api.Signature(m) == expected);
        var matches = impl.Methods(type, name).Where(m => impl.Signature(m) == expected).ToArray();
        Require(matches.Length == 1 && matches[0].Attributes == reference.Attributes &&
                (matches[0].Attributes & MethodAttributes.MemberAccessMask) == MethodAttributes.Public &&
                matches[0].RelativeVirtualAddress != 0 &&
                (matches[0].ImplAttributes & MethodImplAttributes.InternalCall) == 0, "binding");
        var method = matches[0];
        var body = pe.GetMethodBody(method.RelativeVirtualAddress);
        Require(!body.GetILContent().IsEmpty, "missing body");
        if (name == ".ctor")
            Require(body.GetILContent().AsSpan().SequenceEqual(new byte[] { 0x2a }), "constructor");
        if (name == "get_Item")
        {
            int start = heapStart + md.GetHeapMetadataOffset(HeapIndex.Blob) +
                        MetadataTokens.GetHeapOffset(method.Signature);
            Require(bytes[start] < 128, "signature length");
            tests.Add((start + bytes[start], 0x09, "binding"));
        }
        if (report)
            Console.WriteLine($"{type}.{name} {expected} {Convert.ToHexString(md.GetBlobBytes(method.Signature))}");
    }
    Bind("System.Object", ".ctor", "instance void()");
    Bind("System.Array", "get_Length", "instance i32()");
    Bind(Span, "op_Implicit", $"static value {Span}<!0>(!0[])");
    Bind(Span, "get_Item", "instance modreq(System.Runtime.InteropServices.InAttribute) !0&(i32)");
    // A well-formed semantic subset is insufficient to admit a different build.
    Require(Convert.ToHexString(SHA256.HashData(bytes)) == WasmHash, "digest");
    tests.Add((0x20, (byte)(bytes[0x20] ^ 1), "digest"));
    return tests;
}

sealed class ModuleReader : IDisposable
{
    public PEReader Pe { get; }
    public MetadataReader Md { get; }
    public string Identity => Md.GetAssemblyDefinition().GetAssemblyName().FullName;

    public ModuleReader(byte[] bytes)
    {
        Pe = new PEReader(new MemoryStream(bytes));
        Md = Pe.GetMetadataReader();
    }

    public void Dispose() => Pe.Dispose();

    public string Name(EntityHandle handle)
    {
        if (handle.IsNil)
            return "";
        if (handle.Kind != HandleKind.TypeDefinition)
            throw new InvalidDataException("non-local type");
        var type = Md.GetTypeDefinition((TypeDefinitionHandle)handle);
        return Md.GetString(type.Namespace) + "." + Md.GetString(type.Name);
    }

    public TypeDefinition Type(string name) => Md.GetTypeDefinition(
        Md.TypeDefinitions.Single(h => Name(h) == name && !Md.GetTypeDefinition(h).IsNested));

    public IEnumerable<MethodDefinition> Methods(string type, string name) =>
        Type(type).GetMethods().Select(Md.GetMethodDefinition).Where(m => Md.GetString(m.Name) == name);

    public string Signature(MethodDefinition method)
    {
        var blob = Md.GetBlobReader(method.Signature);
        var header = blob.ReadSignatureHeader();
        if (header.RawValue is not (0 or 0x20))
            throw new InvalidDataException("convention");
        int count = blob.ReadCompressedInteger();
        string result = Decode(ref blob);
        var args = new string[count];
        for (int i = 0; i < count; ++i)
            args[i] = Decode(ref blob);
        if (blob.RemainingBytes != 0 || header.IsInstance == method.Attributes.HasFlag(MethodAttributes.Static))
            throw new InvalidDataException("signature");
        return $"{(header.IsInstance ? "instance" : "static")} {result}({string.Join(',', args)})";
    }

    // Preserve CLASS vs VALUETYPE, signature modifiers and generic arguments.
    // Only the above pinned, trusted inputs and their local mutations are read.
    public string Decode(ref BlobReader blob)
    {
        switch (blob.ReadByte())
        {
            case 0x01: return "void";
            case 0x08: return "i32";
            case 0x09: return "u32";
            case 0x0e: return "string";
            case 0x0f: return Decode(ref blob) + "*";
            case 0x10: return Decode(ref blob) + "&";
            case 0x11: return "value " + Name(blob.ReadTypeHandle());
            case 0x12: return "class " + Name(blob.ReadTypeHandle());
            case 0x13: return "!" + blob.ReadCompressedInteger();
            case 0x15:
                string generic = Decode(ref blob);
                if (blob.ReadCompressedInteger() != 1)
                    throw new InvalidDataException("generic arity");
                return generic + "<" + Decode(ref blob) + ">";
            case 0x18: return "native int";
            case 0x1d: return Decode(ref blob) + "[]";
            case 0x1f: return "modreq(" + Name(blob.ReadTypeHandle()) + ") " + Decode(ref blob);
            default: throw new InvalidDataException("unknown signature element");
        }
    }
}
