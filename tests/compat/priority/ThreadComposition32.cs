using System;
using System.Threading;

internal static class ThreadInput32
{
    extension(int input)
    {
        public bool InitiallyOwned => (input & 1) != 0;
    }
}

public static class ThreadComposition32Cases
{
    public static int RecursiveFailure(int x)
    {
        var gate = new Lock();
        var spin = new SpinLock(true);
        bool taken = false;
        bool repeated = false;
        try
        {
            lock (gate)
            {
                spin.Enter(ref taken);
                try
                {
                    using (gate.EnterScope())
                    {
                        spin.TryEnter(TimeSpan.Zero, ref repeated);
                    }
                }
                finally { if (taken) spin.Exit(); }
            }
        }
        catch (LockRecursionException)
        {
            if (repeated || spin.IsHeld || gate.IsHeldByCurrentThread) return -1;
            x ^= 104;
        }
        if (!gate.TryEnter(TimeSpan.Zero)) return -2;
        gate.Exit();
        return x;
    }

    public static int NestedReaders(int x)
    {
        var gate = new Lock();
        using var readers = new ReaderWriterLockSlim(LockRecursionPolicy.NoRecursion);
        lock (gate)
        {
            readers.EnterReadLock();
            try
            {
                try { readers.TryEnterReadLock(0); }
                catch (LockRecursionException) { x ^= 1; }
                try { readers.TryEnterWriteLock(TimeSpan.Zero); }
                catch (LockRecursionException) { x ^= 2; }
                if (!readers.IsReadLockHeld || !gate.IsHeldByCurrentThread) return -1;
            }
            finally { readers.ExitReadLock(); }
        }
        if (gate.IsHeldByCurrentThread || !readers.TryEnterWriteLock(0)) return -2;
        readers.ExitWriteLock();
        return x;
    }

    public static int ScopedLock(int x)
    {
        var gate = new Lock();
        int score = 0;
        try
        {
            lock (gate)
            {
                if (!gate.IsHeldByCurrentThread) return -1;
                using (gate.EnterScope())
                {
                    if (!gate.TryEnter(0)) return -2;
                    gate.Exit();
                    GC.Collect();
                    score += 2;
                }
                if (!gate.IsHeldByCurrentThread) return -3;
                if (x.InitiallyOwned) throw new ArgumentException();
                score += 4;
            }
        }
        catch (ArgumentException) when (gate.IsHeldByCurrentThread)
        {
            score += gate.IsHeldByCurrentThread ? 100 : 8;
        }
        finally { score += gate.IsHeldByCurrentThread ? 200 : 16; }
        if (!gate.TryEnter()) return -4;
        gate.Exit();
        return x ^ score;
    }

    public static int ScopeCopies(int x)
    {
        Lock.Scope empty = default;
        empty.Dispose();
        var gate = new Lock();
        var first = gate.EnterScope();
        var copy = first;
        first.Dispose();
        first.Dispose();
        if (gate.IsHeldByCurrentThread) return -1;
        try { copy.Dispose(); }
        catch (SynchronizationLockException e) { x ^= e.Message.Length; }
        gate.Enter();
        copy.Dispose();
        if (!gate.IsHeldByCurrentThread) return -2;
        gate.Exit();
        return x;
    }

    public static int ScopeAndMutex(int x)
    {
        var gate = new Lock();
        var options = new NamedWaitHandleOptions { CurrentUserOnly = !x.InitiallyOwned };
        using var mutex = new Mutex(x.InitiallyOwned, null, options, out bool created);
        if (!created) return -1;
        try
        {
            lock (gate)
            {
                if (!mutex.WaitOne(0)) return -2;
                try
                {
                    if (x == 0) throw new InvalidOperationException();
                    x ^= 13;
                }
                finally { mutex.ReleaseMutex(); }
            }
        }
        catch (InvalidOperationException) { x ^= 7; }
        if (gate.IsHeldByCurrentThread) return -3;
        try { mutex.ReleaseMutex(); }
        catch (ApplicationException) { x ^= 19; }
        return x;
    }

    public static int MutexOptions(int x)
    {
        NamedWaitHandleOptions options = default;
        if (!options.CurrentSessionOnly || !options.CurrentUserOnly) return -1;
        var second = options;
        second.CurrentSessionOnly = false;
        options.CurrentUserOnly = false;
        if (second.CurrentSessionOnly || !second.CurrentUserOnly ||
            !options.CurrentSessionOnly || options.CurrentUserOnly) return -2;
        using var empty = new Mutex("", second);
        using var acquired = new Mutex(true, null, options);
        try { empty.ReleaseMutex(); }
        catch (ApplicationException) { x ^= 4; }
        acquired.ReleaseMutex();
        WaitHandle[] both = { empty, acquired };
        if (!WaitHandle.WaitAll(both, 0)) return -3;
        empty.ReleaseMutex();
        acquired.ReleaseMutex();
        return x;
    }

    public static int EventAndSemaphore(int x)
    {
        var options = new NamedWaitHandleOptions { CurrentSessionOnly = false, CurrentUserOnly = false };
        using var signal = new EventWaitHandle(true, EventResetMode.AutoReset, "", options, out bool created);
        using var open = new EventWaitHandle(false, EventResetMode.ManualReset, null, options);
        using var sem = new Semaphore(1, 2, null, options, out bool allocated);
        using var extra = new Semaphore(0, 2, "", options);
        if (!created || !allocated) return -1;
        WaitHandle[] all = { signal, sem, open };
        if (WaitHandle.WaitAll(all, 0)) return -2;
        open.Set();
        if (!WaitHandle.WaitAll(all, 0)) return -3;
        if (signal.WaitOne(0) || sem.WaitOne(0) || extra.WaitOne(0)) return -4;
        extra.Release();
        return x ^ WaitHandle.WaitAny(new WaitHandle[] { sem, extra }, 0);
    }

    public static int ThreadIdentity(int x)
    {
        var current = Thread.CurrentThread;
        int id = current.ManagedThreadId;
        if (!current.IsAlive || !ReferenceEquals(current, Thread.CurrentThread)) return -1;
        GC.Collect();
        if (id != Environment.CurrentManagedThreadId || current.ManagedThreadId != id) return -2;
        if (current.Join(0) || current.Join(TimeSpan.Zero)) return -3;
        return x ^ (id > 0 ? 3 : 1);
    }

    public static int ThreadTimeout(int x)
    {
        var current = Thread.CurrentThread;
        try { current.Join(-2); }
        catch (ArgumentOutOfRangeException e) { if (e.ParamName == "millisecondsTimeout") x ^= e.Message.Length; }
        try { current.Join(TimeSpan.MinValue); }
        catch (ArgumentOutOfRangeException e) { if (e.ParamName == "timeout") x ^= 4; }
        try { current.Join(TimeSpan.MaxValue); }
        catch (ArgumentOutOfRangeException e) { if (e.ParamName == "timeout") x ^= 8; }
        return x;
    }
}
