public static class TupleFrameCases
{
    private static (int Id, long Stamp) Make(int input)
    {
        return (~input, ((long)input << 32) | (uint)(input ^ 0x12345678));
    }

    private static (long Stamp, int Id) Reverse((int Id, long Stamp) pair)
    {
        var (id, stamp) = pair;
        return (stamp, id);
    }

    private static ((int, long), (long, int)) Nest(int input)
    {
        var pair = Make(input);
        return (pair, Reverse(Make(~input)));
    }

    private static int Fold(int first, long second)
    {
        return unchecked(first * 17 + (int)(second >> 32) * 31 + (int)second);
    }

    public static int Returned(int input)
    {
        var (id, stamp) = Make(input);
        return Fold(id, stamp);
    }

    public static int Reversed(int input)
    {
        long stamp;
        int id;
        (stamp, id) = Reverse(Make(input));
        return Fold(id, stamp);
    }

    public static int Nested(int input)
    {
        var ((id, stamp), (otherStamp, otherId)) = Nest(input);
        return unchecked(Fold(id, stamp) * 13 + Fold(otherId, otherStamp));
    }

    private static ((int, long), (long, int)) Exchange(((int, long), (long, int)) value)
    {
        (value.Item1.Item2, value.Item2.Item1) = (value.Item2.Item1, value.Item1.Item2);
        (value.Item2.Item2, value.Item1.Item1) = (value.Item1.Item1, value.Item2.Item2);
        return value;
    }

    public static int CopySwap(int input)
    {
        var original = Nest(input);
        var ((id, stamp), (otherStamp, otherId)) = Exchange(original);
        var ((a, b), (c, d)) = original;
        return unchecked(Fold(id, stamp) * 11 + Fold(otherId, otherStamp) * 19
            + Fold(a, b) * 23 + Fold(d, c));
    }

    private static (int, long) Choose((int, long) first, int condition, (int, long) second)
    {
        return condition < 0 ? second : first;
    }

    public static int Branch(int input)
    {
        var (id, stamp) = Choose(Make(input), input, Make(~input));
        return Fold(id, stamp);
    }

    private static (int, long) Empty() => default;

    public static int Zero(int input)
    {
        var value = Empty();
        var copy = value;
        value.Item2 = long.MinValue + input;
        return unchecked(Fold(value.Item1, value.Item2) + Fold(copy.Item1, copy.Item2));
    }

    private static (int, int) Flip((int, int) pair) => (pair.Item2, pair.Item1);

    public static int SameWidth(int input)
    {
        var (a, b) = Flip((input, ~input));
        (b, a) = (a, b);
        return unchecked(a * 7 + b);
    }

    private static (long, (int, long)) Wrap(long prefix, (int, long) item)
    {
        return (prefix, item);
    }

    public static int RightNested(int input)
    {
        var (prefix, (id, stamp)) = Wrap(-4294967297L, Make(input));
        return Fold(id, unchecked(stamp + prefix));
    }

    private sealed class Converter
    {
        public (long, int) Convert((int, long) pair) => (~pair.Item2, -pair.Item1);
    }

    public static int Instance(int input)
    {
        var (stamp, id) = new Converter().Convert(Make(input));
        return Fold(id, stamp);
    }

    private static ((int, long), (long, int)) Reset(((int, long), (long, int)) pair)
    {
        pair = default;
        return pair;
    }

    public static int ResetCopy(int input)
    {
        var original = Nest(input);
        var ((id, stamp), (otherStamp, otherId)) = Reset(original);
        return unchecked(Fold(original.Item1.Item1, original.Item1.Item2)
            + Fold(id, stamp) * 31 + Fold(otherId, otherStamp));
    }

    public static int LiveBorrow(int input)
    {
        var value = Nest(input);
        ref long stamp = ref value.Item2.Item1;
        ref int id = ref value.Item1.Item1;
        value = Nest(unchecked(input + 37));
        stamp ^= value.Item1.Item2;
        id = unchecked(value.Item2.Item2 + 11);
        return unchecked(Fold(value.Item1.Item1, value.Item2.Item1) * 7
            + Fold(value.Item2.Item2, value.Item1.Item2));
    }

    private static (long, int) Reassign((int, long) value, int input)
    {
        value = Make(unchecked(input + 9));
        return Reverse(value);
    }

    public static int ReplaceParameter(int input)
    {
        var original = Make(input);
        var (stamp, id) = Reassign(original, ~input);
        return unchecked(Fold(id, stamp) * 5 + Fold(original.Id, original.Stamp));
    }
}
