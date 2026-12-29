using System;

public static class Entry
{
    private const long Leap = 638447616000000000L;
    private const long Last = 3155378975999999999L;
    private static DateTimeKind Kind(int x) =>
        x < 0 ? DateTimeKind.Utc : x > 0 ? DateTimeKind.Local : DateTimeKind.Unspecified;
    private static DateTime Source(int x) => new(Leap + x, Kind(x));
    private static DateTime Edge(int x) => new(
        x == int.MinValue ? 0 : x == int.MaxValue ? Last : Leap + x, Kind(x));
    private static DateTimeOffset Offset(int x) => new(Leap + x,
        new TimeSpan((x < 0 ? -840L : x > 0 ? 345L : 0L) * TimeSpan.TicksPerMinute));
    // Multiplying the full interval before splitting it loses low ticks.
    private static double Amount(int x) =>
        x == int.MinValue ? -700000.76543211 : x == int.MaxValue ? 700000.76543211 : x * 1.95;

    private static int Stamp(DateTime stamp)
    {
        long bits = stamp.Ticks;
        return (int)(bits ^ (bits >> 32)) ^ ((int)stamp.Kind << 29);
    }

    private static int Wall(DateTimeOffset stamp)
    {
        long bits = stamp.UtcTicks;
        return (int)(bits ^ (bits >> 32)) ^ stamp.TotalOffsetMinutes;
    }

    public static int Date(int x) => Stamp(Edge(x).Date);
    public static int Clock(int x)
    {
        long ticks = Edge(x).TimeOfDay.Ticks;
        return (int)(ticks ^ (ticks >> 32));
    }

    public static int Back(int x)
    {
        var value = Edge(x);
        var result = value.Date.AddTicks(value.TimeOfDay.Ticks);
        return result.Ticks == value.Ticks ? (int)result.Kind : -1;
    }

    public static int Ticks(int x) => Stamp(Source(x).AddTicks(x));
    public static int Days(int x) => Stamp(Source(x).AddDays(Amount(x)));
    public static int Hours(int x) => Stamp(Source(x).AddHours(Amount(x)));
    public static int Minutes(int x) => Stamp(Source(x).AddMinutes(Amount(x)));
    public static int Seconds(int x) => Stamp(Source(x).AddSeconds(Amount(x)));
    public static int Millis(int x) => Stamp(Source(x).AddMilliseconds(Amount(x)));
    public static int Micros(int x) => Stamp(Source(x).AddMicroseconds(Amount(x)));
    public static int OffsetDate(int x) => Stamp(Offset(x).Date);
    public static int OffsetClock(int x) => (int)Offset(x).TimeOfDay.Ticks;
    public static int OffsetTicks(int x) => Wall(Offset(x).AddTicks(x));
    public static int OffsetDays(int x) => Wall(Offset(x).AddDays(Amount(x)));
    public static int OffsetHours(int x) => Wall(Offset(x).AddHours(Amount(x)));
    public static int OffsetMinutes(int x) => Wall(Offset(x).AddMinutes(Amount(x)));
    public static int OffsetSeconds(int x) => Wall(Offset(x).AddSeconds(Amount(x)));
    public static int OffsetMillis(int x) => Wall(Offset(x).AddMilliseconds(Amount(x)));
    public static int OffsetMicros(int x) => Wall(Offset(x).AddMicroseconds(Amount(x)));

    public static int TickLimit(int x)
    {
        var edge = new DateTime(x < 0 ? 0 : Last, Kind(x));
        try { return Stamp(edge.AddTicks(x)); }
        catch (ArgumentOutOfRangeException e) { return -e.ParamName.Length; }
    }

    public static int DayLimit(int x)
    {
        double days = x == int.MinValue ? double.NegativeInfinity :
            x == int.MaxValue ? double.PositiveInfinity : x == 0 ? double.NaN : x * 3652059.0;
        try { return Stamp(Source(x).AddDays(days)); }
        catch (ArgumentOutOfRangeException e) { return -e.ParamName.Length; }
    }

    public static int DateLimit(int x)
    {
        var edge = new DateTime(x < 0 ? 0 : Last, Kind(x));
        try { return Stamp(edge.AddMicroseconds(x * 0.125)); }
        catch (ArgumentOutOfRangeException e) { return -e.ParamName.Length; }
    }

    public static int UtcLimit(int x)
    {
        // The shifted wall clock fits. Only the corresponding UTC instant overflows.
        const long delta = 14L * TimeSpan.TicksPerHour;
        var edge = new DateTimeOffset(x < 0 ? delta : Last - delta, new TimeSpan(x < 0 ? delta : -delta));
        try { return Wall(edge.AddMicroseconds(x * 0.125)); }
        catch (ArgumentOutOfRangeException e) { return -e.ParamName.Length; }
    }

    public static int Recover(int x)
    {
        try { return Wall(Offset(x).AddHours(x < 0 ? -90000000.0 : 90000000.0)); }
        catch (ArgumentOutOfRangeException e)
        {
            GC.Collect();
            return Wall(Offset(x).AddSeconds(Amount(x))) ^ e.ParamName.Length;
        }
    }

    public static void Main()
    {
        if (Environment.Version.ToString() != "10.0.14" || IntPtr.Size != 8) throw new Exception();
        Console.Error.WriteLine(typeof(object).Assembly.Location);
        int[] inputs = [0, 1, -1, int.MinValue, int.MaxValue];
        Converter<int, int>[] methods = [Date, Clock, Back, Ticks, Days, Hours, Minutes, Seconds, Millis, Micros,
            OffsetDate, OffsetClock, OffsetTicks, OffsetDays, OffsetHours, OffsetMinutes, OffsetSeconds, OffsetMillis,
            OffsetMicros, TickLimit, DayLimit, DateLimit, UtcLimit, Recover];
        foreach (var run in methods)
            Console.WriteLine($"Entry\t{run.Method.Name}\t" + string.Join("\t", Array.ConvertAll(inputs, run)));
    }
}
