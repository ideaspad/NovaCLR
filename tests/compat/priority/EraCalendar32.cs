using System;
using System.Globalization;

public static class EraCalendar32Cases
{
    public static int HebrewRange(int x)
    {
        Calendar c = new HebrewCalendar();
        var min = c.MinSupportedDateTime;
        var max = c.MaxSupportedDateTime;
        var d = (x & 1) == 0 ? min : max;
        return c.GetYear(d) * 10000 + c.GetMonth(d) * 100 + c.GetDayOfMonth(d)
            + c.GetDayOfYear(d) * 7 + (int)c.GetDayOfWeek(d) + c.GetEra(d) + c.Eras[0]
            + (int)c.AlgorithmType * 123 + (int)(max.Ticks % 10000)
            + min.DayOfYear * 11 + max.DayOfYear * 29;
    }

    public static int HebrewYearLengths(int x)
    {
        var c = new HebrewCalendar();
        int h = x;
        for (int y = 5343; y <= 5999; y++)
        {
            int months = c.GetMonthsInYear(y, 1);
            h = h * 31 + c.GetDaysInYear(y, 0) + months * 17 + c.GetLeapMonth(y, 1) * 41
                + (c.IsLeapYear(y, 1) ? 4096 : 0);
        }
        return h;
    }

    public static int HebrewCycle(int x)
    {
        var c = new HebrewCalendar();
        int h = 0;
        int start = 5770 + (x & 7);
        for (int y = start; y < start + 19; y++)
        {
            int months = c.GetMonthsInYear(y);
            for (int m = 1; m <= months; m++)
            {
                int d = c.GetDaysInMonth(y, m, 1);
                var t = c.ToDateTime(y, m, d, 12, 5, 6, 7, 1);
                h = h * 31 + t.Year * 1000 + t.DayOfYear + c.GetDayOfYear(t) * 7
                    + (c.IsLeapMonth(y, m, 1) ? 32 : 0) + (c.IsLeapDay(y, m, d, 1) ? 256 : 0)
                    + (c.IsLeapDay(y, m, 1) ? 512 : 0);
            }
        }
        return h;
    }

    public static int HebrewConstruct(int x)
    {
        var c = new HebrewCalendar();
        int m = 5 + (x & 3);
        int d = c.GetDaysInMonth(5784, m);
        var t = new DateTime(5784, m, d, 11, 20, 37, 123, c);
        var basic = new DateTime(5784, m, d, c);
        return (int)c.GetMilliseconds(t) + c.GetMonth(t) * 100 + c.GetYear(t) * 31
            + c.GetDayOfMonth(t) + basic.Month * 13 + basic.DayOfYear * 17 + t.Year;
    }

    public static int HebrewMovement(int x)
    {
        Calendar c = new HebrewCalendar();
        int h = x;
        for (int m = 1; m <= 13; ++m)
        {
            var t = c.ToDateTime(5784, m, c.GetDaysInMonth(5784, m), 23, 59, 59, 999).AddTicks(57);
            var a = c.AddYears(t, 1);
            var b = c.AddYears(t, -1);
            DateTime next;
            try { next = c.AddMonths(t, (x & 1) == 0 ? 23 : -37); }
            catch (ArgumentOutOfRangeException e)
            {
                h = h * 31 + (e.ParamName == "months" ? m : 0);
                continue;
            }
            h = h * 31 + c.GetMonth(a) * 100 + c.GetDayOfMonth(a) + c.GetDayOfMonth(b)
                + next.DayOfYear + next.Year + (int)(next.Ticks % 10000) + (int)next.Kind;
        }
        return h;
    }

    public static int EraFields(int x)
    {
        var h = new HebrewCalendar();
        var j = new JulianCalendar();
        var a = new HijriCalendar();
        return h.GetDaysInYear(5783 + (x & 1), HebrewCalendar.HebrewEra)
            + j.GetDaysInMonth(1900, 2, JulianCalendar.JulianEra) * 17
            + a.GetDaysInYear(1445, HijriCalendar.HijriEra);
    }

    public static int HebrewWeek(int x)
    {
        var c = new HebrewCalendar();
        int h = x;
        for (int y = 5775; y <= 5794; y++)
        {
            var d = c.ToDateTime(y, 1, 1 + (x & 3), 0, 0, 0, 0);
            for (int rule = 0; rule < 3; rule++)
                h = h * 31 + c.GetWeekOfYear(d, (CalendarWeekRule)rule, (DayOfWeek)(y % 7));
        }
        return h;
    }

    public static int HebrewWindow(int x)
    {
        var c = new HebrewCalendar();
        int n = x & 63;
        int h = c.TwoDigitYearMax + c.ToFourDigitYear(n) * 31;
        c.TwoDigitYearMax = 5900;
        h += c.ToFourDigitYear(n) + c.ToFourDigitYear(5343) * 7;
        c.TwoDigitYearMax = 99;
        return h + c.ToFourDigitYear(n);
    }

    public static int HebrewInvalid(int x)
    {
        Calendar c = new HebrewCalendar();
        int h = x;
        try { c.ToDateTime(5343, 4, 6, 0, 0, 0, 0); }
        catch (ArgumentOutOfRangeException e) { h += e.ParamName == "time" ? 1 : 0; }
        try { c.AddMonths(c.MaxSupportedDateTime, 1); }
        catch (ArgumentOutOfRangeException e) { h += e.ParamName == "months" ? 2 : 0; }
        try { c.AddYears(c.MinSupportedDateTime, -1); }
        catch (ArgumentOutOfRangeException e) { h += e.ParamName == "years" ? 4 : 0; }
        try { c.GetDaysInMonth(5783, 13); }
        catch (ArgumentOutOfRangeException e) { h += e.ParamName == "month" ? 8 : 0; }
        try { c.TwoDigitYearMax = 5342; }
        catch (ArgumentOutOfRangeException e) { h += e.ParamName == "value" ? 16 : 0; }
        try { c.AddDays(c.MaxSupportedDateTime, 1); }
        catch (ArgumentException) { h += 32; }
        try { c.GetYear(c.MaxSupportedDateTime.AddTicks(1)); }
        catch (ArgumentOutOfRangeException e) { h += e.ParamName == "time" ? 64 : 0; }
        return h;
    }

    public static int JapaneseEras(int x)
    {
        var c = new JapaneseCalendar();
        var eras = c.Eras;
        int h = x;
        for (int i = 0; i < eras.Length; ++i)
        {
            int id = eras[i];
            var t = c.ToDateTime(1, 12, 31, 0, 0, 0, 0, id);
            h = h * 31 + id * 131 + t.Year * 1000 + c.GetYear(t) * 11 + c.GetEra(t);
        }
        eras[0] = 0;
        return h + c.Eras[0] + (int)c.AlgorithmType * 23;
    }

    public static int JapaneseBoundaries(int x)
    {
        // Scan both sides of every era transition reported by the .NET 10.0.14 reference.
        Calendar c = new JapaneseCalendar();
        int h = x;
        for (int i = 0; i < 4; i++)
        {
            var start = i == 0 ? new DateTime(1912, 7, 30) : i == 1 ? new DateTime(1926, 12, 25)
                : i == 2 ? new DateTime(1989, 1, 8) : new DateTime(2019, 5, 1);
            var prior = start.AddTicks(-1);
            h = h * 31 + c.GetEra(prior) * 10000 + c.GetYear(prior) * 100 + c.GetEra(start)
                + c.GetYear(start) + c.GetDayOfYear(start) * 991;
        }
        return h;
    }

    public static int JapaneseFields(int x)
    {
        var c = new JapaneseCalendar();
        int h = x;
        for (int id = 0; id <= 5; id++)
        {
            int y = 1 + (x & 3);
            int d = c.GetDaysInMonth(y, 2, id);
            h = h * 31 + c.GetDaysInYear(y, id) + c.GetMonthsInYear(y, id)
                + (c.IsLeapYear(y, id) ? 64 : 0) + (c.IsLeapDay(y, 2, d, id) ? 128 : 0)
                + (c.IsLeapMonth(y, 2, id) ? 256 : 0) + c.GetLeapMonth(y, id);
        }
        return h;
    }

    public static int JapaneseConvert(int x)
    {
        Calendar c = new JapaneseCalendar();
        int y = 1 + (x & 3);
        var t = new DateTime(y, 6, 1, c);
        var early = c.ToDateTime(1, 1, 1, 17, 15, 14, 13, 5);
        var late = c.ToDateTime(32, 2, 29, 17, 15, 14, 13, 4);
        var current = c.ToDateTime(y, 6, 1, 0, 0, 0, 0);
        return t.Year + (current == t ? 65536 : 0) + c.GetEra(early) * 17 + c.GetEra(late)
            + late.Year * 11 + early.Millisecond + c.GetMonth(t) + c.GetDayOfMonth(t);
    }

    public static int JapaneseRange(int x)
    {
        var c = new JapaneseCalendar();
        var min = c.MinSupportedDateTime;
        var max = c.MaxSupportedDateTime;
        var d = new DateTime(2019, 4, 30).AddDays(x & 1);
        var a = c.AddMonths(d, -2);
        var b = c.AddYears(d, 1);
        int h = c.GetYear(max) + c.GetEra(min) + c.GetDayOfMonth(min) + c.GetMonth(min) + min.Year
            + c.GetEra(a) * 7 + c.GetEra(b) * 101 + c.GetDayOfMonth(a) + c.GetDayOfYear(b)
            + c.GetWeekOfYear(d, CalendarWeekRule.FirstFourDayWeek, DayOfWeek.Monday);
        h += c.TwoDigitYearMax * 73;
        c.TwoDigitYearMax = 2100;
        return h + c.ToFourDigitYear(1 + (x & 31)) * 1000 + c.ToFourDigitYear(7981);
    }

    public static int JapaneseInvalid(int x)
    {
        var c = new JapaneseCalendar();
        int h = x;
        try { c.ToDateTime(1, 9, 7, 0, 0, 0, 0, 1); }
        catch (ArgumentOutOfRangeException e) { h += e.ParamName == "time" ? 1 : 0; }
        try { c.ToFourDigitYear(0); }
        catch (ArgumentOutOfRangeException e) { h += e.ParamName == "year" ? 2 : 0; }
        try { c.GetDaysInMonth(7982, 1, 5); }
        catch (ArgumentOutOfRangeException e) { h += e.ParamName == "year" ? 4 : 0; }
        try { c.TwoDigitYearMax = 7982; }
        catch (ArgumentOutOfRangeException e) { h += e.ParamName == "value" ? 8 : 0; }
        try { c.GetDaysInYear(1, 6); }
        catch (ArgumentOutOfRangeException e) { h += e.ParamName == "era" ? 16 : 0; }
        try { c.GetDayOfWeek(c.MinSupportedDateTime.AddTicks(-1)); }
        catch (ArgumentOutOfRangeException e) { h += e.ParamName == "time" ? 32 : 0; }
        return h;
    }
}
