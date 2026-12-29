using System.Runtime.CompilerServices;

public static class Ledger
{
    public static int Modules, Starts, Closed, Faults, Wrappers, Divisor, Seed;

    [ModuleInitializer]
    public static void Start()
    {
        ++Modules;
        Seed = 5;
    }

    public static int State(int n) => n ^ (Modules * 10000 + Starts * 1000 + Closed * 100 + Faults * 10 + Wrappers);
    internal static int Take(int value) => value * 10 + ++Closed;
    public static int Local(int n) => n ^ Broken.Value;
    public static int Snapshot(int n) => n ^ Regular.Initial;
    public static int Nested(int n) => n ^ Wrapped<int>.Value;
}

public static class Regular
{
    public static int Number;
    public static readonly int Initial;

    static Regular()
    {
        ++Ledger.Starts;
        Number = Ledger.Seed;
        Initial = Cell<int>.Value;
        Number += 7;
    }
}

public static class Cell<T>
{
    public static readonly int Value;

    static Cell()
    {
        Value = Ledger.Take(Regular.Number);
    }
}

public static class Broken
{
    public static readonly int Value;

    static Broken()
    {
        ++Ledger.Faults;
        Value = 19 / Ledger.Divisor;
    }
}

public static class Wrapped<T>
{
    public static readonly int Value;

    static Wrapped()
    {
        ++Ledger.Wrappers;
        Value = Broken.Value;
    }
}

public static class Collecting
{
    public static readonly int Value;

    static Collecting()
    {
        System.GC.Collect();
        Value = 29;
    }
}
