// Read metadata from these freshly built fixtures only. No fixture methods are invoked.
using System;
using System.Collections.Generic;
using System.IO;
using System.Linq;
using System.Reflection;

static class Sites
{
    static void Check(bool ok, string message)
    {
        if (!ok) throw new InvalidDataException(message);
    }

    static MethodInfo Call(MethodInfo method, int offset, int table)
    {
        byte[] bytes = method.GetMethodBody().GetILAsByteArray();
        Check(bytes[offset] == 0x28, $"{method} IL_{offset:X4} is not a call");
        int token = BitConverter.ToInt32(bytes, offset + 1);
        Check((token >> 24) == table, $"Unexpected operand {token:X8}");
        return (MethodInfo)method.Module.ResolveMethod(token);
    }

    static void InspectBridge(string path, string sites)
    {
        var entry = Assembly.LoadFrom(path).GetType("Entry", true);
        var bridge = Assembly.LoadFrom(Path.Combine(Path.GetDirectoryName(path), "Bridge.dll"));
        var leaf = Assembly.LoadFrom(Path.Combine(Path.GetDirectoryName(path), "Leaf.dll"));
        var rows = File.ReadLines(sites).Skip(1).Select(line => line.Split('\t')).ToArray();
        var targets = new HashSet<int>();
        int count = 0;
        foreach (var method in entry.GetMethods(BindingFlags.Public | BindingFlags.Static))
        {
            if (!method.Name.StartsWith("chain_", StringComparison.Ordinal)) continue;
            var outer = rows.Single(r => r[0] == "Entry::" + method.Name && r[5].StartsWith("Bridge::"));
            var middle = Call(method, Convert.ToInt32(outer[2][3..], 16), 10);
            var inner = rows.Single(r => r[0] == outer[5]);
            int offset = Convert.ToInt32(inner[2][3..], 16);
            var target = Call(middle, offset, 10);
            Check(method.MetadataToken.ToString("X8") == outer[1] &&
                middle.Module.Assembly == bridge && middle.Name == outer[5][8..] &&
                middle.MetadataToken.ToString("X8") == outer[4] && outer[4] == inner[1] &&
                target.Module.Assembly == leaf && "Leaf::" + target.Name == inner[5] &&
                target.MetadataToken.ToString("X8") == inner[4], "Incorrect Bridge or Leaf target");
            foreach (var (owner, row) in new[] { (method, outer), (middle, inner) })
            {
                var body = owner.GetMethodBody().GetILAsByteArray();
                int token = BitConverter.ToInt32(body, Convert.ToInt32(row[2][3..], 16) + 1);
                Check(token.ToString("X8") == row[3] &&
                    Convert.ToHexString(owner.Module.ResolveSignature(token)) == row[6], "MemberRef drift");
            }
            targets.Add(middle.MetadataToken);
            count++;
        }
        Check(count == 56 && targets.Count == 10, "Unexpected nested method inventory");
    }

    static void Main(string[] args)
    {
        InspectBridge(args[0], args[1]);
        var entry = Assembly.LoadFrom(args[2]).GetType("Entry", true);
        var caller = entry.GetMethod("Count129");
        var root = Call(caller, 1, 10);
        Check(caller.MetadataToken == 0x06000002 && root.Module.Name == "GraphLibrary.dll" &&
            root.DeclaringType.FullName == "Boundary" && root.Name == "Count129", "Wrong graph root");

        // The typed graph counts the external root once and one node per distinct leaf.
        var body = root.GetMethodBody().GetILAsByteArray();
        var seen = new HashSet<int> { root.MetadataToken };
        int pc = 0;
        for (int i = 0; i < 128; i++)
        {
            Check(body[pc++] == 0x02, "Expected ldarg.0");
            var target = Call(root, pc, 6);
            Check(target.DeclaringType == root.DeclaringType && target.Name == $"Leaf{i}" &&
                seen.Add(target.MetadataToken), "Unexpected or repeated leaf");
            if (seen.Count == 129)
                Console.WriteLine($"{root.MetadataToken:X8}\tIL_{pc:X4}\t{target.MetadataToken:X8}\t{target.Name}");
            pc += 5;
            if (i > 0) Check(body[pc++] == 0x58, "Expected add");
        }
        Check(pc + 1 == body.Length && body[pc] == 0x2A, "Expected ret");
    }
}
