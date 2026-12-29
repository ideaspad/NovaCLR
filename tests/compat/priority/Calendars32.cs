using System;
using System.Globalization;

public static class Calendars32Cases
{
    public static int JulianParts(int x)
    {
        Calendar c = new JulianCalendar();
        var t = new DateTime(2024, 2, 29, 12, 4, 55, DateTimeKind.Utc).AddDays(x & 31);
        int year = c.GetYear(t);
        int month = c.GetMonth(t);
        int day = c.GetDayOfMonth(t);
        var restored = c.ToDateTime(year, month, day, 12, 4, 55, 0, 1);
        var next = c.AddYears(t, (x & 1) == 0 ? 1 : -1);
        var prev = c.AddMonths(t, -1);
        int hash = year * 10000 + month * 100 + day;
        return hash + c.GetDayOfYear(t) * 7 + c.GetDaysInYear(year)
            + c.GetEra(t) + c.GetDaysInMonth(year, month) + c.GetMonthsInYear(year)
            + c.GetWeekOfYear(t, CalendarWeekRule.FirstFourDayWeek, DayOfWeek.Monday)
            + next.DayOfYear * 31 + prev.DayOfYear * 13 + (int)next.Kind
            + (int)c.AlgorithmType * 991 + (t == restored ? 65536 : 0);
    }

    public static int JulianClamp(int x)
    {
        Calendar c = new JulianCalendar();
        int year = 1700 + (x & 3) * 100;
        var leap = c.ToDateTime(year, 2, 29, 0, 0, 0, 0);
        var january = c.ToDateTime(year, 1, 31, 0, 0, 0, 0);
        return c.GetDayOfMonth(leap) * 10000 + c.GetDayOfMonth(c.AddMonths(leap, 0)) * 100
            + c.GetDayOfMonth(c.AddMonths(january, 1));
    }

    public static int JulianBounds(int x)
    {
        Calendar c = new JulianCalendar();
        var min = c.MinSupportedDateTime;
        var max = c.MaxSupportedDateTime;
        c.TwoDigitYearMax = 1900;
        int result = c.GetYear(min) * 100 + c.GetMonth(min) * 31 + c.GetDayOfMonth(min)
            + c.GetYear(max) * 23 + c.GetMonth(max) * 19 + c.GetDayOfMonth(max)
            + c.GetWeekOfYear(min, CalendarWeekRule.FirstFullWeek, DayOfWeek.Sunday)
            + c.ToFourDigitYear((x & 1) + 23);
        var eras = c.Eras;
        eras[0] = 99;
        try { c.GetDaysInYear(1900, 2); }
        catch (ArgumentOutOfRangeException e) { if (e.ParamName == "era") result += 262144; }
        return result + c.Eras[0];
    }

    public static int ThaiBuddhistParts(int x)
    {
        Calendar c = new ThaiBuddhistCalendar();
        var t = new DateTime(2024, 2, 29, 12, 4, 55, DateTimeKind.Utc).AddDays(x & 31);
        int year = c.GetYear(t);
        int month = c.GetMonth(t);
        int day = c.GetDayOfMonth(t);
        var restored = c.ToDateTime(year, month, day, 12, 4, 55, 0, 1);
        var next = c.AddYears(t, (x & 1) == 0 ? 1 : -1);
        var prev = c.AddMonths(t, -1);
        int hash = year * 10000 + month * 100 + day;
        return hash + c.GetDayOfYear(t) * 7 + c.GetDaysInYear(year)
            + c.GetEra(t) + c.GetDaysInMonth(year, month) + c.GetMonthsInYear(year)
            + c.GetWeekOfYear(t, CalendarWeekRule.FirstFourDayWeek, DayOfWeek.Monday)
            + next.DayOfYear * 31 + prev.DayOfYear * 13 + (int)next.Kind
            + (int)c.AlgorithmType * 991 + (t == restored ? 65536 : 0);
    }

    public static int ThaiBuddhistBounds(int x)
    {
        Calendar c = new ThaiBuddhistCalendar();
        var min = c.MinSupportedDateTime;
        var max = c.MaxSupportedDateTime;
        c.TwoDigitYearMax = 2567;
        int result = c.GetYear(min) * 100 + c.GetMonth(min) * 31 + c.GetDayOfMonth(min)
            + c.GetYear(max) * 23 + c.GetMonth(max) * 19 + c.GetDayOfMonth(max)
            + c.GetWeekOfYear(min, CalendarWeekRule.FirstFullWeek, DayOfWeek.Sunday)
            + c.ToFourDigitYear((x & 1) + 23);
        var eras = c.Eras;
        eras[0] = 99;
        try { c.GetDaysInYear(2567, 2); }
        catch (ArgumentOutOfRangeException e) { if (e.ParamName == "era") result += 262144; }
        return result + c.Eras[0];
    }

    public static int KoreanParts(int x)
    {
        Calendar c = new KoreanCalendar();
        var t = new DateTime(2024, 2, 29, 12, 4, 55, DateTimeKind.Utc).AddDays(x & 31);
        int year = c.GetYear(t);
        int month = c.GetMonth(t);
        int day = c.GetDayOfMonth(t);
        var restored = c.ToDateTime(year, month, day, 12, 4, 55, 0, 1);
        var next = c.AddYears(t, (x & 1) == 0 ? 1 : -1);
        var prev = c.AddMonths(t, -1);
        int hash = year * 10000 + month * 100 + day;
        return hash + c.GetDayOfYear(t) * 7 + c.GetDaysInYear(year)
            + c.GetEra(t) + c.GetDaysInMonth(year, month) + c.GetMonthsInYear(year)
            + c.GetWeekOfYear(t, CalendarWeekRule.FirstFourDayWeek, DayOfWeek.Monday)
            + next.DayOfYear * 31 + prev.DayOfYear * 13 + (int)next.Kind
            + (int)c.AlgorithmType * 991 + (t == restored ? 65536 : 0);
    }

    public static int KoreanBounds(int x)
    {
        Calendar c = new KoreanCalendar();
        var min = c.MinSupportedDateTime;
        var max = c.MaxSupportedDateTime;
        c.TwoDigitYearMax = 4357;
        int result = c.GetYear(min) * 100 + c.GetMonth(min) * 31 + c.GetDayOfMonth(min)
            + c.GetYear(max) * 23 + c.GetMonth(max) * 19 + c.GetDayOfMonth(max)
            + c.GetWeekOfYear(min, CalendarWeekRule.FirstFullWeek, DayOfWeek.Sunday)
            + c.ToFourDigitYear((x & 1) + 23);
        var eras = c.Eras;
        eras[0] = 99;
        try { c.GetDaysInYear(4357, 2); }
        catch (ArgumentOutOfRangeException e) { if (e.ParamName == "era") result += 262144; }
        return result + c.Eras[0];
    }

    public static int TaiwanParts(int x)
    {
        Calendar c = new TaiwanCalendar();
        var t = new DateTime(2024, 2, 29, 12, 4, 55, DateTimeKind.Utc).AddDays(x & 31);
        int year = c.GetYear(t);
        int month = c.GetMonth(t);
        int day = c.GetDayOfMonth(t);
        var restored = c.ToDateTime(year, month, day, 12, 4, 55, 0, 1);
        var next = c.AddYears(t, (x & 1) == 0 ? 1 : -1);
        var prev = c.AddMonths(t, -1);
        int hash = year * 10000 + month * 100 + day;
        return hash + c.GetDayOfYear(t) * 7 + c.GetDaysInYear(year)
            + c.GetEra(t) + c.GetDaysInMonth(year, month) + c.GetMonthsInYear(year)
            + c.GetWeekOfYear(t, CalendarWeekRule.FirstFourDayWeek, DayOfWeek.Monday)
            + next.DayOfYear * 31 + prev.DayOfYear * 13 + (int)next.Kind
            + (int)c.AlgorithmType * 991 + (t == restored ? 65536 : 0);
    }

    public static int TaiwanBounds(int x)
    {
        Calendar c = new TaiwanCalendar();
        var min = c.MinSupportedDateTime;
        var max = c.MaxSupportedDateTime;
        c.TwoDigitYearMax = 113;
        int result = c.GetYear(min) * 100 + c.GetMonth(min) * 31 + c.GetDayOfMonth(min)
            + c.GetYear(max) * 23 + c.GetMonth(max) * 19 + c.GetDayOfMonth(max)
            + c.GetWeekOfYear(min, CalendarWeekRule.FirstFullWeek, DayOfWeek.Sunday)
            + c.ToFourDigitYear((x & 1) + 23);
        var eras = c.Eras;
        eras[0] = 99;
        try { c.GetDaysInYear(113, 2); }
        catch (ArgumentOutOfRangeException e) { if (e.ParamName == "era") result += 262144; }
        return result + c.Eras[0];
    }

    public static int HijriParts(int x)
    {
        Calendar c = new HijriCalendar { HijriAdjustment = 0 };
        var t = new DateTime(2024, 2, 29, 12, 4, 55, DateTimeKind.Utc).AddDays(x & 31);
        int year = c.GetYear(t);
        int month = c.GetMonth(t);
        int day = c.GetDayOfMonth(t);
        var restored = c.ToDateTime(year, month, day, 12, 4, 55, 0, 1);
        var next = c.AddYears(t, (x & 1) == 0 ? 1 : -1);
        var prev = c.AddMonths(t, -1);
        int hash = year * 10000 + month * 100 + day;
        return hash + c.GetDayOfYear(t) * 7 + c.GetDaysInYear(year)
            + c.GetEra(t) + c.GetDaysInMonth(year, month) + c.GetMonthsInYear(year)
            + c.GetWeekOfYear(t, CalendarWeekRule.FirstFourDayWeek, DayOfWeek.Monday)
            + next.DayOfYear * 31 + prev.DayOfYear * 13 + (int)next.Kind
            + (int)c.AlgorithmType * 991 + (t == restored ? 65536 : 0);
    }

    public static int HijriBounds(int x)
    {
        Calendar c = new HijriCalendar { HijriAdjustment = 0 };
        var min = c.MinSupportedDateTime;
        var max = c.MaxSupportedDateTime;
        c.TwoDigitYearMax = 1445;
        int result = c.GetYear(min) * 100 + c.GetMonth(min) * 31 + c.GetDayOfMonth(min)
            + c.GetYear(max) * 23 + c.GetMonth(max) * 19 + c.GetDayOfMonth(max)
            + c.GetWeekOfYear(min, CalendarWeekRule.FirstFullWeek, DayOfWeek.Sunday)
            + c.ToFourDigitYear((x & 1) + 23);
        var eras = c.Eras;
        eras[0] = 99;
        try { c.GetDaysInYear(1445, 2); }
        catch (ArgumentOutOfRangeException e) { if (e.ParamName == "era") result += 262144; }
        return result + c.Eras[0];
    }

    public static int JulianLeap(int x)
    {
        Calendar c = new JulianCalendar();
        int y = (x & 1) == 0 ? 1900 : 2100;
        var a = new DateOnly(y, 2, 29, c);
        var b = new DateTime(y, 2, 29, 23, 59, 58, 900, 456, c, DateTimeKind.Utc);
        var d = new DateTimeOffset(y, 2, 29, 23, 59, 58, 900, c, TimeSpan.FromMinutes(180));
        return (c.IsLeapYear(y) ? 1 : 0) + (c.IsLeapDay(y, 2, 29, 0) ? 2 : 0)
            + a.Day * 7 + b.Day * 31 + d.Day * 17 + b.Microsecond + (int)b.Kind * 999;
    }

    public static int HijriLeap(int x)
    {
        var h = new HijriCalendar { HijriAdjustment = (x & 1) == 0 ? -2 : 2 };
        Calendar c = Calendar.ReadOnly(h);
        int y = 1445;
        var t = c.ToDateTime(y, 12, 30, 23, 59, 59, 0);
        var a = new DateTime(y, 12, 30, h);
        var next = c.AddDays(t, 1);
        h.HijriAdjustment = 0;
        return (c.IsLeapDay(y, 12, 30) ? 1 : 0) + (c.IsLeapYear(y) ? 2 : 0)
            + c.GetYear(next) * 31 + c.GetDayOfYear(next) + a.Day + t.DayOfYear
            + h.GetDayOfMonth(t) * 11 + h.HijriAdjustment;
    }

    public static int HijriCycle(int x)
    {
        var c = new HijriCalendar { HijriAdjustment = 0 };
        int result = x;
        for (int year = 1441; year <= 1470; ++year)
        {
            var last = c.GetDaysInMonth(year, 12);
            var t = c.ToDateTime(year, 12, last, 0, 0, 0, 0);
            result = result * 31 + c.GetYear(t) + c.GetDayOfYear(t) + c.GetDayOfMonth(t)
                + (c.IsLeapYear(year) ? 1024 : 0) + t.DayOfYear;
        }
        return result;
    }

    public static int Invalid(int x)
    {
        Calendar j = new JulianCalendar();
        Calendar t = new TaiwanCalendar();
        var h = new HijriCalendar();
        int result = x;
        try { j.ToDateTime(1, 1, 2, 0, 0, 0, 0); }
        catch (ArgumentOutOfRangeException) { result += 1; }
        try { t.GetYear(DateTime.MinValue); }
        catch (ArgumentOutOfRangeException e) { if (e.ParamName == "time") result += 2; }
        try { t.AddDays(t.MinSupportedDateTime, -1); }
        catch (ArgumentException) { result += 4; }
        try { h.HijriAdjustment = 3; }
        catch (ArgumentOutOfRangeException e) { if (e.ParamName == "value") result += 8; }
        try { h.GetDaysInMonth(9666, 5); }
        catch (ArgumentOutOfRangeException e) { if (e.ParamName == "month") result += 16; }
        try { j.AddMonths(DateTime.UnixEpoch, -120001); }
        catch (ArgumentOutOfRangeException e) { if (e.ParamName == "months") result += 32; }
        return result;
    }
}
