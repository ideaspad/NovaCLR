using System.Runtime.CompilerServices;

public static class Entry
{
    internal static int Runs;
    internal static int Order;
    internal static int Value;

    public static int Plain(int arg) => arg * 3 + 1;
    public static int Add(int delta) => Value += delta;
    public static int History(int arg) => Order + 10000 * Runs + arg;
}

internal static class Nested
{
    static Nested()
    {
        Entry.Order = Entry.Order * 10 + 2;
        Entry.Add(Entry.Plain(2));
    }

    internal static int Next(int delta) => Entry.Add(delta);
}

internal static class Bootstrap
{
    // This library exists specifically to exercise C# module initializers.
#pragma warning disable CA2255
    [ModuleInitializer]
    internal static void Init()
    {
        Entry.Runs++;
        Entry.Order = Entry.Order * 10 + 1;
        Entry.Add(Entry.Plain(7));
        Nested.Next(-4);
        Entry.Order = Entry.Order * 10 + 3;
#if BROKEN
        Entry.Add(Divide(Entry.Runs));
#endif
    }

    [ModuleInitializer]
    internal static void Complete()
    {
        Entry.Order = Entry.Order * 10 + 4;
        Entry.Add(5);
    }
#pragma warning restore CA2255

#if BROKEN
    [MethodImpl(MethodImplOptions.NoInlining)]
    internal static int Divide(int runs) => 100 / (runs - 1);
#endif
}
