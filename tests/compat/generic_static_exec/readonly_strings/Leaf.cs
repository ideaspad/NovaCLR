namespace Base;

public static class Counter
{
    public static int Runs;
    public static int Trace;
}

public static class Leaf
{
    public static readonly string Seed;
    public static readonly string Distinct;
    public static readonly string Stable = "shared-literal";
    public static string Active;

    static Leaf()
    {
        ++Counter.Runs;
        Counter.Trace = Counter.Trace * 10 + 1;
        Seed = new string('k', 9);
        Distinct = new string('k', 9);
        Active = Seed;
    }
}
