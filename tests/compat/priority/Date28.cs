using System;
using System.Globalization;
using Microsoft.VisualBasic;

public static class Date28Cases
{
    public static int OffsetParts(int x)
    {
        var offset = TimeSpan.FromMinutes(x < 0 ? -210 : 345);
        var value = new DateTimeOffset(2024, 2, 29, x < 0 ? 23 : 0, 9, 42, 123, 456, offset).AddTicks(x % 10);
        value.Deconstruct(out DateOnly date, out TimeOnly time, out TimeSpan delta);
        var rebuilt = new DateTimeOffset(date, time, delta);
        if (!value.EqualsExact(rebuilt)) return -1;
        return (int)time.Ticks ^ date.DayNumber ^ (int)delta.TotalMinutes;
    }

    public static int AcrossMidnight(int x)
    {
        var value = DateTimeOffset.UnixEpoch.ToOffset(TimeSpan.FromHours(x < 0 ? -14 : 14));
        var (date, time, zone) = value;
        return date.DayOfYear * 10000 + time.Hour * 100 + (int)zone.TotalHours;
    }

    public static int Bounds(int x)
    {
        var a = x < 0 ? DateTimeOffset.MinValue : DateTimeOffset.MaxValue;
        DateOnly d = new DateOnly(2000, 1, 1);
        TimeOnly t = new TimeOnly(1, 2, 3);
        TimeSpan s = TimeSpan.FromHours(2);
        a.Deconstruct(out d, out t, out s);
        if (s != TimeSpan.Zero) return -1;
        return d.Year ^ (int)t.Ticks;
    }

    public static int ReadonlyEpoch(int x)
    {
        DateTimeOffset.UnixEpoch.Deconstruct(out var d, out var t, out var s);
        return d.Year ^ (int)t.Ticks ^ (int)s.Ticks ^ x;
    }

    public static int BasicClock(int x)
    {
        var s = x < 0 ? "  12:15:30.125 AM " : "11:59:01 pm";
        var a = DateAndTime.TimeValue(s);
        return a.Hour * 10000000 + a.Minute * 100000 + a.Second * 1000 + a.Millisecond;
    }

    public static int BasicDate(int x)
    {
        var s = x < 0 ? " 02/29/2024 01:45 PM " : "01/01/2000 12:05 AM";
        var d = DateAndTime.DateValue(s);
        var t = DateAndTime.TimeValue(s);
        return d.Year * 10000 + d.DayOfYear * 100 + t.Hour;
    }

    public static int BasicRejected(int x)
    {
        try { return DateAndTime.TimeValue(x < 0 ? "13:00 PM" : "12:60 AM").Hour; }
        catch (InvalidCastException) { return x; }
    }

    public static int BasicMeridiem(int x)
    {
        var input = x == 0 ? "00:45 PM" : x == -1 ? "8:03PM" : x == 1 ? "12 PM" :
            x < 0 ? "23:00 AM" : "1:01 AM";
        try
        {
            var value = DateAndTime.TimeValue(input);
            return value.Hour * 100 + value.Minute;
        }
        catch (InvalidCastException) { return -1; }
    }
}
