public sealed class Counter
{
    public int Value;
    public int Calls;
    public int Next()
    {
        Calls++;
        return Calls;
    }
}

public static partial class Language14
{
    private static void Set(Counter? box, Counter side)
    {
        box?.Value = side.Next() + 8;
    }

    public static int NullAssignment()
    {
        var box = new Counter();
        Set(null, box);
        Set(box, box);
        return box.Calls * 10 + box.Value;
    }

    private static void Add(int[]? target, Counter side)
    {
        target?[side.Next() - 1] += side.Next();
    }

    public static int NullIndex()
    {
        int[] values = { 4 };
        var side = new Counter();
        Add(null, side);
        Add(values, side);
        return side.Calls * 10 + values[0];
    }
}
