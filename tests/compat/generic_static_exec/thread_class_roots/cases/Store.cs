using System;

namespace Shared;

public sealed class Gauge
{
    public int Value;
    public long Total;
    public Gauge Next;
    public readonly Gauge[] Links;

    public Gauge(int value)
    {
        Value = value;
        Total = ((long)value << 32) + 17;
        Next = this;
        Links = new Gauge[2];
        Links[0] = this;
    }

    public int Raise(int delta)
    {
        Value += delta;
        Total += delta;
        return Value;
    }
}

public static class Box<T>
{
    [ThreadStatic] public static string ThreadText;
    public static Gauge Shared;
    [ThreadStatic] public static Gauge Local;
    [ThreadStatic] public static T ThreadItem;
    [ThreadStatic] public static readonly Gauge Frozen;
}

public static class Plain
{
    [ThreadStatic] public static Gauge Local;
    public static Gauge Shared;
}

public static class InitBox<T>
{
    [ThreadStatic] public static Gauge Local;
    public static readonly Gauge Shared;

    static InitBox()
    {
        int ticket = ++Home.GenericStarts;
        Local = new Gauge(ticket * 10 + 1);
        Shared = new Gauge(ticket * 10 + 2);
        Local.Links[1] = Shared;
    }
}

public static class InitPlain
{
    [ThreadStatic] public static Gauge Local;
    public static readonly Gauge Shared;

    static InitPlain()
    {
        int ticket = ++Home.PlainStarts;
        Local = new Gauge(ticket * 30 + 1);
        Shared = new Gauge(ticket * 30 + 2);
        Local.Links[1] = Shared;
    }
}

public static class Home
{
    public static int GenericStarts;
    public static int PlainStarts;

    public static int Starts(int x) => GenericStarts * 100 + PlainStarts;

    public static int ReclaimPing(int x) => x + 1;

    public static int ReadRecycledShared(int x)
    {
        GC.Collect();
        var item = Box<long>.Shared;
        return item == null ? -1 : item.Next.Value;
    }

    public static int ClearRecycledShared(int x)
    {
        Box<long>.Shared = null;
        return x;
    }

    public static int ReadBoxLocal(int x)
    {
        GC.Collect();
        var item = Box<int>.Local;
        if (item == null) return -1;
        return item.Next.Value * 100 + (int)(item.Total >> 32) * 10 + (ReferenceEquals(item.Links[0], item) ? 1 : 0);
    }

    public static int ReadTypedItem(int x)
    {
        var item = Box<Gauge>.ThreadItem;
        if (item == null) return -1;
        return item.Value + (ReferenceEquals(item, Box<int>.Local) ? 1000 : 0);
    }

    public static int ReadPlainLocal(int x)
    {
        GC.Collect();
        var item = Plain.Local;
        return item == null ? -1 : item.Next.Value;
    }

    public static int ReadInitBox(int x)
    {
        var local = InitBox<int>.Local;
        var shared = InitBox<int>.Shared;
        int lv = local == null ? 0 : local.Value;
        int sv = shared == null ? 0 : shared.Value;
        int linked = local != null && ReferenceEquals(local.Links[1], shared) ? 1 : 0;
        return lv * 1000 + sv * 10 + linked;
    }

    public static int ReadInitPlain(int x)
    {
        var local = InitPlain.Local;
        var shared = InitPlain.Shared;
        int lv = local == null ? 0 : local.Value;
        int sv = shared == null ? 0 : shared.Value;
        int linked = local != null && ReferenceEquals(local.Links[1], shared) ? 1 : 0;
        return lv * 1000 + sv * 10 + linked;
    }

    public static int ClearAllLocals(int x)
    {
        Box<int>.Local = null;
        Box<Gauge>.ThreadItem = null;
        Plain.Local = null;
        InitBox<int>.Local = null;
        InitPlain.Local = null;
        return x;
    }

    public static int Collect(int x)
    {
        GC.Collect();
        return (int)GC.GetTotalMemory(false);
    }
}
