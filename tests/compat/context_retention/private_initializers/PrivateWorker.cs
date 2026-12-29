using System.Reflection;
using System.Runtime.CompilerServices;
using System.Runtime.Loader;

[assembly: AssemblyVersion("1.0.0.0")]

public static class Entry
{
    public static int Runs;
    public static int BrokenRuns;
    private static int counter;

    [ModuleInitializer]
    public static void Start()
    {
        // Every owner loads the exact same image. A retry of a failed
        // initializer would succeed and become visible in the next method.
        ++Runs;
        var context = AssemblyLoadContext.GetLoadContext(Assembly.GetExecutingAssembly());
        counter = context.Name == "bad" ? 18 / (Runs - 1) : 20 * Runs;
    }

    public static int Next(int n) => n ^ ++counter;
    public static int Peek(int n) => n ^ counter;
    public static int Checked(int n) => checked(n + 1);
}

public static class Broken
{
    private static readonly int value;
    static Broken()
    {
        ++Entry.BrokenRuns;
        value = checked(int.MaxValue + (2 - Entry.BrokenRuns));
    }

    public static int Next(int n) => n + value;
    public static int Peek(int n) => n ^ value;
}
