using System;
using System.Globalization;
using System.Numerics;

public static class CrossValues32Cases
{
    private static int Direct<T>(T x, T y) where T : struct, INumber<T>
    {
        var sum = x + y;
        int score = sum.Equals(T.Zero) ? 37 : sum.CompareTo(x);
        return score + 19 * sum.ToString("D3", CultureInfo.InvariantCulture).Length;
    }

    private static int Outer<T>(T x, T y) where T : IComparable<T>, IEquatable<T>
        => x.Equals(y) ? 42 : x.CompareTo(y);

    private static int Forward<T>(T x, T y) where T : INumber<T>
        => Outer(x + y, x - y);

    private static int CompareMix<T, U>(T x, T y, U a, U b)
        where T : INumber<T> where U : IEquatable<U>
        => Outer(x * y, x) + 17 * (a.Equals(b) ? 1 : 0);

    public static int DirectInt(int x) => Direct(x, 1);
    public static int ForwardInt(int x) => Forward(x, 1);
    public static int Mixed(int x) => CompareMix(x, -1, (long)x, 0L);
}
