#nullable disable
using System;
using System.Globalization;
using System.Text;

public static class MoreCasingCases
{
    private static Rune Scalar(int x) =>
        new Rune(x == 0 ? 0 : x == 1 ? 0x3a3 : x == -1 ? 0x3c2 : x < 0 ? 0x10400 : 0x10428);

    public static int Chars(int x)
    {
        char ch = x == 0 ? 'a' : x == 1 ? '\u00c4' : x == -1 ? '\u03c2' : x < 0 ? '\u0130' : '\ud800';
        int lower = char.ToLower(ch);
        int upper = char.ToUpper(ch);
        if (lower != char.ToLower(ch, CultureInfo.CurrentCulture)) return -1;
        if (upper != char.ToUpper(ch, CultureInfo.InvariantCulture)) return -2;
        return (lower << 16) | upper;
    }

    public static int Scalars(int x)
    {
        Rune r = Scalar(x);
        Rune upper = Rune.ToUpper(r, CultureInfo.CurrentCulture);
        Rune lower = Rune.ToLower(r, CultureInfo.InvariantCulture);
        return upper.Value * 31 + lower.Value;
    }

    public static int NullCulture(int x)
    {
        try
        {
            if (x == 0) return char.ToLower('X', null);
            if (x == 1) return char.ToUpper('x', null);
            if (x < 0) return Rune.ToLower(Scalar(x), null).Value;
            return Rune.ToUpper(Scalar(x), null).Value;
        }
        catch (ArgumentNullException) { return x; }
    }

    public static int RuneObject(int x)
    {
        Rune r = Scalar(x);
        object boxed = r;
        int result = r.Equals(boxed) ? 1 : 0;
        if (r.Equals((object)r.Value)) result += 2;
        if (r.Equals((object)(char)r.Value)) result += 4;
        if (r.Equals((object)null)) result += 8;
        if (r.Equals((object)"text")) result += 16;
        if (r.Equals((object)new Rune(0))) result += 32;
        return result;
    }

    public static int Spans(int x)
    {
        string input = x == 0 ? "" : x == 1 ? "aZ" : x == -1 ? "\u00df\u03c2\u03a3" :
            x < 0 ? "\U00010400\U00010428" : "\ud800\u0130\u0131";
        ReadOnlySpan<char> source = input.AsSpan();
        char[] buffer = new char[input.Length + 2];
        Span<char> target = buffer.AsSpan(1, input.Length);
        int result = source.ToUpper(target, CultureInfo.InvariantCulture);
        for (int i = 0; i < target.Length; ++i) result = result * 31 + target[i];
        result += source.ToLower(target, CultureInfo.CurrentCulture);
        for (int i = 0; i < target.Length; ++i) result = result * 31 + target[i];
        return result + buffer[0] + buffer[buffer.Length - 1];
    }

    public static int SpanBounds(int x)
    {
        char[] data = new char[4];
        Span<char> buffer = data;
        buffer.Fill('Z');
        ReadOnlySpan<char> source = "tEsT".AsSpan();
        int length = source.ToLower(buffer, null);
        if (x == 0) return length + data[1];
        if (x == 1) return source.ToUpper(buffer.Slice(1), null) * 31 + data[1];
        if (x == -1) return source.ToUpper(buffer, null) + data[0];
        ReadOnlySpan<char> alias = buffer;
        try { return alias.Slice(0, 3).ToUpper(buffer.Slice(1), CultureInfo.CurrentCulture); }
        catch (InvalidOperationException) { return data[0]; }
    }
}
