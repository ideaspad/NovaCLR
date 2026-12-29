using System;
using System.Runtime.CompilerServices;

public static class IntervalCases
{
    [MethodImpl(MethodImplOptions.NoInlining)]
    private static int Fold(TimeSpan value)
    {
        long bits = value.Ticks;
        return unchecked((int)(bits ^ (bits >> 32)));
    }

    public static int Construct(int x)
    {
        int n = x % 211;
        var ticks = new TimeSpan((long)x * 177);
        var hms = new TimeSpan(n, -2, 3);
        var days = new TimeSpan(n, 1, 2, -3);
        var millis = new TimeSpan(n, -4, 5, 6, 765);
        var micros = new TimeSpan(n, 7, 8, 9, 11, -543);
        return Fold(ticks) ^ Fold(hms) ^ Fold(days) ^ Fold(millis) ^ Fold(micros);
    }

    public static int Components(int x)
    {
        var t = new TimeSpan(x % 53, 3, 7, 29, 271, 839) + TimeSpan.FromTicks(-7);
        if (x < 0) t = -t;
        return t.Days + 3 * t.Hours + 5 * t.Minutes + 7 * t.Seconds +
               11 * t.Milliseconds + 13 * t.Microseconds + 17 * t.Nanoseconds;
    }

    public static int Totals(int x)
    {
        var t = TimeSpan.FromTicks((long)x * 211 - 13);
        long ticks = t.Ticks;
        int result = 0;
        if (t.TotalDays == ticks / 864000000000d) result |= 1;
        if (t.TotalHours == ticks / 36000000000d) result |= 2;
        if (t.TotalMinutes == ticks / 600000000d) result |= 4;
        if (t.TotalSeconds == ticks / 10000000d) result |= 8;
        if (t.TotalMilliseconds == ticks / 10000d) result |= 16;
        if (t.TotalMicroseconds == ticks / 10d) result |= 32;
        if (t.TotalNanoseconds == ticks * 100d) result |= 64;
        return x ^ result;
    }

    public static int IntegralFactories(int x)
    {
        int v = x % 319;
        long n = v;
        var t = TimeSpan.FromDays(v) + TimeSpan.FromHours(v) + TimeSpan.FromMinutes(n)
              + TimeSpan.FromSeconds(n) + TimeSpan.FromMilliseconds(n) + TimeSpan.FromMicroseconds(n);
        return Fold(t);
    }

    public static int CompositeFactories(int x)
    {
        int v = x % 319;
        var a = TimeSpan.FromDays(v, 2, -3, 4, 5, 6);
        var b = TimeSpan.FromHours(v, -7, 8, 9, 10);
        var c = TimeSpan.FromMinutes(v, 11, 12, 13);
        var d = TimeSpan.FromSeconds(v, 14, -15);
        var e = TimeSpan.FromMilliseconds(v, 16);
        return Fold(a + b + c + d + e);
    }

    public static int FractionalFactories(int x)
    {
        double n = (x % 317) / 7.0 + 0.00016;
        return Fold(TimeSpan.FromDays(n)) ^ Fold(TimeSpan.FromHours(n)) ^
               Fold(TimeSpan.FromMinutes(n)) ^ Fold(TimeSpan.FromSeconds(n)) ^
               Fold(TimeSpan.FromMilliseconds(n)) ^ Fold(TimeSpan.FromMicroseconds(n));
    }

    public static int Scale(int x)
    {
        var t = TimeSpan.FromTicks((x % 317) * 2L + 1);
        var u = t.Multiply(0.5);
        var v = t.Divide(2.0);
        if (u != v || u != t * 0.5 || v != 0.5 * t || v != t / 2.0) return 1;
        var unit = TimeSpan.FromTicks(5);
        if (t.Divide(unit) != t / unit) return 2;
        return Fold(u) ^ Fold(t / -0.3);
    }

    public static int Compare(int x)
    {
        var t = TimeSpan.FromTicks(x);
        var z = TimeSpan.Zero;
        int result = t.CompareTo(z) + 17 * TimeSpan.Compare(t, z);
        if (t == z) result += 2;
        if (t != z) result += 4;
        if (t < z) result += 8;
        if (t > z) result += 16;
        if (t <= z) result += 32;
        if (t >= z) result += 64;
        if (TimeSpan.Equals(t, z) && t.Equals(z)) result += 128;
        return result;
    }

    public static int Arithmetic(int x)
    {
        var a = new TimeSpan(x);
        var b = TimeSpan.FromTicks(9999);
        if (a.Add(b) != a + b || a.Subtract(b) != a - b) return 1;
        if (a.Negate() != -a || +a != a) return 2;
        return Fold(a.Duration()) ^ Fold(a - b);
    }

    public static int Overrides(int x)
    {
        var value = TimeSpan.FromTicks((long)x * 100000000 + 3);
        return value.GetHashCode() ^ value.ToString().Length;
    }

    public static int Endpoints(int x)
    {
        var min = TimeSpan.MinValue;
        var max = TimeSpan.MaxValue;
        var zero = TimeSpan.Zero;
        int mask = 0;
        if (min.ToString() == "-10675199.02:48:05.4775808") mask |= 1;
        if (max.ToString() == "10675199.02:48:05.4775807") mask |= 2;
        if (zero.ToString() == "00:00:00") mask |= 4;
        if (max.TotalMilliseconds == 922337203685477d) mask |= 8;
        if (min.TotalMilliseconds == -922337203685477d) mask |= 16;
        if (TimeSpan.FromMicroseconds(-922337203685477580L) - TimeSpan.FromTicks(8) == min) mask |= 32;
        return x ^ mask;
    }

    public static int Overflow(int x)
    {
        int mask = 0;
        var min = TimeSpan.MinValue;
        var max = TimeSpan.MaxValue;
        var one = TimeSpan.FromTicks(1);
        try { _ = max + one; } catch (OverflowException) { mask |= 1; }
        try { _ = min.Subtract(one); } catch (OverflowException) { mask |= 2; }
        try { _ = min.Duration(); } catch (OverflowException) { mask |= 4; }
        try { _ = min.Negate(); } catch (OverflowException) { mask |= 8; }
        try { _ = one / 0.0; } catch (OverflowException) { mask |= 16; }
        try { _ = TimeSpan.Zero / 0.0; } catch (OverflowException) { mask |= 32; }
        if (min / -1.0 == max) mask |= 64;
        return x ^ mask;
    }

    public static int InvalidFactories(int x)
    {
        int mask = 0;
        try { _ = TimeSpan.FromDays(int.MaxValue); } catch (ArgumentOutOfRangeException) { mask |= 1; }
        try { _ = TimeSpan.FromSeconds(long.MinValue); } catch (ArgumentOutOfRangeException) { mask |= 2; }
        try { _ = new TimeSpan(int.MaxValue, 0, 0); } catch (ArgumentOutOfRangeException) { mask |= 4; }
        try { _ = TimeSpan.FromMinutes(double.NaN); } catch (ArgumentException) { mask |= 8; }
        try { _ = TimeSpan.FromHours(double.PositiveInfinity); } catch (OverflowException) { mask |= 16; }
        var zero = TimeSpan.Zero;
        try { _ = zero.Multiply(double.NaN); }
        catch (ArgumentException e) { if (e.ParamName == "factor") mask |= 32; }
        try { _ = zero.Divide(double.NaN); }
        catch (ArgumentException e) { if (e.ParamName == "divisor") mask |= 64; }
        return x ^ mask;
    }
}
