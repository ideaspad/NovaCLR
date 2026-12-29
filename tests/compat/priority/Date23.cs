#nullable disable
using System;
using System.Globalization;
using Microsoft.VisualBasic;

public static class Date23Cases
{
    public static int IsoDate(int x)
    {
        var date = new DateTime(2021, 1, 1, 19, 25, 1, DateTimeKind.Utc).AddDays(x % 9);
        int year = ISOWeek.GetYear(date);
        int week = ISOWeek.GetWeekOfYear(date);
        var actual = ISOWeek.ToDateTime(year, week, date.DayOfWeek);
        if (actual != date.Date || actual.Kind != DateTimeKind.Unspecified) return -1;
        return year * 100 + week;
    }

    public static int IsoDay(int x)
    {
        var date = new DateOnly(2019, 12, 30).AddDays(x % 12);
        int year = ISOWeek.GetYear(date);
        int week = ISOWeek.GetWeekOfYear(date);
        if (ISOWeek.ToDateOnly(year, week, date.DayOfWeek) != date) return -1;
        return year * 100 + week;
    }

    public static int Boundaries(int x)
    {
        int year = x < 0 ? 1 : x == 0 ? 2000 : x == 1 ? 2020 : 9998;
        var first = ISOWeek.GetYearStart(year);
        var last = ISOWeek.GetYearEnd(year);
        if (first.DayOfWeek != DayOfWeek.Monday || last.DayOfWeek != DayOfWeek.Sunday)
            return -1;
        if (last.AddDays(1) != ISOWeek.GetYearStart(year + 1)) return -2;
        return (last - first).Days + first.DayOfYear * 1000;
    }

    public static int LastWeek(int x)
    {
        int year = x < 0 ? 2020 : 2021;
        var sunday = ISOWeek.ToDateOnly(year, 53, (DayOfWeek)7);
        if (sunday != ISOWeek.ToDateOnly(year, 53, DayOfWeek.Sunday)) return -1;
        return sunday.DayNumber ^ ISOWeek.GetYear(DateTime.MaxValue) ^ ISOWeek.GetYear(DateOnly.MinValue);
    }

    public static int RejectWeek(int x)
    {
        try
        {
            if (x < 0) return ISOWeek.GetYearEnd(9999).Day;
            if (x == 0) return ISOWeek.ToDateOnly(0, 0, (DayOfWeek)8).Day;
            if (x == 1) return ISOWeek.ToDateTime(2000, 54, DayOfWeek.Monday).Day;
            return ISOWeek.ToDateOnly(2020, 52, (DayOfWeek)8).Day;
        }
        catch (ArgumentOutOfRangeException e)
        {
            return e.ParamName == "year" ? 11 : e.ParamName == "week" ? 12 :
                e.ParamName == "dayOfWeek" ? 13 : e.ParamName == "value" ? 14 : -1;
        }
    }

    public static int VbParts(int x)
    {
        var date = new DateTime(2000, 2, 29, 23, 58, 12).AddMinutes(x % 130);
        return DateAndTime.Year(date) ^ DateAndTime.Month(date) * 100 ^
            DateAndTime.Day(date) * 1000 ^ DateAndTime.Hour(date) * 10000 ^
            DateAndTime.Minute(date) * 100000 ^ DateAndTime.Second(date);
    }

    public static int VbNames(int x)
    {
        int weekday = DateAndTime.Weekday(new DateTime(2000, 2, 29), FirstDayOfWeek.Monday);
        var name = DateAndTime.WeekdayName(weekday, x < 0, FirstDayOfWeek.Monday);
        var month = DateAndTime.MonthName(6 + x % 5, x > 0);
        return weekday + name.Length * 100 + month.Length * 1000 + name[0] + month[1];
    }

    public static int VbSerial(int x)
    {
        var date = DateAndTime.DateSerial(x < 0 ? 50 : 49, x == 0 ? 13 : 0, 31 + x % 5);
        var time = DateAndTime.TimeSerial(x < 0 ? -1 : 25, 61, x % 30);
        return date.Year * 10000 + date.Month * 100 + date.Day + time.Day * 1000 + time.Hour + time.Second;
    }

    public static int VbInvalid(int x)
    {
        try
        {
            if (x == 0) return DateAndTime.MonthName(13).Length;
            if (x == 1) return DateAndTime.WeekdayName(0).Length;
            if (x == int.MinValue) return DateAndTime.TimeSerial(596524, -48, -48).Hour;
            if (x < 0) return DateAndTime.TimeSerial(-25, 0, 0).Hour;
            return DateAndTime.TimeSerial(x, 0, 0).Day;
        }
        catch (ArgumentOutOfRangeException) { return 11; }
        catch (ArgumentException) { return 12; }
        catch (OverflowException) { return 13; }
    }
}
