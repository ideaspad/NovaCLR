using System;

public static class Entry
{
    public static int Components(int x)
    {
        var value = new TimeSpan((long)x * 1234567L - 89012345L);
        return value.Days ^ value.Hours ^ value.Minutes ^ value.Seconds ^
               value.Milliseconds ^ value.Microseconds ^ value.Nanoseconds;
    }

    public static int Totals(int x)
    {
        var value = new TimeSpan((long)x * 1234567L - 89012345L);
        return (int)value.TotalDays ^ (int)value.TotalHours ^ (int)value.TotalMinutes ^
               (int)value.TotalSeconds ^ (int)value.TotalMilliseconds ^ (int)value.TotalMicroseconds ^
               (int)value.TotalNanoseconds;
    }

    public static int Equal(int x)
    {
        var left = new TimeSpan((long)x * 1234567L);
        var right = new TimeSpan(x == 0 ? 0L : 98765L);
        return left == right ? x : ~x;
    }

    public static int Other(int x)
    {
        var left = new TimeSpan((long)x * 1234567L);
        var right = new TimeSpan(x == 0 ? 0L : 98765L);
        return left != right ? x : ~x;
    }

    public static int Less(int x)
    {
        var left = new TimeSpan((long)x * 1234567L);
        var right = new TimeSpan(x == 0 ? 0L : 98765L);
        return left < right ? x : ~x;
    }

    public static int AtMost(int x)
    {
        var left = new TimeSpan((long)x * 1234567L);
        var right = new TimeSpan(x == 0 ? 0L : 98765L);
        return left <= right ? x : ~x;
    }

    public static int Greater(int x)
    {
        var left = new TimeSpan((long)x * 1234567L);
        var right = new TimeSpan(x == 0 ? 0L : 98765L);
        return left > right ? x : ~x;
    }

    public static int AtLeast(int x)
    {
        var left = new TimeSpan((long)x * 1234567L);
        var right = new TimeSpan(x == 0 ? 0L : 98765L);
        return left >= right ? x : ~x;
    }

    public static int Compare(int x)
    {
        var left = new TimeSpan((long)x * 1234567L);
        var right = new TimeSpan(x == 0 ? 0L : 98765L);
        return TimeSpan.Compare(left, right);
    }

    public static int CompareTo(int x)
    {
        var left = new TimeSpan((long)x * 1234567L);
        var right = new TimeSpan(x == 0 ? 0L : 98765L);
        return left.CompareTo(right);
    }

    public static int Same(int x)
    {
        var left = new TimeSpan((long)x * 1234567L);
        var right = new TimeSpan(x == 0 ? 0L : 98765L);
        return TimeSpan.Equals(left, right) ? x : ~x;
    }

    public static int InstanceSame(int x)
    {
        var left = new TimeSpan((long)x * 1234567L);
        var right = new TimeSpan(x == 0 ? 0L : 98765L);
        return left.Equals(right) ? x : ~x;
    }

    public static int Plus(int x)
    {
        var left = new TimeSpan((long)x * 1234567L);
        return (int)(+left).Ticks;
    }

    public static int From(int x)
    {
        return (int)TimeSpan.FromTicks((long)x * 1234567L).Ticks;
    }

    public static int Add(int x)
    {
        var left = new TimeSpan((long)x * 1234567L);
        var right = new TimeSpan(x == 0 ? 0L : 98765L);
        return (int)(left + right).Ticks;
    }

    public static int Subtract(int x)
    {
        var left = new TimeSpan((long)x * 1234567L);
        var right = new TimeSpan(x == 0 ? 0L : 98765L);
        return (int)(left - right).Ticks;
    }

    public static int Negate(int x)
    {
        var left = new TimeSpan((long)x * 1234567L);
        return (int)(-left).Ticks;
    }

    public static int Duration(int x)
    {
        var left = new TimeSpan((long)x * 1234567L);
        return (int)left.Duration().Ticks;
    }

    public static int Ratio(int x)
    {
        var left = new TimeSpan((long)x * 1234567L);
        var right = new TimeSpan(x == 0 ? 0L : 98765L);
        return (int)(left / right);
    }

    public static int InstanceAdd(int x)
    {
        var left = new TimeSpan((long)x * 1234567L);
        var right = new TimeSpan(x == 0 ? 0L : 98765L);
        return (int)left.Add(right).Ticks;
    }

    public static int InstanceSubtract(int x)
    {
        var left = new TimeSpan((long)x * 1234567L);
        var right = new TimeSpan(x == 0 ? 0L : 98765L);
        return (int)left.Subtract(right).Ticks;
    }

    public static int InstanceNegate(int x)
    {
        var left = new TimeSpan((long)x * 1234567L);
        return (int)left.Negate().Ticks;
    }

    public static int AddLimit(int x)
    {
        var left = new TimeSpan(long.MaxValue);
        try
        {
            return (int)(left + new TimeSpan((long)x)).Ticks;
        }
        catch (OverflowException)
        {
            return x ^ 0x4552;
        }
    }

    public static int SubtractLimit(int x)
    {
        var left = new TimeSpan(long.MinValue);
        try
        {
            return (int)(left - new TimeSpan((long)x)).Ticks;
        }
        catch (OverflowException)
        {
            return x ^ 0x4552;
        }
    }

    public static int NegateLimit(int x)
    {
        var left = new TimeSpan(x < 0 ? long.MinValue : (long)x);
        try
        {
            return (int)(-left).Ticks;
        }
        catch (OverflowException)
        {
            return x ^ 0x4552;
        }
    }

    public static int DurationLimit(int x)
    {
        var left = new TimeSpan(x < 0 ? long.MinValue : (long)x);
        try
        {
            return (int)left.Duration().Ticks;
        }
        catch (OverflowException)
        {
            return x ^ 0x4552;
        }
    }

    public static void Main()
    {
        if (Environment.Version.ToString() != "10.0.14" || IntPtr.Size != 8) throw new Exception();
        Console.Error.WriteLine(typeof(object).Assembly.Location);
        int[] inputs = [0, 1, -1, int.MinValue, int.MaxValue];
        Converter<int, int>[] methods = [
            Components, Totals, Equal, Other, Less, AtMost,
            Greater, AtLeast, Compare, CompareTo, Same, InstanceSame,
            Plus, From, Add, Subtract, Negate, Duration,
            Ratio, InstanceAdd, InstanceSubtract, InstanceNegate, AddLimit, SubtractLimit,
            NegateLimit, DurationLimit
        ];
        foreach (var run in methods)
            Console.WriteLine($"Entry\t{run.Method.Name}\t" + string.Join("\t", Array.ConvertAll(inputs, run)));
    }
}
