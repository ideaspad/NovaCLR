using System;

public static class Entry
{
    public static int Single(int x) => new Tuple<int>(~x).Item1;

    public static int Pair(int x)
    {
        var v = Tuple.Create(x + 3, ~x);
        return unchecked(17 * v.Item1 - 3 * v.Item2);
    }

    public static int Seven(int x)
    {
        var v = Tuple.Create(x, 11, 22, -x, x - 1, x ^ 404, 31);
        return unchecked(v.Item1 + 3 * v.Item2 + 5 * v.Item3 + 7 * v.Item4
                       + 11 * v.Item5 + 13 * v.Item6 + 17 * v.Item7);
    }

    public static int Eight(int x)
    {
        var v = Tuple.Create(1, 2, 3, 4, 5, x - 1, 7, ~x);
        return unchecked(v.Rest.Item1 * 113 + v.Item6);
    }

    public static int Deep(int x)
    {
        var inner = Tuple.Create(7, 8, 9, 10, 11, 12, x, -x);
        var v = new Tuple<int, int, int, int, int, int, int,
            Tuple<int, int, int, int, int, int, int, Tuple<int>>>(x ^ 9, 1, 2, 3, 4, 5, 6, inner);
        return unchecked(v.Item1 + v.Rest.Item7 * 3 + v.Rest.Rest.Item1 * 17);
    }

    public static int Split(int x)
    {
        var (a, b) = Tuple.Create(x - 2, x + 3);
        return unchecked(a * 11 + b * 31);
    }

    public static int Alias(int x)
    {
        var pair = Tuple.Create(x - 14, x + 27);
        int value;
        pair.Deconstruct(out value, out value);
        return value;
    }

    public static int SplitEight(int x)
    {
        var v = Tuple.Create(1, 2, 3, 4, 5, x - 1, 7, ~x);
        var (a, b, c, d, e, f, g, h) = v;
        return unchecked(a + 2 * b + 3 * c + 5 * d + 7 * e + 11 * f + 13 * g + 17 * h);
    }

    public static int SplitDeep(int x)
    {
        var inner = Tuple.Create(7, 8, 9, 10, 11, 12, x, -x);
        var v = new Tuple<int, int, int, int, int, int, int,
            Tuple<int, int, int, int, int, int, int, Tuple<int>>>(x ^ 9, 1, 2, 3, 4, 5, 6, inner);
        var (a, b, c, d, e, f, g, h, i, j, k, l, m, n, o) = v;
        return unchecked(a + b + c + d + e + f + g + h + i + j + k + l + m + 3 * n + 17 * o);
    }

    public static int NullItem(int x)
    {
        Tuple<int, int> value = x == 0 ? null : Tuple.Create(x, ~x);
        try { return value.Item2; }
        catch (NullReferenceException) { return 158; }
    }

    public static int MaxArity(int x)
    {
        var last = Tuple.Create(x, -x, x + 8, ~x, 19, 20, x ^ 73);
        var rest = new Tuple<int, int, int, int, int, int, int,
            Tuple<int, int, int, int, int, int, int>>(8, 9, 10, 11, x - 5, 13, 14, last);
        var v = new Tuple<int, int, int, int, int, int, int,
            Tuple<int, int, int, int, int, int, int,
            Tuple<int, int, int, int, int, int, int>>>(x, 2, 3, 4, 5, 6, 7, rest);
        var (a, b, c, d, e, f, g, h, i, j, k, l, m, n, o, p, q, r, s, t, u) = v;
        return unchecked(a + b + c + d + e + f + g + h + i + j + k + 5 * l + m + n
                       + o + 7 * p + q + 11 * r + s + t + 19 * u);
    }

    public static int NullSplit(int x)
    {
        Tuple<int, int> value = x == 0 ? null : Tuple.Create(x, ~x);
        int a = 13, b = 71;
        try { value.Deconstruct(out a, out b); }
        catch (NullReferenceException) { return a * 3 + b; }
        return unchecked(a - b);
    }

    public static int Control(int x) => x ^ 73;

    public static void Main()
    {
        Console.Error.WriteLine(typeof(object).Assembly.Location);
        int[] inputs = [0, 1, -1, int.MinValue, int.MaxValue];
        foreach (var method in new Converter<int, int>[] {
            Single, Pair, Seven, Eight, Deep, Split, Alias, SplitEight, SplitDeep, NullItem,
            MaxArity, NullSplit, Control })
            Console.WriteLine($"Entry\t{method.Method.Name}\t" +
                string.Join("\t", Array.ConvertAll(inputs, method)));
    }
}
