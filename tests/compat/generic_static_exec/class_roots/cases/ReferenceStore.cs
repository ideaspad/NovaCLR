using System;

namespace Shared;

public sealed class Gauge
{
    public int Value;
    public long Total;
    public float Weight;
    public double Scale;

    public Gauge(int value)
    {
        Value = value;
        Total = ((long)value << 32) + 31;
        Weight = value;
        Scale = value;
    }

    public int Raise(int delta)
    {
        Value += delta;
        Total += delta;
        Weight += delta;
        Scale += delta;
        return Value;
    }
}

public sealed class Other
{
    public int Value;
    public Other(int value) => Value = value;
}

public sealed class Nested
{
    public Gauge[][] Levels;
}

public static class Box<T>
{
    public static T Value;
    public static Gauge Current;
    public static readonly Gauge Frozen;
}

public static class Plain
{
    public static Gauge Current;
}

public static class Home
{
    private static WeakReference observer;

    public static int Inspect(int x)
    {
        GC.Collect();
        Gauge current = Box<int>.Current;
        if (current == null) return -1;
        return current.Value + ((int)current.Total * 100) + ((int)(current.Total >> 32) * 10000)
            + ((int)current.Scale * 10) + ((int)current.Weight * 1000);
    }

    public static int Aliases(int x)
    {
        Gauge typed = Box<Gauge>.Value;
        return (ReferenceEquals(typed, Box<int>.Current) ? 1000 : 0)
            + (ReferenceEquals(typed, Box<double>.Current) ? 100 : 0)
            + (typed == null ? -1 : typed.Value);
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

    public static int Make(int x)
    {
        Gauge value = new Gauge(x);
        Box<int>.Current = value;
        Box<double>.Current = value;
        Box<Gauge>.Value = value;
        return Observe(0);
    }

    public static int Shift(int x)
    {
        Box<Gauge>.Value.Raise(x);
        return Inspect(0);
    }

    public static int Clear(int x)
    {
        Box<int>.Current = null;
        Box<double>.Current = null;
        Box<Gauge>.Value = null;
        return x;
    }

    public static int Publish(int x)
    {
        Plain.Current = new Gauge(x);
        return Plain.Current.Value;
    }

    public static int PlainRead(int x)
    {
        GC.Collect();
        return Plain.Current == null ? -1 : Plain.Current.Value;
    }
}
