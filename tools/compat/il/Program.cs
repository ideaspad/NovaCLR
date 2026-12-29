using System.Reflection;
using System.Reflection.Metadata;
using System.Reflection.Metadata.Ecma335;
using System.Reflection.PortableExecutable;
using System.Security.Cryptography;
using System.Text;
using System.Text.Json;

sealed class Scan
{
    public SortedDictionary<string, int> Tables { get; } = new(StringComparer.Ordinal);
    public Inventory IL { get; } = new();
    public int ZeroRvaAbstract { get; private set; }
    public int ZeroRvaExternal { get; private set; }
    public int ZeroRvaOther { get; private set; }
    public int NonILWithRva { get; private set; }
    public int PInvokeFlag { get; private set; }
    public int InternalCallFlag { get; private set; }
    public int RuntimeCode { get; private set; }
    public int NativeCode { get; private set; }
    public int BodiesWithEH { get; private set; }
    public int ExceptionRegions { get; private set; }

    public void Read(PEReader pe, string file)
    {
        var md = pe.GetMetadataReader();
        foreach (TableIndex table in Enum.GetValues<TableIndex>())
        {
            int count = md.GetTableRowCount(table);
            if (count != 0)
            {
                string key = table.ToString();
                Tables[key] = Tables.GetValueOrDefault(key) + count;
            }
        }
        foreach (var handle in md.MethodDefinitions)
        {
            var method = md.GetMethodDefinition(handle);
            var code = method.ImplAttributes & MethodImplAttributes.CodeTypeMask;
            bool pinvoke = method.Attributes.HasFlag(MethodAttributes.PinvokeImpl);
            bool internalCall = method.ImplAttributes.HasFlag(MethodImplAttributes.InternalCall);
            if (pinvoke) ++PInvokeFlag;
            if (internalCall) ++InternalCallFlag;
            if (code == MethodImplAttributes.Runtime) ++RuntimeCode;
            if (code == MethodImplAttributes.Native) ++NativeCode;
            if (method.RelativeVirtualAddress == 0)
            {
                if (method.Attributes.HasFlag(MethodAttributes.Abstract))
                    ++ZeroRvaAbstract;
                else if (pinvoke || internalCall || code != MethodImplAttributes.IL)
                    ++ZeroRvaExternal;
                else
                    ++ZeroRvaOther;
                continue;
            }
            if (code != MethodImplAttributes.IL)
            {
                ++NonILWithRva;
                continue;
            }
            try
            {
                var body = pe.GetMethodBody(method.RelativeVirtualAddress);
                if (body.ExceptionRegions.Length > 0)
                {
                    ++BodiesWithEH;
                    ExceptionRegions += body.ExceptionRegions.Length;
                }
                IL.Read(body.GetILContent().AsSpan());
            }
            catch (BadImageFormatException ex)
            {
                throw new BadImageFormatException(
                    $"{file} MethodDef=0x{MetadataTokens.GetToken(handle):X8} {ex.Message}", ex);
            }
        }
    }
}

static class Program
{
    private const string Target = ".NETCoreApp,Version=v10.0/win-x64";

    private static HashSet<string> DllNames(JsonElement assets)
    {
        return assets.EnumerateObject().Select(asset => asset.Name)
            .Where(file => file.EndsWith(".dll", StringComparison.OrdinalIgnoreCase))
            .ToHashSet(StringComparer.Ordinal);
    }

    private static object Inspect(string root, string patch)
    {
        var version = File.ReadAllLines(Path.Combine(root, ".version"));
        if (version.Length < 2 || version[1] != patch)
            throw new InvalidDataException("Expected Microsoft.NETCore.App " + patch);
        using var deps = JsonDocument.Parse(
            File.ReadAllBytes(Path.Combine(root, "Microsoft.NETCore.App.deps.json")));
        var package = deps.RootElement.GetProperty("targets").GetProperty(Target)
            .GetProperty("Microsoft.NETCore.App.Runtime.win-x64/" + patch);
        var managed = DllNames(package.GetProperty("runtime"));
        var native = DllNames(package.GetProperty("native"));
        var files = Directory.EnumerateFiles(root, "*.dll")
            .OrderBy(file => Path.GetFileName(file), StringComparer.Ordinal).ToArray();
        if (managed.Overlaps(native) || !managed.Contains("System.Private.CoreLib.dll") ||
            !managed.Union(native).ToHashSet().SetEquals(files.Select(path => Path.GetFileName(path))))
            throw new InvalidDataException("DLL set differs from the dependency manifest");

        var scan = new Scan();
        using var corpus = IncrementalHash.CreateHash(HashAlgorithmName.SHA256);
        string? coreLib = null;
        foreach (string file in files)
        {
            string name = Path.GetFileName(file);
            using var stream = File.OpenRead(file);
            var hash = SHA256.HashData(stream);
            corpus.AppendData(Encoding.UTF8.GetBytes(name + "\0"));
            corpus.AppendData(hash);
            if (name == "System.Private.CoreLib.dll")
                coreLib = Convert.ToHexStringLower(hash);
            stream.Position = 0;
            using var pe = new PEReader(stream);
            if (pe.HasMetadata != managed.Contains(name))
                throw new InvalidDataException("Unexpected PE metadata presence in " + name);
            if (pe.HasMetadata)
                scan.Read(pe, name);
        }
        return new
        {
            format = 1,
            target = Target,
            patch,
            revision = version[0],
            corpusSha256 = Convert.ToHexStringLower(corpus.GetHashAndReset()),
            coreLibSha256 = coreLib,
            managedDlls = managed.Count,
            nativeDlls = native.Count,
            mode = "System.Reflection.Metadata static inventory",
            novaClrExecution = "NOT_RUN",
            comparison = "scalar Decoder::next opcode syntax only",
            scan
        };
    }

    public static int Main(string[] args)
    {
        try
        {
            var report = args switch
            {
                [var root] => Inspect(root, "10.0.10"),
                ["--patch", "10.0.10" or "10.0.14", var root] => Inspect(root, args[1]),
                _ => throw new ArgumentException(
                    "Usage: IlInventory [--patch 10.0.10|10.0.14] <Microsoft.NETCore.App directory>")
            };
            Console.WriteLine(JsonSerializer.Serialize(report,
                new JsonSerializerOptions { PropertyNamingPolicy = JsonNamingPolicy.CamelCase }));
            return 0;
        }
        catch (Exception ex)
        {
            Console.Error.WriteLine(ex.Message);
            return 1;
        }
    }
}
