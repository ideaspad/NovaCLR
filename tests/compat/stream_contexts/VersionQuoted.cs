using System;
using System.IO;
using System.Reflection;
using System.Runtime.Loader;

public static class StreamVersionQuoted
{
    private const string Normal = "StreamVersionPayload";
    private const string NormalFull = "/*HIGH_NAME*/";
    private const string Special = "Stream,Name=Identity";
    private const string SpecialFull = "Stream\\,Name\\=Identity, Version=2.10.20.30, Culture=neutral, PublicKeyToken=null";
    private static int calls;
    private static string observed;
    private static string notified;
    private static string simple;
    private static string definition;

    private static byte[] High()
    {
        /*HIGH_BYTES*/
    }

    private static byte[] Escaped()
    {
        /*SPECIAL_BYTES*/
    }

    private static Assembly Decline(AssemblyLoadContext owner, AssemblyName request)
    {
        if (owner.Name != "quoted") calls = -100;
        ++calls;
        simple = request.Name;
        notified = request.FullName;
        return null;
    }

    private static int Probe(int route, bool special, string text, string expectedSimple,
                             string expectedFull, string expectedCulture, string expectedEvent)
    {
        GC.Collect();
        var previous = AssemblyLoadContext.CurrentContextualReflectionContext;
        var owner = new AssemblyLoadContext("quoted", true);
        var resident = owner.LoadFromStream(new MemoryStream(special ? Escaped() : High()));
        var handler = new Func<AssemblyLoadContext, AssemblyName, Assembly>(Decline);
        owner.Resolving += handler;
        observed = null;
        notified = null;
        simple = null;
        calls = 0;
        int stage = 2;
        int flags = 0;
        int wrong = 0;
        try
        {
            AssemblyName name = null;
            if (route != 1)
            {
                name = new AssemblyName(text);
                stage = 16;
                observed = name.FullName;
                var again = new AssemblyName(observed);
                if (name.Name != expectedSimple || name.CultureName != expectedCulture ||
                    again.Name != name.Name || again.FullName != observed) wrong = 1;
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
        owner.Resolving -= handler;
        if (observed == expectedFull) flags |= 32;
        if (notified == expectedEvent &&
            (expectedEvent == null ? calls == 0 : calls == 1 && simple == expectedSimple)) flags |= 64;
        var actual = resident.GetName();
        definition = resident.FullName;
        if (actual.Name == (special ? Special : Normal) && definition == (special ? SpecialFull : NormalFull) &&
            actual.FullName == definition && owner.LoadFromAssemblyName(new AssemblyName(definition)) == resident)
            flags |= 128;
        owner.Unload();
        return wrong == 0 && AssemblyLoadContext.CurrentContextualReflectionContext == previous ? flags : -1;
    }

    /*METHODS*/

    private static void Write(string name, Func<int, int> call)
    {
        Console.Write("StreamVersionQuoted\t" + name);
        foreach (int value in new[] { 0, 1, -1, int.MinValue, int.MaxValue })
            Console.Write("\t" + call(value));
        Console.WriteLine("\t" + (observed ?? "-") + "\t" + (notified ?? "-") + "\t" + definition);
    }

    public static void Main()
    {
        Console.WriteLine(Environment.Version);
        /*CALLS*/
    }
}
