using System;
using System.Runtime.CompilerServices;
using System.Runtime.InteropServices;

internal sealed class Job
{
    internal static int Count;
    internal static int Last;
    internal int Code;
    internal Job(int code) => Code = code;

    ~Job()
    {
        Last = Code;
        if (++Count == 1) GC.ReRegisterForFinalize(this);
    }
}

public static class HandleRounds
{
    private static object strong;
    private static object weak;
    private static object longer;

    private static void Drain()
    {
        GC.Collect();
        GC.WaitForPendingFinalizers();
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static void Save(object value)
    {
        strong = GCHandle.Alloc(value);
        weak = GCHandle.Alloc(value, GCHandleType.Weak);
        longer = GCHandle.Alloc(value, GCHandleType.WeakTrackResurrection);
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static bool Read(bool shortLive, bool longLive)
    {
        var first = (GCHandle)weak;
        var second = (GCHandle)longer;
        return (first.Target != null) == shortLive && (second.Target != null) == longLive &&
               (!shortLive || first.Target == second.Target);
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static void Drop()
    {
        var owner = (GCHandle)strong;
        owner.Free();
        strong = null;
    }

    private static void Clear()
    {
        var first = (GCHandle)weak;
        var second = (GCHandle)longer;
        first.Free();
        second.Free();
        weak = longer = null;
    }

    public static int Array(int x)
    {
        var array = new object[] { x, null };
        strong = GCHandle.Alloc(array);
        weak = GCHandle.Alloc(array, GCHandleType.Weak);
        longer = GCHandle.Alloc(array, GCHandleType.WeakTrackResurrection);
        Drain();
        if (!Read(true, true)) return -3;
        Drop();
        Clear();
        return x ^ 17;
    }

    public static int Single(int x)
    {
        var array = new float[] { 1.5f };
        strong = GCHandle.Alloc(array);
        weak = GCHandle.Alloc(array, GCHandleType.Weak);
        longer = GCHandle.Alloc(array, GCHandleType.WeakTrackResurrection);
        Drain();
        if (!Read(true, true)) return -3;
        Drop();
        Clear();
        return x ^ 23;
    }

    public static int Unsigned(int x)
    {
        var array = new uint[] { (uint)x };
        strong = GCHandle.Alloc(array);
        weak = GCHandle.Alloc(array, GCHandleType.Weak);
        longer = GCHandle.Alloc(array, GCHandleType.WeakTrackResurrection);
        Drain();
        if (!Read(true, true)) return -3;
        Drop();
        Clear();
        return x ^ 29;
    }

    public static int Observe(int x)
    {
        var array = new object[] { null, x };
        var raw = new WeakReference(array, true);
        var typed = new WeakReference<object>(array, false);
        Drain();
        bool alive = typed.TryGetTarget(out var target) && target == raw.Target;
        GC.KeepAlive(array);
        return x ^ (alive ? 43 : 0);
    }

    public static int Registration(int x)
    {
        var array = new object[] { x };
        GC.SuppressFinalize(array);
        GC.ReRegisterForFinalize(array);
        Drain();
        int generation = GC.GetGeneration(array);
        GC.KeepAlive(array);
        return x ^ (generation == 1 ? 47 : 0);
    }

    public static int Exact(int x)
    {
        var weak = new WeakReference<int[]>(new int[2]);
        weak.SetTarget(new int[] { x });
        return x ^ (weak.TryGetTarget(out var value) && value[0] == x ? 73 : 0);
    }

    public static int Publish(int x)
    {
        if (x == int.MaxValue)
        {
            Job.Count = 0;
            Save(new Job(x));
        }
        return x ^ 31;
    }

    public static int Release(int x)
    {
        if (x == 0)
        {
            Drain();
            if (Job.Count != 0 || !Read(true, true)) return -7;
            Drop();
            Drain();
            if (Job.Count != 1 || Job.Last != int.MaxValue || !Read(false, true)) return -8;
        }
        return x ^ 37;
    }

    public static int Next(int x)
    {
        if (x == 0)
        {
            Drain();
            if (Job.Count != 2 || !Read(false, true)) return -9;
            Drain();
            if (Job.Count != 2 || !Read(false, false)) return -10;
            Clear();
        }
        return x ^ 41;
    }
}

internal sealed class QueueItem
{
    internal static int Calls;
    internal static int Stamp;
    internal static object Rescue;
    internal int Number;
    internal QueueItem(int n) => Number = n;

    ~QueueItem()
    {
        Stamp = Number;
        if (++Calls == 1)
        {
            Rescue = GCHandle.Alloc(this);
            GC.ReRegisterForFinalize(this);
        }
    }
}

public static class MixedRounds
{
    private static int round;
    private static int phase;
    private static object owner;
    private static object observer;
    private static object watch;
    private static WeakReference raw;
    private static WeakReference<object> typed;
    private static WeakReference brief;

    private static void Drain(int generation)
    {
        GC.Collect(generation);
        GC.WaitForPendingFinalizers();
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static void Store(int code)
    {
        var item = new QueueItem(code);
        var array = new object[] { item, null, item };
        var root = GCHandle.Alloc(null);
        var alias = GCHandle.FromIntPtr(GCHandle.ToIntPtr(root));
        alias.Target = array;
        owner = root;
        var tracking = GCHandle.Alloc(null, GCHandleType.WeakTrackResurrection);
        tracking.Target = array;
        observer = tracking;
        watch = GCHandle.Alloc(item, GCHandleType.WeakTrackResurrection);
        brief = new WeakReference(item);
        raw = new WeakReference(null, true);
        raw.Target = array;
        typed = new WeakReference<object>(null);
        typed.SetTarget(array);
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static bool ArrayState(bool alive)
    {
        var tracked = (GCHandle)observer;
        var target = tracked.Target;
        if ((target != null) != alive || target != raw.Target) return false;
        if (typed.TryGetTarget(out var copy) != alive || copy != target) return false;
        if (!alive) return true;
        var normal = (GCHandle)owner;
        return normal.Target == target && GC.GetGeneration(raw) == GC.GetGeneration(target);
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static bool ChildState(bool alive, bool rescued)
    {
        var tracked = (GCHandle)watch;
        if ((tracked.Target != null) != alive || brief.IsAlive) return false;
        if (!rescued) return QueueItem.Rescue == null;
        var root = (GCHandle)QueueItem.Rescue;
        return root.Target == tracked.Target;
    }

    public static int Start(int x)
    {
        if (x == int.MaxValue)
        {
            Drain(2);
            if (phase != 0) return -50;
            ++round;
            QueueItem.Calls = 0;
            Store(round * 19);
        }
        return x ^ 53;
    }

    public static int Interrupt(int x)
    {
        if (x == 0)
        {
            Drain(0);
            if (QueueItem.Calls != 0 || !ArrayState(true) || !brief.IsAlive) return -51;
            phase = 1;
            throw new InvalidOperationException();
        }
        return x ^ 59;
    }

    public static int Detach(int x)
    {
        if (x == 0)
        {
            Drain(2);
            if (phase != 1 || QueueItem.Calls != 0 || !ArrayState(true) || !brief.IsAlive) return -52;
            var handle = (GCHandle)owner;
            handle.Free();
            owner = null;
            phase = 2;
            throw new ArgumentException();
        }
        return x ^ 61;
    }

    public static int CheckRescue(int x)
    {
        if (x == 0)
        {
            Drain(2);
            if (phase != 2 || !ArrayState(false) || !ChildState(true, true)) return -53;
            if (QueueItem.Calls != 1 || QueueItem.Stamp != round * 19) return -54;
            Drain(2);
            if (QueueItem.Calls != 1 || !ChildState(true, true)) return -55;
        }
        return x ^ 67;
    }

    public static int Release(int x)
    {
        if (x == 0)
        {
            var saved = (GCHandle)QueueItem.Rescue;
            if (round != 1) GC.SuppressFinalize(saved.Target);
            if (round == 3) GC.ReRegisterForFinalize(saved.Target);
            saved.Free();
            QueueItem.Rescue = null;
            phase = 3;
            throw new InvalidOperationException();
        }
        return x ^ 71;
    }

    public static int Complete(int x)
    {
        if (x == 0)
        {
            Drain(2);
            var twice = round != 2;
            if (phase != 3 || QueueItem.Calls != (twice ? 2 : 1) || !ChildState(twice, false)) return -56;
            Drain(2);
            if (!ChildState(false, false) || !ArrayState(false)) return -57;
            var child = (GCHandle)watch;
            var array = (GCHandle)observer;
            child.Free();
            array.Free();
            watch = observer = null;
            brief = raw = null;
            typed = null;
            phase = 0;
        }
        return x ^ (round * 100 + QueueItem.Calls);
    }
}

// The runtime's string arrays use descriptors outside the managed GC heap.
public static class UnsupportedTarget
{
    public static int WeakStrings(int x)
    {
        var weak = GCHandle.Alloc(new string[1], GCHandleType.Weak);
        weak.Free();
        return x;
    }
}
