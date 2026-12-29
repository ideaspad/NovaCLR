using System;
using Microsoft.VisualBasic;
using Microsoft.VisualBasic.CompilerServices;
using V = Microsoft.VisualBasic.Conversion;
using S = Microsoft.VisualBasic.Strings;
using C = Microsoft.VisualBasic.CompilerServices.Conversions;

public static class Basic29Cases
{
    private static int Check(string s)
    {
        if (s == null) return -1;
        int result = s.Length;
        for (int i = 0; i < s.Length; ++i) result = unchecked(result * 31 + s[i]);
        return result;
    }

    public static int Widthbool(int x)
    {
        bool n = x != 0;
        return S.Len(n)
            + 7 * Check(C.ToString(n))
            + 13 * Check(StringType.FromBoolean(n));
    }

    public static int Widthchar(int x)
    {
        char n = (char)x;
        return S.Len(n)
            + 7 * Check(C.ToString(n))
            + 13 * Check(StringType.FromChar(n));
    }

    public static int Widthbyte(int x)
    {
        byte n = (byte)x;
        return S.Len(n)
            + 7 * Check(V.Hex(n))
            + 13 * Check(V.Oct(n))
            + 19 * Check(C.ToString(n))
            + 25 * Check(StringType.FromByte(n));
    }

    public static int Widthsbyte(int x)
    {
        sbyte n = (sbyte)x;
        return S.Len(n)
            + 7 * Check(V.Hex(n))
            + 13 * Check(V.Oct(n));
    }

    public static int Widthshort(int x)
    {
        short n = (short)x;
        return S.Len(n)
            + 7 * Check(V.Hex(n))
            + 13 * Check(V.Oct(n))
            + 19 * Check(C.ToString(n))
            + 25 * Check(StringType.FromShort(n))
            + 31 * (int)V.Fix(n)
            + 37 * (int)V.Int(n);
    }

    public static int Widthushort(int x)
    {
        ushort n = (ushort)x;
        return S.Len(n)
            + 7 * Check(V.Hex(n))
            + 13 * Check(V.Oct(n));
    }

    public static int Widthint(int x)
    {
        int n = x;
        return S.Len(n)
            + 7 * Check(V.Hex(n))
            + 13 * Check(V.Oct(n))
            + 19 * Check(C.ToString(n))
            + 25 * Check(StringType.FromInteger(n))
            + 31 * (int)V.Fix(n)
            + 37 * (int)V.Int(n);
    }

    public static int Widthuint(int x)
    {
        uint n = (uint)x;
        return S.Len(n)
            + 7 * Check(V.Hex(n))
            + 13 * Check(V.Oct(n))
            + 19 * Check(C.ToString(n));
    }

    public static int Widthlong(int x)
    {
        long n = (long)x;
        return S.Len(n)
            + 7 * Check(V.Hex(n))
            + 13 * Check(V.Oct(n))
            + 19 * Check(C.ToString(n))
            + 25 * Check(StringType.FromLong(n))
            + 31 * (int)V.Fix(n)
            + 37 * (int)V.Int(n);
    }

    public static int Widthulong(int x)
    {
        ulong n = (ulong)x;
        return S.Len(n)
            + 7 * Check(V.Hex(n))
            + 13 * Check(V.Oct(n))
            + 19 * Check(C.ToString(n));
    }

    public static int Widthfloat(int x)
    {
        float n = (float)x;
        return S.Len(n);
    }

    public static int Widthdouble(int x)
    {
        double n = (double)x;
        return S.Len(n);
    }

    public static int Floating(int x)
    {
        double d = x / 4.0 - 0.75;
        float f = (x & 7) - 2.5f;
        return (int)V.Fix(d) + 7 * (int)V.Int(d) + 101 * (int)V.Fix(f) + 1237 * (int)V.Int(f);
    }

    public static int Characters(int x)
    {
        char c = S.ChrW((short)x);
        string s = x == 0 ? null : x > 0 ? "" : "猫";
        return S.AscW(c) + S.AscW("猫") + S.GetChar("na\0", (x & 1) + 1)
            + V.Val((char)('8' + (x & 3))) + C.ToChar(s) + CharType.FromString(s);
    }

    public static int Segments(int x)
    {
        string s = x == 0 ? null : "A猫B";
        int n = x & 7;
        return Check(S.Left(s, n)) + 11 * Check(S.Right(s, n))
            + 19 * Check(S.Mid(s, n + 1)) + 41 * Check(S.Mid(s, n + 1, 2));
    }

    public static int Pad(int x)
    {
        int n = x & 7;
        string s = x == 0 ? null : "ABC";
        return Check(S.Space(n)) + 3 * Check(S.LSet(s, n)) + 5 * Check(S.RSet(s, n))
            + 7 * Check(S.StrDup(n, '猫')) + 11 * Check(S.StrDup(n, "AB"))
            + 13 * Check(C.FromCharAndCount((char)x, n));
    }

    public static int Trimming(int x)
    {
        string s = x == 0 ? null : x > 0 ? "　 \ta\t 　" : " 　 ";
        return Check(S.Trim(s)) + 7 * Check(S.LTrim(s)) + 17 * Check(S.RTrim(s)) + S.Len(s);
    }

    public static int Colors(int x) => Information.RGB(x & 511, 256, x & 127);

    public static int Bounds(int x)
    {
        int result = 0;
        try { result = S.ChrW(x); } catch (ArgumentException) { result = 1; }
        try { result += Check(S.Left("A", x)); } catch (ArgumentException) { result += 11; }
        try { result += Check(S.Mid("A", x, 2)); } catch (ArgumentException) { result += 23; }
        try { result += S.AscW(""); } catch (ArgumentException) { result += 41; }
        try { result += Check(S.StrDup(1, "")); } catch (ArgumentException) { result += 53; }
        return result;
    }
}
