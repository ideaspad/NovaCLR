public sealed class Marker : IMarker { }
public sealed class Other { }
public sealed class Box<T> { }
public interface IMarker { }

public static class ArrayPeer
{
    private static object[]? previous;
    private static object[]? typed;

    public static object[] Erased() => Source<Marker>();
    public static int HoldNamed(int x)
    {
        var a = Source<Box<Marker>>();
        int mask = typed == null ? 1 : ReferenceEquals(typed, a) ? 2 : 0;
        if (ReferenceEquals(a, Array.Empty<Box<Marker>>()) &&
            !ReferenceEquals(a, Source<Box<Other>>())) mask |= 4;
        if (a.GetType() == typeof(Box<Marker>[])) mask |= 8;
        typed = a;
        return x ^ mask;
    }

    public static int Bytes(int x) => Array.Empty<byte>().Length ^ x;
    public static int MarkerLength(int x) => Array.Empty<Marker>().Length ^ x;
    public static int BoxLength(int x) => Array.Empty<Box<string>>().Length ^ x;
    public static int Longs(int x) => Array.Empty<long>().Length ^ x;
    private static T[] Source<T>() => Array.Empty<T>();
    public static long[] LongValues() => Source<long>();
    public static ulong[] UnsignedValues() => Source<ulong>();
    public static double[] FloatValues() => Source<double>();
    public static long[] LocalLongValues() => new long[0];
    public static int Numbers(int x) => Array.Empty<int>().Length ^ x;
    public static int Objects(int x) => Array.Empty<object>().Length ^ x;
    public static int Texts(int x) => Array.Empty<string>().Length ^ x;
    public static byte[] Octets() => Array.Empty<byte>();
    public static int[] Values() => Array.Empty<int>();
    public static byte[] LocalOctets() => new byte[0];
    public static int[] LocalValues() => new int[0];
    public static object[] Shared() => Array.Empty<object>();
    public static string[] Words() => Array.Empty<string>();
    public static string[] LocalWords() => new string[0];
    public static object[] Fresh() => new object[0];

    public static int Hold(int x)
    {
        int mask = previous == null ? 1 : ReferenceEquals(previous, Array.Empty<object>()) ? 2 : 4;
        previous = Array.Empty<object>();
        return x ^ mask;
    }
}
