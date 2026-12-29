using System;

public static class Entry
{
    private const long Leap = 638447616001234567L;
    private const long Last = 3155378975999999999L;
    private const long Minute = TimeSpan.TicksPerMinute;

    private static DateTimeKind Kind(int x) =>
        x < 0 ? DateTimeKind.Local : x > 0 ? DateTimeKind.Utc : DateTimeKind.Unspecified;
    private static int Step(int x) => x == int.MinValue ? -13 : x == int.MaxValue ? 13 : x;
    private static TimeSpan Delta(int x) =>
        new(x == int.MinValue ? -864000000001L : x == int.MaxValue ? 864000000001L : x);
    private static DateTime Source(int x) => new(Leap, Kind(x));
    private static DateTime Left(int x) => new(x == int.MinValue ? 0 : x == int.MaxValue ? Last : Leap + x, Kind(x));
    private static DateTime Right(int x) => new(x == int.MinValue ? Last : x == int.MaxValue ? 0 : Leap,
        x < 0 ? DateTimeKind.Utc : DateTimeKind.Local);
    private static DateTimeOffset Offset(int x) =>
        new(Leap, new TimeSpan((x < 0 ? -840L : x > 0 ? 345L : 0L) * Minute));
    private static DateTimeOffset East(int x) => new(x == int.MinValue ? 0 : x == int.MaxValue ? Last : Leap + x,
        new TimeSpan(x == int.MinValue || x == int.MaxValue ? 0 : 840 * Minute));
    private static DateTimeOffset West(int x) => new(x == int.MinValue ? Last : x == int.MaxValue ? 0 :
        x == 0 ? Leap - 1680 * Minute : Leap, new TimeSpan(x == int.MinValue || x == int.MaxValue ? 0 : -840 * Minute));

    private static int Stamp(DateTime value)
    {
        long ticks = value.Ticks;
        return (int)(ticks ^ (ticks >> 32)) ^ ((int)value.Kind << 29);
    }

    private static int Wall(DateTimeOffset value)
    {
        long ticks = value.UtcTicks;
        return (int)(ticks ^ (ticks >> 32)) ^ value.TotalOffsetMinutes;
    }

    public static int DifferenceLow(int x) => (int)Left(x).Subtract(Right(x)).Ticks;
    public static int DifferenceHigh(int x) => (int)((Left(x) - Right(x)).Ticks >> 32);
    public static int Difference(int x)
    {
        var left = Left(x);
        var right = Right(x);
        long delta = left.Subtract(right).Ticks;
        return delta == (left - right).Ticks && delta == left.Ticks - right.Ticks ? 1 : 0;
    }

    public static int Subtract(int x) => Stamp(Source(x).Subtract(Delta(x)));
    public static int Minus(int x) => Stamp(Source(x) - Delta(x));
    public static int Add(int x) => Stamp(Source(x).Add(Delta(x)));
    public static int Plus(int x) => Stamp(Source(x) + Delta(x));
    public static int Months(int x) => Stamp(Source(x).AddMonths(Step(x)));
    public static int Years(int x) => Stamp(Source(x).AddYears(Step(x)));
    public static int DayOnly(int x) => DateOnly.FromDayNumber(738944).AddMonths(Step(x)).AddYears(-Step(x)).DayNumber;

    public static int UtcLow(int x) => (int)East(x).Subtract(West(x)).Ticks;
    public static int UtcHigh(int x) => (int)((East(x) - West(x)).Ticks >> 32);
    public static int UtcDifference(int x)
    {
        var left = East(x);
        var right = West(x);
        GC.Collect();
        long delta = left.Subtract(right).Ticks;
        return delta == (left - right).Ticks && delta == left.UtcTicks - right.UtcTicks ? 1 : 0;
    }

    public static int OffsetSubtract(int x) => Wall(Offset(x).Subtract(Delta(x)));
    public static int OffsetMinus(int x) => Wall(Offset(x) - Delta(x));
    public static int OffsetAdd(int x) => Wall(Offset(x).Add(Delta(x)));
    public static int OffsetPlus(int x) => Wall(Offset(x) + Delta(x));
    public static int OffsetMonths(int x) => Wall(Offset(x).AddMonths(Step(x)));
    public static int OffsetYears(int x) => Wall(Offset(x).AddYears(Step(x)));
    public static int MonthGap(int x)
    {
        var start = Offset(x);
        return (int)(start.AddMonths(Step(x)).Subtract(start).Ticks / TimeSpan.TicksPerDay);
    }

    public static int TickLimit(int x)
    {
        var edge = new DateTime(x < 0 ? Last : 0, Kind(x));
        var delta = new TimeSpan(x == int.MinValue ? long.MinValue : x == int.MaxValue ? long.MaxValue : x);
        try { return Stamp(edge.Subtract(delta)); }
        catch (ArgumentOutOfRangeException e) { return -e.ParamName.Length; }
    }

    public static int UtcLimit(int x)
    {
        const long shift = 840 * Minute;
        var edge = new DateTimeOffset(x < 0 ? Last - shift : shift, new TimeSpan(x < 0 ? -shift : shift));
        try { return Wall(edge - Delta(x)); }
        catch (ArgumentOutOfRangeException e) { return -e.ParamName.Length; }
    }

    public static int MonthLimit(int x)
    {
        try { return Wall(Offset(x).AddMonths(x)); }
        catch (ArgumentOutOfRangeException e) { return -e.ParamName.Length; }
    }

    public static int YearLimit(int x)
    {
        try { return Wall(Offset(x).AddYears(x)); }
        catch (ArgumentOutOfRangeException e) { return -e.ParamName.Length; }
    }

    public static void Main()
    {
        if (Environment.Version.ToString() != "10.0.14" || IntPtr.Size != 8) throw new Exception();
        Console.Error.WriteLine(typeof(object).Assembly.Location);
        int[] inputs = [0, 1, -1, int.MinValue, int.MaxValue];
        Converter<int, int>[] methods = [DifferenceLow, DifferenceHigh, Difference, Subtract, Minus, Add, Plus,
            Months, Years, DayOnly, UtcLow, UtcHigh, UtcDifference, OffsetSubtract, OffsetMinus, OffsetAdd, OffsetPlus,
            OffsetMonths, OffsetYears, MonthGap, TickLimit, UtcLimit, MonthLimit, YearLimit];
        foreach (var run in methods)
            Console.WriteLine($"Entry\t{run.Method.Name}\t" + string.Join("\t", Array.ConvertAll(inputs, run)));
    }
}
