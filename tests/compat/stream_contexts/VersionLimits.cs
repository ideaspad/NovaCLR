using System;
using System.IO;
using System.Reflection;
using System.Runtime.Loader;

public static class StreamVersionLimits
{
    private const string Payload = "StreamVersionPayload";
    private const string HighName = "/*HIGH_NAME*/";
    private const int ByContext = 0;
    private const int ByText = 1;
    private const int ByName = 2;
    private static string fullName;
    private static string eventName;
    private static int resolutions;

    private static byte[] High()
    {
        /*HIGH_BYTES*/
    }

    private static Assembly Decline(AssemblyLoadContext context, AssemblyName request)
    {
        ++resolutions;
        eventName = request.FullName;
        return null;
    }

    private static int Probe(int route, string request, string normalized)
    {
        GC.Collect();
        var owner = new AssemblyLoadContext("limits", true);
        var original = owner.LoadFromStream(new MemoryStream(High()));
        var decline = new Func<AssemblyLoadContext, AssemblyName, Assembly>(Decline);
        owner.Resolving += decline;
        fullName = null;
        eventName = null;
        resolutions = 0;
        var previous = AssemblyLoadContext.CurrentContextualReflectionContext;
        // A FileLoadException from the constructor must not be accepted as a lookup failure.
        const int constructing = 8;
        const int reading = 16;
        const int loading = 32;
        int stage = constructing;
        int flags = 0;
        try
        {
            AssemblyName name = null;
            if (route != ByText)
            {
                name = new AssemblyName(request);
                stage = reading;
                fullName = name.FullName;
            }
            stage = loading;
            Assembly selected;
            if (route == ByContext)
            {
                selected = owner.LoadFromAssemblyName(name);
            }
            else
            {
                var scope = owner.EnterContextualReflection();
                try
                {
                    selected = route == ByText ? Assembly.Load(request) : Assembly.Load(name);
                }
                finally
                {
                    scope.Dispose();
                }
            }
            flags = selected == original ? 1 : 2;
        }
        catch (FileNotFoundException)
        {
            if (stage == loading) flags = 4;
        }
        catch (FileLoadException)
        {
            flags = stage;
        }

        if (fullName != null && fullName == normalized) flags |= 64;
        if (owner.LoadFromAssemblyName(new AssemblyName(Payload)) == original) flags |= 512;
        if (resolutions == 0) flags |= 128;
        if (resolutions == 1 && eventName == normalized) flags |= 256;
        if (AssemblyLoadContext.CurrentContextualReflectionContext == previous &&
            AssemblyLoadContext.GetLoadContext(original) == owner && original.FullName == HighName) flags |= 1024;
        owner.Resolving -= decline;
        owner.Unload();
        return flags;
    }

    /*METHODS*/

    private static void Write(string name, Func<int, int> call)
    {
        Console.Write("StreamVersionLimits\t" + name);
        foreach (int value in new[] { 0, 1, -1, int.MinValue, int.MaxValue })
            Console.Write("\t" + call(value));
        Console.WriteLine("\t" + (fullName ?? "-") + "\t" + (eventName ?? "-"));
    }

    public static void Main()
    {
        Console.WriteLine(Environment.Version);
        /*CALLS*/
    }
}
