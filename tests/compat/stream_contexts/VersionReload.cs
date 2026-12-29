using System;
using System.IO;
using System.Linq;
using System.Reflection;
using System.Runtime.Loader;

public static class StreamVersionReload
{
    private const string Payload = "StreamVersionPayload";
    private const string HighName = "/*HIGH_NAME*/";
    private const string LowName = "/*LOW_NAME*/";

    private static byte[] High()
    {
        /*HIGH_BYTES*/
    }

    private static byte[] Low()
    {
        /*LOW_BYTES*/
    }

    private static int Query(AssemblyLoadContext owner, Assembly[] saved, int route, string name)
    {
        try
        {
            Assembly result;
            if (route == 0)
            {
                result = owner.LoadFromAssemblyName(new AssemblyName(name));
            }
            else
            {
                var scope = owner.EnterContextualReflection();
                try
                {
                    result = route == 1 ? Assembly.Load(name) : Assembly.Load(new AssemblyName(name));
                }
                finally
                {
                    scope.Dispose();
                }
            }
            return result == saved[0] ? 1 : 0;
        }
        catch (FileNotFoundException)
        {
            return 2;
        }
    }

    private static int Observe(AssemblyLoadContext owner, Assembly[] saved, int route, bool high)
    {
        var current = owner.Assemblies.ToArray();
        if (saved.Length != 1 || current.Length != 1 || saved[0] != current[0]) return 0;
        var assembly = saved[0];
        if (AssemblyLoadContext.GetLoadContext(assembly) != owner ||
            assembly.FullName != (high ? HighName : LowName)) return 0;
        if (assembly.GetManifestResourceStream("Neutral.bin").ReadByte() != (high ? 42 : 25)) return 0;
        int bits = 1;
        if (Query(owner, saved, route, Payload) == 1) bits |= 2;
        if (Query(owner, saved, route, LowName) == 1) bits |= 4;
        return bits | Query(owner, saved, route, HighName) << 3;
    }

    private static int Probe(int route, bool high, bool nextHigh)
    {
        GC.Collect();
        var previous = AssemblyLoadContext.CurrentContextualReflectionContext;
        var retiring = new AssemblyLoadContext("same", true);
        var peer = new AssemblyLoadContext("same", true);
        var first = retiring.LoadFromStream(new MemoryStream(high ? High() : Low()));
        var second = peer.LoadFromStream(new MemoryStream(high ? Low() : High()));
        var saved = retiring.Assemblies.ToArray();
        var other = peer.Assemblies.ToArray();
        int bits = Observe(retiring, saved, route, high) | Observe(peer, other, route, !high) << 5;
        retiring.Unload();
        try
        {
            retiring.LoadFromStream(new MemoryStream(nextHigh ? High() : Low()));
        }
        catch (InvalidOperationException)
        {
            bits |= 1 << 25;
        }

        // The old object and its snapshot remain live while a new owner reuses the name.
        var replacement = new AssemblyLoadContext("same", true);
        var third = replacement.LoadFromStream(new MemoryStream(nextHigh ? High() : Low()));
        var fresh = replacement.Assemblies.ToArray();
        try
        {
            replacement.LoadFromStream(new MemoryStream(nextHigh ? Low() : High()));
        }
        catch (FileLoadException)
        {
            bits |= 1 << 26;
        }
        GC.Collect();
        bits |= Observe(replacement, fresh, route, nextHigh) << 10;
        bits |= Observe(peer, other, route, !high) << 15;
        bits |= Observe(retiring, saved, route, high) << 20;
        if (first != second && first != third && second != third &&
            first == saved[0] && second == other[0] && third == fresh[0]) bits |= 1 << 27;
        replacement.Unload();
        peer.Unload();
        return AssemblyLoadContext.CurrentContextualReflectionContext == previous ? bits : -1;
    }

    /*METHODS*/

    private static void Write(string name, Func<int, int> call)
    {
        Console.Write("StreamVersionReload\t" + name);
        foreach (int value in new[] { 0, 1, -1, int.MinValue, int.MaxValue })
            Console.Write("\t" + call(value));
        Console.WriteLine();
    }

    public static void Main()
    {
        Console.WriteLine(Environment.Version);
        /*CALLS*/
    }
}
