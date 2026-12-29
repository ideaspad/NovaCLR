using System;

public static class Decimal19Cases
{
    private static int Bits(decimal value)
    {
        int[] words = decimal.GetBits(value);
        return unchecked(((words[0] * 31 + words[1]) * 31 + words[2]) * 31 + words[3]);
    }

    public static int SpanBits(int x)
    {
        decimal number = new decimal(x, ~x, 123, x < 0, 23);
        var words = new int[6];
        words[0] = 91;
        words[5] = 79;
        Span<int> output = words.AsSpan(1, 4);
        int count = decimal.GetBits(number, output);
        ReadOnlySpan<int> source = output;
        decimal copy = new decimal(source);
        output[1] = 0;
        return Bits(copy) ^ words[0] ^ words[5] ^ count;
    }

    public static int TryBits(int x)
    {
        var words = new int[5];
        words[0] = 123;
        bool ok = decimal.TryGetBits(new decimal(x), words.AsSpan(0, x < 0 ? 3 : 5), out int count);
        return count ^ words[0] ^ words[3] ^ (ok ? 7 : 11);
    }

    public static int BadSpan(int x)
    {
        var words = new int[4];
        words[3] = x | 1;
        try
        {
            ReadOnlySpan<int> source = words.AsSpan(0, x < 0 ? 3 : 4);
            return Bits(new decimal(source));
        }
        catch (ArgumentException) { return ~x; }
    }

    public static int ShortDestination(int x)
    {
        var words = new int[3];
        words[0] = 99;
        try { return decimal.GetBits(x, words); }
        catch (ArgumentException) { return x ^ words[0]; }
    }

    public static int ObjectMembers(int x)
    {
        decimal a = new decimal(x);
        decimal b = new decimal(0, 0, 0, true, 3);
        int n = a.Equals((object)b) ? 7 : 11;
        if (a.Equals((object)x) || a.Equals(null)) return -1;
        return n + a.CompareTo((object)b) * 3 + a.CompareTo((object)null);
    }

    public static int OtherBox(int x)
    {
        decimal a = x;
        try { return a.CompareTo((object)x); }
        catch (ArgumentException) { return x; }
    }

    public static int Checked(int x)
    {
        decimal a = decimal.CreateChecked(x);
        decimal b = decimal.CreateChecked(unchecked((ulong)(long)x));
        decimal c = decimal.CreateChecked((float)x);
        return unchecked(Bits(a) + Bits(b) * 3 + Bits(c) * 5);
    }

    public static int Saturating(int x)
    {
        double d = x < 0 ? double.NegativeInfinity : x == 0 ? double.NaN : double.PositiveInfinity;
        decimal a = decimal.CreateSaturating(d);
        decimal b = decimal.CreateTruncating((float)d);
        return unchecked(Bits(a) + Bits(b) * 3);
    }

    public static int CheckedOverflow(int x)
    {
        double d = x < 0 ? double.NaN : 1e50;
        try { return Bits(decimal.CreateChecked(d)); }
        catch (OverflowException) { return x; }
    }

    public static int Integer(int x)
    {
        decimal a = new decimal(x, ~x, 42, x < 0, 3);
        int n = decimal.ConvertToInteger<int>(a);
        int b = decimal.ConvertToIntegerNative<byte>(a);
        long l = decimal.ConvertToInteger<long>(a);
        uint u = decimal.ConvertToIntegerNative<uint>(a);
        return unchecked(n * 7 + b * 3 + (int)l + (int)u);
    }

    public static int Small(int x)
    {
        decimal a = new decimal(x & 65535, 0, 0, x < 0, 1);
        int n = decimal.ConvertToIntegerNative<short>(a);
        int b = decimal.ConvertToInteger<sbyte>(a);
        int ch = decimal.ConvertToInteger<char>(a);
        return unchecked(n * 7 + b * 3 + ch + Bits(decimal.CreateTruncating((ushort)(x & 65535))));
    }

    private static int Hash(string s)
    {
        int hash = s.Length;
        for (int i = 0; i < s.Length; ++i) hash = unchecked(hash * 31 + s[i]);
        return hash;
    }

    public static int CustomFormats(int x)
    {
        decimal d = new decimal(x, 0, 0, x < 0, 4);
        return Hash(d.ToString("#,##0.00##")) ^ Hash(d.ToString("0000.00")) ^
               Hash(d.ToString("#.##")) ^ Hash(d.ToString("0.0#%"));
    }

    public static int Constants(int x)
    {
        decimal d = x < 0 ? decimal.MinusOne : x == 0 ? decimal.Zero : decimal.One;
        return Bits(d) ^ Bits(decimal.MaxValue) ^ Bits(decimal.MinValue);
    }
}
