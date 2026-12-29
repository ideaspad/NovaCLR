using System;
using System.Buffers.Binary;
using System.Globalization;
using System.IO;
using System.Linq;
using System.Reflection;
using System.Reflection.Metadata;
using System.Reflection.Metadata.Ecma335;
using System.Reflection.PortableExecutable;
using System.Runtime.Loader;
using System.Text;

static class Program
{
    static void Require(bool valid, string reason)
    {
        if (!valid) throw new InvalidDataException(reason);
    }

    // Each negative image differs by exactly one byte. They test NovaCLR's
    // binding boundary and are never run by the reference VM.
    static int Inspect(string path, string output)
    {
        byte[] bytes = File.ReadAllBytes(path);
        using var pe = new PEReader(new MemoryStream(bytes));
        var reader = pe.GetMetadataReader();
        var handle = reader.FieldDefinitions.Single();
        var field = reader.GetFieldDefinition(handle);
        var blob = reader.GetBlobReader(field.Signature);
        Require(reader.GetString(field.Name) == "Cell" && field.Attributes.HasFlag(FieldAttributes.Static)
                && blob.ReadByte() == 0x06 && blob.ReadByte() == 0x1F, "Expected static modreq");
        var type = reader.GetTypeReference((TypeReferenceHandle)blob.ReadTypeHandle());
        var scope = reader.GetAssemblyReference((AssemblyReferenceHandle)type.ResolutionScope);
        Require(blob.ReadByte() == 0x08 && blob.RemainingBytes == 0 &&
                reader.GetString(type.Name) == "IsVolatile" &&
                reader.GetString(type.Namespace) == "System.Runtime.CompilerServices" &&
                reader.GetString(scope.Name) == "System.Runtime" &&
                scope.Version == new Version(10, 0, 0, 0) &&
                Convert.ToHexString(reader.GetBlobBytes(scope.PublicKeyOrToken)) == "B03F5F7F11D50A3A",
                "Unexpected IsVolatile field binding");
        byte[] signature = reader.GetBlobBytes(field.Signature);
        Console.WriteLine($"System.Runtime {scope.Version} IsVolatile sig={Convert.ToHexString(signature)}");
        int metadata = pe.PEHeaders.MetadataStartOffset;
        int strings = metadata + reader.GetHeapMetadataOffset(HeapIndex.String);
        int blobs = metadata + reader.GetHeapMetadataOffset(HeapIndex.Blob);
        void Change(string name, int offset, byte expected, byte replacement)
        {
            Require(bytes[offset] == expected && expected != replacement, name);
            byte[] negative = (byte[])bytes.Clone();
            negative[offset] = replacement;
            File.WriteAllBytes(Path.Combine(output, name + ".dll"), negative);
        }
        Change("name", strings + MetadataTokens.GetHeapOffset(type.Name), (byte)'I', (byte)'X');
        Change("namespace", strings + MetadataTokens.GetHeapOffset(type.Namespace), (byte)'S', (byte)'X');
        Change("key", blobs + MetadataTokens.GetHeapOffset(scope.PublicKeyOrToken) + 1, 0xB0, 0xB1);
        Change("instance", metadata + reader.GetTableMetadataOffset(TableIndex.Field),
               (byte)field.Attributes, (byte)(field.Attributes & ~FieldAttributes.Static));
        // Field signature length and public key token length fit in one byte.
        Require(signature.Length < 128, "unexpected field signature length");
        Change("i8", blobs + MetadataTokens.GetHeapOffset(field.Signature) + signature.Length, 8, 10);

        int divSite = -1, methods = 0;
        foreach (var methodHandle in reader.MethodDefinitions)
        {
            var method = reader.GetMethodDefinition(methodHandle);
            string name = reader.GetString(method.Name);
            byte[] il = pe.GetMethodBody(method.RelativeVirtualAddress).GetILBytes();
            string accesses = "";
            for (int i = 0; i < il.Length; ++i)
            {
                if (il[i] is not (0x7E or 0x80)) continue;
                Require(i >= 2 && il[i - 2] == 0xFE && il[i - 1] == 0x13 &&
                        BinaryPrimitives.ReadInt32LittleEndian(il.AsSpan(i + 1)) ==
                            MetadataTokens.GetToken(handle), "Expected volatile. field access");
                accesses += il[i] == 0x7E ? "R" : "W";
                i += 4;
            }
            Require(accesses == name switch
            {
                "Read" => "R",
                "WriteAndRead" => "WR",
                "Cycle" => "RWRWR",
                "Fault" => "RWR",
                _ => throw new InvalidDataException(name),
            }, name);
            if (name == "Fault")
            {
                Require(il[^2] == 0x5B && il[^1] == 0x2A, "Expected div; ret");
                divSite = il.Length - 2;
            }
            Console.WriteLine($"{name} accesses={accesses} IL={Convert.ToHexString(il)}");
            ++methods;
        }
        Require(methods == 4 && divSite >= 0, "Incomplete input");
        return divSite;
    }

    static void Main(string[] args)
    {
        CultureInfo.CurrentCulture = CultureInfo.InvariantCulture;
        string path = typeof(VolatileCases).Assembly.Location;
        int divSite = Inspect(path, args[0]);
        Type Load(string label) => new AssemblyLoadContext(label)
            .LoadFromAssemblyPath(path).GetType("VolatileCases", true);
        Type[] images = [Load("one"), Load("two")];
        using var writer = new StreamWriter(Path.Combine(args[0], "rows.txt"), false, Encoding.ASCII);
        int calls = 0, executed = 0, faults = 0;
        void Run(int image, string name, params int[] values)
        {
            var invoke = images[image].GetMethod(name).CreateDelegate<Func<int, int>>();
            var expected = new int[values.Length];
            int failed = -1;
            for (int i = 0; i < values.Length; ++i)
            {
                ++executed;
                try { expected[i] = invoke(values[i]); }
                catch (DivideByZeroException)
                {
                    failed = i;
                    ++faults;
                    break;
                }
            }
            string site = failed < 0 ? "-" : $"IL_{divSite:X4}";
            writer.WriteLine($"{image} {name} {values.Length} {failed} {site}");
            for (int i = 0; i < values.Length; ++i)
                writer.WriteLine($"{values[i]} {expected[i]}");
            ++calls;
        }
        Run(0, "Read", 0);
        Run(0, "WriteAndRead", int.MaxValue);
        Run(1, "Read", 0);
        Run(0, "Cycle", 1);
        Run(0, "Read", 0);
        Run(1, "WriteAndRead", -41);
        Run(1, "Cycle", int.MinValue, -2, 17);
        Run(1, "Read", 0);
        Run(0, "Read", 0);
        Run(0, "Fault", 0);
        Run(0, "Read", 0);
        Run(1, "Fault", 3, 0, 5);
        Run(1, "Read", 0);
        Run(0, "WriteAndRead", -5, 0, 10);
        Run(0, "Read", 0);
        Run(1, "Read", 0);
        Run(1, "WriteAndRead", int.MinValue);
        Run(1, "Cycle", -1, int.MaxValue, 1);
        Run(1, "Read", 0);
        Run(0, "Read", 0);
        Console.WriteLine($"Microsoft .NET {Environment.Version} calls={calls} executed={executed} faults={faults}");
    }
}
