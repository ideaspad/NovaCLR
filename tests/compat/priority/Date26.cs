using System;
using System.Globalization;

public static class Date26Cases
{
    public static int ParseStrings(int x)
    {
        var text = x < 0 ? "2000-02-29T01:02:03.1234567-03:30" : "2024-12-31T19:20:59+05:45";
        var a = DateTimeOffset.Parse(text);
        var b = DateTimeOffset.Parse(text, CultureInfo.InvariantCulture);
        var c = DateTimeOffset.Parse(text, CultureInfo.InvariantCulture, DateTimeStyles.AdjustToUniversal);
        if (!a.EqualsExact(b) || a != c || c.Offset != TimeSpan.Zero) return -1;
        return a.TotalOffsetMinutes ^ (int)c.UtcTicks ^ c.Hour;
    }

    public static int ParseSpans(int x)
    {
        var s = x < 0 ? " 2000-01-01 00:59:01 -14:00 " : " 1999-12-31 12:22:22 +14:00 ";
        var span = s.AsSpan(1, s.Length - 2);
        var a = DateTimeOffset.Parse(span, CultureInfo.InvariantCulture);
        var b = DateTimeOffset.Parse(span, CultureInfo.InvariantCulture, DateTimeStyles.AdjustToUniversal);
        if (a != b || b.TotalOffsetMinutes != 0) return -1;
        return a.TotalOffsetMinutes + b.Day * 2000 + b.Hour;
    }

    public static int TryStrings(int x)
    {
        var s = x < 0 ? "1999-12-31T23:59:59Z" : "0001-01-01T00:30:00+00:30";
        var culture = CultureInfo.InvariantCulture;
        if (!DateTimeOffset.TryParse(s, out var a) || !DateTimeOffset.TryParse(s, culture, out var b) ||
            !DateTimeOffset.TryParse(s, culture, DateTimeStyles.AdjustToUniversal, out var c)) return -1;
        if (!a.EqualsExact(b) || c != a || c.Offset != TimeSpan.Zero) return -2;
        return a.Minute ^ (int)c.UtcTicks;
    }

    public static int TrySpans(int x)
    {
        var s = (x < 0 ? "1970-01-01 01:45:23+01:00" : "1980-04-07T22:20:49-08:30").AsSpan();
        var culture = CultureInfo.InvariantCulture;
        if (!DateTimeOffset.TryParse(s, out var a) || !DateTimeOffset.TryParse(s, culture, out var b) ||
            !DateTimeOffset.TryParse(s, culture, DateTimeStyles.AdjustToUniversal, out var c)) return -1;
        if (!a.EqualsExact(b) || c != a || c.Offset != TimeSpan.Zero) return -2;
        return c.Hour ^ a.TotalOffsetMinutes ^ c.Day;
    }

    public static int Exact(int x)
    {
        var s = x < 0 ? "2020-02-29T21:22:23.0123456+12:45" : "2023-04-01T13:19:57.0000001-09:30";
        var culture = CultureInfo.InvariantCulture;
        var a = DateTimeOffset.ParseExact(s, "O", culture);
        var b = DateTimeOffset.ParseExact(s, "o", culture, DateTimeStyles.AdjustToUniversal);
        var c = DateTimeOffset.ParseExact(s.AsSpan(), "O".AsSpan(), culture, DateTimeStyles.None);
        if (a != b || b.Offset != TimeSpan.Zero || !a.EqualsExact(c)) return -1;
        if (!DateTimeOffset.TryParseExact(s, "O", culture, DateTimeStyles.None, out var d) || !d.EqualsExact(a))
            return -2;
        if (!DateTimeOffset.TryParseExact(s.AsSpan(), "O".AsSpan(), culture, DateTimeStyles.None, out var e) ||
            !e.EqualsExact(a)) return -3;
        return a.TotalOffsetMinutes ^ (int)a.UtcTicks;
    }

    public static int Many(int x)
    {
        var s = x < 0 ? "2000/01/01 10:11:12 -03:00" : "2012/02/29 13:14:15 +07:30";
        var formats = new[] { "yyyy-MM-dd", "yyyy/MM/dd HH:mm:ss zzz" };
        var culture = CultureInfo.InvariantCulture;
        var a = DateTimeOffset.ParseExact(s, formats, culture, DateTimeStyles.None);
        var b = DateTimeOffset.ParseExact(s.AsSpan(), formats, culture, DateTimeStyles.AdjustToUniversal);
        if (a != b || b.Offset != TimeSpan.Zero) return -1;
        if (!DateTimeOffset.TryParseExact(s, formats, culture, DateTimeStyles.None, out var c) || !a.EqualsExact(c))
            return -2;
        if (!DateTimeOffset.TryParseExact(s.AsSpan(), formats, culture, DateTimeStyles.None, out var d) ||
            !a.EqualsExact(d)) return -3;
        return d.DayOfYear * 2000 + a.TotalOffsetMinutes + b.Hour;
    }

    public static int Failures(int x)
    {
        var s = x == 0 ? "2001-02-29T00:00:00Z" : x == 1 ? "2020-01-01T23:59:59+14:01" :
            x == -1 ? "2020-01-01T23:59:59-04:60" : x < 0 ? "0001-01-01T00:00:00+00:01" :
            "9999-12-31T23:59:59-00:01";
        var value = DateTimeOffset.UnixEpoch;
        if (DateTimeOffset.TryParse(s, out value) || !value.EqualsExact(DateTimeOffset.MinValue)) return -1;
        try { return DateTimeOffset.Parse(s).Year; }
        catch (FormatException) { return x; }
    }

    public static int InvalidStyles(int x)
    {
        var styles = x < 0 ? DateTimeStyles.AssumeLocal | DateTimeStyles.AssumeUniversal :
            DateTimeStyles.NoCurrentDateDefault;
        try
        {
            return DateTimeOffset.TryParse("2000-01-01Z", CultureInfo.InvariantCulture, styles, out var value)
                ? value.Year : -1;
        }
        catch (ArgumentException e) { return e.ParamName == "styles" ? 1 : 2; }
    }

    public static int AssumeUtc(int x)
    {
        var s = x < 0 ? "1970-01-01T00:00:00" : "2000-02-29T13:10:49";
        var a = DateTimeOffset.ParseExact(s, "s", CultureInfo.InvariantCulture, DateTimeStyles.AssumeUniversal);
        var b = DateTimeOffset.Parse(s, CultureInfo.InvariantCulture, DateTimeStyles.AssumeUniversal);
        return a.EqualsExact(b) && a.Offset == TimeSpan.Zero ? a.Year + a.Hour : -1;
    }

    public static int RfcAndUniversal(int x)
    {
        var s = x < 0 ? "Thu, 29 Feb 2024 23:59:59 GMT" : "Wed, 01 Jan 2020 00:00:01 GMT";
        var t = x < 0 ? "2024-02-29 23:59:59Z" : "2020-01-01 00:00:01Z";
        var a = DateTimeOffset.ParseExact(s, "R", CultureInfo.InvariantCulture);
        var b = DateTimeOffset.ParseExact(t, "u", CultureInfo.InvariantCulture);
        return a.EqualsExact(b) && a.TotalOffsetMinutes == 0 ? a.DayOfYear * 60 + a.Second : -1;
    }

    public static int StylesAndOffset(int x)
    {
        var s = x < 0 ? "2024-02-29T01:02:03.7654321+0200" : "2024-02-29T01:02:03.7654321-00:60";
        var culture = CultureInfo.InvariantCulture;
        var simple = DateTimeOffset.TryParseExact(s, "O", culture, DateTimeStyles.None, out var a);
        var styled = DateTimeOffset.TryParseExact(s, "O", culture, DateTimeStyles.AdjustToUniversal, out var b);
        if (simple == styled) return -1;
        return a.TotalOffsetMinutes * 100 + b.Hour;
    }

    public static int Nulls(int x)
    {
        try
        {
            if (x < 0) return DateTimeOffset.Parse(null).Year;
            if (x == 0) return DateTimeOffset.ParseExact("2024", (string)null, CultureInfo.InvariantCulture).Year;
            return DateTimeOffset.ParseExact("2024", (string[])null, CultureInfo.InvariantCulture,
                                             DateTimeStyles.None).Year;
        }
        catch (ArgumentNullException e)
        {
            return e.ParamName == "input" ? 1 : e.ParamName == "format" ? 2 : e.ParamName == "formats" ? 3 : -1;
        }
    }
}
