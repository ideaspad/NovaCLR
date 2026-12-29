#if GC_TARGETS
using System;
using System.Runtime;
using System.Runtime.CompilerServices;
using System.Runtime.InteropServices;

internal static class HandleTargets
{
    private sealed class Finalizable
    {
        public static int Calls;
        ~Finalizable() => ++Calls;
    }

    private static void Reject(string name, Action action)
    {
        try
        {
            action();
            Console.WriteLine($"{name} accepted");
        }
        catch (Exception e) when (e is ArgumentException or InvalidOperationException)
        {
            Console.WriteLine($"{name} {e.GetType().Name}");
        }
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static WeakReference Install(GCHandle handle, int value)
    {
        int[] item = [value];
        handle.Target = item;
        return new WeakReference(item);
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static void Show(string stage, GCHandle handle, WeakReference? first = null,
                             WeakReference? second = null)
    {
        int value = handle.Target is int[] item ? item[0] : 0;
        Console.WriteLine($"{stage} {(handle.IsAllocated ? 1 : 0)} {value} " +
                          $"{(first?.IsAlive == true ? 1 : 0)} {(second?.IsAlive == true ? 1 : 0)}");
    }

    private static void Retarget(GCHandleType kind)
    {
        var handle = GCHandle.Alloc(null, kind);
        Show(kind.ToString(), handle);
        if (kind == GCHandleType.Pinned)
            Console.WriteLine($"empty-pin {(handle.AddrOfPinnedObject() == IntPtr.Zero ? 1 : 0)}");
        WeakReference first = Install(handle, 11);
        GC.Collect();
        Show("first", handle, first);
        if (kind == GCHandleType.Pinned)
        {
            Reject("bad-pin", () => handle.Target = new object[] { new object() });
            Console.WriteLine($"pin {Marshal.ReadInt32(handle.AddrOfPinnedObject())}");
        }
        WeakReference second = Install(handle, 23);
        GC.Collect();
        Show("replace", handle, first, second);
        if (kind == GCHandleType.Pinned)
            Console.WriteLine($"pin {Marshal.ReadInt32(handle.AddrOfPinnedObject())}");
        handle.Target = null;
        GC.Collect();
        Show("clear", handle, first, second);
        handle.Free();
        Reject("freed", () => handle.Target = null);
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static void Assign(GCHandle strong, GCHandle weak, GCHandle longer)
    {
        var item = new Finalizable();
        strong.Target = weak.Target = longer.Target = item;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static void Observe(GCHandle weak, GCHandle longer)
    {
        GC.Collect();
        GC.WaitForPendingFinalizers();
        Console.WriteLine($"final {Finalizable.Calls} {(weak.Target == null ? 0 : 1)} " +
                          $"{(longer.Target == null ? 0 : 1)}");
    }

    private static void Finalization()
    {
        var strong = GCHandle.Alloc(null);
        var weak = GCHandle.Alloc(null, GCHandleType.Weak);
        var longer = GCHandle.Alloc(null, GCHandleType.WeakTrackResurrection);
        for (int i = 0; i < 2; ++i)
        {
            Assign(strong, weak, longer);
            Observe(weak, longer);
            strong.Target = null;
            Observe(weak, longer);
            Observe(weak, longer);
        }
        strong.Free();
        weak.Free();
        longer.Free();
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static WeakReference Replace(DependentHandle edge, int value)
    {
        int[] array = [value];
        edge.Dependent = array;
        return new WeakReference(array);
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static void Inspect(DependentHandle edge, WeakReference first, WeakReference? second = null)
    {
        GC.Collect();
        var (key, dependent) = edge.TargetAndDependent;
        int value = dependent is int[] item ? item[0] : 0;
        Console.WriteLine($"edge {(key == null ? 0 : 1)} {value} {(first.IsAlive ? 1 : 0)} " +
                          $"{(second?.IsAlive == true ? 1 : 0)}");
    }

    private static void Dependent()
    {
        var key = new object();
        var edge = new DependentHandle(key, null);
        WeakReference first = Replace(edge, 37);
        Inspect(edge, first);
        Reject("change-key", () => edge.Target = key);
        WeakReference second = Replace(edge, 41);
        Inspect(edge, first, second);
        edge.Dependent = null;
        Inspect(edge, first, second);
        second = Replace(edge, 43);
        Inspect(edge, first, second);
        edge.Target = null;
        Inspect(edge, first, second);
        edge.Target = null;
        Inspect(edge, Replace(edge, 47));
        Reject("restore-key", () => edge.Target = key);
        edge.Dispose();
        Reject("disposed", () => edge.Dependent = null);
        var empty = new DependentHandle(null, key);
        Inspect(empty, Replace(empty, 53));
        empty.Dispose();
        GC.KeepAlive(key);
    }

    public static void Main()
    {
        foreach (var kind in new[] { GCHandleType.Normal, GCHandleType.Pinned,
                                     GCHandleType.Weak, GCHandleType.WeakTrackResurrection })
            Retarget(kind);
        Finalization();
        Dependent();
    }
}
#endif
