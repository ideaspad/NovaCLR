public struct Tiny
{
    public int Value;
}

public static class MixedCases
{
    private static T Identity<T>(T value) => value;
    private static T Forward<T>(T value) => Identity<T>(value);
    private static T Empty<T>() => default(T);

    public static int Text(int x) => Identity<string>(x < 0 ? "abc" : "hello").Length;

    public static int Record(int x)
    {
        Tiny item;
        item.Value = x + 17;
        return Identity<Tiny>(item).Value;
    }

    public static int Combined(int x)
    {
        Tiny item;
        item.Value = x - 7;
        return Identity<int>(x) + Identity<string>("abcd").Length * 3 + Identity<Tiny>(item).Value;
    }

    public static int Nested(int x)
    {
        Tiny item;
        item.Value = x - 11;
        return Forward<Tiny>(item).Value + Forward<string>(x < 0 ? "a" : "abc").Length
            - Forward<int>(x + 1) * 2;
    }

    public static int EmptyInt(int x) => Empty<int>() + x;
    public static int EmptyTiny(int x) => Empty<Tiny>().Value - x;
    public static int Both(int x) => Empty<Tiny>().Value + Identity<int>(x) + Empty<int>();

    private static T Relay<T>(T value) where T : class, System.Collections.IEnumerable
        => Forward(value);

    public static int Bytes(int x)
    {
        var values = new byte[2];
        Relay(values)[1] = (byte)x;
        return values[1];
    }

    public static int Chars(int x)
    {
        var values = new char[1];
        values[0] = (char)x;
        return Relay(values)[0];
    }

    public static int References(int x)
    {
        var words = new string[1];
        var objects = new object[2];
        Relay(words)[0] = x < 0 ? "left" : "right";
        Relay(objects)[1] = words[0];
        return (objects[1] == (object)words[0] ? 10 : 0) + Relay(words)[0].Length;
    }

    private static int RequireStrings<T>(int x) where T : class, System.Collections.Generic.IList<string>
        => ~x;

    public static int Strings(int x) => RequireStrings<string[]>(x);

    private static T[] Project<T>(T[] items) => Relay(items);

    public static int Elements(int x) => Project(new byte[x & 1]).Length
        + Project(new char[x & 2]).Length + Project(new string[x & 4]).Length
        + Project(new object[x & 8]).Length;

    public static int Signed16(int x)
    {
        var values = new short[2];
        Project(values)[1] = (short)(x ^ 0x8000);
        return Relay(values)[1];
    }

    public static int Unsigned16(int x)
    {
        var values = new ushort[2];
        Relay(values)[1] = (ushort)x;
        return Project(values)[1];
    }

    public static int Length16(int x) => Project(new short[x & 3]).Length;

    public static int Null16(int x)
    {
        try
        {
            return Project<ushort>(x < 0 ? null : new ushort[2]).Length;
        }
        catch (System.NullReferenceException)
        {
            return -7;
        }
    }

    public static int Bounds16(int x)
    {
        var items = Project(new short[1]);
        try
        {
            return items[x];
        }
        catch (System.IndexOutOfRangeException)
        {
            return -5;
        }
    }

    private static int Measure<T>(T item) where T : struct, IMeasure => item.Read();

    public static int Implicit(int x)
    {
        ImplicitSize item;
        item.Amount = x;
        return Measure(item);
    }

    public static int Explicit(int x)
    {
        ExplicitSize item;
        item.Amount = x;
        return Measure(item);
    }

    public static int Ordered(int x)
    {
        ImplicitSize first;
        ExplicitSize second;
        first.Amount = x;
        second.Amount = x + 3;
        return Measure(first) * 2 - Measure(second);
    }

    public static int Reversed(int x)
    {
        ImplicitSize first;
        ExplicitSize second;
        first.Amount = x;
        second.Amount = x + 3;
        return Measure(second) * 2 + Measure(first);
    }
}

public interface IMeasure
{
    int Read();
}

public struct ImplicitSize : IMeasure
{
    public int Amount;
    public int Read() => Amount + 17;
}

public struct ExplicitSize : IMeasure
{
    public int Amount;
    int IMeasure.Read() => Amount * 3 - 4;
    // Name-based binding would incorrectly select the public method.
    public int Read() => -999;
}
