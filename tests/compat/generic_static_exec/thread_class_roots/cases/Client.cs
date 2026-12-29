using System;
using Shared;

public static class Guest
{
    private static WeakReference recycledObserver;
    private static WeakReference workerObserver;

    public static int SeedThreadString(int x)
    {
        Box<long>.ThreadText = "seed";
        return Box<long>.ThreadText.Length + x;
    }

    public static int InstallRecycledShared(int x)
    {
        var shared = new Gauge(x);
        Box<long>.Shared = shared;
        recycledObserver = new WeakReference(shared);
        return recycledObserver.IsAlive ? shared.Value : -1;
    }

    public static int CheckRecycledAlive(int x)
    {
        GC.Collect();
        return recycledObserver != null && recycledObserver.IsAlive ? 1 : 0;
    }

    public static int InstallLocals(int x)
    {
        var g1 = new Gauge(x);
        var g2 = new Gauge(x + 20);
        Box<int>.Local = g1;
        Box<Gauge>.ThreadItem = g1;
        Plain.Local = g2;
        return (ReferenceEquals(Box<int>.Local, Box<Gauge>.ThreadItem) ? 1000 : 0)
            + (ReferenceEquals(Box<int>.Local, Plain.Local) ? 100 : 0)
            + g1.Value;
    }

    public static int ReadLocals(int x)
    {
        GC.Collect();
        var a = Box<int>.Local;
        var b = Box<Gauge>.ThreadItem;
        var c = Plain.Local;
        int av = a == null ? 0 : a.Next.Value;
        int bv = b == null ? 0 : b.Value;
        int cv = c == null ? 0 : c.Next.Value;
        return av * 10000 + bv * 100 + cv;
    }

    public static int RefAssign(int x)
    {
        ref Gauge slot = ref (x == 0 ? ref Box<int>.Local : ref Plain.Local);
        GC.Collect();
        slot = new Gauge(x == 0 ? 41 : 42);
        return slot.Value;
    }

    public static int MutateViaRef(int x)
    {
        ref Gauge slot = ref Box<Gauge>.ThreadItem;
        GC.Collect();
        slot.Raise(x);
        return Box<int>.Local.Value;
    }

    public static int TouchInits(int x)
    {
        var a = InitBox<int>.Local;
        var b = InitBox<int>.Shared;
        var c = InitPlain.Local;
        var d = InitPlain.Shared;
        int av = a == null ? 0 : a.Value;
        int bv = b == null ? 0 : b.Value;
        int cv = c == null ? 0 : c.Value;
        int dv = d == null ? 0 : d.Value;
        return av * 1000000 + bv * 10000 + cv * 100 + dv;
    }

    public static int SetInitLocals(int x)
    {
        InitBox<int>.Local = new Gauge(x);
        InitPlain.Local = new Gauge(x + 1);
        return InitBox<int>.Local.Value * 100 + InitPlain.Local.Value;
    }

    public static int InstallWorkerObserved(int x)
    {
        var item = new Gauge(x);
        Box<int>.Local = item;
        Box<Gauge>.ThreadItem = item;
        Plain.Local = new Gauge(x + 3);
        workerObserver = new WeakReference(item);
        return workerObserver.IsAlive ? item.Value : -1;
    }

    // Deliberately touches NO Shared fields so peer GC runs before Store reclaims!
    public static int WorkerAlive(int x)
    {
        GC.Collect();
        return workerObserver != null && workerObserver.IsAlive ? 1 : 0;
    }

    public static int ReadFrozen(int x) => Box<int>.Frozen == null ? 1 : 0;

    public static int RejectStore(int x)
    {
        Box<int>.Local = null;
        return x;
    }

    public static int ClearWorkerRef(int x)
    {
        workerObserver = null;
        recycledObserver = null;
        return x;
    }
}
