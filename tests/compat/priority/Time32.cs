using System;
using System.Globalization;

public static class Time32Cases
{
    public static int Providers(int x)
    {
        var a = DateTimeFormatInfo.InvariantInfo;
        var b = DateTimeFormatInfo.CurrentInfo;
        var c = DateTimeFormatInfo.GetInstance(CultureInfo.InvariantCulture);
        var d = DateTimeFormatInfo.GetInstance(null);
        var f = new DateTimeFormatInfo();
        return (a.IsReadOnly ? 1 : 0) + (b.IsReadOnly ? 2 : 0)
            + (c.IsReadOnly ? 4 : 0) + (d.IsReadOnly ? 8 : 0)
            + (f.IsReadOnly ? 16 : 0) + (DateTimeFormatInfo.GetInstance(f) == f ? 32 : 0)
            + (a == b ? 64 : 0) + (c == d ? 128 : 0)
            + CultureInfo.InvariantCulture.DateTimeFormat.ShortTimePattern.Length + x;
    }

    public static int Scalar(int x)
    {
        var f = new DateTimeFormatInfo();
        int result = f.AMDesignator.Length * 11 + f.PMDesignator.Length
            + f.DateSeparator[0] + f.TimeSeparator[0]
            + (int)f.CalendarWeekRule + (int)f.FirstDayOfWeek;
        f.AMDesignator = "a";
        f.PMDesignator = "p";
        f.DateSeparator = (x & 1) == 0 ? "-" : "**";
        f.TimeSeparator = ".";
        f.FirstDayOfWeek = DayOfWeek.Monday;
        f.CalendarWeekRule = CalendarWeekRule.FirstFourDayWeek;
        return result + f.AMDesignator[0] + f.PMDesignator[0] + f.DateSeparator.Length
            + f.TimeSeparator[0] + (int)f.FirstDayOfWeek + (int)f.CalendarWeekRule;
    }

    public static int Names(int x)
    {
        var f = DateTimeFormatInfo.CurrentInfo;
        int hash = x;
        for (int i = 0; i < 7; ++i)
        {
            hash = hash * 31 + f.GetDayName((DayOfWeek)i).Length;
            hash = hash * 31 + f.GetShortestDayName((DayOfWeek)i)[1];
            hash = hash * 31 + f.GetAbbreviatedDayName((DayOfWeek)i)[2];
        }
        for (int month = 1; month <= 13; ++month)
        {
            hash = hash * 31 + f.GetMonthName(month).Length;
            hash = hash * 31 + f.GetAbbreviatedMonthName(month).Length;
        }
        return hash;
    }

    public static int NamesArrays(int x)
    {
        var f = new DateTimeFormatInfo();
        int month = (x & 1) == 0 ? 1 : 11;
        var days = f.DayNames;
        days[1] = "modified";
        int result = f.GetDayName(DayOfWeek.Monday).Length;
        f.DayNames = days;
        days[1] = "after";
        var months = f.MonthNames;
        months[month] = "before";
        f.MonthNames = months;
        months[month] = "z";
        return result * 31 + f.DayNames[1].Length + f.GetMonthName(month + 1).Length
            + f.AbbreviatedDayNames[1][2] + f.ShortestDayNames[3][1]
            + f.AbbreviatedMonthNames[month][1] + f.MonthGenitiveNames[month].Length
            + f.AbbreviatedMonthGenitiveNames[month][2];
    }

    public static int Eras(int x)
    {
        var f = new DateTimeFormatInfo();
        return f.GetEra("a.d.") + f.GetEra("Ad") + f.GetEra("x") * 31
            + f.GetEraName(x & 1).Length * 11 + f.GetAbbreviatedEraName(x & 1).Length
            + f.NativeCalendarName.Length;
    }

    public static int CalendarSlot(int x)
    {
        var f = new DateTimeFormatInfo();
        f.FirstDayOfWeek = DayOfWeek.Tuesday;
        f.ShortDatePattern = "custom";
        var c = new GregorianCalendar();
        c.TwoDigitYearMax = 2020 + (x & 1);
        f.Calendar = c;
        var copy = DateTimeFormatInfo.ReadOnly(f);
        c.TwoDigitYearMax = 2049;
        return f.ShortDatePattern.Length + (int)f.FirstDayOfWeek + f.Calendar.TwoDigitYearMax
            + copy.Calendar.TwoDigitYearMax * 7 + (copy.Calendar.IsReadOnly ? 8 : 0)
            + (DateTimeFormatInfo.ReadOnly(copy) == copy ? 16 : 0);
    }

    public static int BuiltInPatterns(int x)
    {
        var f = DateTimeFormatInfo.InvariantInfo;
        int result = f.LongDatePattern.Length + f.LongTimePattern.Length
            + f.FullDateTimePattern.Length + f.MonthDayPattern.Length + f.YearMonthPattern.Length
            + f.RFC1123Pattern.Length + f.SortableDateTimePattern.Length + f.UniversalSortableDateTimePattern.Length;
        var formats = f.GetAllDateTimePatterns();
        for (int i = 0; i < formats.Length; ++i)
        {
            for (int j = 0; j < formats[i].Length; ++j) result = result * 31 + formats[i][j];
        }
        return result ^ x;
    }

    public static int PatternChanges(int x)
    {
        var f = new DateTimeFormatInfo();
        f.SetAllDateTimePatterns(new string[] { "d1", "d2" }, 'd');
        f.SetAllDateTimePatterns(new string[] { "t1", "t2" }, 't');
        f.ShortDatePattern = (x & 1) == 0 ? "d2" : "d3";
        f.LongDatePattern = "date";
        f.LongTimePattern = "clock";
        int result = f.FullDateTimePattern.Length;
        f.FullDateTimePattern = "custom";
        var patterns = f.GetAllDateTimePatterns('g');
        for (int i = 0; i < patterns.Length; ++i)
        {
            result = result * 31 + patterns[i][1] + patterns[i][4] * 7;
        }
        return result + f.FullDateTimePattern.Length;
    }

    public static int Invalid(int x)
    {
        var f = new DateTimeFormatInfo();
        int mask = 0;
        try { f.GetDayName((DayOfWeek)7); }
        catch (ArgumentOutOfRangeException ex) { if (ex.ParamName == "dayofweek") mask |= 1; }
        try { f.GetShortestDayName((DayOfWeek)(-1)); }
        catch (ArgumentOutOfRangeException ex) { if (ex.ParamName == "dayOfWeek") mask |= 2; }
        try { f.GetMonthName(14); }
        catch (ArgumentOutOfRangeException ex) { if (ex.ParamName == "month") mask |= 4; }
        try { f.GetEraName(2); }
        catch (ArgumentOutOfRangeException ex) { if (ex.ParamName == "era") mask |= 8; }
        try { f.SetAllDateTimePatterns(new string[] { "x", null! }, 'd'); }
        catch (ArgumentNullException ex) { if (ex.ParamName == "patterns[1]") mask |= 16; }
        try { f.GetAllDateTimePatterns('X'); }
        catch (ArgumentException ex) { if (ex.ParamName == "format") mask |= 32; }
        try { DateTimeFormatInfo.InvariantInfo.MonthNames = new string[13]; }
        catch (InvalidOperationException) { mask |= 64; }
        try { f.Calendar = new GregorianCalendar(GregorianCalendarTypes.Arabic); }
        catch (ArgumentOutOfRangeException ex) { if (ex.ParamName == "value") mask |= 128; }
        return mask ^ x;
    }

    public static int ZoneProperties(int x)
    {
        var zone = TimeZoneInfo.CreateCustomTimeZone("Test/Offset", TimeSpan.FromMinutes((x & 1) == 0 ? -90 : 345),
            "Custom Clock", "Test Standard");
        DateTime a = DateTime.UnixEpoch;
        DateTimeOffset b = DateTimeOffset.UnixEpoch;
        int mask = (zone.IsAmbiguousTime(a) ? 1 : 0) | (zone.IsAmbiguousTime(b) ? 2 : 0)
            | (zone.IsInvalidTime(a) ? 4 : 0) | (zone.IsDaylightSavingTime(a) ? 8 : 0)
            | (zone.IsDaylightSavingTime(b) ? 16 : 0) | (zone.SupportsDaylightSavingTime ? 32 : 0)
            | (zone.HasIanaId ? 64 : 0);
        return mask * 1024 + zone.Id.Length + zone.DisplayName.Length + zone.DaylightName.Length
            + zone.StandardName.Length + zone.GetUtcOffset(a).Minutes
            + zone.GetUtcOffset(b).Hours + zone.BaseUtcOffset.Hours;
    }

    public static int ZoneRoundtrip(int x)
    {
        var zone = TimeZoneInfo.CreateCustomTimeZone(@"Aa;\[]", TimeSpan.FromMinutes(-90), "D; [X]", @"Std \X");
        var other = TimeZoneInfo.CreateCustomTimeZone(@"aa;\[]", TimeSpan.FromMinutes(-90), null, null);
        var text = zone.ToSerializedString();
        var parsed = TimeZoneInfo.FromSerializedString(text);
        return (zone.Equals(other) ? 1 : 0) + (zone.HasSameRules(parsed) ? 2 : 0)
            + (text == @"Aa\;\\\[\];-90;D\; \[X\];Std \\X;Std \\X;;" ? 4 : 0)
            + (zone.Id == parsed.Id ? 8 : 0) + (zone.StandardName == parsed.StandardName ? 16 : 0)
            + (zone.DisplayName == parsed.DisplayName ? 32 : 0) + (zone.Equals(null) ? 64 : 0) + x;
    }

    public static int ZoneConvert(int x)
    {
        var east = TimeZoneInfo.CreateCustomTimeZone("east", TimeSpan.FromMinutes(345), null, null);
        var west = TimeZoneInfo.CreateCustomTimeZone("west", TimeSpan.FromMinutes(-480), null, null);
        var utc = DateTime.UnixEpoch.AddMinutes(x & 255);
        var first = TimeZoneInfo.ConvertTimeFromUtc(utc, east);
        var second = TimeZoneInfo.ConvertTime(first, east, west);
        var roundtrip = TimeZoneInfo.ConvertTimeToUtc(second, west);
        var third = TimeZoneInfo.ConvertTime(utc, west);
        var instant = TimeZoneInfo.ConvertTime(DateTimeOffset.UnixEpoch, west);
        return first.Hour + first.Minute + second.Day + second.Hour + instant.Hour + instant.Offset.Hours
            + (int)roundtrip.Kind + (roundtrip == utc ? 100 : 0) + (third == second ? 200 : 0)
            + (TimeZoneInfo.ConvertTimeToUtc(utc) == utc ? 400 : 0)
            + (int)TimeZoneInfo.ConvertTime(utc, TimeZoneInfo.Utc).Kind;
    }

    public static int ZoneBounds(int x)
    {
        var east = TimeZoneInfo.CreateCustomTimeZone("east", TimeSpan.FromHours(14), null, null);
        var west = TimeZoneInfo.CreateCustomTimeZone("west", TimeSpan.FromHours(-14), null, null);
        var min = TimeZoneInfo.ConvertTime(DateTimeOffset.MinValue, west);
        var max = TimeZoneInfo.ConvertTime(DateTimeOffset.MaxValue, east);
        return min.Offset.Hours + max.Offset.Hours + min.Year + max.Year
            + TimeZoneInfo.ConvertTimeFromUtc(DateTime.MinValue, west).Year
            + TimeZoneInfo.ConvertTimeToUtc(DateTime.MaxValue, west).Year + x;
    }

    public static int ZoneErrors(int x)
    {
        int result = 0;
        try { TimeZoneInfo.CreateCustomTimeZone("", TimeSpan.Zero, null, null); }
        catch (ArgumentException e) { if (e.ParamName == "id") result += 1; }
        try { TimeZoneInfo.CreateCustomTimeZone("x", TimeSpan.FromTicks(1), null, null); }
        catch (ArgumentException e) { if (e.ParamName == "baseUtcOffset") result += 2; }
        try { TimeZoneInfo.CreateCustomTimeZone("x", TimeSpan.FromHours(-15), null, null); }
        catch (ArgumentOutOfRangeException e) { if (e.ParamName == "baseUtcOffset") result += 4; }
        var zone = TimeZoneInfo.CreateCustomTimeZone("east", TimeSpan.FromMinutes(60), null, null);
        try { TimeZoneInfo.ConvertTime(DateTime.UnixEpoch, zone, TimeZoneInfo.Utc); }
        catch (ArgumentException e) { if (e.ParamName == "sourceTimeZone") result += 8; }
        try { zone.HasSameRules(null!); }
        catch (ArgumentNullException e) { if (e.ParamName == "other") result += 16; }
        try { TimeZoneInfo.FromSerializedString(@"a\?;0;;;;;"); }
        catch (System.Runtime.Serialization.SerializationException) { result += 32; }
        return result ^ x;
    }
}
