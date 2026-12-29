using System;
using System.IO;
using System.Reflection;
using System.Runtime.Loader;

public static class StreamVersionNames
{
    private const string Payload = "StreamVersionPayload";
    private const int Empty = 0;
    private const int Parsed = 1;
    private const int Entry = 2;
    private const int Definition = 3;
    private const int Reference = 4;
    private const int ByContext = 5;
    private const int ByText = 6;
    private const int ByName = 7;

    private static int observations;
    private static string simple;
    private static string full;
    private static string culture;
    private static int major;
    private static int minor;
    private static int build;
    private static int revision;

    private static byte[] High()
    {
        /*HIGH_BYTES*/
    }

    private static void Observe(AssemblyName name)
    {
        ++observations;
        simple = name.Name;
        full = name.FullName;
        culture = name.CultureName;
        var version = name.Version;
        if (version is null)
        {
            major = -1;
            minor = -1;
            build = -1;
            revision = -1;
        }
        else
        {
            major = version.Major;
            minor = version.Minor;
            build = version.Build;
            revision = version.Revision;
        }
    }

    private static Assembly Decline(AssemblyLoadContext context, AssemblyName request)
    {
        if (context.Name != "properties") observations = -100;
        Observe(request);
        return null;
    }

    private static int Probe(int route, string request)
    {
        observations = 0;
        if (route == Empty || route == Parsed)
        {
            Observe(route == Empty ? new AssemblyName() : new AssemblyName(request));
            return 1;
        }
        if (route == Entry)
        {
            Observe(Assembly.GetExecutingAssembly().GetName());
            return 2;
        }

        GC.Collect();
        var owner = new AssemblyLoadContext("properties", true);
        var original = owner.LoadFromStream(new MemoryStream(High()));
        var previous = AssemblyLoadContext.CurrentContextualReflectionContext;
        int flags = 0;
        if (route == Definition)
        {
            Observe(original.GetName());
            flags = 2;
        }
        else if (route == Reference)
        {
            var refs = original.GetReferencedAssemblies();
            if (refs.Length == 1)
            {
                Observe(refs[0]);
                flags = 4;
            }
        }
        else
        {
            var decline = new Func<AssemblyLoadContext, AssemblyName, Assembly>(Decline);
            owner.Resolving += decline;
            try
            {
                Assembly selected;
                if (route == ByContext)
                {
                    selected = owner.LoadFromAssemblyName(new AssemblyName(request));
                }
                else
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
                if (selected == original) flags = 8;
                Observe(selected.GetName());
            }
            catch (FileNotFoundException)
            {
                // Only the Resolving callback may supply the observation on a miss.
                flags = 16;
            }
            owner.Resolving -= decline;
        }
        if (AssemblyLoadContext.CurrentContextualReflectionContext == previous &&
            owner.LoadFromAssemblyName(new AssemblyName(Payload)) == original) flags |= 32;
        owner.Unload();
        return flags;
    }

    private static int Check(string expectedName, string expectedFull, string expectedCulture,
                             int expectedMajor, int expectedMinor, int expectedBuild, int expectedRevision)
    {
        int flags = observations == 1 ? 64 : 0;
        if (simple == expectedName && full == expectedFull) flags |= 128;
        if (culture == expectedCulture) flags |= 256;
        if (major == expectedMajor && minor == expectedMinor &&
            build == expectedBuild && revision == expectedRevision) flags |= 512;
        return flags;
    }

    /*METHODS*/

    private static string Text(string value)
    {
        return value == null ? "<null>" : value.Length == 0 ? "<empty>" : value;
    }

    private static void Write(string name, Func<int, int> call)
    {
        Console.Write("StreamVersionNames\t" + name);
        foreach (int value in new[] { 0, 1, -1, int.MinValue, int.MaxValue })
            Console.Write("\t" + call(value));
        string version = major < 0 ? "<null>" : $"{major}.{minor}.{build}.{revision}";
        Console.WriteLine($"\t{Text(simple)}\t{Text(full)}\t{Text(culture)}\t{version}");
    }

    public static void Main()
    {
        Console.WriteLine(Environment.Version);
        /*CALLS*/
    }
}
