using System;
using System.Threading;

public static class ThreadState32Cases
{
    public static int SpinValidation(int x)
    {
        SpinLock gate = default;
        bool taken = true;
        try { gate.TryEnter(-2, ref taken); }
        catch (ArgumentException e) { if (e.ParamName == null && !taken) x ^= 1; }
        taken = true;
        try { gate.TryEnter(TimeSpan.MinValue, ref taken); }
        catch (ArgumentOutOfRangeException e) { if (e.ParamName == "timeout" && taken) x ^= 2; }
        taken = false;
        try { gate.TryEnter(-2, ref taken); }
        catch (ArgumentOutOfRangeException e) { if (e.ParamName == "millisecondsTimeout") x ^= 4; }
        try { SpinWait.SpinUntil(null, -2); }
        catch (ArgumentOutOfRangeException e) { if (e.ParamName == "millisecondsTimeout") x ^= 8; }
        try { SpinWait.SpinUntil(null, TimeSpan.MinValue); }
        catch (ArgumentOutOfRangeException e) { if (e.ParamName == "timeout") x ^= 16; }
        try { SpinWait.SpinUntil(null, 0); }
        catch (ArgumentNullException e) { if (e.ParamName == "condition") x ^= 32; }
        return x;
    }

    public static int Retrying(int x)
    {
        var state = new Condition();
        var condition = new Func<bool>(state.Check);
        state.Count = -10;
        SpinWait.SpinUntil(condition);
        if (state.Count != 2) return -1;
        state.Count = -2;
        if (!SpinWait.SpinUntil(condition, int.MaxValue)) return -2;
        state.Count = -4;
        if (!SpinWait.SpinUntil(condition, Timeout.InfiniteTimeSpan)) return -3;
        return x ^ state.Count;
    }

    public static int MultiTimeout(int x)
    {
        WaitHandle[] set = new WaitHandle[1];
        try { WaitHandle.WaitAll(set, -2, false); }
        catch (ArgumentOutOfRangeException e) { if (e.ParamName == "millisecondsTimeout") x ^= 1; }
        try { WaitHandle.WaitAny(null, TimeSpan.MinValue, false); }
        catch (ArgumentOutOfRangeException e) { if (e.ParamName == "timeout") x ^= 2; }
        try { WaitHandle.WaitAll(null, TimeSpan.MaxValue); }
        catch (ArgumentOutOfRangeException e) { if (e.ParamName == "timeout") x ^= 4; }
        var closed = new ManualResetEvent(true);
        set[0] = closed;
        closed.Close();
        try { WaitHandle.WaitAny(set, 0); }
        catch (ObjectDisposedException) { x ^= 8; }
        return x;
    }

    public static int NullAction(int x)
    {
        using var gate = new Barrier(1, null);
        gate.SignalAndWait();
        gate.AddParticipant();
        if (gate.SignalAndWait(0)) return -1;
        return x ^ (int)gate.CurrentPhaseNumber;
    }

    private sealed class Poster
    {
        public int Code;

        public void Advance(Barrier gate)
        {
            Code += gate.ParticipantCount + gate.ParticipantsRemaining + (int)gate.CurrentPhaseNumber;
            try { gate.AddParticipant(); }
            catch (InvalidOperationException) { Code += 4; }
            try { gate.SignalAndWait(0); }
            catch (InvalidOperationException) { Code += 8; }
            try { gate.Dispose(); }
            catch (InvalidOperationException) { Code += 16; }
            // The callback may grow the same synchronization pool while posting.
            using var extra = new ManualResetEventSlim(true);
            if (extra.IsSet) Code += 32;
        }

        public void MayThrow(Barrier gate)
        {
            ++Code;
            if (gate.CurrentPhaseNumber == 0) throw new InvalidOperationException("phase zero");
        }
    }

    public static int PostPhase(int x)
    {
        var poster = new Poster();
        using var gate = new Barrier(2, poster.Advance);
        if (gate.SignalAndWait(0) || poster.Code != 0) return -1;
        gate.RemoveParticipant();
        GC.Collect();
        gate.SignalAndWait();
        if (gate.CurrentPhaseNumber != 1 || !gate.SignalAndWait(0)) return -2;
        return x ^ (poster.Code + 100 * (int)gate.CurrentPhaseNumber);
    }

    public static int PostPhaseError(int x)
    {
        var poster = new Poster();
        using var gate = new Barrier(1, poster.MayThrow);
        int score = 0;
        try { gate.SignalAndWait(); }
        catch (BarrierPostPhaseException error)
        {
            score = error.Message.Length + error.InnerException!.Message.Length;
        }
        gate.SignalAndWait();
        return x ^ (score + 100 * poster.Code + 1000 * (int)gate.CurrentPhaseNumber);
    }

    public static int All(int x)
    {
        using var first = new AutoResetEvent(true);
        using var second = new ManualResetEvent(false);
        using var permits = new Semaphore(1, 1);
        var set = new WaitHandle[] { first, permits, second };
        if (WaitHandle.WaitAll(set, 0)) return -1;
        if (!first.WaitOne(0) || !permits.WaitOne(0)) return -2;
        first.Set();
        permits.Release();
        second.Set();
        if (!WaitHandle.WaitAll(set, TimeSpan.Zero, false)) return -3;
        if (permits.WaitOne(0) || first.WaitOne(0) || !second.WaitOne(0)) return -4;
        first.Set();
        permits.Release();
        if (!WaitHandle.WaitAll(set)) return -5;
        if (WaitHandle.WaitAll(set, TimeSpan.Zero) || WaitHandle.WaitAll(set, 0, true)) return -6;
        return x ^ set.Length;
    }

    public static int Any(int x)
    {
        using var first = new AutoResetEvent(false);
        using var second = new ManualResetEvent(false);
        using var permits = new Semaphore(0, 2);
        WaitHandle[] set = { first, second, permits };
        int score = WaitHandle.WaitAny(set, 0);
        if (score != WaitHandle.WaitTimeout) return -1;
        permits.Release(2);
        if (WaitHandle.WaitAny(set) != 2) return -2;
        second.Set();
        first.Set();
        if (WaitHandle.WaitAny(set, TimeSpan.Zero) != 0) return -3;
        if (WaitHandle.WaitAny(set, 0, true) != 1) return -4;
        second.Reset();
        if (WaitHandle.WaitAny(set, TimeSpan.Zero, false) != 2) return -5;
        return x ^ score ^ (set[0] == first ? 1 : 0);
    }

    public static int MultiProjection(int x)
    {
        using var counter = new CountdownEvent(1);
        using var permits = new SemaphoreSlim(1);
        using var gate = new Mutex();
        WaitHandle[] set = { counter.WaitHandle, permits.AvailableWaitHandle, gate };
        if (WaitHandle.WaitAll(set, 0)) return -1;
        try { gate.ReleaseMutex(); }
        catch (ApplicationException) { x ^= 1; }
        counter.Signal();
        if (!WaitHandle.WaitAll(set, 0)) return -2;
        gate.ReleaseMutex();
        if (permits.CurrentCount != 1) return -3;
        return x ^ 17;
    }

    public static int MultiErrors(int x)
    {
        using var manual = new ManualResetEvent(true);
        var repeated = new WaitHandle[] { manual, manual };
        if (WaitHandle.WaitAny(repeated, 0) != 0) return -1;
        try { WaitHandle.WaitAll(repeated, 0); }
        catch (DuplicateWaitObjectException) { x ^= 1; }
        try { WaitHandle.WaitAny(new WaitHandle[0], 0); }
        catch (ArgumentException e) { if (e.ParamName == "waitHandles") x ^= 2; }
        try { WaitHandle.WaitAll(new WaitHandle[65], 0); }
        catch (NotSupportedException) { x ^= 4; }
        try { WaitHandle.WaitAny(new WaitHandle[1], 0); }
        catch (ArgumentNullException e) { if (e.ParamName == "waitHandles[0]") x ^= 8; }
        try { WaitHandle.WaitAll(null, -2); }
        catch (ArgumentNullException e) { if (e.ParamName == "waitHandles") x ^= 16; }
        return x;
    }

    public static int TrackedSpin(int x)
    {
        var gate = new SpinLock(true);
        bool taken = false;
        if (!gate.IsThreadOwnerTrackingEnabled) return -1;
        gate.Enter(ref taken);
        if (!taken || !gate.IsHeld || !gate.IsHeldByCurrentThread) return -2;
        bool other = false;
        try { gate.TryEnter(0, ref other); }
        catch (LockRecursionException) { x ^= 1; }
        if (other) return -3;
        gate.Exit();
        if (gate.IsHeld || gate.IsHeldByCurrentThread) return -4;
        try { gate.Exit(); }
        catch (SynchronizationLockException) { x ^= 2; }
        try { gate.TryEnter(ref taken); }
        catch (ArgumentException) { x ^= 4; }
        return taken ? -5 : x;
    }

    public static int IndependentSpins(int x)
    {
        var gate = new SpinLock(false);
        bool taken = false;
        gate.TryEnter(TimeSpan.Zero, ref taken);
        if (!taken || gate.IsThreadOwnerTrackingEnabled) return -1;
        var other = gate;
        gate.Exit(false);
        if (gate.IsHeld || !other.IsHeld) return -2;
        bool blocked = false;
        other.TryEnter(0, ref blocked);
        if (blocked) return -3;
        other.Exit(true);
        try { return other.IsHeldByCurrentThread ? -4 : -5; }
        catch (InvalidOperationException) { return x ^ 6; }
    }

    private sealed class Condition
    {
        public int Count;
        public bool Check() { Count++; return Count > 1; }
    }

    public static int Predicates(int x)
    {
        var state = new Condition();
        var condition = new Func<bool>(state.Check);
        if (SpinWait.SpinUntil(condition, 0)) return -1;
        if (!SpinWait.SpinUntil(condition, TimeSpan.Zero)) return -2;
        SpinWait.SpinUntil(condition);
        return x ^ state.Count;
    }

    public static int Progress(int x)
    {
        SpinWait spin = default;
        for (int i = 0; i < 10; ++i) spin.SpinOnce();
        if (!spin.NextSpinWillYield || spin.Count != 10) return -1;
        spin.SpinOnce(-1);
        var copy = spin;
        spin.Reset();
        if (spin.Count != 0 || copy.Count != 11) return -2;
        try { spin.SpinOnce(-2); }
        catch (ArgumentOutOfRangeException e) { if (e.ParamName == "sleep1Threshold") x ^= 1; }
        return x ^ copy.Count;
    }
}
