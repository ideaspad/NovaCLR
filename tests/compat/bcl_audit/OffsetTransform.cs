using System;

public static class Entry
{
    private const long Epoch = 621355968000000000L;
    private const long Limit = 3155378975999999999L;
    private const long Minute = TimeSpan.TicksPerMinute;

    private static DateTimeOffset Source(int x)
    {
        long offset = x == 0 ? 840L : x == 1 ? -840L : x == -1 ? 330L : x < 0 ? -345L : 0L;
        long delta = x == int.MinValue ? -10000001L : x == int.MaxValue ? 10000001L : x;
        return new DateTimeOffset(Epoch + delta + offset * Minute, new TimeSpan(offset * Minute));
    }

    private static TimeSpan Target(int x) =>
        new TimeSpan((x == 0 ? -840L : x == 1 ? 840L : x == -1 ? 0L : x < 0 ? 345L : -330L) * Minute);

    private static DateTimeOffset Shift(int x) => Source(x).ToOffset(Target(x));

    private static DateTimeOffset Edge(int x) =>
        new DateTimeOffset(x > 0 ? Limit : 0L, new TimeSpan(0L));

    public static int Offset(int x) => Shift(x).TotalOffsetMinutes;
    public static int WallLow(int x) => unchecked((int)Shift(x).Ticks);
    public static int WallHigh(int x) => (int)(Shift(x).Ticks >> 32);
    public static int Seconds(int x) => (int)Shift(x).ToUnixTimeSeconds();
    public static int Millis(int x) => (int)Shift(x).ToUniversalTime().ToUnixTimeMilliseconds();

    public static int Utc(int x)
    {
        var start = Source(x);
        var utc = start.ToUniversalTime();
        return utc.Ticks == start.UtcTicks && utc.UtcTicks == utc.Ticks ? utc.TotalOffsetMinutes : -1;
    }

    public static int Kind(int x)
    {
        var utc = Shift(x).ToUniversalTime();
        return (int)utc.UtcDateTime.Kind * 10 + (int)utc.DateTime.Kind;
    }

    public static int RoundTrip(int x)
    {
        var start = Source(x);
        var original = start.Offset;
        var moved = start.ToOffset(Target(x));
        return moved.UtcTicks == start.UtcTicks && moved.ToOffset(original).EqualsExact(start) ? 1 : 0;
    }

    public static int EdgeIn(int x)
    {
        long target = x == 0 ? 0L : x > 0 ? -840 * Minute : 840 * Minute;
        var moved = Edge(x).ToOffset(new TimeSpan(target));
        return moved.Ticks == (x > 0 ? Limit : 0L) + target ? moved.TotalOffsetMinutes : int.MinValue;
    }

    private static int Attempt(DateTimeOffset value, long offset)
    {
        long before = value.UtcTicks;
        int minutes = value.TotalOffsetMinutes;
        try
        {
            value = value.ToOffset(new TimeSpan(offset));
            return value.TotalOffsetMinutes;
        }
        catch (ArgumentOutOfRangeException e)
        {
            if (value.UtcTicks != before || value.TotalOffsetMinutes != minutes || e.ActualValue != null) return -1;
            return e.ParamName == "offset" ? 1 : e.ParamName == "t" ? 2 : -2;
        }
        catch (ArgumentException e)
        {
            if (value.UtcTicks != before || value.TotalOffsetMinutes != minutes) return -3;
            return e.ParamName == "offset" ? 3 : -4;
        }
    }

    public static int Precision(int x) =>
        Attempt(Source(x), x == int.MinValue ? -840 * Minute - 1 : x == int.MaxValue ? 840 * Minute + 1 : x);

    public static int Range(int x) =>
        Attempt(Source(x), (x == int.MinValue ? -1440L : x == int.MaxValue ? 1440L : x * 841L) * Minute);

    // At either limit DateTime addition fails before either offset check.
    public static int EdgeOut(int x) =>
        Attempt(Edge(x), x == int.MinValue ? -841 * Minute : x == int.MaxValue ? 841 * Minute : x);

    public static void Main()
    {
        if (Environment.Version.ToString() != "10.0.14" || IntPtr.Size != 8) throw new Exception();
        Console.Error.WriteLine(typeof(object).Assembly.Location);
        int[] inputs = [0, 1, -1, int.MinValue, int.MaxValue];
        Converter<int, int>[] methods = [
            Offset, WallLow, WallHigh, Seconds, Millis, Utc, Kind, RoundTrip, EdgeIn, Precision, Range, EdgeOut
        ];
        foreach (var fn in methods)
            Console.WriteLine($"Entry\t{fn.Method.Name}\t" + string.Join('\t', Array.ConvertAll(inputs, fn)));
    }
}
