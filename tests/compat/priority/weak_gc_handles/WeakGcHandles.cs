using System;
using System.Runtime.CompilerServices;
using System.Runtime.InteropServices;

internal sealed class WeakFinalizerProbe
{
    internal static WeakFinalizerProbe Saved;
    internal static int Runs;
    internal int Value;

    internal WeakFinalizerProbe(int value) => Value = value;

    ~WeakFinalizerProbe()
    {
        ++Runs;
        Saved = this;
    }
}

public static class WeakGcHandleCases
{
    // The caller retains a boxed handle copy. Its payload must never root
    // the weak target once the strong slot on this frame disappears.
    [MethodImpl(MethodImplOptions.NoInlining)]
    private static object Boxed(int x, bool track)
    {
        object value = x;
        var weak = GCHandle.Alloc(value, track ? GCHandleType.WeakTrackResurrection : GCHandleType.Weak);
        object box = weak;
        GC.Collect();
        if (weak.Target != value || (int)weak.Target != x || !weak.Equals(box))
            throw new InvalidOperationException();
        GC.KeepAlive(value);
        return box;
    }

    public static int BoxedExpiry(int x)
    {
        object box = Boxed(x, x < 0);
        GC.Collect();
        var weak = (GCHandle)box;
        int flags = weak.IsAllocated && weak.Target == null ? 1 : 0;
        var copy = weak;
        object next = ~x;
        copy.Target = next;
        GC.Collect();
        if (weak.Target == next && (int)weak.Target == ~x) flags |= 2;
        weak.Target = null;
        if (copy.Target == null) flags |= 4;
        weak.Free();
        if (!weak.IsAllocated && copy.IsAllocated) flags |= 8;
        GC.KeepAlive(next);
        return x ^ flags;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static void Attach(object boxedWeak, object boxedStrong, int x)
    {
        var weak = (GCHandle)boxedWeak;
        var strong = (GCHandle)boxedStrong;
        var data = new int[1];
        data[0] = x;
        strong.Target = data;
        weak.Target = data;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static int Observe(object boxedHandle, int x)
    {
        var handle = (GCHandle)boxedHandle;
        return ((int[])handle.Target)[0] == x ? 1 : 0;
    }

    public static int CookieAndStrongRoot(int x)
    {
        var strong = GCHandle.Alloc(null);
        var weak = GCHandle.Alloc(null, GCHandleType.Weak);
        Attach(weak, strong, x);
        IntPtr token = GCHandle.ToIntPtr(weak);
        weak = default;
        GC.Collect();
        var copy = GCHandle.FromIntPtr(token);
        int flags = Observe(copy, x);
        strong.Free();
        GC.Collect();
        if (copy.Target == null && copy.IsAllocated) flags |= 2;
        copy.Free();
        if (!copy.IsAllocated) flags |= 4;
        return x ^ flags;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static void AttachFinalizer(object first, object second, int x)
    {
        var shortHandle = (GCHandle)first;
        var longHandle = (GCHandle)second;
        var value = new WeakFinalizerProbe(x);
        shortHandle.Target = value;
        longHandle.Target = value;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static int ReleaseResurrection(object boxedHandle, int x)
    {
        var handle = (GCHandle)boxedHandle;
        object target = handle.Target;
        bool same = target != null && target == WeakFinalizerProbe.Saved &&
                    WeakFinalizerProbe.Saved.Value == x;
        WeakFinalizerProbe.Saved = null;
        return same ? 2 : 0;
    }

    public static int Resurrection(int x)
    {
        WeakFinalizerProbe.Runs = 0;
        var first = GCHandle.Alloc(null, GCHandleType.Weak);
        var second = GCHandle.Alloc(null, GCHandleType.WeakTrackResurrection);
        AttachFinalizer(first, second, x);
        GC.Collect();
        GC.WaitForPendingFinalizers();
        GC.Collect();
        int flags = first.Target == null && WeakFinalizerProbe.Runs == 1 ? 1 : 0;
        flags |= ReleaseResurrection(second, x);
        GC.Collect();
        if (first.Target == null && second.Target == null && WeakFinalizerProbe.Runs == 1) flags |= 4;
        first.Free();
        second.Free();
        return x ^ flags;
    }

    public static int InvalidOperations(int x)
    {
        int flags = 0;
        var handle = GCHandle.Alloc(null, x == 0 ? GCHandleType.Weak : GCHandleType.WeakTrackResurrection);
        try { _ = handle.AddrOfPinnedObject(); }
        catch (InvalidOperationException) { flags |= 1; }
        handle.Free();
        try { handle.Free(); }
        catch (InvalidOperationException) { flags |= 2; }
        try { _ = handle.Target; }
        catch (InvalidOperationException) { flags |= 4; }
        try { handle.Target = x; }
        catch (InvalidOperationException) { flags |= 8; }
        try { _ = GCHandle.Alloc(null, (GCHandleType)(x < 0 ? -1 : 4)); }
        catch (ArgumentOutOfRangeException) { flags |= 16; }
        return x ^ flags;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static int ObserveBox(object box, WeakReference raw, WeakReference<object> other, int x)
    {
        var weak = (GCHandle)box;
        object number = (long)x * 100003;
        weak.Target = number;
        other.SetTarget(number);
        raw.Target = number;
        GC.Collect();
        int flags = other.TryGetTarget(out object value) && value == weak.Target ? 1 : 0;
        if (raw.IsAlive && raw.Target == number && (long)weak.Target == (long)x * 100003)
            flags |= 2;
        GC.KeepAlive(number);
        return flags;
    }

    public static int WeakObservers(int x)
    {
        var handle = GCHandle.Alloc(null, GCHandleType.WeakTrackResurrection);
        var raw = new WeakReference(null);
        var other = new WeakReference<object>(null);
        int flags = ObserveBox(handle, raw, other, x);
        GC.Collect();
        object destination = new object();
        if (handle.Target == null && !raw.IsAlive && raw.Target == null) flags |= 4;
        if (!other.TryGetTarget(out destination) && destination == null) flags |= 8;
        try { _ = GC.GetGeneration(raw); }
        catch (ArgumentException) { flags |= 16; }
        handle.Free();
        return x ^ flags;
    }

    public static int ReuseAfterCollection(int x)
    {
        var first = GCHandle.Alloc(null, GCHandleType.Weak);
        var second = GCHandle.Alloc(null, GCHandleType.WeakTrackResurrection);
        var firstCopy = GCHandle.FromIntPtr(GCHandle.ToIntPtr(first));
        for (int i = 0; i < 8; ++i)
        {
            object value = x ^ i;
            firstCopy.Target = value;
            second.Target = first.Target;
            GC.Collect();
            if (first.Target != value || first.Target != second.Target || (int)second.Target != (x ^ i))
                return ~x;
            first.Target = null;
            if (firstCopy.Target != null || second.Target != value) return ~x;
            second.Target = null;
            GC.KeepAlive(value);
        }
        first.Free();
        second.Free();
        return x;
    }
}

// Invalid or unimplemented VM inputs are exercised only by NovaCLR.
// The .NET oracle never dereferences a stale or foreign handle.
public static class RejectedHandleCases
{
    public static int StaleCookie(int x)
    {
        var weak = GCHandle.Alloc(x, GCHandleType.Weak);
        IntPtr token = GCHandle.ToIntPtr(weak);
        weak.Free();
        var replacement = GCHandle.Alloc(~x, GCHandleType.Weak);
        var invalid = GCHandle.FromIntPtr(token);
        replacement.Free();
        return invalid.IsAllocated ? 1 : 0;
    }

    public static int ForeignCookie(int x)
    {
        var weak = new WeakGCHandle<int[]>(new int[1], x < 0);
        var invalid = GCHandle.FromIntPtr(WeakGCHandle<int[]>.ToIntPtr(weak));
        weak.Dispose();
        return invalid.IsAllocated ? 1 : 0;
    }

    public static int Pinned(int x)
    {
        var pin = GCHandle.Alloc(new int[1], GCHandleType.Pinned);
        pin.Free();
        return x;
    }
}
