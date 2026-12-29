#nullable disable
using System;
using System.Globalization;

public static class Date20Cases
{
    public static int Box(int x)
    {
        var date = DateTime.UnixEpoch;
        object value = date.AddTicks(x);
        int c = date.CompareTo(value);
        if (date.Equals(value) != (c == 0) || date.CompareTo(null) != 1) return -1;
        if (date.Equals((object)x)) return -2;
        try { _ = date.CompareTo((object)x); }
        catch (ArgumentException e) { return e.ParamName == null ? c + (int)date.GetTypeCode() : -4; }
        return -3;
    }

    public static int Parts(int x)
    {
        var date = new DateTime(2000, 3, 1).AddTicks(x);
        date.Deconstruct(out int year, out int month, out int day);
        return year * 10000 + month * 100 + day;
    }

    public static int FileTime(int x)
    {
        var date = DateTime.UnixEpoch.AddTicks(x);
        long file = date.ToFileTime();
        if (date.ToFileTimeUtc() != file || date.ToUniversalTime() != date || date.IsDaylightSavingTime()) return -1;
        var copy = DateTime.FromFileTimeUtc(file);
        if (copy.Kind != DateTimeKind.Utc || copy.Ticks != date.Ticks) return -2;
        return (int)file ^ DateTime.FromFileTimeUtc(0).Year;
    }

    public static int Binary(int x)
    {
        var kind = x < 0 ? DateTimeKind.Utc : DateTimeKind.Unspecified;
        var date = DateTime.SpecifyKind(DateTime.UnixEpoch.AddTicks(x), kind);
        long bits = date.ToBinary();
        var copy = DateTime.FromBinary(bits);
        if (copy.Kind != kind || copy.Ticks != date.Ticks) return -1;
        var local = DateTime.SpecifyKind(copy, DateTimeKind.Local);
        if (local.ToLocalTime().Ticks != local.Ticks) return -2;
        return (int)(bits >> 32);
    }

    public static int ConversionErrors(int x)
    {
        int count = 0;
        try { _ = DateTime.FromFileTimeUtc(-1); }
        catch (ArgumentOutOfRangeException e) { if (e.ParamName == "fileTime") ++count; }
        try { _ = DateTime.FromBinary(3155378976000000000L); }
        catch (ArgumentException e) { if (e.ParamName == "dateData") ++count; }
        try { _ = DateTime.MinValue.ToFileTimeUtc(); }
        catch (ArgumentOutOfRangeException) { ++count; }
        return x ^ count;
    }

    public static int Standard(int x)
    {
        var date = new DateTime(2024, 2, 29, 13, 2, 3);
        if (date.ToString() != "02/29/2024 13:02:03") return -1;
        if (date.ToLongDateString() != "Thursday, 29 February 2024") return -2;
        if (date.ToLongTimeString() != "13:02:03") return -3;
        if (date.ToShortDateString() != "02/29/2024") return -4;
        if (date.ToShortTimeString() != "13:02") return -5;
        return date.AddTicks(x).ToString().Length;
    }

    public static int Formats(int x)
    {
        var date = DateTime.UnixEpoch.AddTicks(x);
        string[] a = date.GetDateTimeFormats();
        string[] b = date.GetDateTimeFormats(CultureInfo.InvariantCulture);
        string[] c = date.GetDateTimeFormats('g');
        string[] d = date.GetDateTimeFormats('t', CultureInfo.InvariantCulture);
        int h = 0;
        for (int i = 0; i < a.Length; ++i)
        {
            if (a[i] != b[i]) return -1;
            for (int j = 0; j < a[i].Length; ++j) h = h * 31 + a[i][j];
        }
        return h ^ c.Length ^ d[3].Length;
    }

    public static int Parse(int x)
    {
        string raw = x < 0 ? "1900-02-28" : "2000-02-29";
        var date = DateTime.Parse(raw);
        if (DateTime.Parse(raw, null) != date || !DateTime.TryParse(raw, out var copy) || copy != date) return -1;
        if (!DateTime.TryParse(raw, CultureInfo.InvariantCulture, out copy) || copy != date) return -2;
        const DateTimeStyles flags = DateTimeStyles.AdjustToUniversal | DateTimeStyles.AssumeUniversal;
        var utc = DateTime.Parse(raw, CultureInfo.InvariantCulture, flags);
        if (!DateTime.TryParse(raw, null, flags, out copy) || utc.Kind != DateTimeKind.Utc || copy.Kind != utc.Kind) return -3;
        return date.DayOfYear;
    }

    public static int SpanParse(int x)
    {
        string raw = x < 0 ? "[2024-02-29T13:02:03.1234567]" : "[2000-01-02T01:03:05.0010000]";
        var text = raw.AsSpan(1, raw.Length - 2);
        var date = DateTime.Parse(text, null);
        if (DateTime.Parse(text, null, DateTimeStyles.None) != date) return -1;
        if (!DateTime.TryParse(text, out var copy) || copy != date) return -2;
        if (!DateTime.TryParse(text, null, out copy) || copy != date) return -3;
        if (!DateTime.TryParse(text, null, DateTimeStyles.None, out copy) || copy != date) return -4;
        var fmt = "O".AsSpan();
        if (DateTime.ParseExact(text, fmt, null, DateTimeStyles.None) != date) return -5;
        if (!DateTime.TryParseExact(text, fmt, null, DateTimeStyles.None, out copy) || copy != date) return -6;
        return (int)date.Ticks;
    }

    public static int Multiple(int x)
    {
        string raw = x < 0 ? "2024-02-29" : "20240229";
        string[] formats = { "yyyyMMdd", "yyyy-MM-dd" };
        var date = DateTime.ParseExact(raw, formats, null, DateTimeStyles.None);
        if (DateTime.ParseExact(raw.AsSpan(), formats, null, DateTimeStyles.None) != date) return -1;
        if (!DateTime.TryParseExact(raw, formats, null, DateTimeStyles.None, out var copy) || date != copy) return -2;
        if (!DateTime.TryParseExact(raw.AsSpan(), formats, null, DateTimeStyles.None, out copy) || date != copy) return -3;
        return date.DayOfYear ^ x;
    }

    public static int Bad(int x)
    {
        int mask = 0;
        if (!DateTime.TryParse("2023-02-29", out var failed) && failed == default) mask |= 1;
        try { _ = DateTime.Parse(null); }
        catch (ArgumentNullException e) { if (e.ParamName == "s") mask |= 2; }
        try { _ = DateTime.ParseExact("bad", (string[])null, null, DateTimeStyles.None); }
        catch (ArgumentNullException e) { if (e.ParamName == "formats") mask |= 4; }
        try { _ = DateTime.TryParse("bad", null, (DateTimeStyles)256, out failed); }
        catch (ArgumentException e) { if (e.ParamName == "styles") mask |= 8; }
        return mask ^ x;
    }

    public static int TryFormat(int x)
    {
        var date = DateTime.UnixEpoch.AddTicks(x);
        Span<char> text = new char[28];
        Span<byte> bytes = new byte[28];
        var spec = "O".AsSpan();
        if (!date.TryFormat(text, out int n, spec, null) || n != 28) return -1;
        if (!date.TryFormat(bytes, out int count, spec, null) || count != n) return -2;
        if (date.TryFormat(text.Slice(1), out count, spec, null) || count != 0) return -3;
        return text[0] + bytes[1] * 100 + text[25] * 10000;
    }
}
