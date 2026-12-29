#nullable disable
using System;
using System.Globalization;

public static class IntervalTextCases
{
    public static int Parse(int x)
    {
        var t = TimeSpan.Parse(x < 0 ? " -1.02:03:04.5678901 " : "1:2:3:4.005", CultureInfo.InvariantCulture);
        var t2 = TimeSpan.Parse("24:00:00");
        var t3 = TimeSpan.Parse("1:02:.4");
        return x ^ t.GetHashCode() ^ t2.GetHashCode() ^ t3.GetHashCode();
    }

    public static int TryParse(int x)
    {
        var t = TimeSpan.FromTicks(42);
        int mask = 0;
        if (TimeSpan.TryParse("23:59:59.00000005", out t) && t.Ticks == 863990000001L) mask |= 1;
        if (!TimeSpan.TryParse("1:60:00", out t) && t == TimeSpan.Zero) mask |= 2;
        if (TimeSpan.TryParse("-10675199.02:48:05.4775808", CultureInfo.InvariantCulture, out t) &&
            t == TimeSpan.MinValue) mask |= 4;
        if (!TimeSpan.TryParse("10675199.02:48:05.4775808", out t) && t == TimeSpan.Zero) mask |= 8;
        if (TimeSpan.TryParse("1.23:04", out t) && t.Days == 1 && t.Hours == 23) mask |= 16;
        if (!TimeSpan.TryParse(null, out t) && t == TimeSpan.Zero) mask |= 32;
        return x ^ mask;
    }

    public static int Invalid(int x)
    {
        int mask = 0;
        try { _ = TimeSpan.Parse(null); }
        catch (ArgumentNullException e) { if (e.ParamName == "input") mask |= 1; }
        try { _ = TimeSpan.Parse("1.0"); } catch (FormatException) { mask |= 2; }
        try { _ = TimeSpan.Parse("1:02:03.12345678"); } catch (OverflowException) { mask |= 4; }
        try { _ = TimeSpan.ParseExact("24:00:00", "c", null); } catch (OverflowException) { mask |= 8; }
        try { _ = TimeSpan.ParseExact("1", (string)null, null); }
        catch (ArgumentNullException e) { if (e.ParamName == "format") mask |= 16; }
        try { _ = TimeSpan.ParseExact("23:00:01", "G", null); } catch (FormatException) { mask |= 32; }
        return x ^ mask;
    }

    public static int StandardFormat(int x)
    {
        var t = TimeSpan.Parse(x < 0 ? "-1.02:03:04.567" : "1.02:03:04.567");
        var sign = x < 0 ? "-" : "";
        var z = TimeSpan.Zero;
        int mask = 0;
        if (t.ToString("c") == sign + "1.02:03:04.5670000") mask |= 1;
        if (t.ToString("g", CultureInfo.InvariantCulture) == sign + "1:2:03:04.567") mask |= 2;
        if (t.ToString("G", null) == sign + "1:02:03:04.5670000") mask |= 4;
        if (z.ToString("G") == "0:00:00:00.0000000" && z.ToString("g") == "0:00:00") mask |= 8;
        if (t.ToString("t") == t.ToString("T") && t.ToString(null) == t.ToString("")) mask |= 16;
        return mask ^ x;
    }

    public static int Exact(int x)
    {
        var t = TimeSpan.ParseExact("1.02:03", "T", null);
        var g = TimeSpan.ParseExact("-1:02:03:04.5", "G", CultureInfo.InvariantCulture);
        int mask = 0;
        if (t.Days == 1 && t.Hours == 2 && t.Minutes == 3) mask |= 1;
        if (g.Milliseconds == -500) mask |= 2;
        if (TimeSpan.TryParseExact("12:13:14.5", "g", null, out t) && t.Milliseconds == 500) mask |= 4;
        if (!TimeSpan.TryParseExact("1.02:03", "g", null, out t) && t == TimeSpan.Zero) mask |= 8;
        if (!TimeSpan.TryParseExact(null, "c", null, out t)) mask |= 16;
        return x ^ mask;
    }

    public static int Custom(int x)
    {
        var t = TimeSpan.Parse("-1.02:03:04.567");
        var c = TimeSpan.ParseExact("1.02:03:04.567", @"d\.hh\:mm\:ss\.FFFFFFF", null);
        int mask = 0;
        if (t.ToString(@"d\.hh\:mm\:ss\.fffffff") == "1.02:03:04.5670000") mask |= 1;
        if (t.ToString("'days='dd' h='h' min='m' sec='s'.'FFFFFFF") == "days=01 h=2 min=3 sec=4.567") mask |= 2;
        if (t.ToString("%F") == "5" && t.ToString("%d") == "1") mask |= 4;
        if (c == -t) mask |= 8;
        if (TimeSpan.TryParseExact("8:9:10", @"h\:m\:s", null, out c) && c.Minutes == 9) mask |= 16;
        if (!TimeSpan.TryParseExact("8:9:10", @"hh\:mm\:ss", null, out c) && c == TimeSpan.Zero) mask |= 32;
        return mask ^ x;
    }

    public static int BadFormat(int x)
    {
        var t = TimeSpan.FromTicks(x);
        int mask = 0;
        try { _ = t.ToString("hh:mm:ss"); } catch (FormatException) { mask |= 1; }
        try { _ = t.ToString("ddddddddd"); } catch (FormatException) { mask |= 2; }
        try { _ = t.ToString("d"); } catch (FormatException) { mask |= 4; }
        try { _ = t.ToString("hh'"); } catch (FormatException) { mask |= 8; }
        try { _ = t.ToString("ffffffff"); } catch (FormatException) { mask |= 16; }
        return mask ^ x;
    }

    public static int Styles(int x)
    {
        const TimeSpanStyles negative = TimeSpanStyles.AssumeNegative;
        var t = TimeSpan.ParseExact("10675199.02:48:05.4775808", @"d\.hh\:mm\:ss\.fffffff", null, negative);
        int mask = 0;
        if (t == TimeSpan.MinValue) mask |= 1;
        if (TimeSpan.TryParseExact("1:2:3", @"h\:m\:s", null, negative, out t) && t.Hours == -1) mask |= 2;
        if (TimeSpan.TryParseExact("1", "c", null, negative, out t) && t.Days == 1) mask |= 4;
        try { _ = TimeSpan.TryParseExact(null, "c", null, (TimeSpanStyles)2, out t); }
        catch (ArgumentException e) { if (e.ParamName == "styles" && t.Days == 1) mask |= 8; }
        return x ^ mask;
    }

    public static int RoundTrip(int x)
    {
        var t = TimeSpan.FromTicks((long)x * 3100000001L);
        var g = t.ToString("g", CultureInfo.InvariantCulture);
        if (TimeSpan.ParseExact(g, "g", CultureInfo.InvariantCulture) != t) return 1;
        if (!TimeSpan.TryParse(t.ToString(), out var round) || t != round) return 2;
        if (TimeSpan.Parse(t.ToString("G"), null) != t) return 3;
        return t.GetHashCode();
    }
}
