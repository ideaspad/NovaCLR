#nullable disable
using System;
using System.Runtime.CompilerServices;
using System.Text;

public static class InterpolationCases
{
    private static string Input(int x)
    {
        if (x == 0) return null;
        if (x == 1) return "";
        if (x < 0) return "\uD83D\uDE80";
        return "A\0b";
    }

    private static int Hash(string s)
    {
        int hash = s.Length;
        for (int i = 0; i < s.Length; ++i) hash = unchecked(hash * 31 + s[i]);
        return hash;
    }

    public static int Default(int x) =>
        Hash($"<{{{x}}}> {x,-8} {x:X8} {x,12:D6} {Input(x)} {Input(x),-4}");

    public static int Primitive(int x) =>
        Hash($"{x > 0}/{(char)x}/{(sbyte)x:X2}/{(byte)x:B8}/{(short)x}/{(ushort)x}/{(uint)x}/{(long)x}/{(ulong)x:x}/{(float)x}/{(double)x}");

    public static int DirectHandler(int x)
    {
        var h = new DefaultInterpolatedStringHandler(2, 3, null);
        h.AppendLiteral("[");
        h.AppendFormatted((object)Input(x), 3, null);
        h.AppendFormatted((ReadOnlySpan<char>)Input(x));
        h.AppendFormatted((ReadOnlySpan<char>)Input(x), -3, null);
        h.AppendLiteral("]");
        string snapshot = h.ToString();
        h.Clear();
        return Hash(snapshot) + h.ToStringAndClear().Length;
    }

    public static int CreateText(int x) => Hash(string.Create(null, $"({x,8:x4}){Input(x)}"));

    public static int CreateBuffer(int x)
    {
        var source = new char[32];
        string s = string.Create(null, source, $"A{x:D4}Z");
        return Hash(s) + source[0] + source[1] + source[2];
    }

    public static int Builder(int x)
    {
        var b = new StringBuilder();
        b.Append($"<{x}> {x,5} {x:X} {x,-8:D5} {Input(x)} {Input(x),4}");
        b.AppendLine($"({x})");
        b.Append(null, $"{(sbyte)x:X2}");
        b.AppendLine(null, $"={x:B}");
        return Hash(b.ToString());
    }

    public static int Captured(int x)
    {
        var b = new StringBuilder();
        var h = new StringBuilder.AppendInterpolatedStringHandler(2, 3, b, null);
        h.AppendLiteral("{");
        h.AppendFormatted((object)Input(x), 4, null);
        h.AppendFormatted((ReadOnlySpan<char>)Input(x));
        h.AppendFormatted((ReadOnlySpan<char>)Input(x), -4, null);
        h.AppendLiteral("}");
        return Hash(b.ToString()) ^ b.Append(ref h).Length;
    }

    public static int CharArrays(int x)
    {
        var a = new char[3];
        a[0] = 'A';
        a[1] = (char)x;
        a[2] = '\0';
        var b = new StringBuilder();
        b.Append(a).Append(a, 1, 2).Insert(0, a).Insert(1, a, 0, 2);
        b.CopyTo(1, a, 0, 2);
        return Hash(b.ToString()) ^ a[0] ^ a[1];
    }

    public static int CharSpanCopy(int x)
    {
        var b = new StringBuilder("abc");
        b[1] = (char)x;
        var a = new char[3];
        b.CopyTo(0, (Span<char>)a, 3);
        return (a[0] * 31 + a[1]) * 31 + a[2];
    }

    public static int Join(int x)
    {
        var parts = new string[3];
        parts[0] = "A";
        parts[1] = Input(x);
        var b = new StringBuilder();
        b.AppendJoin(':', parts).AppendJoin("::", parts);
        return Hash(b.ToString());
    }

    public static int ObjectArrays(int x)
    {
        var parts = new object[3];
        parts[0] = "X";
        parts[2] = Input(x);
        var b = new StringBuilder();
        b.AppendJoin(',', parts).AppendJoin("_", parts);
        b.AppendFormat("<{2}>{1}{0}", parts);
        b.AppendFormat(null, "[{1,-3}]{0}{2}", parts);
        return Hash(b.ToString());
    }
}
