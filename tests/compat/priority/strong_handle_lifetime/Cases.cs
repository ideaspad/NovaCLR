using System;
using System.Runtime.CompilerServices;
using System.Runtime.InteropServices;

internal sealed class Beacon
{
    internal static int Calls;
    internal static int Stamp;
    internal readonly int Code;
    internal Beacon(int code) => Code = code;
    ~Beacon()
    {
        ++Calls;
        Stamp = Code;
    }
}

public static class StrongHandles
{
    private static object primary;
    private static object alias;
    private static WeakReference<Beacon> first;
    private static WeakReference<Beacon> second;

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static void Setup(int x)
    {
        var value = new Beacon(x);
        var handle = GCHandle.Alloc(value, GCHandleType.Normal);
        primary = handle;
        alias = GCHandle.FromIntPtr(GCHandle.ToIntPtr(handle));
        first = new WeakReference<Beacon>(value, true);
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static bool Live(WeakReference<Beacon> weak, int x)
    {
        var a = (GCHandle)primary;
        var b = (GCHandle)alias;
        if (!a.IsAllocated || !b.IsAllocated || a.Target != b.Target) return false;
        var copy = GCHandle.FromIntPtr(GCHandle.ToIntPtr(b));
        return weak.TryGetTarget(out var item) && item == copy.Target && item.Code == x;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static void Move(int x)
    {
        var item = new Beacon(x);
        second = new WeakReference<Beacon>(item, true);
        var b = (GCHandle)alias;
        b.Target = item;
    }

    private static void Drain()
    {
        GC.Collect();
        GC.WaitForPendingFinalizers();
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static bool Found(WeakReference<Beacon> weak) => weak.TryGetTarget(out var item);

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static bool Drop()
    {
        var handle = (GCHandle)primary;
        handle.Free();
        primary = alias = null;
        return !handle.IsAllocated;
    }

    public static int Local(int x)
    {
        var item = new Beacon(x);
        GC.SuppressFinalize(item);
        var handle = GCHandle.Alloc(item);
        var copy = GCHandle.FromIntPtr(GCHandle.ToIntPtr(handle));
        handle.Target = null;
        if (copy.Target != null) return -1;
        copy.Target = item;
        if (handle.Target != item) return -2;
        copy.Free();
        return x ^ 11;
    }

    public static int Temporary(int x)
    {
        var item = new InvalidOperationException();
        var handle = GCHandle.Alloc(item);
        var copy = GCHandle.FromIntPtr(GCHandle.ToIntPtr(handle));
        GC.Collect();
        if (copy.Target != item) return -7;
        copy.Target = null;
        if (handle.Target != null) return -8;
        handle.Target = item;
        if (copy.Target != item) return -9;
        copy.Free();
        return x ^ 29;
    }

    public static int Publish(int x)
    {
        if (x == int.MaxValue)
        {
            Beacon.Calls = 0;
            Setup(x);
            Drain();
            if (Beacon.Calls != 0 || !Live(first, x)) return -11;
        }
        return x ^ 13;
    }

    public static int Observe(int x)
    {
        if (!Live(first, int.MaxValue)) return -14;
        return x ^ 31;
    }

    public static int Replace(int x)
    {
        if (x == 0)
        {
            Drain();
            if (Beacon.Calls != 0 || !Live(first, int.MaxValue)) return -21;
            Move(int.MinValue);
            if (!Live(second, int.MinValue)) return -22;
        }
        return x ^ 17;
    }

    public static int Recover(int x)
    {
        if (x == 0)
        {
            Drain();
            if (Beacon.Calls != 1 || Beacon.Stamp != int.MaxValue || !Found(first)) return -31;
            Drain();
            if (Found(first) || !Live(second, int.MinValue)) return -32;
            if (!Drop()) return -33;
        }
        return x ^ 19;
    }

    public static int Released(int x)
    {
        if (x == 0)
        {
            Drain();
            if (Beacon.Calls != 2 || Beacon.Stamp != int.MinValue || !Found(second)) return -41;
            Drain();
            if (Found(second)) return -42;
            first = second = null;
        }
        return x ^ 23;
    }

    public static int AllocEmpty(int x)
    {
        if (x == int.MaxValue)
        {
            var h = GCHandle.Alloc(null);
            primary = h;
            alias = h;
        }
        return x ^ 37;
    }

    public static int Fill(int x)
    {
        var h = (GCHandle)primary;
        var copy = (GCHandle)alias;
        if (!h.IsAllocated || !copy.IsAllocated) return -51;
        if (x == 0 && copy.Target != null) return -52;
        h.Target = x;
        if ((int)copy.Target != x) return -53;
        return x ^ 41;
    }

    public static int EmptyAgain(int x)
    {
        if (x == 0)
        {
            var h = (GCHandle)alias;
            Drain();
            if ((int)h.Target != int.MaxValue) return -54;
            h.Target = null;
            var other = (GCHandle)primary;
            if (other.Target != null || !Drop()) return -55;
        }
        return x ^ 43;
    }
}

// Integer cookies are exercised only in the native ABI test.
// The .NET reference program never narrows an address to Int32.
public static class CookieProbe
{
    public static int Create(int x)
    {
        var handle = GCHandle.Alloc(new int[] { x });
        return unchecked((int)GCHandle.ToIntPtr(handle));
    }

    public static int Read(int id)
    {
        var handle = GCHandle.FromIntPtr((IntPtr)id);
        var values = (int[])handle.Target;
        return values[0];
    }

    public static int Sweep(int x)
    {
        GC.Collect();
        GC.WaitForPendingFinalizers();
        return x;
    }

    public static int Free(int id)
    {
        var handle = GCHandle.FromIntPtr((IntPtr)id);
        handle.Free();
        return handle.IsAllocated ? -1 : 1;
    }
}
