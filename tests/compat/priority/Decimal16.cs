using System;
using System.Text;

public static class Decimal16Cases
{
    private static int Hash(string text)
    {
        int n = text.Length;
        for (int i = 0; i < text.Length; i++) n = unchecked(n * 31 + text[i]);
        return n;
    }

    public static int Builder(int x)
    {
        var b = new StringBuilder("[]");
        var a = new decimal(x, 0, 0, x < 0, 4);
        b.Insert(1, a).Append(12.3400m).Append((decimal)x);
        return Hash(b.ToString());
    }

    public static int Extremes(int x)
    {
        var b = new StringBuilder();
        b.Append(decimal.MaxValue).Append(decimal.MinValue);
        b.Insert(0, new decimal(1, 0, 0, x < 0, 28));
        b.Append(new decimal(0, 0, 0, true, 3));
        return Hash(b.ToString());
    }

    public static int Integer(int x)
    {
        var b = new StringBuilder();
        b.Append(new decimal((long)x)).Append(new decimal(unchecked((uint)x)));
        b.Append(new decimal(unchecked((ulong)(long)x)));
        b.Append(new decimal(long.MinValue)).Append(new decimal(ulong.MaxValue));
        return Hash(b.ToString());
    }

    public static int ArrayCopy(int x)
    {
        int[] bits = new int[4];
        bits[0] = x;
        bits[1] = ~x;
        bits[2] = 2468;
        bits[3] = unchecked((int)0x801C0000);
        decimal a = new decimal(bits);
        bits[2] = 0;
        var copy = decimal.GetBits(a);
        copy[0] = 0;
        var original = decimal.GetBits(a);
        return Hash(a.ToString()) ^ original[0] ^ original[2] ^ original[3] ^ a.Scale;
    }

    public static int Compare(int x)
    {
        decimal a = new decimal(x);
        decimal b = new decimal(4200, 0, 0, x < 0, 2);
        decimal c = new decimal(42, 0, 0, x < 0, 0);
        if (b != c || !b.Equals(c) || b.GetHashCode() != c.GetHashCode()) return 777;
        return a.CompareTo(b) + 3 * decimal.Compare(c, a) + 5 * decimal.Sign(a)
            + (a < b ? 7 : 0) + (a >= c ? 11 : 0) + (a == b ? 13 : 0);
    }

    public static int Sign(int x)
    {
        decimal a = new decimal(x, 1, 0, x < 0, 5);
        decimal b = decimal.Abs(a);
        decimal c = decimal.Negate(a);
        var text = new StringBuilder().Append(a).Append(b).Append(c).Append(-a);
        return Hash(text.ToString()) ^ b.GetHashCode();
    }

    public static int EqualScales(int x)
    {
        var a = new decimal(1200, 0, 0, x < 0, 2);
        var b = new decimal(x < 0 ? -12 : 12);
        if (!decimal.Equals(a, b) || a > b || !(a <= b)) return -1;
        return decimal.Min(a, b).Scale * 31 + decimal.Max(a, b).Scale;
    }

    public static int BadScale(int x)
    {
        try { return new StringBuilder().Append(new decimal(x, 0, 0, false, 29)).Length; }
        catch (ArgumentOutOfRangeException) { return x; }
    }

    public static int BadBits(int x)
    {
        var bits = new int[4];
        bits[3] = x | 1;
        try { return new StringBuilder().Append(new decimal(bits)).Length; }
        catch (ArgumentException) { return ~x; }
    }

    public static int BadIndex(int x)
    {
        var b = new StringBuilder("x");
        try { b.Insert(2, new decimal(x)); }
        catch (ArgumentOutOfRangeException) { return b.Length; }
        return -1;
    }
}
