using System;
using System.IO;
using System.Linq;
using System.Reflection;
using System.Runtime.Loader;

public static class StreamVersionResolving
{
    private const string Payload = "StreamVersionPayload";
    private const string HighName = "/*HIGH_NAME*/";
    private const string LowName = "/*LOW_NAME*/";
    private const string Above = "StreamVersionPayload, Version=3.0.0.0, Culture=neutral, PublicKeyToken=null";
    private const string Folded = "streamversionpayload, Version=3.0.0.0, Culture=neutral, PublicKeyToken=null";
    private const string ForeignCulture = "StreamVersionPayload, Version=2.10.20.30, Culture=fr-FR, PublicKeyToken=null";
    private const string Other = "UnrelatedStreamPayload";
    private const string AboveEntry = "StreamVersionResolving, Version=2.0.0.0, Culture=neutral, PublicKeyToken=null";

    private const int ByContext = 0;
    private const int ByText = 1;
    private const int ByName = 2;
    private const int Decline = 0;
    private const int Existing = 1;
    private const int SupplyLow = 2;
    private const int SupplyHigh = 3;
    private const int External = 4;
    private const int Entry = 5;
    private static int mode;
    private static int notifications;
    private static int unloads;
    private static int during;

    private static byte[] High()
    {
        /*HIGH_BYTES*/
    }

    private static byte[] Low()
    {
        /*LOW_BYTES*/
    }

    private static Assembly Resolve(AssemblyLoadContext requester, AssemblyName request)
    {
        ++notifications;
        if (requester.Name != "requester" || request.Name == null) notifications = -100;
        if (mode == Decline) return null;
        if (mode == Existing) return requester.Assemblies.ToArray()[0];
        if (mode == SupplyLow) return requester.LoadFromStream(new MemoryStream(Low()));
        if (mode == SupplyHigh) return requester.LoadFromStream(new MemoryStream(High()));
        if (mode == Entry) return Assembly.GetExecutingAssembly();

        // Always return the exact same external object. Counting calls alone
        // cannot distinguish an alias from a fresh definition in the borrower.
        var all = AppDomain.CurrentDomain.GetAssemblies();
        for (int i = 0; i < all.Length; ++i)
        {
            if (all[i].FullName == HighName && AssemblyLoadContext.GetLoadContext(all[i]).Name == "provider")
                return all[i];
        }
        return null;
    }

    private static int Lookup(AssemblyLoadContext owner, int route, string text)
    {
        try
        {
            Assembly result;
            if (route == ByContext)
            {
                result = owner.LoadFromAssemblyName(new AssemblyName(text));
            }
            else
            {
                var scope = owner.EnterContextualReflection();
                try
                {
                    result = route == ByText ? Assembly.Load(text) : Assembly.Load(new AssemblyName(text));
                }
                finally
                {
                    scope.Dispose();
                }
            }
            var context = AssemblyLoadContext.GetLoadContext(result);
            if (context == owner)
            {
                if (result.FullName == HighName) return 1;
                if (result.FullName == LowName) return 2;
            }
            if (context.Name == "provider" && result.FullName == HighName) return 3;
            if (context == AssemblyLoadContext.Default && result == Assembly.GetExecutingAssembly()) return 4;
            return 5;
        }
        catch (FileNotFoundException) { return 6; }
        catch (FileLoadException) { return 7; }
        catch (InvalidOperationException) { return 8; }
    }

    private static void Unloading(AssemblyLoadContext context)
    {
        ++unloads;
        during = Lookup(context, ByContext, Payload);
    }

    private static int Probe(int route, int handler, int resident, string first, string second, bool keep)
    {
        GC.Collect();
        mode = handler;
        notifications = 0;
        unloads = 0;
        during = 0;
        var previous = AssemblyLoadContext.CurrentContextualReflectionContext;
        var owner = new AssemblyLoadContext("requester", true);
        var provider = new AssemblyLoadContext("provider", true);
        if (handler == External) provider.LoadFromStream(new MemoryStream(High()));
        if (resident != 0)
            owner.LoadFromStream(new MemoryStream(resident == 1 ? High() : Low()));

        var resolve = new Func<AssemblyLoadContext, AssemblyName, Assembly>(Resolve);
        var unload = new Action<AssemblyLoadContext>(Unloading);
        owner.Unloading += unload;
        owner.Resolving += resolve;
        int one = Lookup(owner, route, first);
        int two = Lookup(owner, route, second);
        if (!keep) owner.Resolving -= resolve;
        int before = Lookup(owner, route, first);
        owner.Unload();
        owner.Unload();
        int after = Lookup(owner, route, first);
        if (keep) owner.Resolving -= resolve;
        int removed = Lookup(owner, route, first);
        int simple = Lookup(owner, route, Payload);
        provider.Unload();
        if (unloads != 1 || notifications < 0 || notifications > 9 ||
            AssemblyLoadContext.CurrentContextualReflectionContext != previous) return -1;
        return one + 10 * two + 100 * before + 1000 * during + 10000 * after +
               100000 * removed + 1000000 * simple + 10000000 * notifications;
    }

    /*METHODS*/

    private static void Write(string name, Func<int, int> call)
    {
        Console.Write("StreamVersionResolving\t" + name);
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
