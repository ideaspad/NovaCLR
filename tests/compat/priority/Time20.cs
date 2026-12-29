#nullable disable
using System;
using System.Runtime.CompilerServices;

public static class IntervalObjectCases
{
    private static TimeSpan Sample(int x)
    {
        if (x == int.MinValue) return TimeSpan.MinValue;
        if (x == int.MaxValue) return TimeSpan.MaxValue;
        return TimeSpan.FromTicks((long)x << 32);
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static object Boxed(int x) => Sample(x);

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static int Classify(object value) =>
        value is TimeSpan t ? t.GetHashCode() : 42;

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static TimeSpan Unbox(object value) => (TimeSpan)value;

    public static int Copy(int x)
    {
        var original = Sample(x);
        object box = original;
        original = TimeSpan.FromDays(3);
        GC.Collect();
        var copy = Unbox(box);
        if (copy == original) return 1;
        if (copy != Sample(x)) return 2;
        return copy.GetHashCode() ^ x;
    }

    public static int ExactType(int x)
    {
        var value = Sample(x);
        if (Classify(value.Ticks) != 42 || Classify((ulong)value.Ticks) != 42) return 1;
        if (Classify(x) != 42 || Classify(null) != 42 || Classify("TimeSpan") != 42) return 2;
        return Classify(Boxed(x)) ^ 17;
    }

    public static int Compare(int x)
    {
        var value = Sample(x);
        object a = Boxed(x);
        object b = TimeSpan.Zero;
        int result = 0;
        if (value.CompareTo(a) == 0) result |= 1;
        if (value.CompareTo(b) == value.CompareTo(TimeSpan.Zero)) result |= 2;
        if (value.CompareTo(null) == 1) result |= 4;
        try { _ = value.CompareTo((object)value.Ticks); }
        catch (ArgumentException e) { if (e.ParamName == null) result |= 8; }
        try { _ = value.CompareTo("00:00:00"); }
        catch (ArgumentException) { result |= 16; }
        return result ^ x;
    }

    public static int Equal(int x)
    {
        var value = Sample(x);
        object a = Boxed(x);
        object b = Boxed(x);
        object c = Boxed(x == 0 ? 1 : 0);
        int result = 0;
        if (value.Equals(a) && !value.Equals(c)) result |= 1;
        if (!value.Equals(null) && !value.Equals((object)value.Ticks)) result |= 2;
        if (!value.Equals("00:00:00") && !value.Equals((object)x)) result |= 4;
        if (a.Equals(b) && object.Equals(a, b) && !object.Equals(b, c)) result |= 8;
        if (!object.ReferenceEquals(a, b) && object.ReferenceEquals(a, a)) result |= 16;
        if (!object.Equals(a, value.Ticks) && !object.Equals(value.Ticks, a)) result |= 32;
        return result ^ x;
    }

    public static int ArrayRoot(int x)
    {
        var value = Sample(x);
        var entries = new object[] { Boxed(x), value.Ticks, null };
        entries[2] = entries[0];
        entries[0] = null;
        GC.Collect(0);
        GC.Collect();
        if (entries[1] is TimeSpan || entries[2] is long) return 1;
        var copy = (TimeSpan)entries[2];
        return copy == value ? copy.GetHashCode() ^ 37 : 2;
    }

    public static int WrongType(int x)
    {
        var ticks = Sample(x).Ticks;
        int result = 0;
        try { _ = Unbox(ticks); } catch (InvalidCastException) { result |= 1; }
        try { _ = Unbox((ulong)ticks); } catch (InvalidCastException) { result |= 2; }
        try { _ = (long)Boxed(x); } catch (InvalidCastException) { result |= 4; }
        try { _ = (ulong)Boxed(x); } catch (InvalidCastException) { result |= 8; }
        try { _ = Unbox(null); } catch (NullReferenceException) { result |= 16; }
        return x ^ result;
    }

    public static int TypeIdentity(int x)
    {
        object value = Boxed(x);
        if (value.GetType() != typeof(TimeSpan)) return 1;
        if (value.GetType() == typeof(long)) return 2;
        if (value is long || value is ulong) return 3;
        return ((TimeSpan)value).GetHashCode() ^ x;
    }

    public static int ReadOnlyFields(int x)
    {
        int mask = 0;
        if (TimeSpan.MaxValue.Ticks == long.MaxValue) mask |= 1;
        if (TimeSpan.MinValue.Ticks == long.MinValue) mask |= 2;
        if (TimeSpan.Zero.TotalMilliseconds == 0.0) mask |= 4;
        if (TimeSpan.Zero.Equals((object)TimeSpan.Zero)) mask |= 8;
        if (TimeSpan.MaxValue.CompareTo((object)TimeSpan.MinValue) == 1) mask |= 16;
        try { _ = TimeSpan.MinValue.Duration(); } catch (OverflowException) { mask |= 32; }
        if (TimeSpan.Zero.ToString() == "00:00:00") mask |= 64;
        return x ^ mask;
    }
}
