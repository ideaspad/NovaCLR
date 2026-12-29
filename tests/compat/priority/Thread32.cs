using System;
using System.Threading;

public static class Thread32Cases
{
    public static int AnonymousHandles(int x)
    {
        using var gate = new EventWaitHandle(false, EventResetMode.ManualReset, null, out bool created);
        using var event2 = new EventWaitHandle(true, EventResetMode.ManualReset, "");
        if (!created || gate.WaitOne(0) || !event2.WaitOne(0)) return -1;
        using var first = new Mutex(false, "", out bool fresh);
        using var second = new Mutex(false, null);
        if (!fresh || !first.WaitOne(0) || !second.WaitOne(0)) return -2;
        first.ReleaseMutex();
        second.ReleaseMutex();
        using var permits = new Semaphore(1, 2, "", out bool allocated);
        using var empty = new Semaphore(0, 2, null);
        if (!allocated || !permits.WaitOne(0) || empty.WaitOne(0)) return -3;
        return x ^ 17;
    }

    public static int HandleErrors(int x)
    {
        using var gate = new AutoResetEvent(false);
        using var full = new Semaphore(1, 1);
        try { WaitHandle.SignalAndWait(full, gate, 0, false); }
        catch (InvalidOperationException) { x ^= 1; }
        try { gate.WaitOne(-2); }
        catch (ArgumentOutOfRangeException e) { if (e.ParamName == "millisecondsTimeout") x ^= 2; }
        try { new EventWaitHandle(false, (EventResetMode)2); }
        catch (ArgumentException e) { if (e.ParamName == "mode") x ^= 4; }
        try { new Semaphore(-1, 1); }
        catch (ArgumentOutOfRangeException e) { if (e.ParamName == "initialCount") x ^= 8; }
        return x;
    }

    public static int Events(int x)
    {
        using var auto = new AutoResetEvent(false);
        using var manual = new ManualResetEvent(true);
        EventWaitHandle gate = new EventWaitHandle(false, EventResetMode.AutoReset);
        if (auto.WaitOne(0) || !manual.WaitOne(TimeSpan.Zero, false) || gate.WaitOne(0, true)) return -1;
        if (!auto.Set() || !auto.Set() || !auto.WaitOne() || auto.WaitOne(0)) return -2;
        if (!manual.WaitOne() || !manual.Reset() || manual.WaitOne(TimeSpan.Zero)) return -3;
        if (!gate.Set() || !gate.WaitOne(0) || gate.WaitOne(TimeSpan.Zero)) return -4;
        gate.Close();
        try { gate.Set(); }
        catch (ObjectDisposedException) { x ^= 1; }
        return x;
    }

    public static int MutexDepth(int x)
    {
        using var gate = new Mutex(true);
        var other = new Mutex();
        if (!gate.WaitOne() || !gate.WaitOne(0, false) || !other.WaitOne(0)) return -1;
        gate.ReleaseMutex();
        other.ReleaseMutex();
        gate.ReleaseMutex();
        gate.ReleaseMutex();
        try { gate.ReleaseMutex(); }
        catch (ApplicationException) { x ^= 1; }
        other.Dispose();
        try { other.WaitOne(0); }
        catch (ObjectDisposedException) { x ^= 2; }
        return x;
    }

    public static int SemaphoreCount(int x)
    {
        using var gate = new Semaphore(1, 3);
        if (!gate.WaitOne(0) || gate.WaitOne(TimeSpan.Zero)) return -1;
        if (gate.Release() != 0 || gate.Release(2) != 1) return -2;
        try { gate.Release(); }
        catch (SemaphoreFullException) { x ^= 1; }
        try { gate.Release(0); }
        catch (ArgumentOutOfRangeException e) { if (e.ParamName == "releaseCount") x ^= 2; }
        if (!gate.WaitOne(0) || !gate.WaitOne(TimeSpan.Zero) || !gate.WaitOne(0, false)) return -3;
        return gate.WaitOne(0) ? -4 : x;
    }

    public static int HandleProjection(int x)
    {
        var signal = new ManualResetEventSlim(false);
        using var counter = new CountdownEvent(1);
        using var permits = new SemaphoreSlim(1, 2);
        WaitHandle first = signal.WaitHandle;
        WaitHandle second = counter.WaitHandle;
        WaitHandle third = permits.AvailableWaitHandle;
        if (first != signal.WaitHandle || second != counter.WaitHandle || third != permits.AvailableWaitHandle) return -1;
        if (first.WaitOne(0) || second.WaitOne(0) || !third.WaitOne(0) || !third.WaitOne(0)) return -2;
        if (permits.CurrentCount != 1) return -3;
        signal.Set();
        counter.Signal();
        permits.Wait(0);
        if (!first.WaitOne(0) || !second.WaitOne(0) || third.WaitOne(0)) return -4;
        signal.Reset();
        counter.Reset();
        permits.Release();
        if (first.WaitOne(0) || second.WaitOne(0) || !third.WaitOne(0)) return -5;
        signal.Dispose();
        try { first.WaitOne(0); }
        catch (ObjectDisposedException) { x ^= 4; }
        return x;
    }

    public static int SignalTransfer(int x)
    {
        using var pulse = new AutoResetEvent(false);
        using var gate = new ManualResetEvent(false);
        using var permits = new Semaphore(0, 1);
        if (WaitHandle.SignalAndWait(pulse, gate, 0, false) || !pulse.WaitOne(0)) return -1;
        if (!WaitHandle.SignalAndWait(permits, permits, TimeSpan.Zero, false) || permits.WaitOne(0)) return -2;
        gate.Set();
        if (!WaitHandle.SignalAndWait(pulse, gate) || !pulse.WaitOne(0)) return -3;
        try { WaitHandle.SignalAndWait(null, gate, 0, false); }
        catch (ArgumentNullException e) { if (e.ParamName == "toSignal") x ^= 1; }
        try { WaitHandle.SignalAndWait(pulse, null, 0, false); }
        catch (ArgumentNullException e) { if (e.ParamName == "toWaitOn") x ^= 2; }
        return x;
    }

    public static int TimeoutOverloads(int x)
    {
        using var permits = new SemaphoreSlim(1, 2);
        if (!permits.Wait(-2) || permits.Wait(-2)) return -1;
        permits.Release();
        try { permits.Wait(-2, CancellationToken.None); }
        catch (ArgumentOutOfRangeException e) { if (e.ParamName == "millisecondsTimeout") x ^= 1; }
        if (!permits.Wait(TimeSpan.MaxValue)) return -2;
        try { permits.Wait(TimeSpan.MinValue); }
        catch (ArgumentOutOfRangeException e) { if (e.ParamName == "timeout") x ^= 2; }
        return x;
    }

    public static int LockDepth(int x)
    {
        var gate = new Lock();
        if (gate.IsHeldByCurrentThread) return -1;
        gate.Enter();
        if (!gate.IsHeldByCurrentThread || !gate.TryEnter()) return -2;
        if (!gate.TryEnter(0) || !gate.TryEnter(TimeSpan.Zero)) return -3;
        for (int i = 0; i < 3; i++) gate.Exit();
        if (!gate.IsHeldByCurrentThread) return -4;
        gate.Exit();
        try { gate.Exit(); }
        catch (SynchronizationLockException) { x ^= 8; }
        try { gate.TryEnter(-2); }
        catch (ArgumentOutOfRangeException e) { if (e.ParamName == "millisecondsTimeout") x ^= 16; }
        return gate.IsHeldByCurrentThread ? -5 : x;
    }

    public static int Modes(int x)
    {
        var gate = new ReaderWriterLockSlim();
        gate.EnterReadLock();
        int score = gate.CurrentReadCount * 3 + gate.RecursiveReadCount * 5;
        if (!gate.IsReadLockHeld || gate.IsWriteLockHeld || gate.IsUpgradeableReadLockHeld) return -1;
        try { gate.TryEnterWriteLock(0); }
        catch (LockRecursionException) { score += 7; }
        try { gate.EnterReadLock(); }
        catch (LockRecursionException) { score += 11; }
        try { gate.Dispose(); }
        catch (SynchronizationLockException) { score += 13; }
        gate.ExitReadLock();
        gate.EnterUpgradeableReadLock();
        gate.EnterWriteLock();
        if (!gate.IsWriteLockHeld || !gate.IsUpgradeableReadLockHeld) return -2;
        score += gate.RecursiveWriteCount * 17 + gate.RecursiveUpgradeCount * 19;
        gate.ExitWriteLock();
        gate.ExitUpgradeableReadLock();
        score += gate.WaitingReadCount + gate.WaitingUpgradeCount + gate.WaitingWriteCount;
        gate.Dispose();
        try { gate.EnterReadLock(); }
        catch (ObjectDisposedException e)
        {
            if (e.ObjectName == "System.Threading.ReaderWriterLockSlim") score += 23;
        }
        return x ^ score;
    }

    public static int RecursiveModes(int x)
    {
        using var gate = new ReaderWriterLockSlim(LockRecursionPolicy.SupportsRecursion);
        if (gate.RecursionPolicy != LockRecursionPolicy.SupportsRecursion) return -1;
        if (!gate.TryEnterUpgradeableReadLock(0) || !gate.TryEnterUpgradeableReadLock(TimeSpan.Zero)) return -2;
        if (!gate.TryEnterReadLock(0) || !gate.TryEnterReadLock(TimeSpan.Zero)) return -3;
        if (!gate.TryEnterWriteLock(0) || !gate.TryEnterWriteLock(TimeSpan.Zero)) return -4;
        int score = gate.CurrentReadCount + 3 * gate.RecursiveReadCount +
            5 * gate.RecursiveUpgradeCount + 7 * gate.RecursiveWriteCount;
        gate.ExitWriteLock();
        gate.ExitReadLock();
        gate.ExitUpgradeableReadLock();
        if (!gate.IsReadLockHeld || !gate.IsWriteLockHeld || !gate.IsUpgradeableReadLockHeld) return -5;
        gate.ExitWriteLock();
        gate.ExitReadLock();
        gate.ExitUpgradeableReadLock();
        return score ^ x;
    }

    public static int Countdown(int x)
    {
        var gate = new CountdownEvent(2);
        if (gate.IsSet || gate.Wait(0)) return -1;
        gate.AddCount();
        gate.AddCount(2);
        if (!gate.TryAddCount() || !gate.TryAddCount(2)) return -2;
        int score = gate.CurrentCount + 3 * gate.InitialCount;
        if (gate.Signal() || !gate.Signal(7) || !gate.IsSet || gate.TryAddCount()) return -3;
        gate.Wait();
        gate.Wait(CancellationToken.None);
        if (!gate.Wait(0, CancellationToken.None) || !gate.Wait(TimeSpan.Zero, CancellationToken.None)) return -4;
        gate.Reset();
        if (gate.Wait(TimeSpan.Zero) || gate.CurrentCount != 2) return -5;
        gate.Reset(0);
        if (!gate.IsSet || gate.InitialCount != 0) return -6;
        gate.Dispose();
        try { gate.Reset(); }
        catch (ObjectDisposedException) { score += 11; }
        return x ^ score;
    }

    public static int CountdownBounds(int x)
    {
        using var gate = new CountdownEvent(int.MaxValue);
        try { gate.TryAddCount(1); }
        catch (InvalidOperationException) { x ^= 1; }
        try { gate.Signal(0); }
        catch (ArgumentOutOfRangeException e) { if (e.ParamName == "signalCount") x ^= 2; }
        gate.Signal(int.MaxValue);
        try { gate.Signal(); }
        catch (InvalidOperationException) { x ^= 4; }
        try { gate.AddCount(); }
        catch (InvalidOperationException) { x ^= 8; }
        return gate.CurrentCount == 0 ? x : 0;
    }

    public static int ManualReset(int x)
    {
        using var first = new ManualResetEventSlim();
        using var second = new ManualResetEventSlim(true);
        var gate = new ManualResetEventSlim(false, 31);
        if (first.IsSet || !second.IsSet || gate.Wait(0) || gate.Wait(TimeSpan.Zero)) return -1;
        gate.Set();
        gate.Wait();
        gate.Wait(CancellationToken.None);
        if (!gate.Wait(0, CancellationToken.None) || !gate.Wait(TimeSpan.Zero, CancellationToken.None)) return -2;
        if (!gate.IsSet || first.IsSet || !second.IsSet || gate.SpinCount < 1 || gate.SpinCount > 31) return -3;
        gate.Reset();
        if (gate.IsSet) return -4;
        gate.Dispose();
        gate.Set();
        try { gate.Reset(); }
        catch (ObjectDisposedException) { x ^= 8; }
        return x;
    }

    public static int Permits(int x)
    {
        using var single = new SemaphoreSlim(1);
        single.Wait();
        if (single.Wait(0) || single.Release() != 0) return -1;
        var gate = new SemaphoreSlim(0, 3);
        if (gate.Wait(TimeSpan.Zero) || gate.Release(3) != 0) return -2;
        try { gate.Release(); }
        catch (SemaphoreFullException) { x ^= 1; }
        gate.Wait(CancellationToken.None);
        if (!gate.Wait(0, CancellationToken.None) || !gate.Wait(TimeSpan.Zero, CancellationToken.None)) return -3;
        if (gate.CurrentCount != 0 || gate.Release() != 0 || gate.Release(2) != 1) return -4;
        gate.Dispose();
        try { gate.Wait(0); }
        catch (ObjectDisposedException) { x ^= 2; }
        return x ^ gate.CurrentCount;
    }

    public static int Phases(int x)
    {
        var gate = new Barrier(1);
        gate.SignalAndWait();
        gate.SignalAndWait(CancellationToken.None);
        if (!gate.SignalAndWait(0) || !gate.SignalAndWait(TimeSpan.Zero)) return -1;
        if (!gate.SignalAndWait(0, CancellationToken.None) ||
            !gate.SignalAndWait(TimeSpan.Zero, CancellationToken.None)) return -2;
        long phase = gate.CurrentPhaseNumber;
        if (gate.AddParticipant() != phase || gate.AddParticipants(2) != phase) return -3;
        if (gate.SignalAndWait(0) || gate.SignalAndWait(TimeSpan.Zero, CancellationToken.None)) return -4;
        int score = gate.ParticipantsRemaining * 3 + gate.ParticipantCount * 7;
        gate.RemoveParticipant();
        gate.RemoveParticipants(2);
        if (gate.CurrentPhaseNumber != phase || !gate.SignalAndWait(0)) return -5;
        score += (int)gate.CurrentPhaseNumber;
        gate.Dispose();
        try { gate.AddParticipant(); }
        catch (ObjectDisposedException) { score += 11; }
        return x ^ score;
    }

    public static int Cancellation(int x)
    {
        using var source = new CancellationTokenSource();
        using var countdown = new CountdownEvent(0);
        using var signal = new ManualResetEventSlim(true);
        using var barrier = new Barrier(1);
        using var permits = new SemaphoreSlim(1);
        var token = source.Token;
        source.Cancel();
        try { countdown.Wait(token); }
        catch (OperationCanceledException e) { if (e.CancellationToken == token) x ^= 1; }
        try { signal.Wait(TimeSpan.Zero, token); }
        catch (OperationCanceledException e) { if (e.CancellationToken == token) x ^= 2; }
        try { permits.Wait(0, token); }
        catch (OperationCanceledException e) { if (e.CancellationToken == token) x ^= 4; }
        try { barrier.SignalAndWait(token); }
        catch (OperationCanceledException e) { if (e.CancellationToken == token) x ^= 8; }
        return barrier.CurrentPhaseNumber == 0 && permits.CurrentCount == 1 ? x : 0;
    }

    public static int Arguments(int x)
    {
        try { new Barrier(32768); }
        catch (ArgumentOutOfRangeException e) { if (e.ParamName == "participantCount") x ^= 1; }
        try { new ManualResetEventSlim(false, 2048); }
        catch (ArgumentOutOfRangeException e) { if ((int)e.ActualValue == 2048) x ^= 2; }
        try { new SemaphoreSlim(0, 0); }
        catch (ArgumentOutOfRangeException e) { if (e.ParamName == "maxCount") x ^= 4; }
        try { new CountdownEvent(-1); }
        catch (ArgumentOutOfRangeException e) { if (e.ParamName == "initialCount") x ^= 8; }
        return x;
    }
}
