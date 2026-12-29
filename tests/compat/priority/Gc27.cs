using System;
using System.Runtime.InteropServices;

public static class Gc27Cases
{
    public static int Allocate(int x)
    {
        var handle = GCHandle.Alloc(null);
        bool live = handle.IsAllocated && handle.Target == null;
        handle.Free();
        return live && !handle.IsAllocated ? x ^ 17 : 0;
    }

    public static int Alias(int x)
    {
        object first = new object();
        object second = new object();
        var handle = GCHandle.Alloc(first, GCHandleType.Normal);
        var alias = handle;
        bool before = alias.Target == first;
        handle.Target = second;
        bool after = alias.Target == second;
        alias.Target = null;
        bool cleared = handle.Target == null;
        handle.Free();
        return before && after && cleared && alias.IsAllocated ? x ^ 19 : 0;
    }

    public static int Identity(int x)
    {
        object value = new object();
        var first = GCHandle.Alloc(value);
        var second = GCHandle.Alloc(value);
        var copy = first;
        bool same = first == copy && copy.Equals(first);
        bool separate = first != second && !first.Equals(second);
        first.Free();
        second.Free();
        return same && separate && first == second && first != copy ? x ^ 23 : 0;
    }

    public static int Cookie(int x)
    {
        var value = new object();
        var handle = GCHandle.Alloc(value);
        var token = GCHandle.ToIntPtr(handle);
        var copy = GCHandle.FromIntPtr(token);
        bool same = copy == handle && copy.Target == value;
        copy.Free();
        return same && handle.IsAllocated && !copy.IsAllocated ? x ^ 29 : 0;
    }

    public static int CookieCast(int x)
    {
        var handle = GCHandle.Alloc(null);
        var copy = (GCHandle)(IntPtr)handle;
        bool matches = copy == handle;
        handle.Free();
        return matches ? x ^ 31 : 0;
    }

    public static int KeepAlive(int x)
    {
        var handle = GCHandle.Alloc(new object());
        var token = GCHandle.ToIntPtr(handle);
        handle = default;
        GC.Collect();
        var copy = GCHandle.FromIntPtr(token);
        bool same = GC.GetGeneration(copy.Target!) >= 0;
        copy.Free();
        return same ? x ^ 37 : 0;
    }

    public static int NoPin(int x)
    {
        var handle = GCHandle.Alloc(new object());
        try { handle.AddrOfPinnedObject(); }
        catch (InvalidOperationException) { handle.Free(); return x ^ 41; }
        handle.Free();
        return 0;
    }

    public static int EmptyTarget(int x)
    {
        GCHandle handle = default;
        try { return handle.Target == null ? 1 : 2; }
        catch (InvalidOperationException) { return x ^ 43; }
    }

    public static int RepeatedFree(int x)
    {
        var handle = GCHandle.Alloc(null);
        handle.Free();
        try { handle.Free(); }
        catch (InvalidOperationException) { return x ^ 47; }
        return 0;
    }

    public static int ZeroCookie(int x)
    {
        try { return GCHandle.FromIntPtr(IntPtr.Zero).IsAllocated ? 1 : 2; }
        catch (InvalidOperationException) { return x ^ 53; }
    }
}
