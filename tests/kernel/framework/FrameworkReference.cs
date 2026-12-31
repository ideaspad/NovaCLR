// Independent Microsoft reference process. The supplied inventory has already
// been checked against the pinned SDK. Never load a non-package dependency.
using System;
using System.Collections.Generic;
using System.IO;
using System.Reflection;
using System.Reflection.Metadata;
using System.Reflection.Metadata.Ecma335;
using System.Reflection.PortableExecutable;
using System.Runtime.Loader;
using System.Security.Cryptography;

static class FrameworkReference
{
    static void Require(bool condition, string failure)
    {
        if (!condition)
            throw new InvalidOperationException(failure);
    }

    static void Main(string[] args)
    {
        Require(Environment.Version == new Version(10, 0, 14), "wrong runtime");
        var directory = Path.GetFullPath(args[0]);
        var entries = new Dictionary<string, string>(StringComparer.Ordinal);
        foreach (string file in File.ReadLines(args[1]))
            entries.Add(Path.GetFileNameWithoutExtension(file), Path.Combine(directory, file));
        Require(entries.Count == 172, "wrong package size");
        int strict = 0, redirected = 0, absent = 0;
        using var report = new StreamWriter(args[2]);
        report.WriteLine("source\tref\trequest\tresolved\tmvid\tsha256");
        var hashes = new Dictionary<string, string>();
        foreach (var (source, file) in entries)
        {
            using var pe = new PEReader(File.OpenRead(file));
            var md = pe.GetMetadataReader();
            var original = md.GetAssemblyDefinition().GetAssemblyName();
            var loaded = AssemblyLoadContext.Default.LoadFromAssemblyName(original);
            Require(StringComparer.OrdinalIgnoreCase.Equals(file, loaded.Location) &&
                    loaded.ManifestModule.ModuleVersionId == md.GetGuid(md.GetModuleDefinition().Mvid),
                    $"source mismatch: {file} vs {loaded.Location}");
            var context = AssemblyLoadContext.GetLoadContext(loaded);
            foreach (var handle in md.AssemblyReferences)
            {
                var request = md.GetAssemblyReference(handle).GetAssemblyName();
                int token = MetadataTokens.GetToken(handle);
                report.Write($"{source}\t0x{token:x8}\t{request.FullName}\t");
                if (!entries.TryGetValue(request.Name, out string target))
                {
                    report.WriteLine("outside-package\t-\t-");
                    ++absent;
                    continue;
                }
                var result = context.LoadFromAssemblyName(request);
                var bound = result.GetName();
                Require(StringComparer.OrdinalIgnoreCase.Equals(target, result.Location) &&
                        bound.Name == request.Name && bound.CultureName == request.CultureName &&
                        bound.GetPublicKeyToken().AsSpan().SequenceEqual(request.GetPublicKeyToken()),
                        $"wrong target: {source} 0x{token:x8} -> {bound}");
                if (!hashes.TryGetValue(target, out var digest))
                {
                    digest = Convert.ToHexString(SHA256.HashData(File.ReadAllBytes(result.Location)));
                    hashes.Add(target, digest);
                }
                report.WriteLine($"{bound.FullName}\t{result.ManifestModule.ModuleVersionId}\t{digest}");
                if (bound.Version == request.Version)
                {
                    ++strict;
                    continue;
                }
                Require(request.Version == new Version(0, 0, 0, 0) ||
                        request.Version == new Version(9, 0, 0, 0), "unexpected version change");
                Console.WriteLine($"    {{\"{source}\", 0x{token:x8}, \"{request.Name}\"}},");
                ++redirected;
            }
        }
        Require(strict == 806 && redirected == 126 && absent == 33,
                $"unexpected totals: {strict} {redirected} {absent}");
    }
}
