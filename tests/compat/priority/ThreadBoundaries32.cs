#pragma warning disable SYSLIB0054 // Exercise the legacy Thread.Volatile overloads.
#pragma warning disable SYSLIB0006, CS0618 // Verify .NET 10 exceptions for retired APIs.
using System;
using System.Threading;

public static class ThreadBoundaries32Cases
{
    private static string CollectAndReturn(string value)
    {
        GC.Collect();
        return value;
    }

    private static int ReplaceArgument(string slot, string replacement)
    {
        var first = Volatile.Read(ref slot);
        var old = Interlocked.Exchange(ref slot, CollectAndReturn(replacement));
        return ReferenceEquals(old, first) && ReferenceEquals(slot, replacement)
            ? old.Length * 31 + slot.Length : -1;
    }

    public static int ArgumentSlot(int x)
    {
        string original = new string('Q', 4);
        return ReplaceArgument(original, x < 0 ? "next" : "after") + original.Length;
    }

    public static int FailedOperand(int x)
    {
        object first = x;
        object slot = first;
        try { Interlocked.Exchange(ref slot, checked(x + int.MaxValue)); }
        catch (OverflowException) { return ReferenceEquals(slot, first) ? 19 : 0; }
        return ReferenceEquals(slot, first) ? 0 : (int)slot;
    }

    public static int DistinctPools(int x)
    {
        object slot = x;
        object first = slot;
        object old = Interlocked.CompareExchange(ref slot, null, "text");
        return ReferenceEquals(old, first) && ReferenceEquals(slot, first) ? 3 : 0;
    }

    public static int ExchangeObject(int x)
    {
        object first = x;
        object next = x + 1;
        object slot = first;
        var old = Interlocked.Exchange(ref slot, next);
        GC.Collect();
        return ReferenceEquals(old, first) && ReferenceEquals(slot, next) ? (int)old : -2;
    }

    public static int CompareObject(int x)
    {
        object first = x;
        object equal = x;
        object slot = first;
        object next = "next";
        var miss = Interlocked.CompareExchange(ref slot, next, equal);
        var hit = Interlocked.CompareExchange(ref slot, next, first);
        return ReferenceEquals(miss, first) && ReferenceEquals(hit, first) && ReferenceEquals(slot, next) ? 1 : 0;
    }

    public static int GenericNullObject(int x)
    {
        object slot = null;
        object next = x;
        var prior = Interlocked.CompareExchange<object>(ref slot, next, null);
        GC.Collect();
        var result = Interlocked.Exchange<object>(ref slot, null);
        return prior == null && slot == null && ReferenceEquals(result, next) ? (int)result : 0;
    }

    public static int GenericString(int x)
    {
        string first = new string('a', 3);
        string equal = new string('a', 3);
        string slot = first;
        string replacement = x == 0 ? "next" : null;
        string miss = Interlocked.CompareExchange(ref slot, replacement, equal);
        string hit = Interlocked.CompareExchange(ref slot, replacement, first);
        string after = Interlocked.Exchange(ref slot, "done");
        return ReferenceEquals(miss, first) && ReferenceEquals(hit, first)
            && ReferenceEquals(after, replacement) ? slot.Length : 0;
    }

    public static int VolatileString(int x)
    {
        string slot = null;
        var initial = Volatile.Read(ref slot);
        Volatile.Write(ref slot, x == 0 ? "new" : "pending");
        GC.Collect();
        var read = Volatile.Read(ref slot);
        Volatile.Write(ref slot, null);
        return initial == null && slot == null ? read.Length : -1;
    }

    public static int VolatileObject(int x)
    {
        object slot = "initial";
        object next = x;
        var initial = Volatile.Read(ref slot);
        Volatile.Write(ref slot, next);
        GC.Collect();
        var read = Volatile.Read(ref slot);
        return ReferenceEquals(initial, "initial") && ReferenceEquals(read, next) ? (int)slot : 0;
    }

    public static int LegacyVolatile(int x)
    {
        object slot = null;
        Thread.VolatileWrite(ref slot, x);
        var read = Thread.VolatileRead(ref slot);
        Thread.VolatileWrite(ref slot, null);
        return slot == null ? (int)read : -2;
    }

    public static int GenericPrimitive(int x)
    {
        int value = x;
        int old = Interlocked.CompareExchange<int>(ref value, ~x, x);
        return Interlocked.Exchange<int>(ref value, old) ^ value;
    }

    public static int NestedSlot(int x)
    {
        string slot = "first";
        string next = x < 0 ? "negative" : "other";
        string old = Interlocked.CompareExchange(ref slot, Interlocked.Exchange(ref slot, next), next);
        return ReferenceEquals(old, next) && ReferenceEquals(slot, "first") ? old.Length : -1;
    }

    public static int MonitorOnOldReference(int x)
    {
        object gate = new object();
        object replacement = new object();
        Monitor.Enter(gate);
        object held = Interlocked.Exchange(ref gate, replacement);
        try
        {
            GC.Collect();
            return Monitor.IsEntered(held) && !Monitor.IsEntered(Volatile.Read(ref gate)) ? x ^ 7 : 0;
        }
        finally { Monitor.Exit(held); }
    }

    public static int GenericLong(int x)
    {
        long initial = (1L << 32) + x;
        long slot = initial;
        long miss = Interlocked.CompareExchange<long>(ref slot, 4, x);
        long hit = Interlocked.CompareExchange<long>(ref slot, -7, initial);
        return hit == initial && miss == initial && Interlocked.Exchange<long>(ref slot, x) == -7
            ? (int)slot : 0;
    }

    public static int GenericFloat(int x)
    {
        float value = -0f;
        Interlocked.CompareExchange<float>(ref value, 3f, 0f);
        float hit = Interlocked.CompareExchange<float>(ref value, 5f, -0f);
        return hit == 0f && Interlocked.Exchange<float>(ref value, 7f) == 5f ? x + 19 : 0;
    }

    public static int GenericBoolean(int x)
    {
        bool value = x < 0;
        bool old = Interlocked.Exchange<bool>(ref value, true);
        bool before = Interlocked.CompareExchange<bool>(ref value, false, true);
        return !value && before ? (old ? 1 : 2) : 0;
    }

    public static int GenericCharacter(int x)
    {
        char slot = (char)x;
        char old = Interlocked.Exchange<char>(ref slot, 'Q');
        char hit = Interlocked.CompareExchange<char>(ref slot, old, 'Q');
        return (slot << 1) + hit;
    }

    public static int AbortControl(int x)
    {
        Thread current = Thread.CurrentThread;
        try { current.Abort(); }
        catch (PlatformNotSupportedException e)
        {
            if (e.Message == "Thread abort is not supported on this platform.") x ^= 1;
        }
        try { current.Abort(x); }
        catch (PlatformNotSupportedException e) { x ^= e.HResult; }
        try { Thread.ResetAbort(); }
        catch (PlatformNotSupportedException e)
        {
            if (e.Message == "Thread abort is not supported on this platform.") x ^= 4;
        }
        return x;
    }

    public static int SuspendControl(int x)
    {
        Thread current = Thread.CurrentThread;
        try { current.Suspend(); }
        catch (PlatformNotSupportedException e)
        {
            if (e.Message == "Thread suspend is not supported on this platform.") x ^= 1;
        }
        try { current.Resume(); }
        catch (PlatformNotSupportedException e) { x ^= e.HResult; }
        return x;
    }

    public static int RunningThreadStart(int x)
    {
        Thread current = Thread.CurrentThread;
        try { current.Start(); }
        catch (ThreadStateException e)
        {
            if (e.Message == "Thread is running or terminated; it cannot restart.") x ^= 1;
        }
        try { current.Start(null); }
        catch (ThreadStateException e) { x ^= e.HResult; }
        try { current.UnsafeStart(); }
        catch (ThreadStateException) { x ^= 4; }
        try { current.UnsafeStart(x); }
        catch (ThreadStateException) { x ^= 8; }
        return current.IsAlive ? x : 0;
    }
}
