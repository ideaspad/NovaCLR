#nullable disable
using System;
using System.Runtime.CompilerServices;

public static class DateTime18Cases
{
    public static int Parts(int x)
    {
        int year = x < 0 ? 2000 : x == 0 ? 1 : 9999;
        var value = new DateTime(year, 12, 31, 23, 59, 58, 456, 789, DateTimeKind.Utc);
        if (value.Year != year || value.Month != 12 || value.Day != 31 || value.Kind != DateTimeKind.Utc) return -1;
        if (value.Hour != 23 || value.Minute != 59 || value.Second != 58) return -2;
        if (value.Millisecond != 456 || value.Microsecond != 789 || value.Nanosecond != 0) return -3;
        if (value.Date.Kind != value.Kind || value.Date.Ticks + value.TimeOfDay.Ticks != value.Ticks) return -4;
        return value.DayOfYear * 100 + (int)value.DayOfWeek;
    }

    public static int Box(int x)
    {
        long ticks = 630822816000000000L + x;
        var value = new DateTime(ticks, DateTimeKind.Local);
        object first = value;
        object second = new DateTimeConstantAttribute(ticks).Value;
        var copy = (DateTime)second;
        if (!object.Equals(first, second) || object.ReferenceEquals(first, second)) return -1;
        if (copy.Kind != DateTimeKind.Unspecified || ((DateTime)first).Kind != DateTimeKind.Local) return -2;
        return (int)(copy.Ticks ^ ((DateTime)first).TimeOfDay.Ticks);
    }

    public static int WrongBox(int x)
    {
        object value = x == 0 ? null : (object)x;
        try { return ((DateTime)value).Day; }
        catch (InvalidCastException) { return 17; }
        catch (NullReferenceException) { return 19; }
    }

    public static int Compare(int x)
    {
        DateTime original = new DateTime(4294967296L);
        var specified = DateTime.SpecifyKind(original, DateTimeKind.Local);
        var other = original.AddTicks(x);
        if (original != specified || !DateTime.Equals(original, specified) ||
            !original.Equals(specified) || original.GetHashCode() != specified.GetHashCode()) return -1;
        int cmp = DateTime.Compare(original, other);
        if (cmp != specified.CompareTo(other)) return -2;
        return (other > original ? 1 : 0) | (other < original ? 2 : 0) |
               (other == specified ? 4 : 0) | (other >= specified ? 8 : 0) |
               (other <= specified ? 16 : 0);
    }

    public static int Boundaries(int x)
    {
        var first = DateTime.MinValue;
        var last = DateTime.MaxValue;
        var epoch = DateTime.UnixEpoch;
        if (first.Ticks != 0 || last.Ticks != 3155378975999999999L || last.Nanosecond != 900) return -1;
        if (epoch.Kind != DateTimeKind.Utc || epoch != new DateTime(1970, 1, 1)) return -2;
        var t = TimeSpan.FromTicks(x);
        var before = epoch.Subtract(t);
        if (before != epoch - t || before.Add(t) != epoch || before + t != epoch) return -3;
        return (int)(epoch - before).Ticks ^ (int)epoch.Subtract(first).Ticks;
    }

    public static int Months(int x)
    {
        var leap = new DateTime(2000, 2, 29, 12, 5, 6, DateTimeKind.Utc);
        var shifted = leap.AddYears(x < 0 ? -100 : 400);
        if (shifted.Kind != DateTimeKind.Utc || shifted.Hour != leap.Hour) return -1;
        var january = new DateTime(2024, 1, 31);
        var target = january.AddMonths(x < 0 ? -2 : 1);
        return shifted.Day * 100 + target.Day;
    }

    public static int Invalid(int x)
    {
        int count = 0;
        try { _ = new DateTime(1900, 2, 29); }
        catch (ArgumentOutOfRangeException) { ++count; }
        try { _ = new DateTime(-1L); }
        catch (ArgumentOutOfRangeException) { ++count; }
        try { _ = new DateTime(1L, (DateTimeKind)3); }
        catch (ArgumentException) { ++count; }
        try { _ = DateTime.MaxValue.AddTicks(1); }
        catch (ArgumentOutOfRangeException) { ++count; }
        try { _ = DateTime.MinValue.AddMonths(-1); }
        catch (ArgumentOutOfRangeException) { ++count; }
        return x ^ count;
    }

    public static int Constructors(int x)
    {
        DateTime empty = default;
        var exact = new DateTime(2000, 2, 29, 23, 59, 59);
        var milli = new DateTime(2000, 2, 29, 23, 59, 59, 456);
        var local = new DateTime(2000, 2, 29, 23, 59, 59, 456, DateTimeKind.Local);
        var micro = new DateTime(2000, 2, 29, 23, 59, 59, 456, 123);
        if (empty != DateTime.MinValue || empty.Kind != DateTimeKind.Unspecified) return -1;
        if (milli.Ticks - exact.Ticks != 4560000 || milli != local || local.Kind != DateTimeKind.Local) return -2;
        if (micro.Ticks - milli.Ticks != 1230 || micro.Kind != DateTimeKind.Unspecified) return -3;
        return (int)micro.AddTicks(x).Ticks;
    }

    public static int InvalidTime(int x)
    {
        int count = 0;
        try { _ = new DateTime(2000, 2, 29, 24, 0, 0); }
        catch (ArgumentOutOfRangeException) { ++count; }
        try { _ = new DateTime(2000, 2, 29, 23, 59, 59, -1); }
        catch (ArgumentOutOfRangeException) { ++count; }
        try { _ = new DateTime(2000, 2, 29, 23, 59, 59, 999, 1000); }
        catch (ArgumentOutOfRangeException) { ++count; }
        try { _ = DateTime.SpecifyKind(default, (DateTimeKind)(-1)); }
        catch (ArgumentException) { ++count; }
        try { _ = DateTime.MaxValue - TimeSpan.FromTicks(long.MinValue); }
        catch (ArgumentOutOfRangeException) { ++count; }
        return x ^ count;
    }
}
