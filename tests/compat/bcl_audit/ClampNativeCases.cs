using System;
using System.Numerics;

// Keep all bits of a Double by running each input through a low and a high observer.
// Only Main runs on the reference host. NovaCLR executes the public Int32 entries.
public static class Entry
{
    static float S(int x) => x == 0 ? -0f : x == 1 ? 0f : x == -1 ?
        BitConverter.Int32BitsToSingle(unchecked((int)0xFFC12345)) :
        x < 0 ? float.NegativeInfinity : float.PositiveInfinity;

    static double D(int x) => x == 0 ? -0d : x == 1 ? 0d : x == -1 ?
        BitConverter.Int64BitsToDouble(unchecked((long)0xFFF8123456789ABC)) :
        x < 0 ? double.NegativeInfinity : double.PositiveInfinity;

    static int Low(double x) => unchecked((int)BitConverter.DoubleToInt64Bits(x));
    static int High(double x) => unchecked((int)(BitConverter.DoubleToInt64Bits(x) >> 32));
    static int Raw(float x) => BitConverter.SingleToInt32Bits(x);

    public static int SingleValue(int x) => Raw(float.ClampNative(S(x), -0.75f, 1.25f));
    public static int SingleLower(int x) => Raw(float.ClampNative(0f, S(x), float.PositiveInfinity));
    public static int SingleUpper(int x) => Raw(float.ClampNative(-0f, float.NegativeInfinity, S(x)));
    public static int SingleEqual(int x) => Raw(float.ClampNative(S(x), -0f, 0f));
    public static int SingleReverseZero(int x) => Raw(float.ClampNative(S(x), 0f, -0f));
    public static int SingleSubnormal(int x) => Raw(float.ClampNative(S(x), -float.Epsilon, float.Epsilon));
    public static int SingleRange(int x) => Raw(float.ClampNative(x, -0.125f, 0.25f));

    public static int DoubleValueLo(int x) => Low(double.ClampNative(D(x), -0.75, 1.25));
    public static int DoubleValueHi(int x) => High(double.ClampNative(D(x), -0.75, 1.25));
    public static int DoubleLowerLo(int x) => Low(double.ClampNative(0d, D(x), double.PositiveInfinity));
    public static int DoubleLowerHi(int x) => High(double.ClampNative(0d, D(x), double.PositiveInfinity));
    public static int DoubleUpperLo(int x) => Low(double.ClampNative(-0d, double.NegativeInfinity, D(x)));
    public static int DoubleUpperHi(int x) => High(double.ClampNative(-0d, double.NegativeInfinity, D(x)));
    public static int DoubleEqualLo(int x) => Low(double.ClampNative(D(x), -0d, 0d));
    public static int DoubleEqualHi(int x) => High(double.ClampNative(D(x), -0d, 0d));
    public static int DoubleReverseZeroLo(int x) => Low(double.ClampNative(D(x), 0d, -0d));
    public static int DoubleReverseZeroHi(int x) => High(double.ClampNative(D(x), 0d, -0d));
    public static int DoubleSubnormalLo(int x) => Low(double.ClampNative(D(x), -double.Epsilon, double.Epsilon));
    public static int DoubleSubnormalHi(int x) => High(double.ClampNative(D(x), -double.Epsilon, double.Epsilon));
    public static int DoubleRangeLo(int x) => Low(double.ClampNative(x, -0.125, 0.25));
    public static int DoubleRangeHi(int x) => High(double.ClampNative(x, -0.125, 0.25));

    public static int SingleReversed(int x)
    {
        try { return Raw(float.ClampNative(S(x), 3.5f, -2.5f)); }
        catch (ArgumentException) { return 73; }
    }

    public static int DoubleReversed(int x)
    {
        try { return High(double.ClampNative(D(x), double.PositiveInfinity, double.NegativeInfinity)); }
        catch (ArgumentException) { return 79; }
    }

    public static int SingleMixed(int x)
    {
        try { return Raw(float.ClampNative(-0.25f, S(x), 0.5f)); }
        catch (ArgumentException) { return 83; }
    }

    public static int DoubleMixed(int x)
    {
        try { return Low(double.ClampNative(0.25, -0.5, D(x))); }
        catch (ArgumentException) { return 89; }
    }

    static T Generic<T>(T x, T lo, T hi) where T : INumber<T> => T.ClampNative(x, lo, hi);
    public static int GenericSingle(int x) => Raw(Generic(S(x), -0.75f, 1.25f));
    public static int GenericDouble(int x) => High(Generic(D(x), -0.75, 1.25));
    public static int GenericInteger(int x) => Generic(x, -2, 3);

    public static void Main()
    {
        if (Environment.Version.ToString() != "10.0.14") throw new InvalidOperationException();
        foreach (var method in typeof(Entry).GetMethods(System.Reflection.BindingFlags.Public |
                                                        System.Reflection.BindingFlags.Static))
        {
            if (method.ReturnType != typeof(int)) continue;
            var call = method.CreateDelegate<Func<int, int>>();
            Console.WriteLine($"Entry\t{method.Name}\t{call(0)}\t{call(1)}\t{call(-1)}\t" +
                              $"{call(int.MinValue)}\t{call(int.MaxValue)}");
        }
    }
}
