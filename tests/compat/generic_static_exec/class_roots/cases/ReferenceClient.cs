using System;
using Shared;

public static class Guest
{
    private static WeakReference observer;
    private static object saved;

    public static int Retain(int x)
    {
        saved = Box<int>.Current;
        return ReferenceEquals(saved, Box<Gauge>.Value) ? 1 : 0;
    }

    public static int Release(int x)
    {
        int result = saved == null ? -1 : 1;
        saved = null;
        return result;
    }

    public static int Inspect(int x)
    {
        GC.Collect();
        var value = Box<int>.Current;
        if (value == null) return -1;
        return value.Value + ((int)value.Total * 100) + ((int)(value.Total >> 32) * 10000)
            + ((int)value.Scale * 10) + ((int)value.Weight * 1000);
    }

    public static int Aliases(int x)
    {
        var typed = Box<Gauge>.Value;
        return (ReferenceEquals(typed, Box<int>.Current) ? 1000 : 0)
            + (ReferenceEquals(typed, Box<double>.Current) ? 100 : 0)
            + (typed == null ? -1 : typed.Value);
    }

    public static int Make(int x)
    {
        var first = new Gauge(x);
        Box<int>.Current = first;
        Box<double>.Current = new Gauge(x);
        Box<Gauge>.Value = first;
        observer = new WeakReference(first);
        return Aliases(0);
    }

    public static int Observe(int x)
    {
        observer = new WeakReference(Box<int>.Current);
        return observer.IsAlive ? 1 : 0;
    }

    public static int Alive(int x)
    {
        GC.Collect();
        return observer.IsAlive ? 1 : 0;
    }

    public static int Shift(int x)
    {
        var current = Box<Gauge>.Value;
        current.Raise(x);
        ref int item = ref current.Value;
        GC.Collect();
        item += 2;
        return Inspect(0);
    }

    public static int Copy(int x)
    {
        ref Gauge slot = ref (x == 0 ? ref Box<int>.Current : ref Box<double>.Current);
        GC.Collect();
        slot = Box<Gauge>.Value;
        return ReferenceEquals(slot, Box<Gauge>.Value) ? 1 : 0;
    }

    public static int Remove(int x)
    {
        Box<int>.Current = null;
        Box<double>.Current = null;
        return x;
    }

    public static int Drop(int x)
    {
        Box<Gauge>.Value = null;
        return x;
    }

    public static int Fault(int x)
    {
        Box<int>.Current.Value += 3;
        return 12 / x;
    }

    public static int Unsupported(int x)
    {
        Box<int>.Current = null;
        Box<Nested>.Value = new Nested();
        return x;
    }

    public static int OtherValue(int x)
    {
        var value = Box<Other>.Value;
        if (value == null) Box<Other>.Value = new Other(x);
        return Box<Other>.Value.Value;
    }

    public static int RejectStore(int x)
    {
        Box<int>.Current = null;
        return x;
    }

    public static int ReadFrozen(int x) => Box<int>.Frozen == null ? 1 : 0;

    public static int PlainShift(int x)
    {
        GC.Collect();
        var value = Plain.Current;
        if (value == null) return -1;
        return value.Raise(x);
    }

    public static int PlainAlias(int x)
    {
        Box<int>.Current = Plain.Current;
        return ReferenceEquals(Plain.Current, Box<int>.Current) ? 1 : 0;
    }
}
