using System;
using System.Globalization;
using System.Reflection;
using System.Resources;
using Nova.Tests;

internal static class ResourceOracle
{
    static void TraceImage(Assembly assembly, int first)
    {
        const string name = "Pi.π.中.🍎.é";
        using var stream = assembly.GetManifestResourceStream(name);
        if (stream == null || stream.Length != 3 || stream.ReadByte() != first ||
            assembly.GetManifestResourceStream("Pi.π.中.🍎.e\u0301") != null)
            throw new InvalidOperationException("Unexpected resource identity");
        Console.WriteLine($"Image {assembly.FullName} {name} length={stream.Length} first={first}");
    }

    static void Main(string[] args)
    {
        TraceImage(typeof(ResourceCases).Assembly, 11);
        TraceImage(Assembly.LoadFile(args[0]), 99);
        Console.WriteLine($"Runtime {Environment.Version} current={CultureInfo.CurrentCulture.Name}");
        for (var c = CultureInfo.CurrentUICulture; ; c = c.Parent)
        {
            Console.WriteLine($"UI parent '{c.Name}'");
            if (c.Name.Length == 0) break;
        }
        foreach (int i in new[] { 0, 1, 2 })
        {
            Console.WriteLine($"LookupOnce({i})={ResourceCases.LookupOnce(i)}");
            Console.WriteLine($"Culture({i})={ResourceCases.Culture(i)}");
            Console.WriteLine($"Lookup({i})={ResourceCases.Lookup(i)}");
            Console.WriteLine($"Manifest({i})={ResourceCases.Manifest(i)}");
            Console.WriteLine($"Reader({i})={ResourceCases.Reader(i)}");
            Console.WriteLine($"Range({-i})={ResourceCases.Range(-i)}");
        }
        foreach (int start in new[] { -1, 1 })
        {
            try
            {
                try { Array.Fill(new int[1], 1, start, 1); }
                finally { Console.WriteLine("finally"); }
            }
            catch (ArgumentOutOfRangeException e) when (Filter(e))
            {
                Console.WriteLine($"catch {e.GetType()} 0x{e.HResult:x8} {e.ParamName} {e.Message}");
            }
        }
    }

    static bool Filter(Exception e)
    {
        Console.WriteLine($"filter {e.GetType()}");
        return true;
    }
}
