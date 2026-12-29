using System;

public static class Entry
{
    public static int One(int x)
    {
        var a = Tuple.Create(x + 13).ToValueTuple();
        var b = a.ToTuple();
        return unchecked(1 * b.Item1);
    }

    public static int Two(int x)
    {
        var a = Tuple.Create(x + 13, ~x).ToValueTuple();
        var b = a.ToTuple();
        return unchecked(1 * b.Item1 + 3 * b.Item2);
    }

    public static int Three(int x)
    {
        var a = Tuple.Create(x + 13, ~x, x * 11).ToValueTuple();
        var b = a.ToTuple();
        return unchecked(1 * b.Item1 + 3 * b.Item2 + 5 * b.Item3);
    }

    public static int Four(int x)
    {
        var a = Tuple.Create(x + 13, ~x, x * 11, x - 4).ToValueTuple();
        var b = a.ToTuple();
        return unchecked(1 * b.Item1 + 3 * b.Item2 + 5 * b.Item3 + 7 * b.Item4);
    }

    public static int Five(int x)
    {
        var a = Tuple.Create(x + 13, ~x, x * 11, x - 4, x ^ 51).ToValueTuple();
        var b = a.ToTuple();
        return unchecked(1 * b.Item1 + 3 * b.Item2 + 5 * b.Item3 + 7 * b.Item4 + 9 * b.Item5);
    }

    public static int Six(int x)
    {
        var a = Tuple.Create(x + 13, ~x, x * 11, x - 4, x ^ 51, -x).ToValueTuple();
        var b = a.ToTuple();
        return unchecked(1 * b.Item1 + 3 * b.Item2 + 5 * b.Item3 + 7 * b.Item4 + 9 * b.Item5 + 11 * b.Item6);
    }

    public static int Seven(int x)
    {
        var a = Tuple.Create(x + 13, ~x, x * 11, x - 4, x ^ 51, -x, x + 9).ToValueTuple();
        var b = a.ToTuple();
        return unchecked(1 * b.Item1 + 3 * b.Item2 + 5 * b.Item3 + 7 * b.Item4 + 9 * b.Item5 + 11 * b.Item6 + 13 * b.Item7);
    }

    public static int ValueCreate(int x) => ValueTuple.Create(x, ~x).Item2;

    public static int ZeroValue(int x)
    {
        var value = x == 0 ? default : ValueTuple.Create(x, ~x);
        var tuple = value.ToTuple();
        return unchecked(1 * tuple.Item1 + 3 * tuple.Item2);
    }

    public static int Identity(int x)
    {
        var a = Tuple.Create(x + 5, ~x);
        var alias = a;
        var b = Tuple.Create(x + 5, ~x);
        var c = a.ToValueTuple().ToTuple();
        int flags = (a == alias ? 1 : 0) | (a != b ? 2 : 0) | (a != c ? 4 : 0) | (b != c ? 8 : 0);
        return unchecked(flags * 1009 + a.Item1 * 3 + b.Item2 * 5 + c.Item1 * 7 + c.Item2 * 11);
    }

    public static int Null(int x)
    {
        Tuple<int, int> source = x == 0 ? null : Tuple.Create(x, ~x);
        try { return source.ToValueTuple().Item2; }
        catch (NullReferenceException) { return 939; }
    }

    public static int Control(int x) => x ^ 73;

    public static void Main()
    {
        Console.Error.WriteLine(typeof(object).Assembly.Location);
        int[] inputs = [0, 1, -1, int.MinValue, int.MaxValue];
        foreach (var method in new Converter<int, int>[] {
            One, Two, Three, Four, Five, Six, Seven, ValueCreate, ZeroValue, Identity, Null, Control })
            Console.WriteLine($"Entry\t{method.Method.Name}\t" +
                string.Join("\t", Array.ConvertAll(inputs, method)));
    }
}
