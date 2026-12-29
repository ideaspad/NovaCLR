using System;

public static class Entry
{
    private static int Check(int id, long stamp)
    {
        return unchecked(id * 31 + (int)(stamp >> 32) * 17 + (int)stamp);
    }

    public static int LowHigh(int x)
    {
        var value = (~x, ((long)x << 32) | (uint)(x - 73));
        return Check(value.Item1, value.Item2);
    }

    public static int HighLow(int x)
    {
        var value = (long.MinValue + (long)x * 4294967297L, x + 13);
        return Check(value.Item2, value.Item1);
    }

    public static int Narrow(int x)
    {
        var value = (x, ~x);
        return unchecked(value.Item2 * 13 + value.Item1);
    }

    public static int BothOrders(int x)
    {
        var first = (x, unchecked(long.MaxValue - x));
        var second = (first.Item2, ~first.Item1);
        return unchecked(Check(first.Item1, first.Item2) + Check(second.Item2, second.Item1) * 3);
    }

    public static int Zero(int x)
    {
        var value = (0L, 0);
        value.Item2 = x;
        return Check(value.Item2, value.Item1);
    }

    private static (int, long) Make(int x) => (x - 1, (long)x * 4294967297L);

    public static int Returned(int x)
    {
        var (id, stamp) = Make(x);
        return Check(id, stamp);
    }

    private static ((int, long), (long, int)) Nest(int x) =>
        (Make(x), (long.MinValue + x, ~x));

    public static int Nested(int x)
    {
        var ((a, b), (c, d)) = Nest(x);
        return unchecked(Check(a, b) * 19 + Check(d, c));
    }

    public static int Control(int x) => unchecked(x * 3 + 7);

    public static void Main()
    {
        Console.Error.WriteLine(typeof(object).Assembly.Location);
        int[] inputs = [0, 1, -1, int.MinValue, int.MaxValue];
        foreach (var method in new Converter<int, int>[] {
            LowHigh, HighLow, Narrow, BothOrders, Zero, Returned, Nested, Control })
            Console.WriteLine($"Entry\t{method.Method.Name}\t" +
                string.Join("\t", Array.ConvertAll(inputs, method)));
    }
}
