using System;

public static class Entry
{
    private static TimeSpan Left(int x) =>
        new TimeSpan(x == int.MinValue ? -12345678901234L :
                     x == int.MaxValue ? 12345678901234L :
                     (long)x * 1234567L - 890123L);

    private static TimeSpan Right(int x) =>
        new TimeSpan(x == 0 ? -890123L :
                     x == int.MinValue ? 98765432101L :
                     x == int.MaxValue ? -98765432101L :
                     (long)x * 98765L + 4321L);

    private static int Fold(long ticks) =>
        unchecked((int)ticks * 31 ^ (int)(ticks >> 32));

    public static int AddOp(int x) => Fold((Left(x) + Right(x)).Ticks);
    public static int AddMethod(int x) => Fold(Left(x).Add(Right(x)).Ticks);
    public static int SubOp(int x) => Fold((Left(x) - Right(x)).Ticks);
    public static int SubMethod(int x) => Fold(Left(x).Subtract(Right(x)).Ticks);
    public static int NegateOp(int x) => Fold((-Left(x)).Ticks);
    public static int NegateMethod(int x) => Fold(Left(x).Negate().Ticks);
    public static int PlusOp(int x) => Fold((+Left(x)).Ticks);
    public static int DurationMethod(int x) => Fold(Left(x).Duration().Ticks);

    public static int NegateMinValue(int x)
    {
        var value = x <= 0 ? TimeSpan.MinValue : new TimeSpan((long)x * 1000L);
        try { return Fold(value.Negate().Ticks); }
        catch (OverflowException e) { return e.HResult ^ (e.Message.Length << 4) ^ x; }
    }

    public static int NegateOpMinValue(int x)
    {
        var value = x <= 0 ? TimeSpan.MinValue : new TimeSpan((long)x * 1000L);
        try { return Fold((-value).Ticks); }
        catch (OverflowException e) { return e.HResult ^ (e.Message.Length << 4) ^ x; }
    }

    public static int DurationMinValue(int x)
    {
        var value = x <= 0 ? TimeSpan.MinValue : new TimeSpan(-(long)x * 1000L);
        try { return Fold(value.Duration().Ticks); }
        catch (OverflowException e) { return e.HResult ^ (e.Message.Length << 4) ^ x; }
    }

    public static int AddOverflow(int x)
    {
        var edge = x < 0 ? TimeSpan.MinValue : TimeSpan.MaxValue;
        var delta = new TimeSpan(x == 0 ? 0L : x < 0 ? -1L : 1L);
        try
        {
            var sum = (x & 1) == 0 ? edge.Add(delta) : (edge + delta);
            return Fold(sum.Ticks);
        }
        catch (OverflowException e) { return e.HResult ^ (e.Message.Length << 4) ^ x; }
    }

    public static int SubOverflow(int x)
    {
        var edge = x < 0 ? TimeSpan.MaxValue : TimeSpan.MinValue;
        var delta = new TimeSpan(x == 0 ? 0L : x < 0 ? -1L : 1L);
        try
        {
            var diff = (x & 1) == 0 ? edge.Subtract(delta) : (edge - delta);
            return Fold(diff.Ticks);
        }
        catch (OverflowException e) { return e.HResult ^ (e.Message.Length << 4) ^ x; }
    }

    public static int FromTicksCase(int x)
    {
        long ticks = x == int.MinValue ? long.MinValue : x == int.MaxValue ? long.MaxValue : (long)x * 7654321L;
        return Fold(TimeSpan.FromTicks(ticks).Ticks);
    }

    public static int FromSecondsLong(int x)
    {
        const long limit = long.MaxValue / TimeSpan.TicksPerSecond;
        long seconds = x == int.MinValue ? -limit - 1 :
                       x == int.MaxValue ? limit + 1 :
                       x == -1 ? -limit : x == 1 ? limit : 42L;
        try { return Fold(TimeSpan.FromSeconds(seconds).Ticks); }
        catch (ArgumentOutOfRangeException e) { return e.HResult ^ (e.Message.Length << 4) ^ x; }
    }

    public static int FromSecondsDouble(int x)
    {
        double seconds = x == 0 ? double.NaN :
                         x == -1 ? double.NegativeInfinity :
                         x == 1 ? double.PositiveInfinity :
                         x == int.MinValue ? -922337203686.0 : 123.456;
        try { return Fold(TimeSpan.FromSeconds(seconds).Ticks); }
        catch (ArgumentException e) { return e.HResult ^ (e.Message.Length << 4) ^ 17; }
        catch (OverflowException e) { return e.HResult ^ (e.Message.Length << 4) ^ x; }
    }

    public static int FromMillisLong(int x)
    {
        const long limit = long.MaxValue / TimeSpan.TicksPerMillisecond;
        long ms = x == int.MinValue ? -limit - 1 :
                  x == int.MaxValue ? limit + 1 :
                  x == -1 ? -limit : x == 1 ? limit : 1250L;
        try { return Fold(TimeSpan.FromMilliseconds(ms).Ticks); }
        catch (ArgumentOutOfRangeException e) { return e.HResult ^ (e.Message.Length << 4) ^ x; }
    }

    public static int FromMillisDouble(int x)
    {
        const double maxMs = (double)long.MaxValue / TimeSpan.TicksPerMillisecond;
        double ms = x == 0 ? double.NaN :
                    x == -1 ? double.NegativeInfinity :
                    x == 1 ? double.PositiveInfinity :
                    x == int.MaxValue ? maxMs : -123.75;
        try { return Fold(TimeSpan.FromMilliseconds(ms).Ticks); }
        catch (ArgumentException e) { return e.HResult ^ (e.Message.Length << 4) ^ 29; }
        catch (OverflowException e) { return e.HResult ^ (e.Message.Length << 4) ^ x; }
    }

    public static int FromUnitsCompound(int x)
    {
        var a = TimeSpan.FromDays(x % 31);
        var b = TimeSpan.FromHours(x % 23);
        var c = TimeSpan.FromMinutes((long)(x % 59));
        var d = TimeSpan.FromMicroseconds((long)(x % 997));
        var e = TimeSpan.FromMilliseconds((long)(x % 500), (long)(x % 1000));
        return Fold((a + b + c + d + e).Ticks);
    }

    public static int CompareAll(int x)
    {
        var a = Left(x);
        var b = Right(x);
        object boxed = b;
        GC.Collect();
        int c1 = TimeSpan.Compare(a, b);
        int c2 = a.CompareTo(b);
        int c3 = a.CompareTo(boxed);
        int c4 = a.CompareTo(null);
        return (c1 + 2) | ((c2 + 2) << 3) | ((c3 + 2) << 6) | ((c4 + 2) << 9);
    }

    public static int CompareObjectFault(int x)
    {
        var a = Left(x);
        try { return a.CompareTo((object)(x == 0 ? "wrong" : (object)x)); }
        catch (ArgumentException e) { return e.HResult ^ (e.Message.Length << 4) ^ x; }
    }

    public static int EqualsAll(int x)
    {
        var a = Left(x);
        var b = x == 0 ? a : Right(x);
        object boxed = b;
        GC.Collect();
        int mask = 0;
        if (TimeSpan.Equals(a, b)) mask |= 1;
        if (a.Equals(b)) mask |= 2;
        if (a.Equals(boxed)) mask |= 4;
        if (a.Equals(null)) mask |= 8;
        if (a.Equals((object)x)) mask |= 16;
        return mask;
    }

    public static int RelationalOps(int x)
    {
        var a = Left(x);
        var b = x == 0 ? a : Right(x);
        int mask = 0;
        if (a == b) mask |= 1;
        if (a != b) mask |= 2;
        if (a < b) mask |= 4;
        if (a <= b) mask |= 8;
        if (a > b) mask |= 16;
        if (a >= b) mask |= 32;
        return mask;
    }

    public static int HashAndProps(int x)
    {
        var a = Left(x);
        int h = a.GetHashCode();
        int parts = a.Days ^ a.Hours ^ a.Minutes ^ a.Seconds ^
                    a.Milliseconds ^ a.Microseconds ^ a.Nanoseconds;
        int totals = (int)a.TotalSeconds ^ (int)a.TotalMilliseconds;
        return h ^ parts ^ totals;
    }

    public static void Main()
    {
        if (Environment.Version.ToString() != "10.0.14" || IntPtr.Size != 8) throw new Exception();
        Console.Error.WriteLine(typeof(object).Assembly.Location);
        int[] inputs = [0, 1, -1, int.MinValue, int.MaxValue];
        Converter<int, int>[] methods = [
            AddOp, AddMethod, SubOp, SubMethod, NegateOp, NegateMethod, PlusOp, DurationMethod,
            NegateMinValue, NegateOpMinValue, DurationMinValue, AddOverflow, SubOverflow,
            FromTicksCase, FromSecondsLong, FromSecondsDouble, FromMillisLong, FromMillisDouble,
            FromUnitsCompound, CompareAll, CompareObjectFault, EqualsAll, RelationalOps, HashAndProps
        ];
        foreach (var run in methods)
            Console.WriteLine($"Entry\t{run.Method.Name}\t" + string.Join("\t", Array.ConvertAll(inputs, run)));
    }
}
