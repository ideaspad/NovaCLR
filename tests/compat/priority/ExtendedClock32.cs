using System;
using System.Globalization;

public static class ExtendedClock32Cases
{
    public static int CloneReadOnly(int x)
    {
        var source = DateTimeFormatInfo.InvariantInfo;
        var copy = (DateTimeFormatInfo)source.Clone();
        int result = (source.IsReadOnly ? 1 : 0) + (copy.IsReadOnly ? 2 : 0)
            + (copy.Calendar.IsReadOnly ? 4 : 0) + (copy.Calendar == source.Calendar ? 8 : 0);
        copy.Calendar.TwoDigitYearMax = 2110 + (x & 7);
        copy.ShortDatePattern = "yyyy/dd/MM";
        copy.DayNames = new[] { "S", "M", "T", "W", "T", "F", "S" };
        return result + copy.Calendar.TwoDigitYearMax * 17 + source.Calendar.TwoDigitYearMax
            + copy.GetDayName(DayOfWeek.Friday).Length * 512 + source.GetDayName(DayOfWeek.Friday).Length;
    }

    public static int CloneCalendar(int x)
    {
        var original = new DateTimeFormatInfo();
        original.Calendar.TwoDigitYearMax = 2010 + (x & 7);
        original.CalendarWeekRule = CalendarWeekRule.FirstFourDayWeek;
        original.DateSeparator = "==";
        var first = (DateTimeFormatInfo)original.Clone();
        var frozen = DateTimeFormatInfo.ReadOnly(first);
        var second = (DateTimeFormatInfo)frozen.Clone();
        first.Calendar.TwoDigitYearMax = 2055;
        second.Calendar.TwoDigitYearMax = 2070;
        second.DateSeparator = "~";
        return (int)second.CalendarWeekRule + second.DateSeparator.Length * 32 + frozen.DateSeparator.Length
            + original.Calendar.TwoDigitYearMax * 11 + first.Calendar.TwoDigitYearMax * 47
            + second.Calendar.TwoDigitYearMax * 19 + frozen.Calendar.TwoDigitYearMax;
    }

    public static int ClonePatterns(int x)
    {
        var f = new DateTimeFormatInfo();
        string[] formats = { "HH:mm:ss", "hh:mm:ss tt" };
        f.SetAllDateTimePatterns(formats, 'T');
        var clone = (DateTimeFormatInfo)f.Clone();
        formats[1] = (x & 1) == 0 ? "h:mm" : "hh.mm.ss";
        int h = clone.GetAllDateTimePatterns('T')[1].Length;
        clone.SetAllDateTimePatterns(new[] { "hh:mm", "HHmm", "HH.mm.ss" }, 'T');
        var a = clone.GetAllDateTimePatterns('T');
        a[0] = "changed";
        return h + clone.LongTimePattern.Length * 17 + f.LongTimePattern.Length * 41
            + clone.GetAllDateTimePatterns('T')[0].Length * 71 + f.GetAllDateTimePatterns('T')[1].Length * 13;
    }

    public static int CloneNames(int x)
    {
        var f = new DateTimeFormatInfo();
        string[] names = f.DayNames;
        names[1] = "First";
        f.DayNames = names;
        var clone = (DateTimeFormatInfo)f.Clone();
        names[1] = "Shared";
        int h = f.GetDayName(DayOfWeek.Monday).Length * 31 + clone.GetDayName(DayOfWeek.Monday).Length;
        var copied = clone.DayNames;
        copied[1] = (x & 1) == 0 ? "New" : "Edited name";
        clone.DayNames = copied;
        return h * 31 + f.GetDayName(DayOfWeek.Monday).Length * 31 + clone.GetDayName(DayOfWeek.Monday).Length;
    }

    public static int GetFormat(int x)
    {
        var f = new DateTimeFormatInfo();
        var a = (DateTimeFormatInfo)f.GetFormat(typeof(DateTimeFormatInfo));
        a.TimeSeparator = "##";
        return x + (a == f ? 1 : 0) + f.TimeSeparator.Length * 2
            + (f.GetFormat(typeof(string)) == null ? 8 : 0)
            + (f.GetFormat(typeof(int)) == null ? 16 : 0)
            + (f.GetFormat(null) == null ? 32 : 0);
    }

    public static int GetFormatClone(int x)
    {
        var f = (DateTimeFormatInfo)DateTimeFormatInfo.InvariantInfo.Clone();
        var g = (DateTimeFormatInfo)f.GetFormat(typeof(DateTimeFormatInfo));
        g.Calendar.TwoDigitYearMax = 2021 + (x & 31);
        return f.Calendar.TwoDigitYearMax + (g == f ? 1 : 0)
            + (DateTimeFormatInfo.InvariantInfo.Calendar == g.Calendar ? 2 : 0)
            + (g.GetFormat(typeof(object)) == null ? 4 : 0);
    }

    public static int CultureGetFormat(int x)
    {
        var culture = CultureInfo.InvariantCulture;
        var a = (DateTimeFormatInfo)culture.GetFormat(typeof(DateTimeFormatInfo));
        var b = (DateTimeFormatInfo)((IFormatProvider)culture).GetFormat(typeof(DateTimeFormatInfo));
        return x + (a == culture.DateTimeFormat ? 1 : 0) + (b == a ? 2 : 0)
            + (culture.GetFormat(typeof(string)) == null ? 4 : 0)
            + (culture.GetFormat(null) == null ? 8 : 0);
    }

    public static int InterfaceGetFormat(int x)
    {
        var f = new DateTimeFormatInfo();
        var g = (DateTimeFormatInfo)((IFormatProvider)f).GetFormat(typeof(DateTimeFormatInfo));
        g.TimeSeparator = "-";
        return x + (f.TimeSeparator == "-" ? 1 : 0) + (g == f ? 2 : 0)
            + (((IFormatProvider)f).GetFormat(typeof(int)) == null ? 4 : 0)
            + (((IFormatProvider)f).GetFormat(null) == null ? 8 : 0);
    }

    public static int CloneErrors(int x)
    {
        var f = DateTimeFormatInfo.ReadOnly(new DateTimeFormatInfo());
        int h = x;
        try { f.SetAllDateTimePatterns(null, 'P'); }
        catch (InvalidOperationException) { h += 1; }
        try { f.DayNames = null; }
        catch (InvalidOperationException) { h += 2; }
        var g = (DateTimeFormatInfo)f.Clone();
        try { g.DayNames = null; }
        catch (ArgumentNullException e) { h += e.ParamName == "value" ? 4 : 0; }
        try { g.SetAllDateTimePatterns(new[] { "yyyy", null }, 'Y'); }
        catch (ArgumentNullException e) { h += e.ParamName == "patterns[1]" ? 8 : 0; }
        try { g.Calendar = null; }
        catch (ArgumentNullException e) { h += e.ParamName == "value" ? 16 : 0; }
        return h;
    }

    public static int GuidTimestamp(int x)
    {
        long ms = 1742000000123L + x;
        var time = DateTimeOffset.FromUnixTimeMilliseconds(ms).AddTicks(x & 8191);
        var id = Guid.CreateVersion7(time);
        var bytes = id.ToByteArray(true);
        long encoded = 0;
        for (int i = 0; i < 6; ++i) encoded = encoded * 256 + bytes[i];
        return (int)(encoded >> 16) + id.Version + ((bytes[8] & 192) << 5) + (encoded == ms ? 8192 : 0);
    }

    public static int GuidOffset(int x)
    {
        var time = new DateTimeOffset(2026, 2, 14, 8, 30, 0, TimeSpan.FromMinutes((x & 1) == 0 ? 345 : -210));
        var local = Guid.CreateVersion7(time).ToByteArray(true);
        var utc = Guid.CreateVersion7(time.ToUniversalTime()).ToByteArray(true);
        long encoded = 0;
        int result = 0;
        for (int i = 0; i < 6; ++i)
        {
            if (local[i] != utc[i]) result |= 1 << i;
            encoded = encoded * 256 + local[i];
        }
        return result + (encoded == time.ToUnixTimeMilliseconds() ? 128 : 0) + (local[6] >> 4);
    }

    public static int GuidBoundaries(int x)
    {
        var min = Guid.CreateVersion7(DateTimeOffset.UnixEpoch.AddTicks(x & 8191)).ToByteArray(true);
        var max = Guid.CreateVersion7(DateTimeOffset.MaxValue).ToByteArray(true);
        int result = 0;
        for (int i = 0; i < 6; ++i) result = result * 31 + min[i] * 17 + max[i];
        return result;
    }

    public static int GuidBeforeEpoch(int x)
    {
        int h = x;
        try { Guid.CreateVersion7(DateTimeOffset.UnixEpoch.AddTicks(-1)); }
        catch (ArgumentOutOfRangeException e) { h += e.ParamName == "timestamp" ? 1 : 0; }
        try { Guid.CreateVersion7(DateTimeOffset.MinValue); }
        catch (ArgumentOutOfRangeException e) { h += e.ParamName == "timestamp" ? 2 : 0; }
        try { Guid.CreateVersion7(new DateTimeOffset(1970, 1, 1, 0, 1, 0, TimeSpan.FromHours(1))); }
        catch (ArgumentOutOfRangeException e) { h += e.ParamName == "timestamp" ? 4 : 0; }
        return h;
    }
}
