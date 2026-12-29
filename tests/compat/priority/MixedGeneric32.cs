using System;
using System.Numerics;
using System.Runtime.Intrinsics;

public static class MixedGeneric32Cases
{
    private static int Angle<T>(T x) where T : struct, IFloatingPointIeee754<T>, IConvertible
    {
        var (s, c) = T.SinCos(x);
        int code = (int)s.GetTypeCode();
        return 17 * code + (s.Equals(c) ? 4 : 0) + s.CompareTo(c);
    }

    private static int Product<T>(T x, T y, T target) where T : struct, INumber<T>
    {
        var value = x * y;
        return value.CompareTo(target) + (value.Equals(target) ? 9 : 0);
    }

    public static int TwoInstantiations(int x)
    {
        double angle = (x % 7) * 0.25;
        return Angle(angle) + 11 * Angle((float)angle);
    }

    public static int VectorToGeneric(int x)
    {
        var data = Vector128.CreateSequence(x, 1);
        var pair = Vector128.Widen(data);
        return Product(data[0], data[1], x) + 17 * pair.Upper[1].CompareTo(pair.Lower[0]);
    }
}
