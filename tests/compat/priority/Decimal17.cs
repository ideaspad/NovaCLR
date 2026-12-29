using System;

public static class Decimal17Cases
{
    // Preserve sign and scale, including the representation of zero.
    private static int Bits(decimal a)
    {
        int[] b = decimal.GetBits(a);
        return unchecked(((b[0] * 31 + b[1]) * 31 + b[2]) * 31 + b[3]);
    }

    public static int Operators(int x)
    {
        decimal a = new decimal(x, ~x, 123, x < 0, 12);
        decimal b = new decimal(~x, 123, 0, false, 8);
        int n = Bits(a + b) ^ Bits(a - b) ^ Bits(a * b) ^ Bits(a / b) ^ Bits(a % b);
        a++;
        b--;
        return n ^ Bits(a) ^ Bits(b);
    }

    public static int MixedScales(int x)
    {
        int hash = 0;
        for (int n = 1; n <= 32; ++n)
        {
            x = unchecked(x * 1664525 + 1013904223);
            var a = new decimal(x, ~x, n, x < 0, (byte)(11 + n % 18));
            var b = new decimal(~x, x, 33 - n, x > 0, (byte)(9 + n % 20));
            hash = unchecked(hash * 31 + Bits(a + b));
            hash = unchecked(hash * 31 + Bits(a - b));
            hash = unchecked(hash * 31 + Bits(a * b));
            hash = unchecked(hash * 31 + Bits(a / b));
            hash = unchecked(hash * 31 + Bits(a % b));
        }
        return hash;
    }

    public static int NamedMath(int x)
    {
        decimal a = new decimal(x, ~x, x, x < 0, 22);
        decimal b = new decimal(456789, 123, 34, false, 15);
        return Bits(decimal.Add(a, b)) ^ Bits(decimal.Subtract(a, b)) ^ Bits(decimal.Multiply(a, b)) ^
               Bits(decimal.Divide(a, b)) ^ Bits(decimal.Remainder(a, b));
    }

    public static int Round(int x)
    {
        decimal a = new decimal(125 + (x & 1) * 10, 0, 0, x < 0, 2);
        var mode = (MidpointRounding)((uint)x % 5);
        return Bits(decimal.Round(a)) ^ Bits(decimal.Round(a, 1)) ^
               Bits(decimal.Round(a, MidpointRounding.AwayFromZero)) ^ Bits(decimal.Round(a, 1, mode));
    }

    public static int Directed(int x)
    {
        decimal a = new decimal(x, 12, 34, x < 0, 8);
        int n = Bits(decimal.Floor(a)) ^ Bits(decimal.Ceiling(a)) ^ Bits(decimal.Truncate(a));
        return n ^ Bits(decimal.Round(a, 4, MidpointRounding.ToNegativeInfinity)) ^
               Bits(decimal.Round(a, 2, MidpointRounding.ToPositiveInfinity)) ^
               Bits(decimal.Round(a, 6, MidpointRounding.ToZero));
    }

    public static int Currency(int x)
    {
        long raw = (long)x * 10001;
        decimal a = decimal.FromOACurrency(raw);
        decimal b = new decimal(123455, 0, 0, x < 0, 5);
        return Bits(a) ^ (int)decimal.ToOACurrency(a) ^ (int)decimal.ToOACurrency(b);
    }

    public static int Predicates(int x)
    {
        decimal a = new decimal(x & 255, 0, 0, x < 0, 1);
        int n = decimal.IsCanonical(a) ? 1 : 0;
        if (decimal.IsEvenInteger(a)) n += 2;
        if (decimal.IsOddInteger(a)) n += 4;
        if (decimal.IsInteger(a)) n += 8;
        if (decimal.IsNegative(a)) n += 16;
        if (decimal.IsPositive(a)) n += 32;
        return n;
    }

    public static int Magnitude(int x)
    {
        decimal a = new decimal(x, 0, 0, x < 0, 4);
        decimal b = decimal.CopySign(42.00m, a);
        return Bits(decimal.Clamp(a, -22.1m, 123.00m)) ^ Bits(decimal.MaxMagnitude(a, b)) ^
               Bits(decimal.MinMagnitude(a, b));
    }

    public static int Small(int x)
    {
        decimal d = new decimal(x & 127, 0, 0, false, 1);
        return decimal.ToByte(d) + decimal.ToSByte(d) + decimal.ToInt16(d) + decimal.ToUInt16(d) +
               (byte)d + (sbyte)d + (short)d + (ushort)d + (char)d;
    }

    public static int Large(int x)
    {
        decimal a = new decimal(x, 0, 0, false, 0);
        decimal b = x;
        return unchecked((int)decimal.ToUInt32(a) + decimal.ToInt32(b) + (int)decimal.ToInt64(b) +
               (int)decimal.ToUInt64(a) + (int)(long)b + (int)(ulong)a + (int)(uint)a + (int)b);
    }

    public static int Float(int x)
    {
        decimal a = new decimal(x, ~x, 17, x < 0, 16);
        return unchecked((int)(decimal.ToDouble(a) + decimal.ToSingle(a) + (float)a + (double)a));
    }

    public static int Overflow(int x)
    {
        decimal a = decimal.MaxValue;
        try { return Bits(a + (x < 0 ? 1m : 0.5m)); }
        catch (OverflowException) { return x; }
    }

    public static int ConvertOverflow(int x)
    {
        decimal a = x < 0 ? -1.01m : 256m;
        try { return decimal.ToByte(a); }
        catch (OverflowException) { return ~x; }
    }

    public static int DivideZero(int x)
    {
        decimal a = x;
        decimal b = new decimal(0, 0, 0, true, 9);
        try { return x < 0 ? Bits(a / b) : Bits(a % b); }
        catch (DivideByZeroException) { return x; }
    }

    public static int BadRound(int x)
    {
        try { return Bits(decimal.Round(x, x < 0 ? 29 : 0, (MidpointRounding)9)); }
        catch (ArgumentOutOfRangeException) { return ~x; }
        catch (ArgumentException) { return x; }
    }
}
