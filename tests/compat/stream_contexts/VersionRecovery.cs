using System;
using System.IO;
using System.Linq;
using System.Reflection;
using System.Runtime.Loader;

public static class StreamVersionRecovery
{
    private const string Simple = "StreamVersionPayload";
    private const string Token = ", PublicKeyToken=null";
    private const string Neutral = ", Culture=neutral";
    private const string Low = Simple + ", Version=2.9.999.999";
    private const string LowerCase = "streamversionpayload, Version=2.9.999.999";
    private const string High = "/*HIGH_NAME*/";
    private const string Partial = Simple + ", Version=2.10";
    private const string OtherToken = Low + ", PublicKeyToken=aaaabbbbccccdddd";
    private const string Above = Simple + ", Version=3.0.0.0";
    private static int route;
    private static int action;
    private static int callbacks;
    private static int wrong;

    private static byte[] Image()
    {
        /*HIGH_BYTES*/
    }

    private static Assembly Resolve(AssemblyLoadContext owner, AssemblyName request)
    {
        ++callbacks;
        if (owner.Name != "recover" || request.Name == null) wrong = 1;
        if (callbacks == 2) return owner.Assemblies.ToArray()[0];
        var assembly = owner.LoadFromStream(new MemoryStream(Image()));
        if (action == 1) return assembly;
        if (action == 2) return null;
        throw new InvalidOperationException();
    }

    private static int Query(AssemblyLoadContext owner, string text, bool initial)
    {
        try
        {
            Assembly result;
            if (route == 0)
            {
                result = owner.LoadFromAssemblyName(new AssemblyName(text));
            }
            else
            {
                var scope = owner.EnterContextualReflection();
                try
                {
                    result = route == 1 ? Assembly.Load(text) : Assembly.Load(new AssemblyName(text));
                }
                finally
                {
                    scope.Dispose();
                }
            }
            if (result.FullName != High || AssemblyLoadContext.GetLoadContext(result) != owner ||
                !owner.Assemblies.Contains(result)) wrong = 1;
            return 1;
        }
        catch (FileNotFoundException) { return 0; }
        catch (FileLoadException)
        {
            if (!initial) wrong = 1;
            return 2;
        }
    }

    private static int Probe(int path, string key, int mode, bool retry)
    {
        GC.Collect();
        route = path;
        action = mode;
        callbacks = 0;
        wrong = 0;
        var previous = AssemblyLoadContext.CurrentContextualReflectionContext;
        var owner = new AssemblyLoadContext("recover", true);
        var resolver = new Func<AssemblyLoadContext, AssemblyName, Assembly>(Resolve);
        if (mode != 0) owner.Resolving += resolver;
        int first = Query(owner, key, true);
        if (mode == 0) owner.LoadFromStream(new MemoryStream(Image()));
        int again = retry ? Query(owner, key, false) : 0;
        if (mode != 0) owner.Resolving -= resolver;
        int mask = Query(owner, Simple, false) |
                   Query(owner, Simple + Token, false) << 1 |
                   Query(owner, Simple + Neutral, false) << 2 |
                   Query(owner, Simple + Neutral + Token, false) << 3 |
                   Query(owner, "streamversionpayload", false) << 4 |
                   Query(owner, Low, false) << 5 |
                   Query(owner, Low + Token, false) << 6 |
                   Query(owner, Low + Neutral, false) << 7 |
                   Query(owner, Low + Neutral + Token, false) << 8 |
                   Query(owner, LowerCase, false) << 9 |
                   Query(owner, Partial, false) << 10 |
                   Query(owner, Partial + ".0", false) << 11 |
                   Query(owner, High, false) << 12 |
                   Query(owner, OtherToken, false) << 13 |
                   Query(owner, Above, false) << 14 |
                   Query(owner, Simple + ", Version=02.009.0999.0999", false) << 15;
        if (owner.Assemblies.ToArray().Length != 1 || callbacks > 2) wrong = 1;
        owner.Unload();
        if (wrong != 0 || AssemblyLoadContext.CurrentContextualReflectionContext != previous) return -1;
        return mask | first << 16 | again << 18 | callbacks << 19;
    }

    /*METHODS*/

    private static void Write(string name, Func<int, int> call)
    {
        Console.Write("StreamVersionRecovery\t" + name);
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
