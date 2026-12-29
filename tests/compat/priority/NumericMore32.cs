using System;
using System.Globalization;
using System.Numerics;

public static class NumericMore32Cases
{
    private static int Score(string s)
    {
        int result = s.Length;
        for (int i = 0; i < s.Length; ++i) result = unchecked(result * 31 + s[i]);
        return result;
    }

    public static int BooleanFields(int x)
    {
        string text = x < 0 ? bool.TrueString : bool.FalseString;
        return Score(text) + 7 * Score(bool.TrueString) + 11 * Score(bool.FalseString);
    }

    private static T Text<T>(string s) where T : IParsable<T>
    {
        if (T.TryParse(s, null, out T value)) return T.Parse(s, null);
        return value;
    }

    public static int StringParse(int x) => Text<int>(x < 0 ? " -2147483648 " : x == 0 ? null : "+432");

    private static T Chars<T>(string s) where T : ISpanParsable<T>
    {
        ReadOnlySpan<char> chars = s.AsSpan();
        if (T.TryParse(chars, null, out T value)) return T.Parse(chars, null);
        return value;
    }

    public static int CharParse(int x) => Chars<int>(x < 0 ? "wrong" : x == 0 ? "2147483648" : " 43 ");

    private static T Bytes<T>(byte[] data) where T : IUtf8SpanParsable<T>
    {
        ReadOnlySpan<byte> bytes = data;
        if (T.TryParse(bytes, null, out T value)) return T.Parse(bytes, null);
        return value;
    }

    public static int ByteParse(int x)
    {
        byte[] data = new byte[] { 45, 49, 50 };
        if (x < 0) data[0] = 255;
        if (x == 0) data[2] = 32;
        return Bytes<int>(data);
    }

    public static int HalfPairs(int x)
    {
        Half h = (Half)((x % 19) / 16f);
        var a = Half.SinCos(h);
        var b = Half.SinCosPi(h);
        return BitConverter.HalfToInt16Bits(a.Sin) + 3 * BitConverter.HalfToInt16Bits(a.Cos) +
            5 * BitConverter.HalfToInt16Bits(b.SinPi) + 13 * BitConverter.HalfToInt16Bits(b.CosPi);
    }

    public static int HalfText(int x)
    {
        Half h = x == 0 ? Half.NegativeZero : x == 1 ? Half.NaN : (Half)(x % 19 * 0.25f);
        return Score(h.ToString()) + h.GetHashCode() * 31;
    }

    public static int HalfEquals(int x)
    {
        Half h = x == 0 ? Half.NegativeZero : x == 1 ? Half.NaN : (Half)(x % 19 * 0.25f);
        object boxed = h;
        return (h.Equals(boxed) ? 1 : 0) + (h.Equals((object)x) ? 2 : 0) +
            (h.Equals((object)Half.Zero) ? 4 : 0) + (h.Equals((object)null) ? 8 : 0);
    }

    public static int TotalOrderDouble(int x)
    {
        var comparer = new TotalOrderIeee754Comparer<double>();
        double a = x == 0 ? -0d : x == 1 ? double.NaN : x;
        double b = x < 0 ? -0d : 0d;
        return comparer.Compare(a, b) * 11 + comparer.Compare(b, a) * 7 +
            (comparer.Equals(a, b) ? 13 : 0) + (comparer.Equals(a, a) ? 31 : 0) +
            (comparer.GetHashCode(a) == a.GetHashCode() ? 43 : 0);
    }

    public static int TotalOrderSingle(int x)
    {
        var comparer = new TotalOrderIeee754Comparer<float>();
        float a = x == 0 ? -0f : x == 1 ? float.NaN : x;
        float b = x < 0 ? -0f : 0f;
        return comparer.Compare(a, b) * 19 + comparer.Compare(b, a) * 5 +
            (comparer.Equals(a, b) ? 17 : 0) + (comparer.Equals(a, a) ? 23 : 0) +
            (comparer.GetHashCode(a) == a.GetHashCode() ? 53 : 0);
    }

    public static int TotalOrderComparer(int x)
    {
        var first = new TotalOrderIeee754Comparer<double>();
        var second = new TotalOrderIeee754Comparer<double>();
        object other = x == 0 ? null : x < 0 ? (object)second : new TotalOrderIeee754Comparer<float>();
        return (first.Equals(second) ? 1 : 0) + (first.Equals(other) ? 2 : 0) +
            (first.GetHashCode() == second.GetHashCode() ? 7 : 0);
    }

    public static int BooleanReferences(int x)
    {
        string field = x < 0 ? bool.TrueString : bool.FalseString;
        string literal = x < 0 ? "True" : "False";
        return (object.ReferenceEquals(field, literal) ? 1 : 0) +
            (object.ReferenceEquals(field, bool.TrueString) ? 4 : 0) +
            (object.ReferenceEquals(field, bool.FalseString) ? 7 : 0);
    }

    public static int HalfUnbox(int x)
    {
        Half value = x == 0 ? Half.NegativeZero : x == 1 ? Half.NaN : (Half)(x % 7);
        object boxed = value;
        if (x == -1) boxed = x;
        try
        {
            Half result = (Half)boxed;
            return BitConverter.HalfToInt16Bits(result) + (boxed is Half ? 17 : 0);
        }
        catch (InvalidCastException) { return 83; }
    }

    public static int OrderNaN(int x)
    {
        var comparer = new TotalOrderIeee754Comparer<double>();
        long raw = 0x7ff8000000000001L + (uint)x;
        if (x < 0) raw |= long.MinValue;
        double a = BitConverter.Int64BitsToDouble(raw);
        double b = BitConverter.Int64BitsToDouble(raw + 1);
        double inf = x < 0 ? double.NegativeInfinity : double.PositiveInfinity;
        return (comparer.Equals(a, b) ? 1 : 0) + 17 * comparer.Compare(a, b) +
            113 * comparer.Compare(b, a) + 23 * comparer.Compare(a, inf);
    }

    public static int OrderHalf(int x)
    {
        var comparer = new TotalOrderIeee754Comparer<Half>();
        Half a = x == 0 ? Half.NegativeZero : x == 1 ? Half.NaN : (Half)(x % 11);
        Half b = x < 0 ? Half.NegativeZero : Half.Zero;
        return 17 * comparer.Compare(a, b) + comparer.Compare(b, a) +
            (comparer.Equals(a, b) ? 13 : 0) + (comparer.Equals(a, a) ? 19 : 0) +
            (comparer.GetHashCode(a) == a.GetHashCode() ? 43 : 0);
    }

    public static int OrderTypes(int x)
    {
        var value = new TotalOrderIeee754Comparer<double>();
        object box = x < 0 ? (object)value : new TotalOrderIeee754Comparer<float>();
        int result = box is TotalOrderIeee754Comparer<double> ? 1 : 0;
        try
        {
            var other = (TotalOrderIeee754Comparer<double>)box;
            return result + (other.Equals(value) ? 7 : 0);
        }
        catch (InvalidCastException) { return result + 11; }
    }

    private static T Number<T>(string text) where T : INumberBase<T>
    {
        const NumberStyles style = NumberStyles.Float;
        bool valid = T.TryParse(text, style, null, out T n);
        return valid ? n + T.Parse(text, style, null) : n;
    }

    public static int FloatingParse(int x)
    {
        string text = x == 0 ? null : x == 1 ? "1.25e2" : x < 0 ? "-19.5" : "bad";
        byte[] bytes = new byte[] { 45, 49, 46, 50, 53 };
        if (x == 0) bytes[0] = 254;
        double a = Text<double>(text) + Chars<double>(text) + Bytes<double>(bytes) + Number<double>(text);
        float b = Text<float>(text) + Chars<float>(text) + Bytes<float>(bytes) + Number<float>(text);
        return (int)(a * 16) + 179 * (int)(b * 16);
    }

    public static int BoxEquality(int x)
    {
        object a = x < 0 ? Half.NaN : Half.NegativeZero;
        object b = x < 0 ? BitConverter.Int16BitsToHalf(0x7c01) : Half.Zero;
        object c = new TotalOrderIeee754Comparer<double>();
        object d = x == 1 ? (object)new TotalOrderIeee754Comparer<Half>() : new TotalOrderIeee754Comparer<double>();
        return (object.Equals(a, b) ? 1 : 0) + (object.Equals(c, d) ? 2 : 0) + (object.Equals(a, c) ? 4 : 0);
    }
}
