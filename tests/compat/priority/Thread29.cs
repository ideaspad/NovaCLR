#pragma warning disable SYSLIB0054 // Include the legacy Thread.Volatile overloads.
using System;
using System.Threading;

public static class Thread29Cases
{
    public static int SignedByte(int x)
    {
        sbyte slot = -128;
        sbyte next = unchecked((sbyte)x);
        int old = Interlocked.Exchange(ref slot, next);
        int hit = Interlocked.CompareExchange(ref slot, -17, next);
        int miss = Interlocked.CompareExchange(ref slot, 11, 17);
        int observed = Volatile.Read(ref slot);
        Volatile.Write(ref slot, next);
        int seen = Thread.VolatileRead(ref slot);
        Thread.VolatileWrite(ref slot, -83);
        return old + hit * 3 + miss * 5 + observed * 7 + seen * 11 + slot * 13;
    }

    public static int UnsignedByte(int x)
    {
        byte slot = 255;
        byte next = unchecked((byte)x);
        int old = Interlocked.Exchange(ref slot, next);
        int hit = Interlocked.CompareExchange(ref slot, 239, next);
        int miss = Interlocked.CompareExchange(ref slot, 11, 17);
        int observed = Volatile.Read(ref slot);
        Volatile.Write(ref slot, next);
        int seen = Thread.VolatileRead(ref slot);
        Thread.VolatileWrite(ref slot, 173);
        return old + hit * 3 + miss * 5 + observed * 7 + seen * 11 + slot * 13;
    }

    public static int Recursive(int x)
    {
        object gate = new object();
        object other = new object();
        Monitor.Enter(gate);
        if (Monitor.IsEntered(other) || !Monitor.TryEnter(gate)) return -1;
        Monitor.Pulse(gate);
        Monitor.Exit(gate);
        GC.Collect();
        if (!Monitor.IsEntered(gate) || !Monitor.TryEnter(gate, 0)) return -2;
        Monitor.PulseAll(gate);
        if (Monitor.Wait(gate, 0) || Monitor.Wait(gate, TimeSpan.Zero, true)) return -3;
        Monitor.Exit(gate);
        if (!Monitor.IsEntered(gate) || Monitor.Wait(gate, 0, false)) return -4;
        Monitor.Exit(gate);
        return Monitor.IsEntered(gate) ? -5 : x;
    }

    public static int Taken(int x)
    {
        object gate = new object();
        bool first = false, second = false, third = false, fourth = false;
        Monitor.Enter(gate, ref first);
        Monitor.TryEnter(gate, ref second);
        Monitor.TryEnter(gate, 1, ref third);
        Monitor.TryEnter(gate, TimeSpan.Zero, ref fourth);
        if (!first || !second || !third || !fourth) return -1;
        if (!Monitor.TryEnter(gate, TimeSpan.Zero) || Monitor.Wait(gate, TimeSpan.Zero)) return -2;
        for (int i = 0; i < 5; i++) Monitor.Exit(gate);
        return Monitor.IsEntered(gate) ? -3 : x;
    }

    public static int Rejected(int x)
    {
        object gate = new object();
        bool taken = true;
        try { Monitor.Enter(gate, ref taken); }
        catch (ArgumentException) { x ^= 1; }
        try { Monitor.TryEnter(gate, -2); }
        catch (ArgumentOutOfRangeException) { x ^= 2; }
        try { Monitor.Exit(gate); }
        catch (SynchronizationLockException) { x ^= 4; }
        try { Monitor.Pulse(gate); }
        catch (SynchronizationLockException) { x ^= 8; }
        try { Monitor.IsEntered(null); }
        catch (ArgumentNullException) { x ^= 16; }
        try { Monitor.Wait(gate); }
        catch (SynchronizationLockException) { x ^= 32; }
        return taken && !Monitor.IsEntered(gate) ? x : -1;
    }

    public static int ValidationOrder(int x)
    {
        object gate = new object();
        bool taken = true;
        try { Monitor.TryEnter(null, -2); }
        catch (ArgumentNullException) { x ^= 1; }
        try { Monitor.Wait(null, -2); }
        catch (ArgumentNullException) { x ^= 2; }
        try { Monitor.TryEnter(null, -2, ref taken); }
        catch (ArgumentOutOfRangeException) { x ^= 4; }
        catch (ArgumentNullException) { x ^= 64; }
        catch (ArgumentException) { x ^= 8; }
        try { Monitor.TryEnter(gate, TimeSpan.MaxValue, ref taken); }
        catch (ArgumentOutOfRangeException) { x ^= 16; }
        try { Monitor.Wait(gate, -2); }
        catch (ArgumentOutOfRangeException) { x ^= 32; }
        return x;
    }

    public static int LockFinally(int x)
    {
        object gate = new object();
        try
        {
            lock (gate)
            {
                if (!Monitor.IsEntered(gate)) return -1;
                throw new InvalidOperationException();
            }
        }
        catch (InvalidOperationException)
        {
            return Monitor.IsEntered(gate) ? -2 : x;
        }
    }
}
