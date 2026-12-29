using System;
using System.Globalization;

public static class Date25Cases
{
    public static int Parts(int x)
    {
        var zone = TimeSpan.FromMinutes(x < 0 ? -210 : 345);
        var value = new DateTimeOffset(2024, 2, 29, 1, 59, 58, 987, 654, zone).AddTicks(x % 10);
        if (value.Offset != zone || value.DateTime.Kind != DateTimeKind.Unspecified ||
            value.UtcDateTime.Kind != DateTimeKind.Utc || value.UtcTicks + zone.Ticks != value.Ticks) return -1;
        if (value.Date + value.TimeOfDay != value.DateTime || value.Date.Kind != DateTimeKind.Unspecified) return -2;
        return value.Year + value.Month * 31 + value.Day + value.DayOfYear * 1000 + (int)value.DayOfWeek +
            value.Hour * 60 + value.Minute + value.Second + value.TotalOffsetMinutes +
            value.Millisecond * 10000 + value.Microsecond + value.Nanosecond;
    }

    public static int Epoch(int x)
    {
        var value = DateTimeOffset.FromUnixTimeSeconds(x).AddTicks(-1);
        if (value.ToUnixTimeSeconds() != (long)x - 1 || value.ToUnixTimeMilliseconds() != (long)x * 1000 - 1) return -1;
        if (DateTimeOffset.FromUnixTimeMilliseconds(x).ToUnixTimeMilliseconds() != x) return -2;
        return (int)((value - DateTimeOffset.UnixEpoch).Ticks >> 20);
    }

    public static int Equality(int x)
    {
        var a = new DateTimeOffset(2020, 1, 31, 23, 42, 51, 988, TimeSpan.FromHours(-7));
        var b = a.ToOffset(TimeSpan.FromMinutes(x < 0 ? 840 : -840));
        if (!a.Equals(b) || a.EqualsExact(b) || !DateTimeOffset.Equals(a, b) || a != b) return -1;
        if (a.CompareTo(b) != 0 || a.GetHashCode() != b.GetHashCode() || a < b || a > b) return -2;
        if (!(a <= b && a >= b && a == b) || b.ToUniversalTime().UtcTicks != a.UtcTicks) return -3;
        return DateTimeOffset.Compare(a, b.AddTicks(x)) + b.Hour * 100;
    }

    public static int Calendar(int x)
    {
        var a = new DateTimeOffset(2024, 2, 29, 23, 59, 59, TimeSpan.FromHours(5));
        var b = a.AddYears(1).AddMonths(x % 12).AddDays(1.5).AddHours(-4).AddMinutes(5.25);
        var c = b.AddSeconds(1.25).AddMilliseconds(123.456).AddMicroseconds(-15.5);
        var delta = TimeSpan.FromTicks(x);
        if (c.Subtract(delta) + delta != c || c.Add(delta) - delta != c) return -1;
        return (int)c.Subtract(b).Ticks ^ b.Day ^ b.Month * 1000 ^ c.TotalOffsetMinutes;
    }

    public static int Build(int x)
    {
        var zone = TimeSpan.FromMinutes(x < 0 ? -90 : 90);
        var t = new DateTime(2020, 11, 30, 17, 0, 5).AddTicks(x);
        var a = new DateTimeOffset(t, zone);
        var b = new DateTimeOffset(t.Ticks, zone);
        var c = new DateTimeOffset(DateOnly.FromDateTime(t), TimeOnly.FromDateTime(t), zone);
        DateTimeOffset d = a.UtcDateTime;
        var e = new DateTimeOffset(a.UtcDateTime);
        if (!a.EqualsExact(b) || !a.EqualsExact(c) || d != e || a != d) return -1;
        return a.Hour * 100 + d.Hour;
    }

    public static int Bounds(int x)
    {
        if (DateTimeOffset.MinValue.UtcTicks != 0 || DateTimeOffset.MaxValue.UtcTicks != DateTime.MaxValue.Ticks)
            return -1;
        var value = x < 0 ? DateTimeOffset.MinValue : DateTimeOffset.MaxValue;
        return (int)(value.Ticks >> 32) ^ value.Year;
    }

    public static int Local(int x)
    {
        var v = DateTimeOffset.FromUnixTimeSeconds(1609459200L + x % 300);
        var local = v.ToLocalTime();
        if (local != v || local.LocalDateTime.Kind != DateTimeKind.Local || local.DateTime != v.LocalDateTime) return -1;
        if (DateTimeOffset.FromFileTime(v.ToFileTime()) != local) return -2;
        var utc = DateTimeOffset.UtcNow;
        var now = DateTimeOffset.Now;
        if (utc.Offset != TimeSpan.Zero || (utc - now).Duration().TotalSeconds > 60) return -3;
        return v.Second;
    }

    public static int Text(int x)
    {
        var a = new DateTimeOffset(2020, 1, 1, 0, 0, 0, TimeSpan.FromMinutes(x < 0 ? -90 : 330));
        var t = a.ToString("O", CultureInfo.InvariantCulture);
        if (t != (x < 0 ? "2020-01-01T00:00:00.0000000-01:30" : "2020-01-01T00:00:00.0000000+05:30")) return -1;
        if (a.ToString("zzz") != (x < 0 ? "-01:30" : "+05:30")) return -2;
        return a.ToString().Length + a.ToString(CultureInfo.InvariantCulture).Length + t.Length;
    }

    public static int TryFormat(int x)
    {
        var v = DateTimeOffset.UnixEpoch.ToOffset(TimeSpan.FromMinutes(x < 0 ? -210 : 570));
        char[] chars = new char[33];
        byte[] bytes = new byte[33];
        var culture = CultureInfo.InvariantCulture;
        if (!v.TryFormat(chars, out int n, "O", culture) || n != 33) return -1;
        if (!v.TryFormat(bytes, out int m, "O", culture) || m != n) return -2;
        var text = v.ToString("O", culture);
        int result = 0;
        for (int i = 0; i < n; ++i)
        {
            if (chars[i] != bytes[i] || text[i] != chars[i]) return -3;
            result = unchecked(31 * result + chars[i]);
        }
        if (v.TryFormat(new char[32], out int count, "O", culture) || count != 0) return -4;
        return result;
    }

    public static int Box(int x)
    {
        var a = DateTimeOffset.UnixEpoch.AddSeconds(x);
        object b = a.ToOffset(TimeSpan.FromMinutes(390));
        if (!a.Equals(b) || a.Equals((object)a.UtcDateTime)) return -1;
        return ((DateTimeOffset)b).TotalOffsetMinutes ^ a.GetHashCode();
    }

    public static int Invalid(int x)
    {
        try
        {
            if (x == 0) return DateTimeOffset.FromUnixTimeMilliseconds(long.MaxValue).Day;
            if (x == 1) return DateTimeOffset.FromUnixTimeSeconds(long.MinValue).Day;
            if (x == -1) return DateTimeOffset.UnixEpoch.ToOffset(TimeSpan.FromHours(15)).Day;
            if (x < 0) return new DateTimeOffset(0L, TimeSpan.FromMinutes(1)).Day;
            return new DateTimeOffset(0L, TimeSpan.FromTicks(1)).Day;
        }
        catch (ArgumentOutOfRangeException e)
        {
            return e.ParamName == "seconds" ? 1 : e.ParamName == "milliseconds" ? 2 :
                e.ParamName == "offset" ? 3 : e.ParamName == "value" ? 4 : 5;
        }
        catch (ArgumentException e) { return e.ParamName == "offset" ? 11 : 12; }
    }
}
