using System;
using System.Collections.Generic;
using System.Globalization;
using System.IO;
using System.Reflection;
using System.Reflection.Metadata;
using System.Reflection.PortableExecutable;
using System.Text;

internal static class Program
{
    private static void InspectBindings()
    {
        using var stream = File.OpenRead(typeof(IntrinsicProbe).Assembly.Location);
        using var pe = new PEReader(stream);
        var metadata = pe.GetMetadataReader();
        int count = 0;
        foreach (var handle in metadata.MemberReferences)
        {
            var member = metadata.GetMemberReference(handle);
            var name = metadata.GetString(member.Name);
            if (name == ".ctor")
                continue;
            var type = metadata.GetTypeReference((TypeReferenceHandle)member.Parent);
            var assembly = metadata.GetAssemblyReference((AssemblyReferenceHandle)type.ResolutionScope);
            var fullName = metadata.GetString(type.Namespace) + "." + metadata.GetString(type.Name);
            var scope = metadata.GetString(assembly.Name);
            var token = Convert.ToHexString(metadata.GetBlobBytes(assembly.PublicKeyOrToken));
            var expected = fullName switch
            {
                "System.Math" or "System.Int32" or "System.Numerics.BitOperations" =>
                    ("System.Runtime", "B03F5F7F11D50A3A"),
                "System.Buffers.Binary.BinaryPrimitives" => ("System.Memory", "CC7B13FFCD2DDD51"),
                _ => throw new InvalidDataException(fullName)
            };
            if ((scope, token) != expected || assembly.Version != new Version(10, 0, 0, 0)
                || !assembly.Culture.IsNil || assembly.Flags != 0)
                throw new InvalidDataException($"Unexpected AssemblyRef for {fullName}.{name}");
            var signature = Convert.ToHexString(metadata.GetBlobBytes(member.Signature));
            Console.WriteLine($"{scope} {assembly.Version} {token} {fullName}.{name} {signature}");
            ++count;
        }
        if (count != 28)
            throw new InvalidDataException("Expected 28 MemberRefs");
    }

    private static int Next(ref uint seed)
    {
        seed = unchecked(1664525u * seed + 1013904223u);
        return unchecked((int)seed);
    }

    private static IEnumerable<(int X, int Y, int Z)> Inputs()
    {
        // The first row is a recovery control for all wrappers. The second
        // exercises overflow, signed Log2 and reversed bounds simultaneously.
        yield return (1, 0, 2);
        yield return (int.MinValue, 1, 0);
        yield return (int.MinValue, -1, int.MaxValue);
        yield return (int.MinValue, 0, 0);
        yield return (int.MaxValue, int.MinValue, int.MaxValue);
        yield return (0, 0, 0);
        yield return (-1, -1, -1);
        yield return (2, 2, 3);
        yield return (3, 2, 3);
        yield return (4, 2, 3);
        yield return (0x40000000, 31, 32);
        yield return (0x40000001, -31, 0);
        yield return (unchecked((int)0x80000001u), 33, 0);
        yield return (unchecked((int)0xAAAAAAAAu), 32, 33);
        yield return (0x55555555, -32, 33);
        yield return (0x12345678, -33, int.MaxValue);
        uint seed = 0x4E434C52;
        for (int i = 0; i < 48; ++i)
            yield return (Next(ref seed), Next(ref seed), Next(ref seed));
    }

    public static void Main(string[] args)
    {
        CultureInfo.CurrentCulture = CultureInfo.InvariantCulture;
        InspectBindings();
        using var output = new StreamWriter(args[0], false, Encoding.ASCII);
        var methods = typeof(IntrinsicProbe).GetMethods(BindingFlags.Public | BindingFlags.Static
                                                       | BindingFlags.DeclaredOnly);
        int rows = 0;
        var failures = new Dictionary<string, int>();
        foreach (var method in methods)
        {
            int count = method.GetParameters().Length;
            var code = method.GetMethodBody()!.GetILAsByteArray()!;
            // Verify the original call offset rather than infer it in the C host.
            int offset = Array.IndexOf(code, (byte)0x28);
            if (offset != count || count is < 1 or > 3 || method.ReturnType != typeof(int))
                throw new InvalidDataException($"Unexpected wrapper IL for {method.Name}");
            foreach (var (x, y, z) in Inputs())
            {
                object[] values = [x, y, z];
                string outcome = "OK";
                int result = 0;
                try
                {
                    result = (int)method.Invoke(null, values[..count])!;
                }
                catch (TargetInvocationException fault) when (fault.InnerException is
                      OverflowException or ArgumentException)
                {
                    outcome = fault.InnerException.GetType().FullName!;
                    failures[outcome] = failures.GetValueOrDefault(outcome) + 1;
                }
                output.WriteLine($"{method.Name} {count} {x} {y} {z} {outcome} {result} IL_{offset:X4}");
                ++rows;
            }
        }
        if (methods.Length != 28 || rows != 28 * 64 || failures.Count != 3)
            throw new InvalidDataException("Incomplete reference coverage");
        foreach (var (type, count) in failures)
            Console.WriteLine($"{type} {count}");
        Console.WriteLine($"Microsoft .NET {Environment.Version} intrinsics {methods.Length} wrappers {rows} rows");
    }
}
