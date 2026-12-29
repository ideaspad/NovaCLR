#nullable disable
using System;
using System.Globalization;

public static class Date21Cases
{
    public static int Calendar(int x)
    {
        var date = new DateOnly(2000, 2, 29);
        date.Deconstruct(out int y, out int m, out int d);
        if (y != date.Year || m != date.Month || d != date.Day) return -1;
        if (date.DayOfYear != 60 || DateOnly.FromDayNumber(date.DayNumber) != date) return -2;
        if (DateOnly.MinValue != default || DateOnly.MaxValue.DayNumber != 3652058) return -3;
        var shifted = date.AddYears(x < 0 ? -100 : 400).AddMonths(1).AddDays(-1);
        return shifted.DayNumber ^ date.GetHashCode() ^ (int)date.DayOfWeek;
    }

    public static int Clock(int x)
    {
        var time = new TimeOnly(23, 59, 58, 456, 789).Add(TimeSpan.FromTicks(7));
        if (TimeOnly.MinValue != default || TimeOnly.MaxValue.Nanosecond != 900) return -1;
        if (time.Millisecond != 456 || time.Microsecond != 789 || time.Nanosecond != 700) return -2;
        if (new TimeOnly(time.Ticks) != time || TimeOnly.FromTimeSpan(time.ToTimeSpan()) != time) return -3;
        time.Deconstruct(out int h, out int m);
        if (new TimeOnly(h, m).Minute != time.Minute) return -4;
        time.Deconstruct(out h, out m, out int s);
        if (new TimeOnly(h, m, s).Second != time.Second) return -5;
        time.Deconstruct(out h, out m, out s, out int ms);
        if (new TimeOnly(h, m, s, ms).Hour != time.Hour) return -6;
        time.Deconstruct(out h, out m, out s, out ms, out int us);
        return time.GetHashCode() ^ (h + m + s + ms + us) ^ x;
    }

    public static int Wrap(int x)
    {
        var time = new TimeOnly(13, 2, 3);
        double hours = x < 0 ? -48.25 : 95.125;
        var t = time.AddHours(hours, out int days);
        if (time.AddHours(hours) != t) return -1;
        var back = t.AddMinutes(-60 * hours, out int reversed);
        if (back != time || reversed != -days || t.AddMinutes(-60 * hours) != time) return -2;
        var duration = x < 0 ? TimeSpan.MinValue : TimeSpan.MaxValue;
        var edge = time.Add(duration, out int full);
        if (time.Add(duration) != edge) return -3;
        return (int)edge.Ticks ^ full ^ days;
    }

    public static int Midnight(int x)
    {
        var a = new TimeOnly(23, 0);
        var b = new TimeOnly(1, 0);
        var mid = x < 0 ? a : x == 0 ? b : TimeOnly.MinValue;
        if (mid.IsBetween(a, a) || !a.IsBetween(a, b) || b.IsBetween(a, b)) return -1;
        if ((b - a).Hours != 2 || (a - b).Hours != 22) return -2;
        return (mid.IsBetween(a, b) ? 1 : 0) + (mid.IsBetween(b, a) ? 2 : 0);
    }

    public static int Join(int x)
    {
        var value = DateTime.UnixEpoch.AddTicks(x);
        var d = DateOnly.FromDateTime(value);
        var t = TimeOnly.FromDateTime(value);
        value.Deconstruct(out DateOnly date, out TimeOnly time);
        if (date != d || time != t) return -1;
        if (new DateTime(d, t) != value || d.ToDateTime(t).Kind != DateTimeKind.Unspecified) return -2;
        if (new DateTime(d, t, DateTimeKind.Local).Kind != DateTimeKind.Local) return -3;
        var copy = d.ToDateTime(t, DateTimeKind.Utc);
        return copy.Ticks == value.Ticks && copy.Kind == value.Kind ? date.DayNumber : -4;
    }

    public static int Errors(int x)
    {
        int count = 0;
        try { _ = DateOnly.FromDayNumber(-1); }
        catch (ArgumentOutOfRangeException e) { if (e.ParamName == "dayNumber") ++count; }
        try { _ = DateOnly.MinValue.AddDays(-1); }
        catch (ArgumentOutOfRangeException e) { if (e.ParamName == "value") ++count; }
        try { _ = new DateOnly(1900, 2, 29); }
        catch (ArgumentOutOfRangeException) { ++count; }
        try { _ = new TimeOnly(24, 0); }
        catch (ArgumentOutOfRangeException) { ++count; }
        try { _ = TimeOnly.FromTimeSpan(TimeSpan.FromTicks(-1)); }
        catch (ArgumentOutOfRangeException e) { if (e.ParamName == "ticks") ++count; }
        try { _ = (DateOnly)(object)TimeOnly.MinValue; }
        catch (InvalidCastException) { ++count; }
        return count ^ x;
    }

    public static int NamedDates(int x)
    {
        var date = x < 0 ? new DateOnly(2024, 2, 29) : new DateOnly(2000, 3, 1);
        string rfc = date.ToString("R");
        string full = date.ToString("D", CultureInfo.InvariantCulture);
        if (DateOnly.ParseExact(rfc, "R") != date || DateOnly.ParseExact(full, "D") != date) return -1;
        if (DateOnly.Parse(rfc) != date || DateOnly.Parse(full) != date) return -2;
        if (DateOnly.TryParseExact("Fri, 29 Feb 2024", "R", out var bad) || bad != default) return -3;
        if (!TimeOnly.TryParseExact("23:34:56", "R", out var time)) return -4;
        return date.DayNumber ^ time.Minute;
    }

    public static int DateCompare(int x)
    {
        var a = new DateOnly(2024, 2, 29);
        var b = x == 0 ? a : a.AddDays(1);
        object obj = b;
        if (a.CompareTo(b) != a.CompareTo(obj) || a.Equals(b) != a.Equals(obj)) return -1;
        if ((DateOnly)obj != b || !object.Equals(obj, (object)b)) return -2;
        if (object.Equals((object)DateOnly.MinValue, (object)TimeOnly.MinValue)) return -3;
        return (a == b ? 1 : 0) | (a < b ? 2 : 0) | (a <= b ? 4 : 0) | (a > b ? 8 : 0) | (a >= b ? 16 : 0);
    }

    public static int DateFormat(int x)
    {
        var a = new DateOnly(2024, 2, 29);
        if (a.ToString() != a.ToShortDateString() || a.ToString(CultureInfo.InvariantCulture) != a.ToString()) return -1;
        var text = a.ToString("O");
        if (text != a.ToString("yyyy-MM-dd", null)) return -2;
        Span<char> chars = new char[20];
        Span<byte> bytes = new byte[20];
        if (!a.TryFormat(chars, out var n, "O".AsSpan(), null) || n != text.Length) return -3;
        if (!a.TryFormat(bytes, out var m, "O".AsSpan(), null) || m != n) return -4;
        if (a.TryFormat(bytes.Slice(19), out m, "O".AsSpan(), null) || m != 0) return -5;
        return a.ToLongDateString().Length ^ chars[0] ^ bytes[n - 1] ^ x;
    }

    public static int DateParse(int x)
    {
        string raw = x < 0 ? "2024-02-29" : "12/31/2023";
        var view = raw.AsSpan();
        var date = DateOnly.Parse(raw);
        if (date != DateOnly.Parse(raw, null) || date != DateOnly.Parse(raw, null, DateTimeStyles.None)) return -1;
        if (date != DateOnly.Parse(view, null) || date != DateOnly.Parse(view, null, DateTimeStyles.None)) return -2;
        if (!DateOnly.TryParse(raw, out var copy) || date != copy) return -3;
        if (!DateOnly.TryParse(view, out copy) || date != copy) return -4;
        if (!DateOnly.TryParse(raw, null, out copy) || date != copy) return -5;
        if (!DateOnly.TryParse(view, null, out copy) || date != copy) return -6;
        if (!DateOnly.TryParse(raw, null, DateTimeStyles.None, out copy) || date != copy) return -7;
        if (!DateOnly.TryParse(view, null, DateTimeStyles.None, out copy) || date != copy) return -8;
        if (DateOnly.TryParse("bad", out copy) || copy != default) return -9;
        return date.GetHashCode();
    }

    public static int DateExact(int x)
    {
        const string raw = "2024-02-29";
        const string format = "yyyy-MM-dd";
        string[] patterns = { "yyyyMMdd", "O" };
        var view = raw.AsSpan();
        var spec = format.AsSpan();
        var date = DateOnly.ParseExact(raw, format);
        const DateTimeStyles style = DateTimeStyles.None;
        if (date != DateOnly.ParseExact(raw, patterns) || date != DateOnly.ParseExact(view, patterns)) return -1;
        if (date != DateOnly.ParseExact(raw, format, null, style) || date != DateOnly.ParseExact(view, spec, null, style)) return -2;
        if (date != DateOnly.ParseExact(raw, patterns, null, style) || date != DateOnly.ParseExact(view, patterns, null, style)) return -3;
        if (!DateOnly.TryParseExact(raw, format, out var copy) || date != copy) return -4;
        if (!DateOnly.TryParseExact(raw, patterns, out copy) || date != copy) return -5;
        if (!DateOnly.TryParseExact(view, spec, out copy) || date != copy) return -6;
        if (!DateOnly.TryParseExact(view, patterns, out copy) || date != copy) return -7;
        if (!DateOnly.TryParseExact(raw, format, null, style, out copy) || date != copy) return -8;
        if (!DateOnly.TryParseExact(raw, patterns, null, style, out copy) || date != copy) return -9;
        if (!DateOnly.TryParseExact(view, spec, null, style, out copy) || date != copy) return -10;
        if (!DateOnly.TryParseExact(view, patterns, null, style, out copy) || date != copy) return -11;
        return date.GetHashCode() ^ x;
    }

    public static int TimeCompare(int x)
    {
        var a = new TimeOnly(23, 59, 58, 123, 456);
        var b = x == 0 ? a : a.AddMinutes(1);
        object obj = b;
        if (a.CompareTo(b) != a.CompareTo(obj) || a.Equals(b) != a.Equals(obj)) return -1;
        if ((TimeOnly)obj != b || !object.Equals(obj, (object)b)) return -2;
        if (object.Equals((object)DateOnly.MinValue, (object)TimeOnly.MinValue)) return -3;
        return (a == b ? 1 : 0) | (a < b ? 2 : 0) | (a <= b ? 4 : 0) | (a > b ? 8 : 0) | (a >= b ? 16 : 0);
    }

    public static int TimeFormat(int x)
    {
        var a = new TimeOnly(23, 59, 58, 123, 456);
        if (a.ToString() != a.ToShortTimeString() || a.ToString(CultureInfo.InvariantCulture) != a.ToString()) return -1;
        var text = a.ToString("O");
        if (text != a.ToString("HH:mm:ss.fffffff", null)) return -2;
        Span<char> chars = new char[20];
        Span<byte> bytes = new byte[20];
        if (!a.TryFormat(chars, out var n, "O".AsSpan(), null) || n != text.Length) return -3;
        if (!a.TryFormat(bytes, out var m, "O".AsSpan(), null) || m != n) return -4;
        if (a.TryFormat(bytes.Slice(19), out m, "O".AsSpan(), null) || m != 0) return -5;
        return a.ToLongTimeString().Length ^ chars[0] ^ bytes[n - 1] ^ x;
    }

    public static int TimeParse(int x)
    {
        string raw = x < 0 ? "12:34:56.7654321" : "01:23:45";
        var view = raw.AsSpan();
        var date = TimeOnly.Parse(raw);
        if (date != TimeOnly.Parse(raw, null) || date != TimeOnly.Parse(raw, null, DateTimeStyles.None)) return -1;
        if (date != TimeOnly.Parse(view, null) || date != TimeOnly.Parse(view, null, DateTimeStyles.None)) return -2;
        if (!TimeOnly.TryParse(raw, out var copy) || date != copy) return -3;
        if (!TimeOnly.TryParse(view, out copy) || date != copy) return -4;
        if (!TimeOnly.TryParse(raw, null, out copy) || date != copy) return -5;
        if (!TimeOnly.TryParse(view, null, out copy) || date != copy) return -6;
        if (!TimeOnly.TryParse(raw, null, DateTimeStyles.None, out copy) || date != copy) return -7;
        if (!TimeOnly.TryParse(view, null, DateTimeStyles.None, out copy) || date != copy) return -8;
        if (TimeOnly.TryParse("bad", out copy) || copy != default) return -9;
        return date.GetHashCode();
    }

    public static int TimeExact(int x)
    {
        const string raw = "12:34:56.7654321";
        const string format = "HH:mm:ss.fffffff";
        string[] patterns = { "HH:mm:ss", "O" };
        var view = raw.AsSpan();
        var spec = format.AsSpan();
        var date = TimeOnly.ParseExact(raw, format);
        const DateTimeStyles style = DateTimeStyles.None;
        if (date != TimeOnly.ParseExact(raw, patterns) || date != TimeOnly.ParseExact(view, patterns)) return -1;
        if (date != TimeOnly.ParseExact(raw, format, null, style) || date != TimeOnly.ParseExact(view, spec, null, style)) return -2;
        if (date != TimeOnly.ParseExact(raw, patterns, null, style) || date != TimeOnly.ParseExact(view, patterns, null, style)) return -3;
        if (!TimeOnly.TryParseExact(raw, format, out var copy) || date != copy) return -4;
        if (!TimeOnly.TryParseExact(raw, patterns, out copy) || date != copy) return -5;
        if (!TimeOnly.TryParseExact(view, spec, out copy) || date != copy) return -6;
        if (!TimeOnly.TryParseExact(view, patterns, out copy) || date != copy) return -7;
        if (!TimeOnly.TryParseExact(raw, format, null, style, out copy) || date != copy) return -8;
        if (!TimeOnly.TryParseExact(raw, patterns, null, style, out copy) || date != copy) return -9;
        if (!TimeOnly.TryParseExact(view, spec, null, style, out copy) || date != copy) return -10;
        if (!TimeOnly.TryParseExact(view, patterns, null, style, out copy) || date != copy) return -11;
        return date.GetHashCode() ^ x;
    }
}
