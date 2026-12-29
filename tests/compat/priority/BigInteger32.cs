using System;
using System.Globalization;
using System.Numerics;

public static class BigInteger32Cases
{
    private static int Digest(BigInteger value)
    {
        // Check the full digit sequence, not just the low word.
        string text = value.ToString();
        int result = text.Length;
        foreach (char unit in text) result = unchecked(result * 37 + unit);
        return result;
    }

    private static BigInteger Sample(int x)
    {
        BigInteger value = (BigInteger.One << 130) + ((BigInteger)x << 69) + (x % 7);
        return x < 0 ? -value : value;
    }

    public static int Identity(int x)
    {
        BigInteger value = x == 0 ? BigInteger.Zero : x == 1 ? BigInteger.One :
            x == -1 ? BigInteger.MinusOne : Sample(x);
        return value.Sign + (value.IsEven ? 2 : 0) + (value.IsOne ? 4 : 0) + (value.IsZero ? 8 : 0)
            + (value.IsPowerOfTwo ? 16 : 0) + (BigInteger.IsEvenInteger(value) ? 32 : 0)
            + (BigInteger.IsNegative(value) ? 64 : 0) + (BigInteger.IsOddInteger(value) ? 128 : 0)
            + (BigInteger.IsPositive(value) ? 256 : 0) + (BigInteger.IsPow2(value) ? 512 : 0)
            + (int)value.GetBitLength() * 1024;
    }

    public static int Addition(int x)
    {
        BigInteger a = Sample(x);
        BigInteger b = new BigInteger((long)x);
        int before = Digest(a++) + Digest(a) * 3 + Digest(--a) * 5;
        return before ^ Digest(a + b) ^ Digest(a - b) * 7 ^ Digest(BigInteger.Add(a, b)) * 11 ^
            Digest(BigInteger.Subtract(a, b)) * 13 ^ Digest(+a) * 17 ^ Digest(BigInteger.Negate(b)) * 19;
    }

    public static int Products(int x)
    {
        BigInteger a = Sample(x);
        BigInteger b = Sample(x % 7 + 2);
        return Digest(a * b) + Digest(BigInteger.Multiply(a, b)) * 3 +
            Digest(BigInteger.Pow(a, 5)) * 5 + Digest(BigInteger.Pow(b, 0)) * 7;
    }

    public static int Division(int x)
    {
        BigInteger a = Sample(x);
        BigInteger b = (BigInteger.One << 67) + new BigInteger(x) + 11;
        if (x == -1 || x == 1) b = -b;
        BigInteger q = BigInteger.DivRem(a, b, out BigInteger r);
        return Digest(q) + Digest(r) * 3 + Digest(a / b) * 5 + Digest(a % b) * 7 +
            Digest(BigInteger.Divide(a, b)) * 11 + Digest(BigInteger.Remainder(a, b)) * 13;
    }

    public static int Ordering(int x)
    {
        BigInteger a = Sample(x);
        BigInteger b = BigInteger.Abs(a);
        BigInteger c = new BigInteger(x);
        return BigInteger.Compare(a, b) + Digest(BigInteger.Max(a, c)) * 3 +
            Digest(BigInteger.Min(b, c)) * 5 + Digest(BigInteger.MaxMagnitude(a, -a)) * 7 +
            Digest(BigInteger.MinMagnitude(a, -a)) * 11 + Digest(BigInteger.CopySign(a, c)) * 13 +
            Digest(BigInteger.Clamp(a, -b, c)) * 17;
    }

    public static int CountBits(int x)
    {
        BigInteger a = x == 0 ? BigInteger.Zero : x == -1 ? BigInteger.MinusOne : Sample(x);
        return (int)BigInteger.PopCount(a) + (int)BigInteger.TrailingZeroCount(a) * 257 +
            (int)BigInteger.LeadingZeroCount(a) * 65537 + (int)BigInteger.Log2(BigInteger.Abs(a)) * 3;
    }

    public static int Bitwise(int x)
    {
        BigInteger a = Sample(x), b = (BigInteger)x << 31;
        return Digest(~a) + Digest(a & b) * 3 + Digest(a | b) * 5 + Digest(a ^ b) * 7;
    }

    public static int Shifts(int x)
    {
        BigInteger a = Sample(x);
        int k = x == 0 ? 160 : (x % 71) + 13;
        return Digest(a << k) + Digest(a >> k) * 3 + Digest(a >>> k) * 5 +
            Digest(BigInteger.RotateLeft(a, k)) * 7 + Digest(BigInteger.RotateRight(a, k)) * 11;
    }

    public static int ShortConstructors(int x)
    {
        return Digest(new BigInteger(x)) + Digest(new BigInteger((uint)x)) * 3 +
            Digest(new BigInteger((long)x)) * 5 + Digest(new BigInteger((ulong)x)) * 7 +
            Digest(new BigInteger(x / 3.5)) * 11 + Digest(new BigInteger(x / 3.5f)) * 13 +
            Digest(new BigInteger((decimal)x)) * 17;
    }

    public static int FromSmall(int x)
    {
        return Digest((byte)x) + Digest((sbyte)x) * 3 + Digest((char)x) * 5 + Digest((short)x) * 7 +
            Digest((ushort)x) * 11 + Digest(x) * 13 + Digest((uint)x) * 17 + Digest((long)x) * 19 +
            Digest((ulong)x) * 23 + Digest((nint)x) * 29 + Digest((nuint)(uint)x) * 31;
    }

    public static int ToSmall(int x)
    {
        BigInteger b = new BigInteger(x % 97 + 110);
        BigInteger s = new BigInteger(x % 113);
        return (byte)b + (sbyte)s * 3 + (char)b * 5 + (short)s * 7 + (ushort)b * 11 +
            (int)s * 13 + (int)(uint)b * 17 + (int)(long)s * 19 + (int)(ulong)b * 23 +
            (int)(nint)s * 29 + (int)(nuint)b * 31;
    }

    public static int WideCast(int x)
    {
        BigInteger v = (BigInteger.One << 90) + x;
        Int128 signed = (Int128)(-v);
        UInt128 unsigned = (UInt128)v;
        return Digest(signed) + Digest(unsigned) * 3 + Digest((BigInteger)(decimal)v) * 5;
    }

    public static int RealCast(int x)
    {
        BigInteger a = new BigInteger(x % 1500);
        return Digest((BigInteger)(float)a) + Digest((BigInteger)(double)a) * 3 +
            Digest((BigInteger)(Half)a) * 5 + Digest((BigInteger)(-1.25e30)) * 7;
    }

    public static int Create(int x)
    {
        return Digest(BigInteger.CreateChecked(x)) + Digest(BigInteger.CreateTruncating((double)x)) * 3 +
            Digest(BigInteger.CreateSaturating((long)x)) * 5;
    }

    public static int Exceptions(int x)
    {
        BigInteger a = Sample(x);
        try
        {
            if (x < 0) return (int)a;
            if (x == 0) return Digest(a / BigInteger.Zero);
            return Digest(BigInteger.Pow(a, -1));
        }
        catch (OverflowException) { return 13; }
        catch (DivideByZeroException) { return 17; }
        catch (ArgumentOutOfRangeException) { return 23; }
    }

    public static int CompareSelf(int x)
    {
        BigInteger a = x == 0 ? BigInteger.Zero : Sample(x);
        BigInteger b = new BigInteger(x % 2);
        return (a == b ? 1 : 0) + (a != b ? 2 : 0) + (a < b ? 4 : 0) +
            (a > b ? 8 : 0) + (a <= b ? 16 : 0) + (a >= b ? 32 : 0) +
            (a.Equals(b) ? 8192 : 0) + a.CompareTo(b) * 16384;
    }

    public static int CompareSigned(int x)
    {
        BigInteger a = x == 0 ? BigInteger.Zero : Sample(x);
        long b = x % 2;
        return (a == b ? 1 : 0) + (b == a ? 2 : 0) + (a != b ? 4 : 0) +
            (b != a ? 8 : 0) + (a < b ? 16 : 0) + (b < a ? 32 : 0) +
            (a > b ? 64 : 0) + (b > a ? 128 : 0) + (a <= b ? 256 : 0) +
            (b <= a ? 512 : 0) + (a >= b ? 1024 : 0) + (b >= a ? 2048 : 0) +
            (a.Equals(b) ? 8192 : 0) + a.CompareTo(b) * 16384;
    }

    public static int CompareUnsigned(int x)
    {
        BigInteger a = x == 0 ? BigInteger.Zero : Sample(x);
        ulong b = (ulong)(x % 2);
        return (a == b ? 1 : 0) + (b == a ? 2 : 0) + (a != b ? 4 : 0) +
            (b != a ? 8 : 0) + (a < b ? 16 : 0) + (b < a ? 32 : 0) +
            (a > b ? 64 : 0) + (b > a ? 128 : 0) + (a <= b ? 256 : 0) +
            (b <= a ? 512 : 0) + (a >= b ? 1024 : 0) + (b >= a ? 2048 : 0) +
            (a.Equals(b) ? 8192 : 0) + a.CompareTo(b) * 16384;
    }

    public static int ByteInput(int x)
    {
        byte[] data = new byte[12];
        data[0] = (byte)x;
        data[2] = 127;
        data[11] = (byte)(x < 0 ? 255 : 128);
        ReadOnlySpan<byte> source = data;
        return Digest(new BigInteger(data)) + Digest(new BigInteger(source, x == 0, true)) * 5;
    }

    public static int ByteOutput(int x)
    {
        BigInteger a = Sample(x);
        byte[] signed = a.ToByteArray();
        byte[] unsigned = BigInteger.Abs(a).ToByteArray(true, true);
        Span<byte> span = new byte[x == 0 ? 1 : 24];
        bool fits = a.TryWriteBytes(span, out int n, false, true);
        int score = n + (fits ? 1 : 0) + a.GetByteCount(false) * 17;
        for (int i = 0; i < signed.Length; i++) score = score * 5 + signed[i];
        for (int i = 0; i < unsigned.Length; i++) score = score * 7 + unsigned[i];
        for (int i = 0; i < n; i++) score = score * 11 + span[i];
        return score;
    }

    public static int Parse(int x)
    {
        string text = x < 0 ? " -123456789012345678901234567 " : "+975312468024680246802468";
        ReadOnlySpan<char> view = text.AsSpan();
        return Digest(BigInteger.Parse(text)) + Digest(BigInteger.Parse(text, null)) * 3 +
            Digest(BigInteger.Parse(text, NumberStyles.Integer)) * 5 +
            Digest(BigInteger.Parse(view, null)) * 7 + Digest(BigInteger.Parse(text, NumberStyles.Integer, null)) * 11 +
            Digest(BigInteger.Parse(view, NumberStyles.Integer, null)) * 13;
    }

    public static int Attempts(int x)
    {
        string text = x == 0 ? null : x == 1 ? "+123" : x == -1 ? "ABC001" : x > 0 ? " 00000 " : "4.5";
        ReadOnlySpan<char> v = text.AsSpan();
        int score = BigInteger.TryParse(text, out BigInteger a) ? 1 : 0;
        score += BigInteger.TryParse(text, null, out BigInteger b) ? 2 : 0;
        score += BigInteger.TryParse(text, NumberStyles.HexNumber, null, out BigInteger c) ? 4 : 0;
        score += BigInteger.TryParse(v, out BigInteger d) ? 8 : 0;
        score += BigInteger.TryParse(v, null, out BigInteger e) ? 16 : 0;
        score += BigInteger.TryParse(v, NumberStyles.HexNumber, null, out BigInteger f) ? 32 : 0;
        return score + Digest(a) + Digest(b) * 3 + Digest(c) * 5 + Digest(d) * 7 + Digest(e) * 11 + Digest(f) * 13;
    }

    public static int Formats(int x)
    {
        BigInteger a = Sample(x);
        string hex = a.ToString("X");
        string padded = a.ToString("D65", null);
        string basic = a.ToString((IFormatProvider)null);
        Span<char> target = new char[x == 1 ? 2 : 160];
        bool ok = a.TryFormat(target, out int count, "B".AsSpan(), null);
        int score = (ok ? count : -1) + padded.Length + 5 * basic.Length;
        for (int i = 0; i < hex.Length; ++i) score = score * 3 + hex[i];
        for (int i = 0; i < count; ++i) score = score * 5 + target[i];
        return score;
    }

    public static int Functions(int x)
    {
        BigInteger a = BigInteger.Abs(Sample(x));
        BigInteger b = BigInteger.Pow(7, 8);
        double l = BigInteger.Log(a) + 3 * BigInteger.Log10(a) + 5 * BigInteger.Log(a, 2);
        BigInteger n = x % 11;
        return Digest(BigInteger.GreatestCommonDivisor(a, b)) * 3 +
            Digest(BigInteger.ModPow(n, 7, 125)) * 7 + (int)Math.Round(l * 1000);
    }

    public static int Signs(int x)
    {
        BigInteger a = x == 0 ? BigInteger.Zero : x < 0 ? -BigInteger.One : BigInteger.One;
        int hash = a.GetHashCode();
        return (hash == (a + 0).GetHashCode() ? 1 : 0) +
            Digest(a >>> 32) * 3 + Digest(a << -5) * 5 + Digest(a >> -60) * 7;
    }

    public static int Boundaries(int x)
    {
        BigInteger value = x == 1 ? -128 : x == -1 ? -129 : x == 0 ? 0 : x < 0 ? 127 : 128;
        byte[] data = value.ToByteArray();
        BigInteger copy = new BigInteger(data);
        string text = copy.ToString("X", null);
        return Digest(copy) + 3 * text.Length + 5 * text[0] + copy.GetByteCount(false) * 11;
    }

    public static int Powers(int x)
    {
        BigInteger a = BigInteger.Pow(10, 120) + x;
        string digits = a.ToString("D150");
        BigInteger b = BigInteger.Parse(digits);
        return Digest(b) + Digest(BigInteger.Parse("1.25e50", NumberStyles.Float, null)) +
            Digest(BigInteger.Parse("10110011", NumberStyles.BinaryNumber, null));
    }

    public static int RealRounding(int x)
    {
        BigInteger v = (BigInteger.One << 53) + (x % 7);
        return Digest((BigInteger)(double)v) + 3 * Digest((BigInteger)(float)v);
    }

    public static int Snapshot(int x)
    {
        BigInteger value = Sample(x);
        object boxed = value;
        value += 1;
        BigInteger restored = (BigInteger)boxed;
        return Digest(restored) + (restored.Equals(boxed) ? 1 : 0) +
            (value.Equals(boxed) ? 2 : 0) + (restored.Equals((object)x) ? 4 : 0) +
            (boxed is BigInteger ? 8 : 0) + value.CompareTo(boxed) * 17 + value.CompareTo(null) * 23;
    }

    public static int Tuple(int x)
    {
        BigInteger a = Sample(x);
        BigInteger b = (BigInteger.One << 63) + x;
        var pair = BigInteger.DivRem(a, b);
        return Digest(pair.Quotient) + 37 * Digest(pair.Remainder);
    }

    public static int ComplexConversion(int x)
    {
        BigInteger original = Sample(x);
        Complex z = (Complex)original;
        Complex other = x == 0 ? new Complex(-1.25, -0d) : x < 0 ? new Complex(2, 1) : Complex.NaN;
        int score = Digest((BigInteger)z);
        try { return score + 3 * Digest((BigInteger)other); }
        catch (OverflowException) { return score + 7; }
    }
}
