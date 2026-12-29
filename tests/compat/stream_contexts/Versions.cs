using System;
using System.IO;
using System.Linq;
using System.Reflection;
using System.Runtime.Loader;

public static class StreamVersions
{
    private const string Payload = "StreamVersionPayload";
    private const string HighName = "/*HIGH_NAME*/";
    private const string LowName = "/*LOW_NAME*/";
    private static int resolutions;

    private static byte[] High()
    {
        /*HIGH_BYTES*/
    }

    private static byte[] Low()
    {
        /*LOW_BYTES*/
    }

    private static Assembly Decline(AssemblyLoadContext context, AssemblyName request)
    {
        // Distinguish a missing notification from an event for another request.
        if (context.Name != "probe" || request.Name != Payload) resolutions = -100;
        ++resolutions;
        return null;
    }

    private const int ByContext = 0;
    private const int ByText = 1;
    private const int ByName = 2;
    private const int StreamHigh = 3;
    private const int StreamLow = 4;

    private static int Probe(int route, string request, bool high)
    {
        // The group cumulatively loads more images than the simultaneous live limit.
        GC.Collect();
        var owner = new AssemblyLoadContext("probe", true);
        var original = owner.LoadFromStream(new MemoryStream(high ? High() : Low()));
        var decline = new Func<AssemblyLoadContext, AssemblyName, Assembly>(Decline);
        resolutions = 0;
        owner.Resolving += decline;
        var previous = AssemblyLoadContext.CurrentContextualReflectionContext;
        int flags;
        try
        {
            Assembly selected;
            if (route == ByContext)
            {
                selected = owner.LoadFromAssemblyName(new AssemblyName(request));
            }
            else if (route == ByText || route == ByName)
            {
                var scope = owner.EnterContextualReflection();
                try
                {
                    selected = route == ByText ? Assembly.Load(request) : Assembly.Load(new AssemblyName(request));
                }
                finally
                {
                    scope.Dispose();
                }
            }
            else
            {
                selected = owner.LoadFromStream(new MemoryStream(route == StreamHigh ? High() : Low()));
            }
            flags = selected == original ? 1 : 2;
        }
        catch (FileNotFoundException)
        {
            flags = 4;
        }
        catch (FileLoadException)
        {
            flags = 8;
        }

        if (original.FullName == (high ? HighName : LowName)) flags |= 16;
        if (owner.LoadFromAssemblyName(new AssemblyName(Payload)) == original) flags |= 32;
        if (owner.Assemblies.ToArray().Length == 1) flags |= 64;
        if (original.GetManifestResourceStream("Neutral.bin").ReadByte() == (high ? 42 : 25)) flags |= 128;
        if (AssemblyLoadContext.CurrentContextualReflectionContext == previous &&
            AssemblyLoadContext.GetLoadContext(original) == owner) flags |= 256;
        if (resolutions == 1) flags |= 512;
        else if (resolutions != 0) flags |= 1024;
        owner.Resolving -= decline;
        owner.Unload();
        return flags;
    }

    public static int Paired(int x)
    {
        GC.Collect();
        var a = new AssemblyLoadContext("a", true);
        var b = new AssemblyLoadContext("b", true);
        var high = a.LoadFromStream(new MemoryStream(High()));
        var low = b.LoadFromStream(new MemoryStream(Low()));
        int flags = high != low && high.FullName == HighName && low.FullName == LowName ? 1 : 0;
        var request = new AssemblyName(LowName);
        if (a.LoadFromAssemblyName(request) == high) flags |= 2;
        if (b.LoadFromAssemblyName(request) == low) flags |= 4;
        var outer = a.EnterContextualReflection();
        if (Assembly.Load(LowName) == high) flags |= 8;
        var inner = b.EnterContextualReflection();
        if (Assembly.Load(request) == low) flags |= 16;
        inner.Dispose();
        b.Unload();
        if (Assembly.Load(request) == high) flags |= 32;
        outer.Dispose();
        a.Unload();
        return x ^ flags;
    }

    /*METHODS*/

    private static void Write(string name, Func<int, int> call)
    {
        Console.Write("StreamVersions\t" + name);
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
