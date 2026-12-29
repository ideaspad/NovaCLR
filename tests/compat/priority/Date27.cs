using System;
using Microsoft.VisualBasic;

public static class Date27Cases
{
    public static int Years(int x)
    {
        var t = new DateTime(2020, 2, 29, 21, 3, 5, DateTimeKind.Utc);
        double n = x < 0 ? -1.9 : 1.9;
        var year = DateAndTime.DateAdd(DateInterval.Year, n, t);
        var quarter = DateAndTime.DateAdd(DateInterval.Quarter, n, t);
        var month = DateAndTime.DateAdd(DateInterval.Month, n, t);
        return year.Day + quarter.Day * 100 + month.Month * 10000 +
               (int)year.Kind * 1000000 + (int)quarter.Kind * 10000000 + (int)month.Kind;
    }

    public static int Elapsed(int x)
    {
        var t = new DateTime(2021, 1, 31, 23, 55, 55);
        var other = t.AddHours(x < 0 ? -26.5 : 26.5).AddSeconds(9);
        long ticks = DateAndTime.DateDiff(DateInterval.Day, t, other) * 100000000;
        ticks += DateAndTime.DateDiff(DateInterval.Hour, t, other) * 1000000;
        ticks += DateAndTime.DateDiff(DateInterval.Minute, t, other);
        ticks += DateAndTime.DateDiff(DateInterval.Second, t, other);
        return (int)ticks;
    }

    public static int Calendar(int x)
    {
        var a = new DateTime(2019, 12, 31, 23, 59, 55);
        var b = x < 0 ? a.AddDays(-400) : a.AddMinutes(1);
        return (int)(DateAndTime.DateDiff(DateInterval.Year, a, b) * 10000 +
                     DateAndTime.DateDiff(DateInterval.Quarter, a, b) * 100 +
                     DateAndTime.DateDiff(DateInterval.Month, a, b));
    }

    public static int Weeks(int x)
    {
        var a = new DateTime(2020, 2, 29, 8, 0, 0);
        var b = a.AddDays(x < 0 ? -8 : 8).AddHours(x % 3);
        return (int)(DateAndTime.DateDiff(DateInterval.WeekOfYear, a, b, FirstDayOfWeek.Monday) * 100 +
                     DateAndTime.DateDiff(DateInterval.Weekday, a, b));
    }

    public static int WeekPart(int x)
    {
        var t = new DateTime(2021, 1, 1).AddDays(x % 11);
        return DateAndTime.DatePart(DateInterval.WeekOfYear, t, FirstDayOfWeek.Monday,
                                    FirstWeekOfYear.FirstFourDays) * 10000 +
               DateAndTime.DatePart(DateInterval.WeekOfYear, t, FirstDayOfWeek.Sunday,
                                    FirstWeekOfYear.FirstFullWeek) * 100 +
               DateAndTime.DatePart(DateInterval.Weekday, t, FirstDayOfWeek.Monday);
    }

    public static int FromString(int x)
    {
        var s = x < 0 ? "2020-02-29 23:38:11.1234" : "2024-06-21 01:23:45";
        var a = DateAndTime.DateValue(s);
        var b = DateAndTime.TimeValue(s);
        if (a.TimeOfDay.Ticks != 0 || b.Year != 1) return -1;
        return a.DayOfYear ^ (int)b.Ticks ^ (int)DateAndTime.TimeValue("17:15:11").Ticks;
    }

    public static int BadString(int x)
    {
        try
        {
            if (x < 0) return DateAndTime.DateValue("2001-02-29").Day;
            return DateAndTime.TimeValue("31:12:00").Second;
        }
        catch (InvalidCastException) { return x; }
    }

    public static int Boxed(int x)
    {
        var a = new DateTime(2024, 2, 29, 12, 0, 0);
        var b = DateAndTime.DateAdd("WW", x < 0 ? -1.5 : 1.5, a);
        int diff = (int)DateAndTime.DateDiff("h", a, b);
        return DateAndTime.DatePart("y", b) * 1000 + diff;
    }

    public static int BoxedParts(int x)
    {
        var a = new DateTime(2021, 1, 2, 15, 59, 23).AddMonths(x % 12);
        return DateAndTime.DatePart("q", a) * 1000000 + DateAndTime.DatePart("h", a) * 10000 +
               DateAndTime.DatePart("n", a) * 100 + DateAndTime.DatePart("s", a);
    }
}
