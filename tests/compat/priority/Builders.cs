#nullable disable
using System;
using System.Text;

public static class BuilderCases
{
    private static string Input(int x)
    {
        if (x == 0) return null;
        if (x == 1) return "";
        if (x < 0) return "a\0A\uD83D\uDE80";
        return "\uD800bBC\uDC00";
    }

    private static int Hash(string value)
    {
        int hash = value.Length;
        for (int i = 0; i < value.Length; ++i) hash = unchecked(hash * 31 + value[i]);
        return hash;
    }

    public static int Constructors(int x)
    {
        var first = new StringBuilder(Input(x));
        var second = new StringBuilder(Input(x), 1);
        var third = new StringBuilder("abcde", x & 1, 3, 2);
        return unchecked((first.Capacity * 19 + second.Capacity) * 31 + Hash(third.ToString()));
    }

    public static int Capacity(int x)
    {
        var b = new StringBuilder(0, 32);
        int first = b.Capacity;
        b.Capacity = 6;
        int next = b.EnsureCapacity(7 + (x & 15));
        return (first * 31 + next) * 31 + b.MaxCapacity;
    }

    public static int Chunks(int x)
    {
        var b = new StringBuilder(1);
        b.Append('a', 1 + (x & 3)).Append("0123456789");
        int first = b.Capacity;
        return first * 31 + b.Clear().Capacity;
    }

    public static int Mutable(int x)
    {
        var b = new StringBuilder();
        var alias = b.Append('a').Append('b', 4);
        b.Length = 8;
        alias[2] = (char)x;
        string original = b.ToString();
        b.Length = 3;
        b[1] = '\0';
        return unchecked(Hash(original) + Hash(alias.ToString(1, 2)) * 17 + b[2]);
    }

    public static int AppendParts(int x)
    {
        var b = new StringBuilder(Input(x));
        b.Append("abcdef", 1, 4).Append(b, 1, 2);
        b.Append(b).Append(new StringBuilder("A"));
        return Hash(b.AppendLine(Input(x)).AppendLine().ToString());
    }

    public static int Edit(int x)
    {
        var b = new StringBuilder("abAbCd");
        b.Insert(0, Input(x)).Insert(2, "qa", 3).Remove(1, 2);
        b.Replace('A', 'a').Replace('a', 'b', 1, 4);
        b.Replace("bb", "xyz").Replace("a", Input(x), 0, 2);
        return Hash(b.ToString());
    }

    public static int Equality(int x)
    {
        var a = new StringBuilder(1).Append(Input(x));
        var b = new StringBuilder(100).Append(Input(x));
        int same = a.Equals(b) ? 1 : 0;
        b.Append('!');
        return same | (a.Equals(b) ? 2 : 0) | (a.Equals((StringBuilder)null) ? 4 : 0);
    }

    public static int TextSlices(int x)
    {
        var b = new StringBuilder();
        b.Append((ReadOnlySpan<char>)Input(x));
        if (!b.Equals((ReadOnlySpan<char>)Input(x))) return -1;
        b.Insert(0, (ReadOnlySpan<char>)"abc");
        b.Replace((ReadOnlySpan<char>)"b", (ReadOnlySpan<char>)"B", 0, 3);
        b.Replace((ReadOnlySpan<char>)"aB", (ReadOnlySpan<char>)Input(x));
        return Hash(b.ToString());
    }

    public static int AppendNumbers(int x)
    {
        var b = new StringBuilder();
        b.Append(x < 0).Append((sbyte)x).Append((byte)x).Append((short)x)
         .Append((ushort)x).Append(x).Append((uint)x).Append((long)x)
         .Append((ulong)x).Append((float)x).Append((double)x);
        return Hash(b.ToString());
    }

    public static int InsertNumbers(int x)
    {
        var b = new StringBuilder();
        b.Insert(0, x >= 0).Insert(0, (sbyte)x).Insert(0, (byte)x).Insert(0, (short)x)
         .Insert(0, (ushort)x).Insert(0, (char)x).Insert(0, x).Insert(0, (uint)x)
         .Insert(0, (long)x).Insert(0, (ulong)x).Insert(0, (float)x).Insert(0, (double)x);
        return Hash(b.ToString());
    }

    public static int DecimalNotation(int x)
    {
        var b = new StringBuilder();
        b.Append(1.25f).Append(-0.0).Append(1E-05).Append(1E-04).Append(1E+16)
         .Append(1E+17).Append(float.NaN).Append(double.NegativeInfinity).Append(x);
        return Hash(b.ToString());
    }

    public static int AppendObjects(int x)
    {
        var b = new StringBuilder();
        b.Append((object)Input(x)).Insert(0, (object)Input(x));
        b.AppendFormat("[{0,5}]", (object)Input(x));
        b.AppendFormat("{1}/{0}", (object)"x", (object)Input(x));
        b.AppendFormat("{2}{0}{1}", (object)"y", (object)null, (object)Input(x));
        return Hash(b.ToString());
    }

    public static int FormatProvider(int x)
    {
        var b = new StringBuilder();
        b.AppendFormat((IFormatProvider)null, "{{{0}}}", (object)Input(x));
        b.AppendFormat((IFormatProvider)null, "{1,-4}{0}", (object)"a", (object)Input(x));
        b.AppendFormat((IFormatProvider)null, "{2}{1}{0}", (object)"a", (object)"b", (object)Input(x));
        return Hash(b.ToString());
    }

    public static int Faults(int x)
    {
        var b = new StringBuilder(1, 4);
        int result = 0;
        try { b.Append('X', 5); }
        catch (ArgumentOutOfRangeException) { result += 1; }
        try { b[1] = (char)x; }
        catch (ArgumentOutOfRangeException) { result += 2; }
        try { result += b[1]; }
        catch (IndexOutOfRangeException) { result += 4; }
        try { b.Replace("", "x"); }
        catch (ArgumentException) { result += 8; }
        try { b.Append((string)null, 1, 0); }
        catch (ArgumentNullException) { result += 16; }
        return result + b.Length * 64;
    }
}
