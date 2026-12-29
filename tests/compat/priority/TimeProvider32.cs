using System;

public static class TimeProvider32Cases
{
    public static int ClockSamples(int x)
    {
        var provider = TimeProvider.System;
        long first = provider.GetTimestamp();
        long next = provider.GetTimestamp();
        int value = provider.TimestampFrequency > 0 ? 1 : 0;
        if (next >= first) value += 2;
        if (provider.GetElapsedTime(first).Ticks >= 0) value += 4;
        if (provider.GetElapsedTime(first, next).Ticks >= 0) value += 8;
        return value + x;
    }

    public static int ClockRate(int x)
    {
        var provider = TimeProvider.System;
        long frequency = provider.TimestampFrequency;
        long begin = x;
        long end = begin + frequency * (2 + (x & 7));
        long positive = provider.GetElapsedTime(begin, end).Ticks;
        long negative = provider.GetElapsedTime(end, begin).Ticks;
        return (int)(positive * 3 + negative);
    }

    public static int ClockWrap(int x)
    {
        var provider = TimeProvider.System;
        long first = long.MaxValue - provider.TimestampFrequency * (1 + (x & 7));
        long second = long.MinValue;
        return (int)provider.GetElapsedTime(first, second - 1 + provider.TimestampFrequency).Ticks;
    }

    public static int UtcSample(int x)
    {
        var first = DateTimeOffset.UtcNow;
        var instant = TimeProvider.System.GetUtcNow();
        var last = DateTimeOffset.UtcNow;
        int result = x;
        if (instant.Offset.Ticks == 0) result += 1;
        if (instant.Ticks >= first.Ticks && instant.Ticks <= last.Ticks) result += 2;
        if (instant.UtcDateTime.Kind == DateTimeKind.Utc) result += 4;
        return result;
    }

    public static int LocalSample(int x)
    {
        var first = DateTimeOffset.UtcNow;
        var stamp = TimeProvider.System.GetLocalNow();
        var last = DateTimeOffset.UtcNow;
        var local = DateTimeOffset.Now;
        long utc = stamp.UtcDateTime.Ticks;
        return x + (stamp.Offset == local.Offset ? 1 : 0)
            + (utc >= first.Ticks ? 2 : 0) + (utc <= last.Ticks ? 4 : 0);
    }

    public static int UtcIdentity(int x)
    {
        var zone = TimeZoneInfo.FindSystemTimeZoneById((x & 1) == 0 ? "uTc" : "UTC");
        TimeZoneInfo.ClearCachedData();
        return zone.Id.Length + (zone == TimeZoneInfo.Utc ? 8 : 0)
            + (zone.HasIanaId ? 16 : 0) + (zone.SupportsDaylightSavingTime ? 32 : 0);
    }

    public static int UtcById(int x)
    {
        var instant = new DateTime(2020 + (x & 7), 3, 19, 12, 24, 36, DateTimeKind.Utc).AddTicks(5);
        var a = TimeZoneInfo.ConvertTimeBySystemTimeZoneId(instant, "UTC");
        var b = TimeZoneInfo.ConvertTimeBySystemTimeZoneId(instant, "utc", "uTc");
        var span = new DateTimeOffset(instant).ToOffset(TimeSpan.FromHours(4.5));
        var c = TimeZoneInfo.ConvertTimeBySystemTimeZoneId(span, "UTC");
        return a.Hour + (int)a.Kind * 48 + (b == a ? 1024 : 0) + (int)b.Kind * 128
            + c.Hour + (int)c.Offset.TotalMinutes + (int)(c.Ticks % 10000);
    }

    public static int TryLookup(int x)
    {
        int h = x;
        if (TimeZoneInfo.TryFindSystemTimeZoneById("uTC", out var zone) && zone == TimeZoneInfo.Utc) h += 1;
        if (!TimeZoneInfo.TryFindSystemTimeZoneById("", out zone) && zone == null) h += 2;
        try { TimeZoneInfo.TryFindSystemTimeZoneById(null, out zone); }
        catch (ArgumentNullException e) { h += e.ParamName == "id" ? 4 : 0; }
        return h;
    }

    public static int InvalidNames(int x)
    {
        int h = x;
        try { TimeZoneInfo.FindSystemTimeZoneById(null); }
        catch (ArgumentNullException e) { h += e.ParamName == "id" ? 1 : 0; }
        try { TimeZoneInfo.FindSystemTimeZoneById(""); }
        catch (TimeZoneNotFoundException) { h += 2; }
        try { TimeZoneInfo.FindSystemTimeZoneById("A\0B"); }
        catch (TimeZoneNotFoundException) { h += 4; }
        try { TimeZoneInfo.ConvertTimeBySystemTimeZoneId(DateTime.MinValue, (string)null); }
        catch (ArgumentNullException e) { h += e.ParamName == "id" ? 8 : 0; }
        return h;
    }

    public static int WindowsLocal(int x)
    {
        if (!OperatingSystem.IsWindows()) return x;
        var zone = TimeProvider.System.LocalTimeZone;
        var local = TimeZoneInfo.Local;
        var now = TimeProvider.System.GetLocalNow();
        var stamp = new DateTime(2020 + (x & 7), 7, 4, 12, 0, 0, DateTimeKind.Utc);
        var wall = TimeZoneInfo.ConvertTimeFromUtc(stamp, zone);
        return (zone == local ? 1 : 0) + (zone.GetUtcOffset(now) == now.Offset ? 2 : 0)
            + (int)wall.Kind * 4 + zone.Id.Length * 16 + (int)zone.BaseUtcOffset.TotalMinutes
            + (TimeZoneInfo.ConvertTimeToUtc(wall, zone) == stamp ? 8192 : 0);
    }

    public static int WindowsLookup(int x)
    {
        if (!OperatingSystem.IsWindows()) return x;
        string id = (x & 1) == 0 ? "Tokyo Standard Time" : "pacific standard time";
        var z = TimeZoneInfo.FindSystemTimeZoneById(id);
        int h = z.Id.Length + (int)z.BaseUtcOffset.TotalMinutes;
        if (TimeZoneInfo.TryFindSystemTimeZoneById(id, out var found) && z == found) h += 1024;
        if (!TimeZoneInfo.TryFindSystemTimeZoneById("No such time zone", out found) && found == null) h += 2048;
        h += z.HasIanaId ? 64 : 0;
        h += z.SupportsDaylightSavingTime ? 128 : 0;
        h += z.GetAdjustmentRules().Length * 256;
        try { TimeZoneInfo.FindSystemTimeZoneById("No such time zone"); }
        catch (TimeZoneNotFoundException) { h += 16384; }
        return h;
    }

    public static int WindowsDst(int x)
    {
        if (!OperatingSystem.IsWindows()) return x;
        var z = TimeZoneInfo.FindSystemTimeZoneById("Pacific Standard Time");
        int value = 0;
        int year = (x & 1) == 0 ? 2006 : 2008;
        for (int month = 1; month <= 12; month++)
        {
            var date = new DateTime(year, month, 20, 11, 30, 0);
            value = value * 31 + (int)z.GetUtcOffset(date).TotalMinutes;
            if (z.IsDaylightSavingTime(date)) value += 1024;
        }
        var gap = new DateTime(2024, 3, 10, 2, 30, 0);
        var overlap = new DateTime(2024, 11, 3, 1, 30, 0);
        return value + (z.IsInvalidTime(gap) ? 1 : 0) + (z.IsAmbiguousTime(overlap) ? 2 : 0);
    }

    public static int WindowsCache(int x)
    {
        if (!OperatingSystem.IsWindows()) return x;
        var a = TimeZoneInfo.Local;
        var b = TimeZoneInfo.FindSystemTimeZoneById("Tokyo Standard Time");
        var c = TimeZoneInfo.FindSystemTimeZoneById("tokyo standard time");
        TimeZoneInfo.ClearCachedData();
        var d = TimeZoneInfo.FindSystemTimeZoneById("Tokyo Standard Time");
        return x + (a == TimeZoneInfo.Local ? 1 : 0) + (b == c ? 2 : 0)
            + (d == b ? 4 : 0) + (d.Equals(b) ? 8 : 0) + (a.HasSameRules(TimeZoneInfo.Local) ? 16 : 0);
    }

    public static int WindowsConversion(int x)
    {
        if (!OperatingSystem.IsWindows()) return x;
        var d = new DateTime(2024, 1 + (x & 7), 22, 10, 30, 0, DateTimeKind.Utc);
        var a = TimeZoneInfo.ConvertTimeBySystemTimeZoneId(d, "Tokyo Standard Time");
        var b = TimeZoneInfo.ConvertTimeBySystemTimeZoneId(a, "Tokyo Standard Time", "Pacific Standard Time");
        var c = TimeZoneInfo.ConvertTimeBySystemTimeZoneId(new DateTimeOffset(d), "Pacific Standard Time");
        return (int)c.Offset.TotalMinutes + c.Hour * 31 + b.Hour * 1024 + a.Hour + (int)a.Kind;
    }
}
