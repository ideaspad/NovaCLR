using System;
using System.Numerics;

public static class NumericCreation32Cases
{
    private static T Checked<T, U>(U n) where T : INumberBase<T> where U : INumberBase<U> =>
        T.CreateChecked(n);

    private static T Saturating<T, U>(U n) where T : INumberBase<T> where U : INumberBase<U> =>
        T.CreateSaturating(n);

    private static T Truncating<T, U>(U n) where T : INumberBase<T> where U : INumberBase<U> =>
        T.CreateTruncating(n);

    private static T Real<T>(double n) where T : INumberBase<T> =>
        T.CreateSaturating(n) + T.CreateTruncating((float)n);

    public static int FromReal(int x)
    {
        double value = x == 0 ? double.NaN : x * 1.75;
        return Real<int>(value) + Real<int>(x / 2.5) * 3;
    }

    public static int CheckedReal(int x)
    {
        double n = x == 0 ? double.NaN : x * 3.25;
        try { return Checked<int, double>(n); }
        catch (OverflowException) { return 177; }
    }

    public static int SaturatedReal(int x)
    {
        double n = x == 0 ? double.NegativeInfinity : x * 2.5;
        return Saturating<int, float>((float)n) + Truncating<int, double>(n) * 13;
    }

    public static int GenericInteger(int x)
    {
        long n = (long)x * 7;
        int checkedResult = 0;
        try { checkedResult = Checked<int, long>(n); }
        catch (OverflowException) { checkedResult = 47; }
        return checkedResult * 7 + Saturating<int, long>(n) * 19 + Truncating<int, long>(n);
    }

    public static int GenericFloating(int x)
    {
        double a = Checked<double, int>(x);
        float b = Saturating<float, double>(a * 0.125);
        double c = Truncating<double, float>(b);
        return (int)(a - c) + (int)(c / 13);
    }

    public static int Identity(int x)
    {
        return Checked<int, int>(x) + (int)Saturating<float, float>(x / 2f) +
            (int)Truncating<double, double>(x * 0.25);
    }

    private static U ConvertInteger<T, U>(T n)
        where T : IFloatingPoint<T> where U : IBinaryInteger<U> =>
        T.ConvertToInteger<U>(n);

    private static U NativeInteger<U, T>(T n)
        where T : IFloatingPoint<T> where U : IBinaryInteger<U> =>
        T.ConvertToIntegerNative<U>(n);

    public static int GenericDestination(int x)
    {
        int a = ConvertInteger<double, int>(x * 0.875);
        long b = NativeInteger<long, float>(x * 0.25f);
        return a + 19 * (int)b;
    }
}
