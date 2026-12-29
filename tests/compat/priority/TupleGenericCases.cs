public static class TupleGenericCases
{
    private static long Stamp(int input) => ((long)input << 32) | (uint)(~input ^ 0x5350414e);
    private static int Fold(int first, long second) =>
        unchecked(first * 31 + (int)second * 17 + (int)(second >> 32));

    private static (int, long) Fixed<T>((int, long) pair, T marker) => pair;
    private static (T, long) Part<T>((T, long) pair) => pair;
    private static (A, B) Pass<A, B>((A, B) pair) => pair;
    private static (B, A) Forward<A, B>((B, A) pair) => Pass<B, A>(pair);
    private static ((A, B), (B, A)) Both<A, B>(((A, B), (B, A)) pair) => pair;
    private static (A, B) Pick<A, B>((A, B) left, int test, (A, B) right)
    {
        (A, B) item = left;
        if (test < 0) item = right;
        return item;
    }

    public static int Control(int x)
    {
        var pair = (x, Stamp(x));
        return Fold(pair.Item1, pair.Item2);
    }

    public static int StaticSlot(int x)
    {
        var (id, stamp) = Fixed((~x, Stamp(x)), x);
        return Fold(id, stamp);
    }

    public static int OneVariable(int x)
    {
        var (id, stamp) = Part((x + 1, Stamp(~x)));
        return Fold(id, stamp);
    }

    public static int Mixed(int x)
    {
        var (id, stamp) = Pass((x, Stamp(x)));
        return Fold(id, stamp);
    }

    public static int Reversed(int x)
    {
        var (stamp, id) = Pass((Stamp(x), ~x));
        return Fold(id, stamp);
    }

    public static int SameWidth(int x)
    {
        var (left, right) = Pass((x, ~x));
        return unchecked(31 * left + right);
    }

    public static int Switch(int x)
    {
        var (id, stamp) = Forward((x, Stamp(x)));
        var (otherStamp, other) = Forward((Stamp(~x), x + 13));
        return unchecked(Fold(id, stamp) * 29 + Fold(other, otherStamp));
    }

    public static int Nested(int x)
    {
        var ((id, stamp), (otherStamp, other)) = Both(((x, Stamp(x)), (Stamp(~x), ~x)));
        return unchecked(19 * Fold(id, stamp) + Fold(other, otherStamp));
    }

    public static int Branch(int x)
    {
        var (id, stamp) = Pick((x, Stamp(x)), x, (~x, Stamp(~x)));
        return Fold(id, stamp);
    }

    private static A First<A, B>((A, B) pair) => pair.Item1;
    private static B Last<A, B>((A, B) pair) => pair.Item2;

    public static int Fields(int x)
    {
        var left = (x, Stamp(~x));
        var right = (Stamp(x), x + 41);
        return unchecked(Fold(First(left), Last(left)) * 7 + Fold(Last(right), First(right)));
    }

    private static (A, B) Set<A, B>((A, B) pair, A first, B second)
    {
        pair.Item1 = first;
        pair.Item2 = second;
        return pair;
    }

    public static int ByValue(int x)
    {
        var original = (x, Stamp(x));
        var (id, stamp) = Set(original, ~x, Stamp(~x));
        return unchecked(Fold(id, stamp) * 11 + Fold(original.Item1, original.Item2));
    }

    public static int Rebind(int x)
    {
        var (first, second) = Set((x, ~x), x + 11, ~(x * 19));
        return unchecked(first * 7 + second);
    }

    private static (A, B) Reset<A, B>() => default;

    public static int Empty(int x)
    {
        var zero = Reset<int, long>();
        var copy = zero;
        zero.Item1 = x;
        zero.Item2 = Stamp(x);
        return unchecked(Fold(zero.Item1, zero.Item2) + Fold(copy.Item1, copy.Item2));
    }

    private static T Identity<T>(T value) => value;

    public static int Argument(int x)
    {
        var (id, stamp) = Identity((x, Stamp(~x)));
        return Fold(id, stamp);
    }

    private static T Relay<T>(T value) => Identity(value);
    private static T Zero<T>() => default;

    public static int ForwardedArgument(int x)
    {
        var ((id, stamp), (otherStamp, other)) = Relay(((x, Stamp(x)), (Stamp(~x), ~x)));
        var (left, right) = Relay((~x, x + 13));
        return unchecked(7 * Fold(id, stamp) + Fold(other, otherStamp) + 31 * left + right);
    }

    public static int ZeroArgument(int x)
    {
        var (id, stamp) = Zero<(int, long)>();
        return unchecked(x + Fold(id, stamp));
    }

    public static int NestedArgument(int x)
    {
        var both = ((x, Stamp(x)), (Stamp(~x), ~x));
        var left = First(both);
        var right = Last(both);
        return unchecked(29 * Fold(left.Item1, left.Item2) + Fold(right.Item2, right.Item1));
    }
}
