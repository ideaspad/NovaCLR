using System;

public static class Entry
{
    private static int Fold(long ticks, double units) =>
        unchecked((int)ticks * 31 + (int)(ticks >> 32) + (int)(long)(units * 3));

    public static int WholeDays(int x)
    {
        const int limit = (int)(long.MaxValue / TimeSpan.TicksPerDay);
        var span = TimeSpan.FromDays(x == int.MinValue ? -limit : x == int.MaxValue ? limit : x);
        return Fold(span.Ticks, span.TotalDays);
    }

    public static int FractionalDays(int x)
    {
        var span = TimeSpan.FromDays(x % 71 * 0.12469);
        return Fold(span.Ticks, span.TotalDays);
    }

    public static int WholeHours(int x)
    {
        const int limit = (int)(long.MaxValue / TimeSpan.TicksPerHour);
        var span = TimeSpan.FromHours(x == int.MinValue ? -limit : x == int.MaxValue ? limit : x);
        return Fold(span.Ticks, span.TotalHours);
    }

    public static int FractionalHours(int x)
    {
        var span = TimeSpan.FromHours(x % 71 * 0.12469);
        return Fold(span.Ticks, span.TotalHours);
    }

    public static int WholeMinutes(int x)
    {
        const long limit = (long.MaxValue / TimeSpan.TicksPerMinute);
        var span = TimeSpan.FromMinutes(x == int.MinValue ? -limit : x == int.MaxValue ? limit : x);
        return Fold(span.Ticks, span.TotalMinutes);
    }

    public static int FractionalMinutes(int x)
    {
        var span = TimeSpan.FromMinutes(x % 71 * 0.12469);
        return Fold(span.Ticks, span.TotalMinutes);
    }

    public static int WholeSeconds(int x)
    {
        const long limit = (long.MaxValue / TimeSpan.TicksPerSecond);
        var span = TimeSpan.FromSeconds(x == int.MinValue ? -limit : x == int.MaxValue ? limit : x);
        return Fold(span.Ticks, span.TotalSeconds);
    }

    public static int FractionalSeconds(int x)
    {
        var span = TimeSpan.FromSeconds(x % 71 * 0.12469);
        return Fold(span.Ticks, span.TotalSeconds);
    }

    public static int WholeMilliseconds(int x)
    {
        const long limit = (long.MaxValue / TimeSpan.TicksPerMillisecond);
        var span = TimeSpan.FromMilliseconds(x == int.MinValue ? -limit : x == int.MaxValue ? limit : x);
        return Fold(span.Ticks, span.TotalMilliseconds);
    }

    public static int FractionalMilliseconds(int x)
    {
        var span = TimeSpan.FromMilliseconds(x % 71 * 0.12469);
        return Fold(span.Ticks, span.TotalMilliseconds);
    }

    public static int WholeMicroseconds(int x)
    {
        const long limit = (long.MaxValue / TimeSpan.TicksPerMicrosecond);
        var span = TimeSpan.FromMicroseconds(x == int.MinValue ? -limit : x == int.MaxValue ? limit : x);
        return Fold(span.Ticks, span.TotalMicroseconds);
    }

    public static int FractionalMicroseconds(int x)
    {
        var span = TimeSpan.FromMicroseconds(x % 71 * 0.12469);
        return Fold(span.Ticks, span.TotalMicroseconds);
    }

    public static int DoubleLimit(int x)
    {
        const double limit = (double)long.MaxValue / TimeSpan.TicksPerMillisecond;
        var value = x == int.MinValue ? -limit : x == int.MaxValue ? limit : x * 0.00019;
        var span = TimeSpan.FromMilliseconds(value);
        return Fold(span.Ticks, span.TotalMilliseconds);
    }

    public static int SubTick(int x)
    {
        var value = x == int.MinValue ? -0.19 : x == int.MaxValue ? 0.19 : x * 0.09;
        var span = TimeSpan.FromMicroseconds(value);
        return Fold(span.Ticks, span.TotalNanoseconds);
    }

    public static int WholeRange(int x)
    {
        const long limit = long.MaxValue / TimeSpan.TicksPerSecond;
        long value = x == int.MinValue ? long.MinValue : x == int.MaxValue ? long.MaxValue : x * (limit + 1);
        try
        {
            return (int)TimeSpan.FromSeconds(value).Ticks;
        }
        catch (ArgumentOutOfRangeException)
        {
            return x ^ 93;
        }
    }

    public static int FractionalRange(int x)
    {
        double value = x == 0 ? double.NaN : x == -1 ? double.NegativeInfinity :
                       x == 1 ? double.PositiveInfinity : x;
        try
        {
            return (int)TimeSpan.FromDays(value).Ticks;
        }
        catch (ArgumentException)
        {
            return 79;
        }
        catch (OverflowException)
        {
            return x ^ 107;
        }
    }

    public static void Main()
    {
        if (Environment.Version.ToString() != "10.0.14" || IntPtr.Size != 8) throw new Exception();
        Console.Error.WriteLine(typeof(object).Assembly.Location);
        int[] inputs = [0, 1, -1, int.MinValue, int.MaxValue];
        Converter<int, int>[] methods = [
            WholeDays, FractionalDays,
            WholeHours, FractionalHours,
            WholeMinutes, FractionalMinutes,
            WholeSeconds, FractionalSeconds,
            WholeMilliseconds, FractionalMilliseconds,
            WholeMicroseconds, FractionalMicroseconds,
            DoubleLimit, SubTick, WholeRange, FractionalRange
        ];
        foreach (var run in methods)
            Console.WriteLine($"Entry\t{run.Method.Name}\t" + string.Join("\t", Array.ConvertAll(inputs, run)));
    }
}
