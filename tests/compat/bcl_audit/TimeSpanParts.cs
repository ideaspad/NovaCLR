using System;

public static class Entry
{
    private static int Fold(long ticks) => unchecked(31 * (int)ticks + (int)(ticks >> 32));

    // Intermediate products may exceed Int64 even when the final answer is tiny.
    public static int Days(int x) =>
        Fold(TimeSpan.FromDays(x, 3, -1440L * x - 180, x % 11, -17, x).Ticks);

    public static int Hours(int x) =>
        Fold(TimeSpan.FromHours(x, -60L * x, x % 17, -(long)x, 1000L * x + 7).Ticks);

    public static int Minutes(int x)
    {
        long value = (x < 0 ? long.MinValue : long.MaxValue) / 60;
        return Fold(TimeSpan.FromMinutes(value, -value * 60, x, -1000L * x + 31).Ticks);
    }

    public static int Seconds(int x)
    {
        long value = (x < 0 ? long.MinValue : long.MaxValue) / 1000;
        return Fold(TimeSpan.FromSeconds(value, -value * 1000, x).Ticks);
    }

    public static int Milliseconds(int x)
    {
        long value = (x < 0 ? long.MinValue : long.MaxValue) / 1000;
        return Fold(TimeSpan.FromMilliseconds(value, -value * 1000 + x).Ticks);
    }

    public static int Endpoints(int x)
    {
        // Multiplication crosses each Int64 bound before cancellation to +192 or -193 microseconds.
        const long crossing = long.MaxValue / 1000 + 1;
        if (x == 1) return Fold(TimeSpan.FromMilliseconds(crossing, long.MinValue).Ticks);
        if (x == -1) return Fold(TimeSpan.FromMilliseconds(-crossing, long.MaxValue).Ticks);
        const long limit = long.MaxValue / TimeSpan.TicksPerMicrosecond;
        long micros = x == int.MinValue ? -limit : x == int.MaxValue ? limit : x;
        return Fold(TimeSpan.FromMilliseconds(micros / 1000, micros % 1000).Ticks);
    }

    public static int Range(int x)
    {
        const long limit = long.MaxValue / TimeSpan.TicksPerMicrosecond;
        long micros = x < 0 ? -limit - 1 : x > 0 ? limit + 1 : 0;
        long seconds = x == int.MinValue ? long.MinValue : x == int.MaxValue ? long.MaxValue : 0;
        try
        {
            return Fold(TimeSpan.FromSeconds(seconds, 0, micros).Ticks);
        }
        catch (ArgumentOutOfRangeException)
        {
            // An out-of-range intermediate must not contaminate a fresh result.
            return Fold(TimeSpan.FromMilliseconds(x, 39).Ticks) ^ 73;
        }
    }

    public static int Recovery(int x) => Fold(TimeSpan.FromMinutes(1, 2, 3, x).Ticks);

    public static void Main()
    {
        if (Environment.Version.ToString() != "10.0.14" || IntPtr.Size != 8) throw new Exception();
        Console.Error.WriteLine(typeof(object).Assembly.Location);
        int[] inputs = [0, 1, -1, int.MinValue, int.MaxValue];
        Converter<int, int>[] methods = [Days, Hours, Minutes, Seconds, Milliseconds, Endpoints, Range, Recovery];
        foreach (var run in methods)
            Console.WriteLine($"Entry\t{run.Method.Name}\t" + string.Join("\t", Array.ConvertAll(inputs, run)));
    }
}
