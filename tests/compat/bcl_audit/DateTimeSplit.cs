using System;

public static class Entry
{
    private static DateTime At(int x) => new(
        x == int.MinValue ? 0 : x == int.MaxValue ? 3155378975999999999L : 638447616000000000L + x,
        x > 0 ? DateTimeKind.Utc : x < 0 ? DateTimeKind.Local : DateTimeKind.Unspecified);

    public static int Day(int x)
    {
        At(x).Deconstruct(out DateOnly day, out _);
        return day.DayNumber;
    }

    public static int ClockLow(int x)
    {
        At(x).Deconstruct(out _, out TimeOnly clock);
        return (int)clock.Ticks;
    }

    public static int ClockHigh(int x)
    {
        At(x).Deconstruct(out _, out TimeOnly clock);
        return (int)(clock.Ticks >> 32);
    }

    public static int RoundTrip(int x)
    {
        DateTime source = At(x);
        var (day, clock) = source;
        GC.Collect();
        var rebuilt = day.ToDateTime(clock, source.Kind);
        return (rebuilt.Ticks == source.Ticks ? 32 : 0) + (int)rebuilt.Kind;
    }

    public static int Overwrite(int x)
    {
        DateTime.MaxValue.Deconstruct(out var day, out var clock);
        At(x).Deconstruct(out day, out clock);
        DateTime result = day.ToDateTime(clock);
        return (int)(result.Ticks ^ (result.Ticks >> 32)) ^ (int)result.Kind;
    }

    public static int Parts(int x)
    {
        var (year, month, day) = At(x);
        return year * 10000 + month * 100 + day;
    }

    public static int Alias(int x)
    {
        int value;
        At(x).Deconstruct(out value, out value, out value);
        return value;
    }

    public static int Reconstruct(int x)
    {
        At(x).Deconstruct(out var year, out var month, out var day);
        var date = new DateOnly(year, month, day);
        DateTime.MinValue.Deconstruct(out _, out TimeOnly midnight);
        return DateOnly.FromDateTime(date.ToDateTime(midnight)).DayNumber;
    }

    public static int DirectDay(int x) => DateOnly.FromDateTime(At(x)).DayNumber;
    public static int DirectClock(int x) => (int)TimeOnly.FromDateTime(At(x)).Ticks;

    public static int DirectJoin(int x)
    {
        var date = DateOnly.FromDayNumber(x < 0 ? 0 : 3652058);
        var clock = new TimeOnly(x > 0 ? 863999999999L : 0L);
        return (int)date.ToDateTime(clock).Ticks;
    }

    public static int DirectKind(int x)
    {
        DateOnly date = default;
        TimeOnly clock = default;
        return (int)date.ToDateTime(clock,
            x < 0 ? DateTimeKind.Utc : x > 0 ? DateTimeKind.Local : DateTimeKind.Unspecified).Kind;
    }

    public static void Main()
    {
        if (Environment.Version.ToString() != "10.0.14" || IntPtr.Size != 8) throw new Exception();
        Console.Error.WriteLine(typeof(object).Assembly.Location);
        int[] inputs = [0, 1, -1, int.MinValue, int.MaxValue];
        Converter<int, int>[] methods = [Day, ClockLow, ClockHigh, RoundTrip, Overwrite, Parts, Alias, Reconstruct,
                                          DirectDay, DirectClock, DirectJoin, DirectKind];
        foreach (var run in methods)
            Console.WriteLine($"Entry\t{run.Method.Name}\t" + string.Join("\t", Array.ConvertAll(inputs, run)));
    }
}
