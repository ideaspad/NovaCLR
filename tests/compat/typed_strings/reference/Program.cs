using System;
using System.Buffers.Binary;
using System.Collections.Generic;
using System.Globalization;
using System.IO;
using System.Reflection.Metadata;
using System.Reflection.Metadata.Ecma335;
using System.Reflection.PortableExecutable;
using System.Text;

static class Program
{
    static Dictionary<string, int> Inspect(bool duplicate)
    {
        using var file = File.OpenRead(typeof(Strings).Assembly.Location);
        using var pe = new PEReader(file);
        var metadata = pe.GetMetadataReader();
        var methods = new Dictionary<string, byte[]>();
        foreach (var handle in metadata.MethodDefinitions)
        {
            var method = metadata.GetMethodDefinition(handle);
            var il = pe.GetMethodBody(method.RelativeVirtualAddress).GetILBytes();
            var name = metadata.GetString(method.Name);
            methods.Add(name, il);
            Console.WriteLine($"{name} sig={Convert.ToHexString(metadata.GetBlobBytes(method.Signature))} IL={Convert.ToHexString(il)}");
        }
        var shapes = new Dictionary<string, (string Wrapper, string Blob, byte Opcode)>
        {
            ["get_Length"] = ("Length", "200008", 0x6F),
            ["get_Chars"] = ("CharAt", "20010308", 0x6F),
            ["op_Equality"] = ("Equal", "0002020E0E", 0x28),
        };
        var sites = new Dictionary<string, int>();
        foreach (var handle in metadata.MemberReferences)
        {
            var member = metadata.GetMemberReference(handle);
            if (member.Parent.Kind != HandleKind.TypeReference) continue;
            var owner = metadata.GetTypeReference((TypeReferenceHandle)member.Parent);
            if (metadata.GetString(owner.Namespace) != "System" ||
                metadata.GetString(owner.Name) != "String") continue;
            var reference = metadata.GetAssemblyReference((AssemblyReferenceHandle)owner.ResolutionScope);
            string scope = metadata.GetString(reference.Name);
            string key = Convert.ToHexString(metadata.GetBlobBytes(reference.PublicKeyOrToken));
            string name = metadata.GetString(member.Name);
            string blob = Convert.ToHexString(metadata.GetBlobBytes(member.Signature));
            var shape = shapes[name];
            if (scope != "System.Runtime" || reference.Version != new Version(10, 0, 0, 0) ||
                key != "B03F5F7F11D50A3A" || blob != shape.Blob)
                throw new InvalidDataException("Unexpected System.String binding");
            int token = MetadataTokens.GetToken(handle);
            byte[] site = new byte[5];
            site[0] = shape.Opcode;
            BinaryPrimitives.WriteInt32LittleEndian(site.AsSpan(1), token);
            int offset = methods[shape.Wrapper].AsSpan().IndexOf(site);
            if (offset < 0) throw new InvalidDataException("Missing call site");
            sites.Add(shape.Wrapper, offset);
            Console.WriteLine($"{scope} {reference.Version} {key} System.String::{name} {token:X8} {blob} IL_{offset:X4}");
        }
        byte[] compareReturn = [0xFE, 0x01, 0x2A];
        if (sites.Count != 3 || !methods["Same"].AsSpan().EndsWith(compareReturn) ||
            !methods["SameLiteral"].AsSpan().EndsWith(compareReturn))
            throw new InvalidDataException("Missing literal or reference comparison");
        // Each non-null arm in Pick is an ldstr followed immediately by ret.
        // Confirm the mutation changed contents while preserving distinct tokens.
        var bTokens = new HashSet<int>();
        var cTokens = new HashSet<int>();
        byte[] pick = methods["Pick"];
        for (int i = 0; i + 5 < pick.Length; ++i)
        {
            if (pick[i] != 0x72 || pick[i + 4] != 0x70 || pick[i + 5] != 0x2A) continue;
            int token = BinaryPrimitives.ReadInt32LittleEndian(pick.AsSpan(i + 1));
            string text = metadata.GetUserString(MetadataTokens.UserStringHandle(token & 0xFFFFFF));
            if (text == "A\0B") bTokens.Add(token);
            if (text == "A\0C") cTokens.Add(token);
        }
        if (bTokens.Count != (duplicate ? 2 : 1) || cTokens.Count != (duplicate ? 0 : 1))
            throw new InvalidDataException("Unexpected #US token mapping");
        Console.WriteLine($"A-NUL-B token count={bTokens.Count}");
        return sites;
    }

    static void Main(string[] args)
    {
        CultureInfo.CurrentCulture = CultureInfo.InvariantCulture;
        var sites = Inspect(args[1] == "duplicate");
        int rows = 0, faults = 0;
        using var writer = new StreamWriter(args[0], false, Encoding.ASCII);
        void Row(string name, int first, int second, Func<int> invoke)
        {
            string outcome = "OK", offset = "-";
            int result = 0;
            try
            {
                result = invoke();
            }
            catch (Exception error) when (error is NullReferenceException or IndexOutOfRangeException)
            {
                outcome = error.GetType().FullName;
                offset = $"IL_{sites[name]:X4}";
                ++faults;
            }
            writer.WriteLine($"{name} {first} {second} {outcome} {result} {offset}");
            ++rows;
        }
        int[] ids = [1, -1, 0, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12];
        int[] indices = [0, 1, 2, 3, 4, 5, 6, 7, 8, -1, int.MinValue, int.MaxValue];
        foreach (int id in ids)
            Row("Length", id, 0, () => Strings.Length(id));
        foreach (int id in ids)
            foreach (int index in indices)
                Row("CharAt", id, index, () => Strings.CharAt(id, index));
        foreach (int left in ids)
            foreach (int right in ids)
                Row("Equal", left, right, () => Strings.Equal(left, right));
        foreach (int left in ids)
            foreach (int right in ids)
                Row("Same", left, right, () => Strings.Same(left, right));
        foreach (int id in ids)
            Row("SameLiteral", id, 0, () => Strings.SameLiteral(id));
        Console.WriteLine($"Microsoft .NET {Environment.Version} rows={rows} exceptions={faults}");
    }
}
