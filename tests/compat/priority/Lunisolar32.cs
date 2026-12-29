using System;
using System.Globalization;

public static class Lunisolar32Cases
{
    public static int ChineseLimits(int x)
    {
        var c = new ChineseLunisolarCalendar();
        var min = c.MinSupportedDateTime;
        var max = c.MaxSupportedDateTime;
        var d = (x & 1) == 0 ? min : max;
        var ids = c.Eras;
        int h = ids.Length + ids[0] * 7 + ids[ids.Length - 1] * 17 + c.GetEra(d) * 31;
        for (int i = 0; i < 7; i++)
        {
            h = h * 31 + c.GetWeekOfYear(min, CalendarWeekRule.FirstFullWeek, (DayOfWeek)i);
            h = h * 31 + c.GetWeekOfYear(min, CalendarWeekRule.FirstFourDayWeek, (DayOfWeek)i);
        }
        return h + min.DayOfYear + max.DayOfYear + c.GetYear(d) * 10000
            + c.GetMonth(d) * 100 + c.GetDayOfMonth(d) + c.GetDayOfYear(d) + c.TwoDigitYearMax;
    }

    public static int KoreanLimits(int x)
    {
        var c = new KoreanLunisolarCalendar();
        var min = c.MinSupportedDateTime;
        var max = c.MaxSupportedDateTime;
        var d = (x & 1) == 0 ? min : max;
        var ids = c.Eras;
        int h = ids.Length + ids[0] * 7 + ids[ids.Length - 1] * 17 + c.GetEra(d) * 31;
        for (int i = 0; i < 7; i++)
        {
            h = h * 31 + c.GetWeekOfYear(min, CalendarWeekRule.FirstFullWeek, (DayOfWeek)i);
            h = h * 31 + c.GetWeekOfYear(min, CalendarWeekRule.FirstFourDayWeek, (DayOfWeek)i);
        }
        return h + min.DayOfYear + max.DayOfYear + c.GetYear(d) * 10000
            + c.GetMonth(d) * 100 + c.GetDayOfMonth(d) + c.GetDayOfYear(d) + c.TwoDigitYearMax;
    }

    public static int JapaneseLimits(int x)
    {
        var c = new JapaneseLunisolarCalendar();
        var min = c.MinSupportedDateTime;
        var max = c.MaxSupportedDateTime;
        var d = (x & 1) == 0 ? min : max;
        var ids = c.Eras;
        int h = ids.Length + ids[0] * 7 + ids[ids.Length - 1] * 17 + c.GetEra(d) * 31;
        for (int i = 0; i < 7; i++)
        {
            h = h * 31 + c.GetWeekOfYear(min, CalendarWeekRule.FirstFullWeek, (DayOfWeek)i);
            h = h * 31 + c.GetWeekOfYear(min, CalendarWeekRule.FirstFourDayWeek, (DayOfWeek)i);
        }
        return h + min.DayOfYear + max.DayOfYear + c.GetYear(d) * 10000
            + c.GetMonth(d) * 100 + c.GetDayOfMonth(d) + c.GetDayOfYear(d) + c.TwoDigitYearMax;
    }

    public static int TaiwanLimits(int x)
    {
        var c = new TaiwanLunisolarCalendar();
        var min = c.MinSupportedDateTime;
        var max = c.MaxSupportedDateTime;
        var d = (x & 1) == 0 ? min : max;
        var ids = c.Eras;
        int h = ids.Length + ids[0] * 7 + ids[ids.Length - 1] * 17 + c.GetEra(d) * 31;
        for (int i = 0; i < 7; i++)
        {
            h = h * 31 + c.GetWeekOfYear(min, CalendarWeekRule.FirstFullWeek, (DayOfWeek)i);
            h = h * 31 + c.GetWeekOfYear(min, CalendarWeekRule.FirstFourDayWeek, (DayOfWeek)i);
        }
        return h + min.DayOfYear + max.DayOfYear + c.GetYear(d) * 10000
            + c.GetMonth(d) * 100 + c.GetDayOfMonth(d) + c.GetDayOfYear(d) + c.TwoDigitYearMax;
    }

    public static int ChineseLunarYear(int x)
    {
        EastAsianLunisolarCalendar c = new ChineseLunisolarCalendar();
        int h = (int)c.AlgorithmType;
        for (int y = 1995 + (x & 3); y < 2028; ++y)
        {
            int n = c.GetMonthsInYear(y, 1);
            int leap = c.GetLeapMonth(y, 1);
            h = h * 31 + c.GetDaysInYear(y, 1) + leap + (c.IsLeapYear(y, 1) ? 1024 : 0);
            int m = leap != 0 ? leap : n;
            int d = c.GetDaysInMonth(y, m, 1);
            var t = c.ToDateTime(y, m, d, 23, 59, 59, 999, 1);
            h = h * 31 + t.Year + t.DayOfYear * 17 + c.GetDayOfYear(t) * 53
                + (c.IsLeapMonth(y, m, 1) ? 128 : 0) + (c.IsLeapDay(y, m, d, 1) ? 256 : 0);
        }
        return h;
    }

    public static int SexagenaryCycle(int x)
    {
        EastAsianLunisolarCalendar c = new ChineseLunisolarCalendar();
        int h = x;
        for (int y = 1983; y < 2044; ++y)
        {
            var d = c.ToDateTime(y, 1, 1, 0, 0, 0, 0);
            int first = c.GetSexagenaryYear(d);
            int last = c.GetSexagenaryYear(d.AddDays(-1));
            h = h * 31 + first * 100 + last + c.GetCelestialStem(first) * 41
                + c.GetTerrestrialBranch(last) * 91 + (int)c.GetDayOfWeek(d);
        }
        return h;
    }

    public static int Shift(int x)
    {
        EastAsianLunisolarCalendar c = new ChineseLunisolarCalendar();
        var d = new DateTime(2024, 1, 1, 7, 35, 41, 123, DateTimeKind.Utc).AddTicks(97);
        var a = c.AddMonths(d, (x & 1) == 0 ? 25 : -27);
        var b = c.AddYears(c.ToDateTime(2023, 13, 1 + (x & 15), 2, 3, 4, 5), 1);
        return a.Year * 100 + a.DayOfYear + (int)(a.Ticks % 10000) + (int)a.Kind
            + c.GetDayOfMonth(b) * 31 + c.GetMonth(b) + b.DayOfYear * 991;
    }

    public static int Windows(int x)
    {
        EastAsianLunisolarCalendar c = new ChineseLunisolarCalendar();
        int h = c.ToFourDigitYear(x & 63);
        c.TwoDigitYearMax = 2029;
        h += c.ToFourDigitYear(30) * 41;
        c = new KoreanLunisolarCalendar();
        try { h += c.ToFourDigitYear(10); }
        catch (ArgumentOutOfRangeException e) { h += e.ParamName == "year" ? 1 : 0; }
        c.TwoDigitYearMax = 2049;
        h += c.ToFourDigitYear(23);
        c = new TaiwanLunisolarCalendar();
        h += c.ToFourDigitYear(139);
        c = new JapaneseLunisolarCalendar();
        return h + c.ToFourDigitYear(31);
    }

    public static int Taiwan(int x)
    {
        var c = new TaiwanLunisolarCalendar();
        int y = 112 + (x & 3);
        var d = new DateTime(y, 2, 15, c);
        var copy = c.ToDateTime(c.GetYear(d), c.GetMonth(d), c.GetDayOfMonth(d), 0, 0, 0, 0, 1);
        return (copy == d ? 512 : 0) + d.Year * 1000 + d.DayOfYear + c.GetSexagenaryYear(d)
            + c.GetDaysInYear(y) * 31 + c.GetLeapMonth(y);
    }

    public static int Japan(int x)
    {
        var c = new JapaneseLunisolarCalendar();
        var first = new DateTime(1989, 1, 7).AddDays(x & 1);
        var second = new DateTime(2019, 4, 30).AddDays(x & 1);
        var current = c.ToDateTime(1, 1, 1, 0, 0, 0, 0, 5);
        var previous = c.ToDateTime(31, 1, 1, 0, 0, 0, 0, 4);
        return c.GetEra(first) + c.GetYear(first) * 131 + c.GetEra(second) * 31
            + c.GetYear(second) * 7 + c.GetSexagenaryYear(second) * 17
            + (current == previous ? 65536 : 0) + current.DayOfYear;
    }

    public static int KoreanHistory(int x)
    {
        var c = new KoreanLunisolarCalendar();
        int h = x;
        // Exercise each discontinuous year boundary measured on .NET 10.0.14.
        for (int index = 0; index < 7; index++)
        {
            int y = index == 0 ? 952 : index == 1 ? 953 : index == 2 ? 1001 : index == 3 ? 1101
                : index == 4 ? 1188 : index == 5 ? 1189 : 1301;
            var anchor = c.ToDateTime(y, 1, 1, 0, 0, 0, 0);
            var prior = anchor.AddDays(-1 - (x & 15));
            h = h * 31 + c.GetYear(prior) * 1000 + c.GetMonth(prior) * 100 + c.GetDayOfMonth(prior)
                + c.GetDayOfYear(prior) * 7 + c.GetDaysInYear(y - 1) + anchor.DayOfYear;
        }
        return h;
    }

    public static int UmAlQuraLimits(int x)
    {
        var c = new UmAlQuraCalendar();
        var min = c.MinSupportedDateTime;
        var max = c.MaxSupportedDateTime;
        var d = (x & 1) == 0 ? min : max;
        int h = (int)c.AlgorithmType + c.GetEra(d) * 7 + c.Eras[0] + c.TwoDigitYearMax;
        for (int i = 0; i < 7; i++)
            h = h * 31 + c.GetWeekOfYear(min, CalendarWeekRule.FirstFullWeek, (DayOfWeek)i);
        return h + c.GetYear(d) * 10000 + c.GetMonth(d) * 100 + c.GetDayOfMonth(d)
            + (int)c.GetDayOfWeek(d) + c.GetDayOfYear(d) + min.DayOfYear + max.DayOfYear;
    }

    public static int UmAlQuraYears(int x)
    {
        var c = new UmAlQuraCalendar();
        int h = x;
        for (int year = 1318; year <= 1500; ++year)
        {
            int n = c.GetMonthsInYear(year, 1);
            int d = c.GetDaysInMonth(year, n, 1);
            var t = c.ToDateTime(year, n, d, 0, 0, 0, 0, 1);
            h = h * 31 + t.DayOfYear + t.Year * 991 + c.GetDaysInYear(year, 1) * 3
                + (c.IsLeapYear(year, 1) ? 32 : 0) + (c.IsLeapMonth(year, n, 1) ? 64 : 0)
                + (c.IsLeapDay(year, n, d, 1) ? 128 : 0) + c.GetLeapMonth(year, 1);
        }
        return h;
    }

    public static int UmAlQuraShift(int x)
    {
        var c = new UmAlQuraCalendar();
        int y = 1440 + (x & 7);
        var t = new DateTime(y, 12, c.GetDaysInMonth(y, 12), 13, 4, 7, c).AddTicks(789);
        var prev = c.AddMonths(t, -23);
        var next = c.AddYears(t, 1);
        int h = c.ToFourDigitYear(50);
        c.TwoDigitYearMax = 1429;
        return h + c.ToFourDigitYear(30) + prev.DayOfYear * 37 + c.GetYear(next) * 7
            + (int)(next.Ticks % 10000) + c.GetDayOfMonth(prev);
    }

    public static int Invalid(int x)
    {
        var c = new ChineseLunisolarCalendar();
        int h = x;
        try { c.GetCelestialStem(61); }
        catch (ArgumentOutOfRangeException e) { h += e.ParamName == "sexagenaryYear" ? 1 : 0; }
        try { c.GetTerrestrialBranch(0); }
        catch (ArgumentOutOfRangeException e) { h += e.ParamName == "sexagenaryYear" ? 2 : 0; }
        try { c.GetDayOfWeek(c.MaxSupportedDateTime.AddTicks(1)); }
        catch (ArgumentOutOfRangeException e) { h += e.ParamName == "time" ? 4 : 0; }
        try { c.AddMonths(c.MinSupportedDateTime, -1); }
        catch (ArgumentOutOfRangeException e) { h += e.ParamName == "year" ? 8 : 0; }
        try { c.GetDaysInMonth(2024, 13); }
        catch (ArgumentOutOfRangeException e) { h += e.ParamName == "month" ? 16 : 0; }
        var u = new UmAlQuraCalendar();
        try { u.GetEra(u.MinSupportedDateTime.AddTicks(-1)); }
        catch (ArgumentOutOfRangeException e) { h += e.ParamName == "time" ? 32 : 0; }
        try { u.IsLeapDay(1445, 12, 31); }
        catch (ArgumentOutOfRangeException e) { h += e.ParamName == "day" ? 64 : 0; }
        return h;
    }

    public static int EarliestWeek(int x)
    {
        var c = new KoreanLunisolarCalendar();
        int h = x;
        for (int i = 0; i < 7; ++i)
        {
            try
            {
                h = h * 31 + c.GetWeekOfYear(c.MinSupportedDateTime.AddTicks(1),
                    CalendarWeekRule.FirstFullWeek, (DayOfWeek)i);
            }
            catch (ArgumentOutOfRangeException e)
            {
                h += e.ParamName == "time" ? 37 : 43;
            }
        }
        return h;
    }

    public static int PersianLimits(int x)
    {
        var c = new PersianCalendar();
        var min = c.MinSupportedDateTime;
        var max = c.MaxSupportedDateTime;
        var t = (x & 1) == 0 ? min : max;
        int h = c.GetYear(t) * 10000 + c.GetMonth(t) * 100 + c.GetDayOfMonth(t)
            + c.GetDayOfYear(t) + (int)c.GetDayOfWeek(t) + c.GetEra(t) * 31 + c.Eras[0];
        for (int i = 0; i < 7; i++)
            h = h * 31 + c.GetWeekOfYear(min, CalendarWeekRule.FirstFullWeek, (DayOfWeek)i);
        return h + c.GetDaysInMonth(9378, 10, PersianCalendar.PersianEra)
            + c.GetDaysInYear(9378) * 17 + c.GetMonthsInYear(9378) * 23 + (int)c.AlgorithmType;
    }

    public static int PersianYears(int x)
    {
        var c = new PersianCalendar();
        int h = x;
        for (int year = 1 + (x & 31); year < 9378; year += 61)
        {
            int months = c.GetMonthsInYear(year, 1);
            int days = c.GetDaysInMonth(year, months, 1);
            var end = c.ToDateTime(year, months, days, 7, 30, 0, 0, 1);
            h = h * 31 + c.GetDaysInYear(year, 1) + end.Month * 101 + end.Day + end.Year
                + (c.IsLeapYear(year, 1) ? 32 : 0) + (c.IsLeapMonth(year, months, 1) ? 64 : 0)
                + (c.IsLeapDay(year, months, days, 1) ? 128 : 0) + c.GetLeapMonth(year, 1);
        }
        return h;
    }

    public static int PersianShift(int x)
    {
        var c = new PersianCalendar();
        var d = new DateTime(1403, 12, 30, c).AddTicks(153);
        var a = c.AddMonths(d, (x & 1) == 0 ? -23 : 7);
        var b = c.AddYears(d, 1);
        int h = c.TwoDigitYearMax + c.ToFourDigitYear(29);
        c.TwoDigitYearMax = 1450;
        return h + c.ToFourDigitYear(51) + a.DayOfYear * 31 + b.Year + c.GetDayOfMonth(b)
            + (int)(a.Ticks % 10000) + c.GetMonth(a) * 991;
    }

    public static int PersianInvalid(int x)
    {
        var c = new PersianCalendar();
        int h = x;
        try { c.GetDaysInMonth(9378, 11); }
        catch (ArgumentOutOfRangeException e) { h += e.ParamName == "month" ? 1 : 0; }
        try { c.ToDateTime(9378, 10, 14, 0, 0, 0, 0); }
        catch (ArgumentOutOfRangeException e) { h += e.ParamName == "day" ? 2 : 0; }
        try { c.AddMonths(c.MinSupportedDateTime, -1); }
        catch (ArgumentOutOfRangeException e) { h += e.ParamName == "year" ? 4 : 0; }
        try { c.GetEra(c.MinSupportedDateTime.AddDays(-1)); }
        catch (ArgumentOutOfRangeException e) { h += e.ParamName == "time" ? 8 : 0; }
        return h;
    }
}
