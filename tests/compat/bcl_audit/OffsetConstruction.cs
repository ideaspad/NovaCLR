using System;

public static class Entry
{
    private const long Minute = TimeSpan.TicksPerMinute;
    private const long Last = 3155378975999999999L;
    private const long Epoch = 621355968000000000L;

    private static long Offset(int x) =>
        x == 0 ? 0L : x == 1 ? 840L : x == -1 ? -840L : x < 0 ? -330L : 345L;

    private static DateTimeOffset Make(int x)
    {
        long delta = Offset(x) * Minute;
        return new DateTimeOffset(Epoch + delta + x, new TimeSpan(delta));
    }

    public static int OffsetMinutes(int x) => Make(x).TotalOffsetMinutes;
    public static int UtcLow(int x) => unchecked((int)Make(x).UtcTicks);
    public static int UtcHigh(int x) => (int)(Make(x).UtcTicks >> 32);

    public static int InPlace(int x)
    {
        long delta = Offset(x) * Minute;
        var local = new DateTimeOffset(Epoch + delta + x, new TimeSpan(delta));
        return local.Ticks == Epoch + delta + x && local.UtcTicks == Epoch + x ? 1 : -1;
    }

    public static int Edge(int x)
    {
        long delta = Offset(x) * Minute;
        long instant = x < 0 ? Last : 0L;
        var local = new DateTimeOffset(instant + delta, new TimeSpan(delta));
        return local.UtcTicks == instant ? local.TotalOffsetMinutes : -1;
    }

    private static int Attempt(long ticks, long offset)
    {
        var value = new DateTimeOffset(Epoch, new TimeSpan(-330L * Minute));
        try
        {
            value = new DateTimeOffset(ticks, new TimeSpan(offset));
            return value.UtcTicks == ticks - offset ? 0 : -1;
        }
        catch (ArgumentOutOfRangeException e)
        {
            if (value.Ticks != Epoch || value.TotalOffsetMinutes != -330 || e.ActualValue != null) return -2;
            return e.ParamName == "offset" ? 1 : e.ParamName == "ticks" ? 2 : -3;
        }
        catch (ArgumentException e)
        {
            if (value.Ticks != Epoch || value.TotalOffsetMinutes != -330) return -4;
            return e.ParamName == "offset" ? 3 : -5;
        }
    }

    private static long Outside(int x) => x == 0 ? Epoch : x == int.MinValue ? long.MinValue :
        x == int.MaxValue ? long.MaxValue : x < 0 ? -1L : Last + 1;

    // Offset checks must precede construction of the wall-clock DateTime.
    public static int Precision(int x) =>
        Attempt(Outside(x), x == int.MinValue ? long.MinValue : x == int.MaxValue ? long.MaxValue : x);

    public static int Range(int x) =>
        Attempt(Outside(x), (x == int.MinValue ? -1440L : x == int.MaxValue ? 1440L : 841L * x) * Minute);

    public static int InvalidTicks(int x) => Attempt(Outside(x), Offset(x) * Minute);

    public static int InvalidUtc(int x) =>
        Attempt(x < 0 ? Last : 0L, Offset(x) * Minute);

    private static int Unix(long count, bool millis)
    {
        try
        {
            var value = millis ? DateTimeOffset.FromUnixTimeMilliseconds(count) :
                DateTimeOffset.FromUnixTimeSeconds(count);
            long scale = millis ? TimeSpan.TicksPerMillisecond : TimeSpan.TicksPerSecond;
            long roundTrip = millis ? value.ToUnixTimeMilliseconds() : value.ToUnixTimeSeconds();
            return value.UtcTicks == Epoch + count * scale && value.TotalOffsetMinutes == 0 &&
                   roundTrip == count ? 1 : -1;
        }
        catch (ArgumentOutOfRangeException e)
        {
            if (e.ParamName != (millis ? "milliseconds" : "seconds")) return -2;
            return e.ActualValue is long actual && actual == count ? 2 : -3;
        }
    }

    public static int Seconds(int x) => Unix(x == int.MinValue ? -62135596800L :
        x == int.MaxValue ? 253402300799L : x, false);

    public static int Millis(int x) => Unix(x == int.MinValue ? -62135596800000L :
        x == int.MaxValue ? 253402300799999L : x, true);

    public static int BadSeconds(int x) => Unix(x == int.MinValue ? long.MinValue :
        x == int.MaxValue ? long.MaxValue : x == 0 ? 0L : x < 0 ? -62135596801L : 253402300800L, false);

    public static int BadMillis(int x) => Unix(x == int.MinValue ? long.MinValue :
        x == int.MaxValue ? long.MaxValue : x == 0 ? 0L : x < 0 ? -62135596800001L : 253402300800000L, true);

    public static void Main()
    {
        if (Environment.Version.ToString() != "10.0.14" || IntPtr.Size != 8) throw new Exception();
        Console.Error.WriteLine(typeof(object).Assembly.Location);
        int[] inputs = [0, 1, -1, int.MinValue, int.MaxValue];
        Converter<int, int>[] methods = [
            OffsetMinutes, UtcLow, UtcHigh, InPlace, Edge, Precision, Range, InvalidTicks, InvalidUtc,
            Seconds, Millis, BadSeconds, BadMillis
        ];
        foreach (var fn in methods)
            Console.WriteLine($"Entry\t{fn.Method.Name}\t" + string.Join('\t', Array.ConvertAll(inputs, fn)));
    }
}
