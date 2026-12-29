using System;
using System.Runtime.CompilerServices;
using System.Threading;

sealed class Revived
{
    public static Revived Saved;
    public static int Runs;

    ~Revived()
    {
        ++Runs;
        Saved = this;
    }
}

sealed class LockCell { }

public static class ExitGate
{
    static object target;
    static WeakReference view;
    static Thread owner;
    [ThreadStatic] static LockCell local;
    [ThreadStatic] static int[] numbers;
    [ThreadStatic] static object untyped;

    [MethodImpl(MethodImplOptions.NoInlining)]
    public static int Begin(int kind)
    {
        owner = Thread.CurrentThread;
        Revived.Saved = null;
        Revived.Runs = 0;
        if (kind == 1) target = new int[3];
        else if (kind == 2) target = new Revived();
        else if (kind == 3)
        {
            local = new LockCell();
            target = local;
        }
        else if (kind == 4)
        {
            numbers = new int[3];
            target = numbers;
        }
        else target = new object();
        view = new WeakReference(target, true);
        return Monitor.IsEntered(target) ? 1 : 0;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    public static int Take(int count)
    {
        int mask = 0;
        for (int i = 0; i < count; ++i)
        {
            Monitor.Enter(target);
            if (Monitor.IsEntered(target)) mask |= 1 << i;
        }
        return mask;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    public static int Release(int count)
    {
        int mask = 0;
        for (int i = 0; i < count; ++i)
        {
            Monitor.Exit(target);
            if (Monitor.IsEntered(target)) mask |= 1 << i;
        }
        return mask;
    }

    public static int Owner(int unused)
    {
        int result = owner.IsAlive ? 1 : 0;
        if (owner.Join(0)) result |= 2;
        if (owner == Thread.CurrentThread) result |= 4;
        if (owner.ManagedThreadId == Environment.CurrentManagedThreadId) result |= 8;
        return result;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    public static int Attempt(int unused)
    {
        object item = target;
        if (item == null) item = Revived.Saved;
        if (item == null) item = view.Target;
        if (item == null) return -1;
        int result = Monitor.IsEntered(item) ? 1 : 0;
        bool taken = false;
        Monitor.TryEnter(item, 0, ref taken);
        if (taken)
        {
            result |= 2;
            if (Monitor.IsEntered(item)) result |= 4;
            Monitor.Exit(item);
        }
        if (Monitor.IsEntered(item)) result |= 8;
        return result;
    }

    public static int WrongExit(int unused)
    {
        object item = target;
        if (item == null) item = Revived.Saved;
        if (item == null) item = view.Target;
        if (item == null) return -1;
        try
        {
            Monitor.Exit(item);
            return 1;
        }
        catch (SynchronizationLockException) { return 0; }
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    public static int Drop(int unused)
    {
        target = null;
        Revived.Saved = null;
        return 0;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    public static int Collect(int unused)
    {
        GC.Collect();
        GC.WaitForPendingFinalizers();
        GC.Collect();
        GC.WaitForPendingFinalizers();
        int result = view.IsAlive ? 1 : 0;
        if (Revived.Saved != null) result |= 2;
        if (target != null) result |= 4;
        return result + 8 * Revived.Runs;
    }

    // Only used by the original worker after its last strong reference
    // disappeared and a finalizer published the same object again.
    [MethodImpl(MethodImplOptions.NoInlining)]
    public static int Drain(int limit)
    {
        object item = Revived.Saved;
        if (item == null) return -1;
        int count = 0;
        try
        {
            while (count < limit)
            {
                Monitor.Exit(item);
                ++count;
            }
        }
        catch (SynchronizationLockException) { return count; }
        return -2;
    }

    public static int Untyped(int unused)
    {
        untyped = new object();
        return Monitor.IsEntered(untyped) ? 1 : 0;
    }

    public static int Block(int mode)
    {
        if (mode == 0)
        {
            Monitor.Enter(target);
            Monitor.Exit(target);
            return 1;
        }
        if (!Monitor.TryEnter(target, 1)) return 0;
        Monitor.Exit(target);
        return 1;
    }
}
