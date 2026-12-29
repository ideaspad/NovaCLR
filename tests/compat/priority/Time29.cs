using System;
using System.Globalization;

public static class Time29Cases
{
    public static int Leap(int x)
    {
        Calendar c = new GregorianCalendar();
        int year = (x & 1) == 0 ? 2000 : 1900;
        int last = c.GetDaysInMonth(year, 2);
        return last + 10 * c.GetDaysInMonth(year, 2, 1) + c.GetDaysInYear(year)
            + c.GetDaysInYear(year, 0) + c.GetMonthsInYear(year) + c.GetMonthsInYear(year, 1)
            + c.GetLeapMonth(year) + c.GetLeapMonth(year, 1)
            + (c.IsLeapDay(year, 2, last) ? 1024 : 0)
            + (c.IsLeapDay(year, 2, last, 0) ? 2048 : 0)
            + (c.IsLeapMonth(year, 2) ? 4096 : 0)
            + (c.IsLeapMonth(year, 2, 1) ? 8192 : 0)
            + (c.IsLeapYear(year) ? 16384 : 0) + (c.IsLeapYear(year, 1) ? 32768 : 0);
    }

    public static int Parts(int x)
    {
        Calendar c = new GregorianCalendar(GregorianCalendarTypes.USEnglish);
        var t = c.ToDateTime(2024, 2, 28 + (x & 1), 23, 56, 12, 789, 1);
        return c.GetYear(t) + c.GetMonth(t) * 7 + c.GetDayOfMonth(t) * 17 + c.GetDayOfYear(t)
            + (int)c.GetDayOfWeek(t) + c.GetEra(t) + c.GetHour(t) * 133
            + c.GetMinute(t) * 5 + c.GetSecond(t) * 11 + (int)c.GetMilliseconds(t)
            + c.GetWeekOfYear(t, CalendarWeekRule.FirstFourDayWeek, DayOfWeek.Monday);
    }

    public static int Add(int x)
    {
        Calendar c = new GregorianCalendar();
        var t = c.ToDateTime(2024, 2, 29, 23, 59, 59, 999);
        int n = (x & 1) == 0 ? -1 : 1;
        t = c.AddYears(t, n);
        t = c.AddMonths(t, -n);
        t = c.AddWeeks(t, n);
        t = c.AddDays(t, n);
        t = c.AddHours(t, n);
        t = c.AddMinutes(t, n);
        t = c.AddSeconds(t, n);
        t = c.AddMilliseconds(t, n * 1.5);
        return (int)(t.Ticks >> 7) ^ (int)t.Ticks;
    }

    public static int Range(int x)
    {
        var c = new GregorianCalendar();
        c.CalendarType = GregorianCalendarTypes.Arabic;
        c.TwoDigitYearMax = 2049 + (x & 1);
        var r = Calendar.ReadOnly(c);
        return (int)c.CalendarType + (int)c.AlgorithmType + (r.IsReadOnly ? 300 : 0)
            + c.MinSupportedDateTime.Year + c.MaxSupportedDateTime.Year
            + c.TwoDigitYearMax + r.ToFourDigitYear(50);
    }

    public static int Constructors(int x)
    {
        Calendar c = new GregorianCalendar();
        int day = 28 + (x & 1);
        return new DateOnly(2024, 2, day, c).DayNumber
            + new DateTime(2024, 2, day, c).DayOfYear
            + new DateTime(2024, 2, day, 5, 6, 7, c).Minute
            + new DateTime(2024, 2, day, 5, 6, 7, 8, c).Millisecond
            + new DateTime(2024, 2, day, 5, 6, 7, 8, 9, c).Microsecond
            + (int)new DateTime(2024, 2, day, 5, 6, 7, 8, c, DateTimeKind.Utc).Kind
            + (int)new DateTime(2024, 2, day, 5, 6, 7, 8, 9, c, DateTimeKind.Local).Kind
            + new DateTimeOffset(2024, 2, day, 5, 6, 7, 8, c, TimeSpan.FromHours(-3)).UtcDateTime.Hour
            + new DateTimeOffset(2024, 2, day, 5, 6, 7, 8, 9, c, TimeSpan.FromHours(8)).UtcDateTime.Day;
    }

    public static int WeekBoundaries(int x)
    {
        Calendar c = new GregorianCalendar();
        int total = 0;
        for (int i = 0; i < 7; i++)
        {
            total = total * 31 + c.GetWeekOfYear(DateTime.MinValue, CalendarWeekRule.FirstFullWeek, (DayOfWeek)i);
            total = total * 31 + c.GetWeekOfYear(DateTime.MinValue, CalendarWeekRule.FirstFourDayWeek, (DayOfWeek)i);
            total = total * 31 + c.GetWeekOfYear(new DateTime(2021, 1, 1 + (x & 1)),
                CalendarWeekRule.FirstDay, (DayOfWeek)i);
        }
        return total;
    }

    public static int Invalid(int x)
    {
        Calendar c = new GregorianCalendar();
        int result = 0;
        try { result += c.GetDaysInYear(2024, 2); }
        catch (ArgumentOutOfRangeException ex) { result += ex.ParamName == "era" ? 4 : 1; }
        try { result += new DateTime(2024, 2, 29, null!).Year; }
        catch (ArgumentNullException ex) { result += ex.ParamName == "calendar" ? 8 : 2; }
        try { Calendar.ReadOnly(c).TwoDigitYearMax = 2111; }
        catch (InvalidOperationException) { result += 16; }
        return result ^ x;
    }
}
