using System;
using System.Numerics;

internal interface INumericHooks<T> : INumberBase<T> where T : INumberBase<T>
{
    public static bool ReadChecked<U>(U x, out T result) where U : INumberBase<U> =>
        T.TryConvertFromChecked(x, out result);

    public static int ToUnsigned<U>(U x) where U : INumberBase<U>
    {
        if (!T.TryConvertFromSaturating(x, out T value)) return -1;
        int score;
        try
        {
            bool ok = T.TryConvertToChecked(value, out uint a);
            score = (ok ? 3 : 0) + 17 * (int)a;
        }
        catch (OverflowException) { score = 107; }
        bool sat = T.TryConvertToSaturating(value, out uint b);
        bool trunc = T.TryConvertToTruncating(value, out uint c);
        return score + (sat ? 5 : 0) + (trunc ? 11 : 0) + (int)b * 31 + (int)c;
    }

    public static int Refused<U>(T x, U initial) where U : INumberBase<U>
    {
        U a = initial, b = initial, c = initial;
        bool ca = T.TryConvertToChecked(x, out a);
        bool cb = T.TryConvertToSaturating(x, out b);
        bool cc = T.TryConvertToTruncating(x, out c);
        return (ca ? 1 : 0) + (cb ? 2 : 0) + (cc ? 4 : 0);
    }

    public static int WideUnsigned<U>(U x) where U : INumberBase<U>
    {
        bool converted = T.TryConvertFromTruncating(x, out T value);
        bool accepted = T.TryConvertToTruncating(value, out ulong y);
        bool back = T.TryConvertFromChecked(y, out T other);
        return (converted ? 1 : 0) + (accepted ? 2 : 0) + (back ? 4 : 0) + (int)(y >> 32) * 17 + (int)y;
    }

    public static T FromChecked<U>(U x) where U : INumberBase<U>
    {
        T.TryConvertFromChecked(x, out T result);
        return result;
    }
    public static T FromSaturating<U>(U x) where U : INumberBase<U>
    {
        T.TryConvertFromSaturating(x, out T result);
        return result;
    }
    public static T FromTruncating<U>(U x) where U : INumberBase<U>
    {
        T.TryConvertFromTruncating(x, out T result);
        return result;
    }
    public static U ToChecked<U>(T x) where U : INumberBase<U>
    {
        T.TryConvertToChecked(x, out U result);
        return result;
    }
    public static U ToSaturating<U>(T x) where U : INumberBase<U>
    {
        T.TryConvertToSaturating(x, out U result);
        return result;
    }
    public static U ToTruncating<U>(T x) where U : INumberBase<U>
    {
        T.TryConvertToTruncating(x, out U result);
        return result;
    }
}

public static class NumericHooks32Cases
{
    public static int FromDouble(int x)
    {
        int a = INumericHooks<int>.FromChecked(x * 0.5);
        int b = INumericHooks<int>.FromSaturating(x * 2.5);
        int c = INumericHooks<int>.FromTruncating(x * 2.5);
        return 17 * a + 31 * b + c;
    }

    public static int FromWide(int x)
    {
        long n = (long)x * 3;
        int score;
        try
        {
            bool ok = INumericHooks<int>.ReadChecked(n, out int a);
            score = (ok ? 3 : 0) + 17 * a;
        }
        catch (OverflowException) { score = 107; }
        int b = INumericHooks<int>.FromSaturating(n);
        int c = INumericHooks<int>.FromTruncating(n);
        return score + 31 * b + c;
    }

    public static int FromReal(int x)
    {
        double n = x == 0 ? double.NaN : x < 0 ? double.NegativeInfinity : x * 3.75;
        try
        {
            bool ok = INumericHooks<int>.ReadChecked(n, out int a);
            return (ok ? 3 : 0) + a;
        }
        catch (OverflowException) { return 107; }
    }

    public static int FromIdentity(int x)
    {
        bool ok = INumericHooks<int>.ReadChecked(x, out int a);
        return (ok ? 3 : 0) + a;
    }

    public static int RealConversions(int x)
    {
        float small = INumericHooks<float>.FromChecked(x * 0.25);
        double large = INumericHooks<double>.FromTruncating(small);
        double wide = INumericHooks<double>.FromSaturating((long)x * 2);
        return (int)(large - wide);
    }

    public static int ToUnsigned(int x) => INumericHooks<int>.ToUnsigned(x * 1.25);

    public static int ToUnsignedReal(int x) => INumericHooks<double>.ToUnsigned(x);

    public static int Refused(int x) => INumericHooks<int>.Refused(x, 3.5f) * 7 +
        INumericHooks<float>.Refused((float)x, 1L) * 19 + INumericHooks<long>.Refused(x, 4.5);

    public static int Unsigned64(int x) => INumericHooks<long>.WideUnsigned(x) +
        INumericHooks<int>.WideUnsigned(x * 1.25) * 13;

    public static int ToDouble(int x)
    {
        double a = INumericHooks<int>.ToChecked<double>(x);
        double b = INumericHooks<int>.ToSaturating<double>(x);
        double c = INumericHooks<int>.ToTruncating<double>(x);
        return (int)(17 * a + 31 * b + c);
    }
}
