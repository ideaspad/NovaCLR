public struct Tiny
{
    public int Value;
}

public static class Ops<T>
{
    public static T Identity(T value) => value;
    public static U Select<U>(T first, U second) => second;
    public static T Empty() => default(T);
    public static T Forward<U>(T first, U second) => Ops<U>.Select<T>(second, first);
    public static T Reset(T value)
    {
        value = default(T);
        return value;
    }
}

public sealed class Parcel<T>
{
    public int Number;
    public Parcel(int number) { Number = number; }
}

public static class Lane<T>
{
    public static int Mark<U>(int x)
    {
        int first = typeof(T) == typeof(Parcel<int>) ? 17 : 2;
        int second = typeof(U) == typeof(Parcel<uint>) ? 7 : 1;
        return x + first + second;
    }

    public static int Flip<U>(int x) => Lane<U>.Mark<T>(x);

    public static U Clear<U>(U value)
    {
        value = default(U);
        return value;
    }

    public static T Relay<U>(T value, U witness, int depth)
    {
        T result;
        try
        {
            if (depth == 0) result = Ops<T>.Identity(value);
            else result = Lane<U>.Bounce<T>(witness, value, depth - 1);
        }
        finally { System.GC.Collect(); }
        return result;
    }

    public static U Bounce<U>(T witness, U value, int depth) =>
        Lane<U>.Relay<T>(value, witness, depth);
}

public static class OwnerCases
{
    public static int Marks(int x) =>
        Lane<Parcel<int>>.Mark<Parcel<uint>>(x) + Lane<Parcel<int>>.Mark<Parcel<uint>>(x)
        - Lane<Parcel<uint>>.Mark<Parcel<int>>(x);

    public static int Flipped(int x) =>
        Lane<Parcel<int>>.Flip<Parcel<uint>>(x) * 2 - Lane<Parcel<uint>>.Flip<Parcel<int>>(x);

    public static int ParcelRelay(int x)
    {
        var first = new Parcel<int>(x + 2);
        var second = new Parcel<uint>(x - 7);
        var left = Lane<Parcel<int>>.Relay(first, second, 2);
        var right = Lane<Parcel<uint>>.Relay(second, first, 1);
        if (!ReferenceEquals(first, left) || !ReferenceEquals(second, right)) return -943;
        return left.Number + 2 * right.Number;
    }

    public static int VectorRelay(int x)
    {
        var first = new Parcel<int>[] { new Parcel<int>(x + 4) };
        var second = new Parcel<uint>[] { new Parcel<uint>(x - 3) };
        var left = Lane<Parcel<int>[]>.Relay(first, second, 1);
        var right = Lane<Parcel<uint>[]>.Relay(second, first, 2);
        if (!ReferenceEquals(first, left) || !ReferenceEquals(second, right)) return -944;
        left[0].Number++;
        return first[0].Number * 2 + right[0].Number;
    }

    public static int MixedRelay(int x)
    {
        var first = new Parcel<long>[] { new Parcel<long>(x + 5) };
        var second = new Parcel<int>(x + 6);
        var left = Lane<Parcel<long>[]>.Relay(first, second, 1);
        var right = Lane<Parcel<int>>.Relay(second, first, 1);
        return 2 * left[0].Number - right.Number;
    }

    public static int VectorDefault(int x)
    {
        var value = new Parcel<int>[] { new Parcel<int>(x) };
        if (Ops<Parcel<int>[]>.Empty() != null) return -945;
        if (Ops<Parcel<int>[]>.Reset(value) != null) return -946;
        var other = new Parcel<uint>[] { new Parcel<uint>(-x) };
        if (Lane<Parcel<int>[]>.Clear(other) != null || Lane<Parcel<uint>[]>.Clear(value) != null)
            return -947;
        if (Ops<Parcel<int>>.Empty() != null || Ops<Parcel<int>>.Reset(value[0]) != null)
            return -948;
        if (other[0].Number != -x) return -949;
        return value[0].Number;
    }

    public static int Word(int x) => Ops<int>.Identity(x);
    public static int Text(int x) => Ops<string>.Identity(x < 0 ? "yes" : "no").Length;

    public static int Record(int x)
    {
        Tiny item;
        item.Value = x - 7;
        return Ops<Tiny>.Identity(item).Value;
    }

    public static int Ordered(int x)
    {
        Tiny item;
        item.Value = x - 7;
        return Ops<int>.Identity(x) + Ops<string>.Identity("abc").Length * 5
            + Ops<Tiny>.Identity(item).Value * 2;
    }

    public static int Reversed(int x)
    {
        Tiny item;
        item.Value = x - 7;
        return Ops<Tiny>.Identity(item).Value - Ops<string>.Identity("abc").Length
            + Ops<int>.Identity(x) * 2;
    }

    public static int PickText(int x) => Ops<int>.Select<string>(x, x < 0 ? "left" : "right").Length;

    public static int PickWord(int x)
    {
        Tiny item;
        item.Value = ~x;
        return Ops<Tiny>.Select<int>(item, x + 13);
    }

    public static int PickRecord(int x)
    {
        Tiny item;
        item.Value = x - 11;
        return Ops<string>.Select<Tiny>("unused", item).Value;
    }

    public static int Exchange(int x)
    {
        Tiny item;
        item.Value = x + 5;
        return Ops<int>.Select<string>(x, "abc").Length
            + Ops<string>.Select<int>("unused", x) * 2
            + Ops<int>.Select<Tiny>(x, item).Value;
    }

    public static int ReverseExchange(int x)
    {
        Tiny item;
        item.Value = x + 5;
        return Ops<int>.Select<Tiny>(x, item).Value
            - Ops<string>.Select<int>("unused", x) * 3
            + Ops<int>.Select<string>(x, "abc").Length;
    }

    public static int EmptyWord(int x) => Ops<int>.Empty() + x;
    public static int EmptyText(int x) => Ops<string>.Empty() is null ? x : ~x;
    public static int EmptyRecord(int x) => Ops<Tiny>.Empty().Value - x;

    public static int Defaults(int x) =>
        Ops<Tiny>.Empty().Value + Ops<int>.Empty() + (Ops<string>.Empty() is null ? x : ~x);

    public static int RelayWord(int x) => Ops<int>.Forward<string>(x + 3, "unused");

    public static int RelayRecord(int x)
    {
        Tiny item;
        item.Value = x - 5;
        return Ops<Tiny>.Forward<int>(item, x).Value;
    }

    public static int Clear(int x) => Ops<string>.Reset("nonempty") is null ? x + 5 : x - 5;

    public static int Reinitialize(int x)
    {
        string value = null;
        value = Ops<string>.Reset(value);
        if (value is not null)
            return 13;
        value = "again";
        return Ops<string>.Reset(value) is null ? x - 7 : x + 7;
    }

    private sealed class PrivateFailure : System.Exception
    {
        private PrivateFailure() { }

        private static PrivateFailure New<T>() => new PrivateFailure();

        internal static int Exercise<T>(int x)
        {
            try { throw New<T>(); }
            catch (PrivateFailure) { return x + 7; }
        }

        internal static int Direct(int x)
        {
            try { throw New<string>(); }
            catch (PrivateFailure) { return x - 5; }
        }
    }

    public static int ExceptionWord(int x) => PrivateFailure.Exercise<int>(x);
    public static int ExceptionText(int x) => PrivateFailure.Exercise<string>(x);
    public static int ExceptionDirect(int x) => PrivateFailure.Direct(x);
}
