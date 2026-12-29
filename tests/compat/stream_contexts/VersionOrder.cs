using System;
using System.IO;
using System.Linq;
using System.Reflection;
using System.Runtime.Loader;

public static class StreamVersionOrder
{
    private const string Simple = "StreamVersionPayload";
    private const string Lower = "streamversionpayload";
    private const string Upper = "STREAMVERSIONPAYLOAD";
    private const string Exact = "StreamVersionPayload, Version=2.10.20.30, Culture=neutral, PublicKeyToken=null";
    private const string Folded = "streamversionpayload, Version=2.10.20.30, Culture=neutral, PublicKeyToken=null";
    private const string Low = "StreamVersionPayload, Version=2.9.999.999, Culture=neutral, PublicKeyToken=null";
    private const string High = "StreamVersionPayload, Version=3.0.0.0, Culture=neutral, PublicKeyToken=null";

    private static int notifications;
    private static int route;
    private static int wrong;

    private static byte[] Image()
    {
        /*HIGH_BYTES*/
    }

    private static int Query(AssemblyLoadContext context, string key, Assembly[] snapshot)
    {
        try
        {
            Assembly result;
            if (route == 0)
            {
                result = context.LoadFromAssemblyName(new AssemblyName(key));
            }
            else
            {
                var scope = context.EnterContextualReflection();
                try
                {
                    result = route == 1 ? Assembly.Load(key) : Assembly.Load(new AssemblyName(key));
                }
                finally
                {
                    scope.Dispose();
                }
            }
            if (result.FullName != Exact) wrong = 1;
            if (snapshot != null)
            {
                int matches = 0;
                for (int i = 0; i < snapshot.Length; ++i)
                    if (snapshot[i] == result) ++matches;
                if (matches != 1) wrong = 1;
            }
            return 1;
        }
        catch (FileNotFoundException)
        {
            return 0;
        }
    }

    private static int Read(AssemblyLoadContext context, Assembly[] target)
    {
        return Query(context, Simple, target) |
               Query(context, Lower, target) << 1 |
               Query(context, Upper, target) << 2 |
               Query(context, Exact, target) << 3 |
               Query(context, Low, target) << 4 |
               Query(context, High, target) << 5 |
               Query(context, Simple, target) << 6;
    }

    private static int Probe(int path, bool standard, int before, string request)
    {
        GC.Collect();
        wrong = 0;
        route = path;
        var ambient = AssemblyLoadContext.CurrentContextualReflectionContext;
        var normal = AssemblyLoadContext.Default;
        var peer = new AssemblyLoadContext("peer", true);
        var own = before == 1 ? new AssemblyLoadContext("own", true) : null;
        int initial = 0;
        if (before != 0)
        {
            var requester = before == 1 ? own : before == 2 ? peer : normal;
            initial = Query(requester, request, null) + 1;
        }

        if (own == null) own = new AssemblyLoadContext("own", true);
        var owner = standard ? normal : own;
        var loaded = owner.LoadFromStream(new MemoryStream(Image()));
        var fresh = new AssemblyLoadContext("fresh", true);
        var snapshot = owner.Assemblies.ToArray();
        int results = Read(own, snapshot) | Read(peer, snapshot) << 7 |
                      Read(fresh, snapshot) << 14 | Read(normal, snapshot) << 21 | initial << 28;
        if (AssemblyLoadContext.GetLoadContext(loaded) != owner) wrong = 1;
        own.Unload();
        peer.Unload();
        fresh.Unload();
        return wrong != 0 || AssemblyLoadContext.CurrentContextualReflectionContext != ambient ? -1 : results;
    }

    private static Assembly Supply(AssemblyLoadContext context, AssemblyName name)
    {
        ++notifications;
        return context.LoadFromStream(new MemoryStream(Image()));
    }

    private static int Resolve(int path, string request)
    {
        GC.Collect();
        route = path;
        wrong = 0;
        notifications = 0;
        var owner = new AssemblyLoadContext("own", true);
        var ambient = AssemblyLoadContext.CurrentContextualReflectionContext;
        var supply = new Func<AssemblyLoadContext, AssemblyName, Assembly>(Supply);
        owner.Resolving += supply;
        int first = Query(owner, request, null);
        owner.Resolving -= supply;
        int bits = Query(owner, Simple, null) | Query(owner, request, null) << 1 |
                   Query(owner, Lower, null) << 2 | Query(owner, Upper, null) << 3 |
                   Query(owner, Exact, null) << 4 | Query(owner, Simple, null) << 5;
        owner.Unload();
        return wrong != 0 || first != 1 || notifications != 1 ||
               AssemblyLoadContext.CurrentContextualReflectionContext != ambient ? -1 : bits;
    }

    /*METHODS*/

    private static void Write(string name, Func<int, int> call)
    {
        Console.Write("StreamVersionOrder\t" + name);
        foreach (int value in new[] { 0, 1, -1, int.MinValue, int.MaxValue })
            Console.Write("\t" + call(value));
        Console.WriteLine();
    }

    public static void Main(string[] args)
    {
        Console.WriteLine(Environment.Version);
        switch (args[0])
        {
            /*CALLS*/
            default: throw new ArgumentException("unknown case");
        }
    }
}
