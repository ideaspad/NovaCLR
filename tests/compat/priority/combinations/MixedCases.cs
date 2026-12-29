using System;
using System.Buffers.Binary;
using System.Text;

internal static class Extensions
{
    extension(int x)
    {
        public int Twist => (x ^ 0x41) + 3;
        public (int, int) PairWith(int y) => (x.Twist, y.Twist);
    }

    extension(ReadOnlySpan<int> items)
    {
        public int Ends => items[0] - 7 * items[items.Length - 1];
    }
}

internal partial class Counter
{
    public int Value { get; set => field = value.Twist; }
    public partial Counter(int seed);
    public int Apply(int x) => Value += x;
}

internal partial class Counter
{
    public partial Counter(int seed) => Value = seed;
}

public static class MixedCases
{
    private static int Next(ref int n) => ++n;

    public static int ConditionalIndex(int x)
    {
        int count = 0;
        int[] data = x < 0 ? null : new int[3];
        data?[Next(ref count)] = Next(ref count).Twist;
        return count * 100 + (data == null ? 0 : data[1]);
    }

    public static int ConditionalProperty(int x)
    {
        int n = 0;
        Counter obj = x == 0 ? null : new Counter(x);
        obj?.Value += Next(ref n);
        return n + (obj == null ? 0 : obj.Value);
    }

    public static int ConditionalThrow(int x)
    {
        int n = 0;
        int[] data = x == 0 ? null : new int[1];
        try { data?[Next(ref n)] = Next(ref n); }
        catch (IndexOutOfRangeException) { return n.Twist; }
        return n;
    }

    public static int DelegateProperty(int x)
    {
        var obj = new Counter(x);
        Func<int, int> apply = obj.Apply;
        int first = apply(17);
        int second = apply(-9);
        return first * 3 + second * 7 + obj.Value;
    }

    public static int TupleAndRange(int x)
    {
        var bounds = new Range(1, new Index(2, true)).GetOffsetAndLength(9);
        var p = x.PairWith(bounds.Length);
        return p.Item1 * 7 + p.Item2 + bounds.Offset;
    }

    private static (int, int, int, int, int, int, int, int) LongTuple(int x)
        => (x, x.Twist, 3, 4, x + 5, x - 6, ~x, x ^ 7);

    public static int ReturnedCopy(int x)
    {
        var a = x.PairWith(~x);
        var b = a;
        b.Item1 = x;
        a.Item2 = x.Twist;
        return 3 * a.Item1 + b.Item1 + 5 * b.Item2 + a.Item2;
    }

    public static int ReturnedRest(int x)
    {
        var first = LongTuple(x);
        var other = first;
        other.Item8 = x + 19;
        return first.Item8 ^ other.Item8 ^ first.Item7 ^ other.Item2;
    }

    public static int ArraySpanExtension(int x)
    {
        var data = new int[4];
        data[0] = x;
        data[3] = ~x;
        return data.Ends;
    }

    public static int ByteOrder(int x)
    {
        var bytes = new byte[6];
        BinaryPrimitives.WriteInt32LittleEndian(bytes, x.Twist);
        return BinaryPrimitives.ReadInt32BigEndian(bytes).Twist;
    }

    public static int ScalarProperty(int x)
    {
        var scalar = new Rune((x & 0x3ff) + 0x10000);
        var text = new StringBuilder();
        text.Append(scalar.ToString());
        text.Append('!');
        return Rune.GetRuneAt(text.ToString(), 0).Value.Twist ^ text.Length;
    }
}
