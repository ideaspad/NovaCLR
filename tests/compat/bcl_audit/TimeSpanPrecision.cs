using System;

public static class Entry
{
    private static long Days(int x) =>
        BitConverter.DoubleToInt64Bits(new TimeSpan(x % 100, -59 * (x % 100), x % 61).TotalDays);

    private static long Hours(int x)
    {
        var value = new TimeSpan(x % 10675199, 2, -47, x % 59);
        return BitConverter.DoubleToInt64Bits(value.TotalHours);
    }

    private static long Minutes(int x) =>
        BitConverter.DoubleToInt64Bits(new TimeSpan(x % 10675199, -3, x % 57, 5, -107).TotalMinutes);

    private static long Seconds(int x)
    {
        var value = new TimeSpan(0, 0, 0, x % 70, x / 1000, x % 1000);
        return BitConverter.DoubleToInt64Bits(value.TotalSeconds);
    }

    private static long Milliseconds(int x)
    {
        long ticks = x == int.MinValue ? long.MinValue : x == int.MaxValue ? long.MaxValue : x;
        return BitConverter.DoubleToInt64Bits(TimeSpan.FromTicks(ticks).TotalMilliseconds);
    }

    private static long Microseconds(int x) =>
        BitConverter.DoubleToInt64Bits(TimeSpan.FromMicroseconds(x / 7.0).TotalMicroseconds);

    private static long Nanoseconds(int x) =>
        BitConverter.DoubleToInt64Bits(TimeSpan.FromSeconds(x % 70, x / 1000, x % 1000).TotalNanoseconds);

    public static int DaysLow(int x) => (int)Days(x);
    public static int DaysHigh(int x) => (int)(Days(x) >> 32);
    public static int HoursLow(int x) => (int)Hours(x);
    public static int HoursHigh(int x) => (int)(Hours(x) >> 32);
    public static int MinutesLow(int x) => (int)Minutes(x);
    public static int MinutesHigh(int x) => (int)(Minutes(x) >> 32);
    public static int SecondsLow(int x) => (int)Seconds(x);
    public static int SecondsHigh(int x) => (int)(Seconds(x) >> 32);
    public static int MillisecondsLow(int x) => (int)Milliseconds(x);
    public static int MillisecondsHigh(int x) => (int)(Milliseconds(x) >> 32);
    public static int MicrosecondsLow(int x) => (int)Microseconds(x);
    public static int MicrosecondsHigh(int x) => (int)(Microseconds(x) >> 32);
    public static int NanosecondsLow(int x) => (int)Nanoseconds(x);
    public static int NanosecondsHigh(int x) => (int)(Nanoseconds(x) >> 32);

    private static int Fold(TimeSpan value) => (int)value.Ticks ^ (int)(value.Ticks >> 32);

    public static int RangeHours(int x)
    {
        try { return Fold(new TimeSpan(x, 0, 1)); }
        catch (ArgumentOutOfRangeException) { return x ^ 77; }
    }

    public static int RangeDays(int x)
    {
        try { return Fold(new TimeSpan(x, -5, 6, 7)); }
        catch (ArgumentOutOfRangeException) { return x ^ 89; }
    }

    public static int Endpoints(int x)
    {
        int sign = x < 0 ? -1 : 1;
        int us = x == int.MaxValue || x == int.MinValue ? 581 : 580;
        try
        {
            return Fold(new TimeSpan(sign * 10675199, sign * 2, sign * 48, sign * 5, sign * 477, sign * us));
        }
        catch (ArgumentOutOfRangeException)
        {
            return Fold(TimeSpan.FromMicroseconds((long)x));
        }
    }

    public static int WideDays(int x)
    {
        // One signed Int64 wrap in the constructor's microsecond accumulator.
        // The compound factory evaluates those same components in Int128.
        int days = x < 0 ? -213503982 : 213503982;
        TimeSpan value;
        try { value = new TimeSpan(days, 0, 0, 0, 0, x % 1000); }
        catch (ArgumentOutOfRangeException) { return 0; }
        try { return Fold(TimeSpan.FromDays(days, 0, 0, 0, 0, x % 1000)); }
        catch (ArgumentOutOfRangeException) { return Fold(value); }
    }

    public static void Main()
    {
        if (Environment.Version.ToString() != "10.0.14" || IntPtr.Size != 8) throw new Exception();
        Console.Error.WriteLine(typeof(object).Assembly.Location);
        int[] inputs = [0, 1, -1, int.MinValue, int.MaxValue];
        Converter<int, int>[] methods = [DaysLow, DaysHigh, HoursLow, HoursHigh, MinutesLow, MinutesHigh,
            SecondsLow, SecondsHigh, MillisecondsLow, MillisecondsHigh, MicrosecondsLow, MicrosecondsHigh,
            NanosecondsLow, NanosecondsHigh, RangeHours, RangeDays, Endpoints, WideDays];
        foreach (var run in methods)
            Console.WriteLine($"Entry\t{run.Method.Name}\t" + string.Join("\t", Array.ConvertAll(inputs, run)));
    }
}
