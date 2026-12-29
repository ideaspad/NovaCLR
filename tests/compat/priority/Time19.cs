#nullable disable
using System;
using System.Globalization;

public static class IntervalSpanCases
{
    public static int ParseSlice(int x)
    {
        string raw = x < 0 ? "[-1.02:03:04.123]" : "[3:04:05]";
        var source = raw.AsSpan(1, raw.Length - 2);
        var t = TimeSpan.Parse(source, CultureInfo.InvariantCulture);
        if (!TimeSpan.TryParse(source, out var a) || a != t) return 1;
        if (!TimeSpan.TryParse(source, null, out a) || a != t) return 2;
        return x ^ t.GetHashCode();
    }

    public static int Empty(int x)
    {
        ReadOnlySpan<char> empty = default;
        ReadOnlySpan<char> bad = "1:2:3.12345678";
        int mask = 0;
        var a = TimeSpan.MaxValue;
        if (!TimeSpan.TryParse(empty, out a) && a == TimeSpan.Zero) mask |= 1;
        try { _ = TimeSpan.Parse(empty); } catch (FormatException) { mask |= 2; }
        try { _ = TimeSpan.Parse(bad); } catch (OverflowException) { mask |= 4; }
        if (!TimeSpan.TryParseExact("1".AsSpan(), empty, null, out a)) mask |= 8;
        if (!TimeSpan.TryParseExact(empty, "c".AsSpan(), null, out a)) mask |= 16;
        return x ^ mask;
    }

    public static int ExactSlice(int x)
    {
        var source = "a02:03:04b".AsSpan(1, 8);
        var pattern = @"_hh\:mm\:ss_".AsSpan(1, 10);
        var t = TimeSpan.ParseExact(source, pattern, null, TimeSpanStyles.AssumeNegative);
        if (!TimeSpan.TryParseExact(source, pattern, CultureInfo.InvariantCulture, out var a) || a != -t) return 1;
        if (!TimeSpan.TryParseExact(source, pattern, null, TimeSpanStyles.AssumeNegative, out a) || a != t) return 2;
        return x ^ t.GetHashCode();
    }

    public static int Multiple(int x)
    {
        var patterns = new string[] { "G", @"hh\:mm\:ss", "c" };
        string source = x < 0 ? "04:05:06" : "08:07:06";
        var style = TimeSpanStyles.AssumeNegative;
        var value = TimeSpan.ParseExact(source, patterns, null);
        var t = TimeSpan.ParseExact(source, patterns, null, style);
        var view = source.AsSpan();
        if (value != -t || TimeSpan.ParseExact(view, patterns, null, style) != t) return 1;
        if (!TimeSpan.TryParseExact(source, patterns, null, out var r) || r != value) return 2;
        if (!TimeSpan.TryParseExact(source, patterns, null, style, out r) || r != t) return 3;
        if (!TimeSpan.TryParseExact(view, patterns, null, out r) || r != value) return 4;
        if (!TimeSpan.TryParseExact(view, patterns, null, style, out r) || r != t) return 5;
        return x ^ t.GetHashCode();
    }

    public static int BadPatterns(int x)
    {
        int mask = 0;
        string[] missing = null;
        try { _ = TimeSpan.ParseExact("1", missing, null); }
        catch (ArgumentNullException e) { if (e.ParamName == "formats") mask |= 1; }
        try { _ = TimeSpan.ParseExact("24:00:00", new[] { "c" }, null); }
        catch (FormatException) { mask |= 2; }
        var value = TimeSpan.MaxValue;
        if (!TimeSpan.TryParseExact("1", new[] { "", "c" }, null, out value) && value == TimeSpan.Zero) mask |= 4;
        if (TimeSpan.TryParseExact("1", new[] { "c", null }, null, out value) && value.Days == 1) mask |= 8;
        if (!TimeSpan.TryParseExact("1".AsSpan(), new string[0], null, out value)) mask |= 16;
        if (!TimeSpan.TryParseExact("1".AsSpan(), missing, null, out value)) mask |= 32;
        return x ^ mask;
    }

    public static int CharacterDestination(int x)
    {
        var t = TimeSpan.FromTicks((long)x * 3500000001L);
        var buffer = new char[36];
        Span<char> dest = new Span<char>(buffer, 2, 32);
        if (!t.TryFormat(dest, out int n)) return 1;
        if (buffer[1] != 0 || buffer[n + 2] != 0) return 2;
        ReadOnlySpan<char> text = dest.Slice(0, n);
        if (!TimeSpan.TryParse(text, out var copy) || copy != t) return 3;
        if (!t.TryFormat(dest, out n, "xGz".AsSpan(1, 1), CultureInfo.InvariantCulture)) return 4;
        return x ^ n ^ buffer[2] ^ buffer[n + 1];
    }

    public static int ByteDestination(int x)
    {
        var t = TimeSpan.FromTicks((long)x * 10000000);
        var data = new byte[36];
        Span<byte> dest = data;
        if (!t.TryFormat(dest.Slice(1, 34), out int n, "g", null)) return 1;
        if (data[0] != 0 || data[n + 1] != 0) return 2;
        int result = n;
        for (int i = 1; i <= n; ++i) result = unchecked(result * 31 + data[i]);
        return x ^ result;
    }

    public static int ShortBuffer(int x)
    {
        var t = TimeSpan.FromHours(2);
        Span<char> chars = new char[9];
        var data = new byte[9];
        Span<byte> bytes = data;
        chars[1] = 'Z';
        data[1] = 88;
        int mask = 0;
        if (!t.TryFormat(chars.Slice(1, 7), out int n) && n == 0 && chars[1] == 'Z') mask |= 1;
        if (!t.TryFormat(bytes.Slice(1, 7), out n) && n == 0 && data[1] == 88) mask |= 2;
        if (t.TryFormat(chars.Slice(1), out n) && n == 8 && chars[1] == '0' && chars[2] == '2') mask |= 4;
        if (t.TryFormat(bytes.Slice(1, 8), out n) && n == 8 && data[1] == 48 && data[2] == 50) mask |= 8;
        if (!t.TryFormat(chars.Slice(0, 0), out n) && n == 0) mask |= 16;
        return x ^ mask;
    }

    public static int LiteralBytes(int x)
    {
        var t = TimeSpan.FromHours(5);
        var data = new byte[8];
        Span<byte> bytes = data;
        int mask = 0;
        if (t.TryFormat(bytes, out int n, "hh'时Ω'") && n == 7 &&
            data[1] == 53 && data[2] == 230 && data[5] == 206 && data[6] == 169) mask |= 1;
        if (!t.TryFormat(bytes.Slice(0, 6), out n, "hh'时Ω'") && n == 0) mask |= 2;
        n = 12;
        try { t.TryFormat(bytes, out n, "hh:mm"); }
        catch (FormatException) { if (n == 12) mask |= 4; }
        try { t.TryFormat(bytes, out n, "'\U0001F40E'"); }
        catch (ArgumentOutOfRangeException e) { if (n == 12 && e.ParamName == "ch") mask |= 8; }
        return x ^ mask;
    }
}
