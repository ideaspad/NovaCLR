using System;
using System.Runtime.CompilerServices;

namespace Nova.Tests;

public static class ConfigurationCases
{
    const string Keys = "System.Resources.UseSystemResourceKeys";
    const string Dynamic = "System.Runtime.CompilerServices.RuntimeFeature.IsDynamicCodeSupported";

    public static int Init(int x)
    {
        RuntimeHelpers.RunClassConstructor(typeof(System.Resources.ResourceReader).TypeHandle);
        return x;
    }

    public static int Read(int x)
    {
        bool value = true;
        bool found = AppContext.TryGetSwitch(Keys, out value);
        return x + (found ? 1 : 0) + (value ? 2 : 0) + (AppContext.GetData(Keys) != null ? 4 : 0);
    }

    public static int WriteSwitch(int x)
    {
        AppContext.SetSwitch(Keys, true);
        return Read(x);
    }

    public static int WriteData(int x)
    {
        AppContext.SetData(Keys, "true");
        return Read(x);
    }

    public static int Direct(int x) => RuntimeFeature.IsDynamicCodeSupported ? x + 1 : x;
    public static int Compiled(int x) => RuntimeFeature.IsDynamicCodeCompiled ? x + 1 : x;
    public static int Named(int x) => RuntimeFeature.IsSupported("IsDynamicCodeSupported") ? x + 1 : x;

    [MethodImpl(MethodImplOptions.InternalCall)]
    static extern int Unavailable(int x);
    static bool Empty(string text) => text == null || text.Length == 0;
    static string Relay(string text) => text;
    static bool InRange(int x, int limit) => (uint)x < (uint)limit;
    static bool Missing(string name) => AppContext.GetData(name) == null;
    static bool Lookup(string name, out bool value) => AppContext.TryGetSwitch(name, out value);

    public static int Nested(int x)
    {
        bool value = true;
        if (Empty(Relay(x > 0 ? "abc" : "x")) || !Empty(null) || !Empty("") ||
            !InRange(4, 7) || !Missing("User.Key") || Lookup("User.Key", out value))
            return Unavailable(x);
        return value ? x : x + 1;
    }

    public static int Mixed(int x) => Empty(x > 0 ? "" : Keys) ? x : Unavailable(x);
    public static int Unbounded(int x) => InRange(x, 7) ? x : Unavailable(x);
    static object data;
    static bool Absent() => data == null;
    public static int Writable(int x)
    {
        data = Keys;
        return Absent() ? x : Unavailable(x);
    }

    public static int Protected(int x)
    {
        try { return 7; }
        finally { data = null; }
    }

#if REFERENCE
    static void Main(string[] args)
    {
        if (args[0] == "early") AppContext.SetData(Dynamic, "false");
        int first = Direct(0);
        AppContext.SetSwitch(Dynamic, true);
        bool set = AppContext.TryGetSwitch(Dynamic, out bool enabled);
        Console.WriteLine($"{args[0]} {first} {Direct(0)} {Compiled(0)} {Named(0)} {set} {enabled}");
        Console.WriteLine($"{Read(10)} {WriteData(10)} {WriteSwitch(10)}");
        Console.WriteLine($"{Init(41)} {Init(-3)}");
        if (Nested(10) != 11 || Nested(-100) != -99) throw new InvalidOperationException();
    }
#endif
}
