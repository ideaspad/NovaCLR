using System;
using System.Buffers.Binary;
using System.Collections.Generic;
using System.Globalization;
using System.IO;
using System.Reflection;
using System.Reflection.Metadata;
using System.Reflection.Metadata.Ecma335;
using System.Reflection.PortableExecutable;
using System.Text;

static class Program
{
    static Dictionary<string, int> Inspect()
    {
        using var file = File.OpenRead(typeof(Dynamic).Assembly.Location);
        using var pe = new PEReader(file);
        var metadata = pe.GetMetadataReader();
        var methods = new Dictionary<string, byte[]>();
        foreach (var handle in metadata.MethodDefinitions)
        {
            var method = metadata.GetMethodDefinition(handle);
            methods.Add(metadata.GetString(method.Name), pe.GetMethodBody(method.RelativeVirtualAddress).GetILBytes());
        }
        var sites = new Dictionary<string, int>();
        foreach (var handle in metadata.MemberReferences)
        {
            var member = metadata.GetMemberReference(handle);
            if (member.Parent.Kind != HandleKind.TypeReference) continue;
            var owner = metadata.GetTypeReference((TypeReferenceHandle)member.Parent);
            string type = metadata.GetString(owner.Name);
            if (metadata.GetString(owner.Namespace) != "System" ||
                type is not ("String" or "Object")) continue;
            string name = metadata.GetString(member.Name);
            string blob = Convert.ToHexString(metadata.GetBlobBytes(member.Signature));
            Console.WriteLine($"System.{type}::{name} {blob}");
            string wrapper = (name, blob) switch
            {
                ("get_Chars", "20010308") => "Unit",
                ("IndexOf", "20010803") => "Find",
                ("IndexOf", "2002080308") => "FindFrom",
                ("IndexOf", "200308030808") => "FindRange",
                ("LastIndexOf", "20010803") => "FindLast",
                ("LastIndexOf", "2002080308") => "LastFrom",
                ("LastIndexOf", "200308030808") => "LastRange",
                ("LastIndexOf", _) when blob.StartsWith("2002080E11", StringComparison.Ordinal) => "Latest",
                ("LastIndexOf", _) when blob.StartsWith("2003080E0811", StringComparison.Ordinal) => "LatestFrom",
                ("LastIndexOf", _) when blob.StartsWith("2004080E080811", StringComparison.Ordinal) => "LatestPart",
                ("Contains", _) when blob.StartsWith("2002020E11", StringComparison.Ordinal) => "HasText",
                ("Contains", _) when blob.StartsWith("2002020311", StringComparison.Ordinal) => "HasOrdinalChar",
                ("Equals", _) when blob.StartsWith("2002020E11", StringComparison.Ordinal) => "SameInstance",
                ("StartsWith", "20010203") => "HeadChar",
                ("EndsWith", "20010203") => "TailChar",
                ("Remove", "20010E08") => "RemoveFrom",
                ("Remove", "20020E0808") => "RemovePart",
                ("Insert", "20020E080E") => "InsertAt",
                ("PadLeft", "20010E08") => "Left",
                ("PadRight", "20010E08") => "Right",
                ("PadLeft", "20020E0803") => "LeftUnit",
                ("PadRight", "20020E0803") => "RightUnit",
                ("Trim", "20000E") => "Trim",
                ("TrimStart", "20000E") => "TrimHead",
                ("TrimEnd", "20000E") => "TrimTail",
                ("Trim", "20010E03") => "TrimUnit",
                ("TrimStart", "20010E03") => "HeadUnit",
                ("TrimEnd", "20010E03") => "TailUnit",
                ("Substring", "20010E08") => "Tail",
                ("Substring", "20020E0808") => "Slice",
                ("Equals", "2001020E") => "Matches",
                ("Contains", "2001020E") => "Includes",
                ("Contains", "20010203") => "HasUnit",
                ("Replace", "20020E0E0E") => "ReplaceText",
                ("Replace", "20020E0303") => "ReplaceUnit",
                ("ToString", "20000E") => "Display",
                ("StartsWith", _) => "Prefix",
                ("EndsWith", _) => "Suffix",
                ("CompareOrdinal", "0005080E080E0808") => "OrdinalPart",
                ("Compare", _) when blob.StartsWith("0006", StringComparison.Ordinal) => "OrderedPart",
                ("IndexOf", _) when blob.StartsWith("2002", StringComparison.Ordinal) => "Search",
                ("IndexOf", _) when blob.StartsWith("2003", StringComparison.Ordinal) => "SearchFrom",
                ("IndexOf", _) when blob.StartsWith("2004", StringComparison.Ordinal) => "SearchPart",
                _ => null,
            };
            if (wrapper == null) continue;
            byte[] call = new byte[5];
            call[0] = name is "Compare" or "CompareOrdinal" ? (byte)0x28 : (byte)0x6F;
            BinaryPrimitives.WriteInt32LittleEndian(call.AsSpan(1), MetadataTokens.GetToken(handle));
            int offset = methods[wrapper].AsSpan().IndexOf(call);
            if (offset < 0) throw new InvalidDataException("Missing call");
            sites.Add(wrapper, offset);
        }
        if (sites.Count != 43) throw new InvalidDataException("Unexpected string overload");
        var pick = typeof(Dynamic).GetMethod("Pick", BindingFlags.NonPublic | BindingFlags.Static)
                                  .CreateDelegate<Func<int, string>>();
        var spaces = new StringBuilder();
        for (int unit = 0; unit <= char.MaxValue; ++unit)
            if (char.IsWhiteSpace((char)unit)) spaces.Append((char)unit);
        if (pick(16) != spaces.ToString()) throw new InvalidDataException("Whitespace set changed");
        Console.WriteLine($"WhiteSpace units={spaces.Length}");
        // Replace can produce distinct, non-interned zero-length strings.
        // Mirror this identity check directly in the pool test.
        string first = pick(1).Replace(pick(1), null);
        string second = pick(6).Replace(pick(6), null);
        if (ReferenceEquals(first, second) || ReferenceEquals(first, string.Empty) ||
            !ReferenceEquals(first.Insert(0, second), second) ||
            !ReferenceEquals(first.Remove(0), string.Empty) ||
            !ReferenceEquals(first.Remove(0, 0), first) ||
            !ReferenceEquals(first.Trim(), first) || !ReferenceEquals(first.PadLeft(0), first))
            throw new InvalidDataException("Unexpected identity for a zero-length result");
        return sites;
    }

    static void Main(string[] args)
    {
        CultureInfo.CurrentCulture = CultureInfo.InvariantCulture;
        var sites = Inspect();
        int rows = 0, faults = 0;
        using var writer = new StreamWriter(args[0], false, Encoding.ASCII);
        void Group(Func<int, int, int, int> invoke, int[] first, int[] second, int[] third)
        {
            string name = invoke.Method.Name;
            int start = rows, errors = faults;
            foreach (int a in first)
            foreach (int b in second)
            foreach (int c in third)
            {
                string outcome = "OK", offset = "-";
                int result = 0;
                try
                {
                    result = invoke(a, b, c);
                }
                catch (Exception error) when (error is NullReferenceException
                    or IndexOutOfRangeException or ArgumentException)
                {
                    outcome = error.GetType().FullName;
                    offset = $"IL_{sites[name]:X4}";
                    ++faults;
                }
                writer.WriteLine($"{name} {a} {b} {c} {outcome} {result} {offset}");
                ++rows;
            }
            Console.WriteLine($"{name} rows={rows-start} exceptions={faults-errors}");
        }
        int[] ids = [1, -1, 0, 2, 3, 4, 5, 6, 7];
        int[] indices = [0, 1, 2, 3, 5, -1, int.MinValue, int.MaxValue];
        Group(Dynamic.Compare, ids, ids, [0]);
        Group(Dynamic.Join, ids, ids, ids);
        Group(Dynamic.Unit, [1, -1, 0, 4], [1, -1, 5], indices);
        Group(Dynamic.Find, ids, [0, 65, 66, 0xD83D, 0xDE80, 0xFFFF, -1, 0x10041], [0]);
        Group(Dynamic.Tail, ids, indices, [1, 0, 3, 5, 6]);
        Group(Dynamic.Slice, ids, indices, indices);
        int[] pieces = [1, -1, 0, 4, 5];
        int[] units = [0, 65, 66, 0xD83D, 0xDE80, -1, 0x10041];
        Group(Dynamic.JoinThree, pieces, pieces, pieces);
        Group(Dynamic.JoinFour, pieces, pieces, pieces);
        Group(Dynamic.JoinFourTail, pieces, pieces, pieces);
        Group(Dynamic.Matches, ids, ids, [0]);
        Group(Dynamic.Includes, ids, ids, [0]);
        Group(Dynamic.HasUnit, ids, units, [0]);
        Group(Dynamic.ReplaceText, [1, -1, 0, 6, 7, 8, 10, 11],
              [1, -1, 0, 2, 3, 4, 6, 8, 9], [1, -1, 0, 3, 4, 8, 9]);
        Group(Dynamic.ReplaceUnit, ids, units, [0, 65, 0xD83D, -1]);
        Group(Dynamic.Display, ids, [0], [0]);
        Group(Dynamic.Prefix, ids, ids, [(int)StringComparison.Ordinal]);
        Group(Dynamic.Suffix, ids, ids, [(int)StringComparison.Ordinal]);
        int[] more = [.. ids, 8, 9, 10, 11, 12, 13, 14, 15];
        int[] modes = [0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10,
                       11, 12, 13, 14, 15, 16, 17, 18, 19, 20, 21, 22];
        Group(Dynamic.Ordinal, more, more, [0]);
        Group(Dynamic.Ordered, more, more, [(int)StringComparison.Ordinal]);
        Group(Dynamic.Search, ids, ids, [(int)StringComparison.Ordinal]);
        Group(Dynamic.SearchFrom, pieces, ids, indices);
        Group(Dynamic.OrdinalPart, pieces, pieces, modes);
        Group(Dynamic.OrderedPart, pieces, pieces, modes);
        Group(Dynamic.SearchPart, pieces, pieces, modes);
        int[] receivers = [1, -1, 0, 4, 6, 7, 11];
        int[] bounds = [0, 1, 2, 3, 4, 5, -1, int.MinValue, int.MaxValue];
        Group(Dynamic.FindFrom, receivers, units, bounds);
        Group(Dynamic.FindRange, receivers, bounds, bounds);
        Group(Dynamic.FindLast, receivers, units, [0]);
        Group(Dynamic.LastFrom, receivers, units, bounds);
        Group(Dynamic.LastRange, receivers, bounds, bounds);
        int[] edit = [1, -1, 0, 4, 6, 7];
        int[] widths = [0, 1, 2, 3, 5, 8, -1, int.MinValue];
        int[] pad = [0, 65, 0xD83D, 0x10041];
        int[] trims = [1, -1, 0, 11, 16, 17, 18, 19, 20, 21, 22];
        int[] trimUnits = [0, 32, 65, 0xD83D, 0x2000, 0x200B, 0x10041];
        Group(Dynamic.RemoveFrom, edit, bounds, [0]);
        Group(Dynamic.RemovePart, edit, bounds, bounds);
        Group(Dynamic.InsertAt, edit, bounds, edit);
        Group(Dynamic.Left, edit, widths, [0]);
        Group(Dynamic.Right, edit, widths, [0]);
        Group(Dynamic.LeftUnit, edit, widths, pad);
        Group(Dynamic.RightUnit, edit, widths, pad);
        Group(Dynamic.Trim, trims, [0], [0]);
        Group(Dynamic.TrimHead, trims, [0], [0]);
        Group(Dynamic.TrimTail, trims, [0], [0]);
        Group(Dynamic.TrimUnit, trims, trimUnits, [0]);
        Group(Dynamic.HeadUnit, trims, trimUnits, [0]);
        Group(Dynamic.TailUnit, trims, trimUnits, [0]);
        int[] haystacks = [1, -1, 0, 6, 7, 10, 11];
        int[] needles = [1, -1, 0, 3, 4, 6, 8, 14];
        int[] ordinal = [(int)StringComparison.Ordinal];
        Group(Dynamic.Latest, haystacks, needles, ordinal);
        Group(Dynamic.LatestFrom, haystacks, needles, bounds);
        Group(Dynamic.LatestPart, haystacks, needles, modes);
        Group(Dynamic.HasText, haystacks, needles, ordinal);
        Group(Dynamic.HasOrdinalChar, receivers, units, ordinal);
        Group(Dynamic.SameText, ids, ids, ordinal);
        Group(Dynamic.SameInstance, ids, ids, ordinal);
        Group(Dynamic.HeadChar, receivers, units, [0]);
        Group(Dynamic.TailChar, receivers, units, [0]);
        Group(Dynamic.Blank, trims, [0], [0]);
        Console.WriteLine($"Microsoft .NET {Environment.Version} rows={rows} exceptions={faults}");
    }
}
