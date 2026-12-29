using System;
using System.IO;
using System.Reflection;
using System.Runtime.Loader;

public static class StreamVersionDisplay
{
    private const string Payload = "StreamVersionPayload";
    private const string HighName = "/*HIGH_NAME*/";
    private static string parsed;
    private static string parsedCulture;
    private static string notified;
    private static int notifications;
    private static int wrong;

    private static byte[] High()
    {
        /*HIGH_BYTES*/
    }

    private static Assembly Decline(AssemblyLoadContext owner, AssemblyName request)
    {
        ++notifications;
        if (owner.Name != "display" || request.Name != Payload) wrong = 1;
        notified = request.FullName;
        return null;
    }

    private static int Probe(int route, string text, string expectedName, string culture, string expectedEvent)
    {
        GC.Collect();
        var previous = AssemblyLoadContext.CurrentContextualReflectionContext;
        var owner = new AssemblyLoadContext("display", true);
        var resident = owner.LoadFromStream(new MemoryStream(High()));
        var decline = new Func<AssemblyLoadContext, AssemblyName, Assembly>(Decline);
        owner.Resolving += decline;
        parsed = null;
        parsedCulture = null;
        notified = null;
        notifications = 0;
        wrong = 0;
        int stage = 2;
        int flags = 0;
        try
        {
            AssemblyName name = null;
            if (route != 1)
            {
                name = new AssemblyName(text);
                stage = 16;
                if (name.Name != Payload) wrong = 1;
                parsed = name.FullName;
                parsedCulture = name.CultureName;
            }
            stage = 4;
            Assembly result;
            if (route == 0)
            {
                result = owner.LoadFromAssemblyName(name);
            }
            else
            {
                var scope = owner.EnterContextualReflection();
                try
                {
                    result = route == 1 ? Assembly.Load(text) : Assembly.Load(name);
                }
                finally
                {
                    scope.Dispose();
                }
            }
            if (result == resident) flags = 1;
        }
        catch (FileLoadException) { flags = stage; }
        catch (FileNotFoundException) { if (stage == 4) flags = 8; }
        owner.Resolving -= decline;
        if (parsed == expectedName && parsedCulture == culture) flags |= 32;
        if (notified == expectedEvent && notifications == (expectedEvent == null ? 0 : 1)) flags |= 64;
        if (owner.LoadFromAssemblyName(new AssemblyName(Payload)) == resident &&
            resident.FullName == HighName && AssemblyLoadContext.GetLoadContext(resident) == owner) flags |= 128;
        owner.Unload();
        return wrong == 0 && AssemblyLoadContext.CurrentContextualReflectionContext == previous ? flags : -1;
    }

    /*METHODS*/

    private static string Show(string value)
    {
        return value == null ? "-" : value.Length == 0 ? "<empty>" : value;
    }

    private static void Write(string name, Func<int, int> call)
    {
        Console.Write("StreamVersionDisplay\t" + name);
        foreach (int value in new[] { 0, 1, -1, int.MinValue, int.MaxValue })
            Console.Write("\t" + call(value));
        Console.WriteLine("\t" + Show(parsed) + "\t" + Show(parsedCulture) + "\t" + Show(notified));
    }

    public static void Main()
    {
        Console.WriteLine(Environment.Version);
        /*CALLS*/
    }
}
