using System;
using System.Globalization;

public static class CalendarGapCases
{
    public static int GregorianParts(int x)
    {
        var calendar = new GregorianCalendar();
        var time = new DateTime(2000, 2, 29, 13, 57, 43, DateTimeKind.Utc).AddDays(x % 367);
        int era = calendar.GetEra(time);
        int year = calendar.GetYear(time);
        int month = calendar.GetMonth(time);
        int day = calendar.GetDayOfMonth(time);
        var copy = calendar.ToDateTime(year, month, day, 13, 57, 43, 0, era);
        return year * 10000 + month * 100 + day + calendar.GetDayOfYear(time) * 397
            + (int)calendar.GetDayOfWeek(time) * 17 + (copy == time ? 1 : 0);
    }

    public static int GregorianCentury(int x)
    {
        var calendar = new GregorianCalendar();
        int year = 1900 + (x & 3) * 100;
        int era = x < 0 ? 1 : 0;
        int day = calendar.GetDaysInMonth(year, 2, era);
        return calendar.GetDaysInYear(year, era) * 10000 + calendar.GetMonthsInYear(year, era) * 100
            + day + calendar.GetLeapMonth(year, era) * 41
            + (calendar.IsLeapDay(year, 2, day, era) ? 67 : 0)
            + (calendar.IsLeapYear(year, era) ? 131 : 0)
            + (calendar.IsLeapMonth(year, 2, era) ? 257 : 0);
    }

    public static int GregorianShift(int x)
    {
        var calendar = new GregorianCalendar();
        var time = new DateTime(2000, 2, 29, 13, 57, 43, DateTimeKind.Utc);
        var first = calendar.AddYears(time, x % 5);
        var second = calendar.AddMonths(first, x % 13);
        return first.DayOfYear * 10000 + second.DayOfYear * 10
            + (int)first.Kind * 3 + (int)second.Kind;
    }

    public static int GregorianLimits(int x)
    {
        var calendar = new GregorianCalendar();
        var eras = calendar.Eras;
        eras[0] = x;
        calendar.TwoDigitYearMax = 1999 + (x & 3);
        return calendar.MinSupportedDateTime.Year + calendar.MaxSupportedDateTime.Year * 31
            + calendar.Eras[0] * 997 + (int)calendar.AlgorithmType * 331
            + calendar.TwoDigitYearMax * 61 + calendar.ToFourDigitYear(x & 63);
    }

    public static int GregorianInvalidEra(int x)
    {
        var calendar = new GregorianCalendar();
        int year = 2000 + (x & 15);
        try
        {
            return calendar.GetDaysInYear(year, x < 0 ? -1 : 2);
        }
        catch (ArgumentOutOfRangeException e)
        {
            return e.ParamName == "era" ? calendar.GetDaysInYear(year, 1) + 4096 : -1;
        }
    }
}
