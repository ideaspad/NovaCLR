using System;
using System.Threading;

public static class ThreadExtras32Cases
{
    public static int Domain(int x)
    {
        var current = AppDomain.CurrentDomain;
        if (current != Thread.GetDomain()) return -1;
        int id = Thread.GetDomainID();
        if (id != current.Id) return -2;
        return x ^ (id + Thread.GetDomain().Id * 5);
    }

    public static int UnnamedSlots(int x)
    {
        var first = Thread.AllocateDataSlot();
        var second = Thread.AllocateDataSlot();
        if (Thread.GetData(first) != null || first == second) return -1;
        Thread.SetData(first, x);
        Thread.SetData(second, ~x);
        GC.Collect();
        int value = (int)Thread.GetData(first);
        Thread.SetData(first, null);
        if (Thread.GetData(first) != null) return -2;
        return value ^ ((int)Thread.GetData(second) >> 5);
    }

    public static int NamedSlots(int x)
    {
        var original = Thread.AllocateNamedDataSlot("Ledger");
        try
        {
            Thread.SetData(original, x);
            if (Thread.GetNamedDataSlot("Ledger") != original) return -1;
            if (Thread.GetData(Thread.GetNamedDataSlot("ledger")) != null) return -2;
            Thread.FreeNamedDataSlot("Ledger");
            var next = Thread.GetNamedDataSlot("Ledger");
            if (next == original || Thread.GetData(next) != null) return -3;
            Thread.SetData(next, 77);
            GC.Collect();
            return (int)Thread.GetData(original) ^ (int)Thread.GetData(next);
        }
        finally
        {
            Thread.FreeNamedDataSlot("Ledger");
            Thread.FreeNamedDataSlot("ledger");
        }
    }

    public static int SlotErrors(int x)
    {
        try { Thread.AllocateNamedDataSlot(null); }
        catch (ArgumentNullException e) { if (e.ParamName == "key") x ^= 1; }
        try { Thread.GetNamedDataSlot(null); }
        catch (ArgumentNullException e) { if (e.ParamName == "key") x ^= 2; }
        try { Thread.FreeNamedDataSlot(null); }
        catch (ArgumentNullException e) { if (e.ParamName == "key") x ^= 4; }
        try { Thread.GetData(null); }
        catch (ArgumentNullException e) { if (e.ParamName == "slot") x ^= 8; }
        try { Thread.SetData(null, null); }
        catch (ArgumentNullException e) { if (e.ParamName == "slot") x ^= 16; }
        var slot = Thread.AllocateNamedDataSlot("");
        try
        {
            Thread.SetData(slot, 17);
            try { Thread.AllocateNamedDataSlot(""); }
            catch (ArgumentException e) { x ^= e.Message.Length; }
            return x + (int)Thread.GetData(Thread.GetNamedDataSlot(""));
        }
        finally { Thread.FreeNamedDataSlot(""); }
    }

    public static int Sequence(int x)
    {
        var gate = new ReaderWriterLock();
        var initial = gate.WriterSeqNum;
        if (!gate.AnyWritersSince(0) || gate.AnyWritersSince(initial)) return -1;
        gate.AcquireWriterLock(0);
        if (gate.AnyWritersSince(initial) || !gate.IsWriterLockHeld) return -2;
        gate.AcquireReaderLock(TimeSpan.Zero);
        if (gate.IsReaderLockHeld) return -3;
        gate.ReleaseReaderLock();
        if (!gate.IsWriterLockHeld) return -4;
        gate.ReleaseWriterLock();
        if (gate.IsWriterLockHeld || !gate.AnyWritersSince(initial)) return -5;
        int next = gate.WriterSeqNum;
        gate.AcquireWriterLock(TimeSpan.Zero);
        gate.AcquireWriterLock(Timeout.Infinite);
        if (gate.AnyWritersSince(next)) return -6;
        gate.ReleaseWriterLock();
        gate.ReleaseWriterLock();
        if (!gate.AnyWritersSince(next)) return -7;
        return initial + 10 * next + 100 * gate.WriterSeqNum + (gate.AnyWritersSince(x) ? 1 : 0);
    }

    public static int Promote(int x)
    {
        var gate = new ReaderWriterLock();
        gate.AcquireReaderLock(0);
        gate.AcquireReaderLock(Timeout.InfiniteTimeSpan);
        int seq = gate.WriterSeqNum;
        LockCookie first = gate.UpgradeToWriterLock(TimeSpan.Zero);
        if (gate.IsReaderLockHeld || !gate.IsWriterLockHeld) return -1;
        LockCookie second = gate.UpgradeToWriterLock(0);
        if (first == second || !gate.IsWriterLockHeld) return -2;
        gate.DowngradeFromWriterLock(ref second);
        if (!gate.IsWriterLockHeld) return -3;
        gate.DowngradeFromWriterLock(ref first);
        if (!gate.IsReaderLockHeld || gate.IsWriterLockHeld) return -4;
        gate.ReleaseReaderLock();
        if (!gate.IsReaderLockHeld) return -5;
        gate.ReleaseReaderLock();
        if (gate.IsReaderLockHeld) return -6;
        return x ^ (gate.AnyWritersSince(seq) ? 100 + gate.WriterSeqNum : 0);
    }

    public static int Restore(int x)
    {
        var gate = new ReaderWriterLock();
        gate.AcquireWriterLock(0);
        gate.AcquireWriterLock(0);
        LockCookie saved = gate.ReleaseLock();
        LockCookie copy = saved;
        if (!saved.Equals(copy) || saved != copy || gate.IsWriterLockHeld) return -1;
        int before = gate.WriterSeqNum;
        GC.Collect();
        gate.RestoreLock(ref saved);
        if (saved == copy || !gate.IsWriterLockHeld) return -2;
        gate.ReleaseWriterLock();
        if (!gate.IsWriterLockHeld) return -3;
        gate.ReleaseWriterLock();
        if (!gate.AnyWritersSince(before)) return -4;
        gate.RestoreLock(ref copy);
        gate.ReleaseWriterLock();
        gate.ReleaseWriterLock();
        if (gate.IsWriterLockHeld || !saved.Equals(copy)) return -5;
        return x ^ gate.WriterSeqNum;
    }

    public static int EmptyAndReader(int x)
    {
        var gate = new ReaderWriterLock();
        var saved = gate.ReleaseLock();
        if (saved == default) return -1;
        gate.RestoreLock(ref saved);
        if (gate.IsReaderLockHeld || gate.IsWriterLockHeld) return -2;
        var before = gate.UpgradeToWriterLock(-1);
        gate.DowngradeFromWriterLock(ref before);
        if (gate.IsReaderLockHeld || gate.IsWriterLockHeld) return -3;
        gate.AcquireReaderLock(0);
        saved = gate.ReleaseLock();
        if (gate.IsReaderLockHeld) return -4;
        gate.RestoreLock(ref saved);
        if (!gate.IsReaderLockHeld) return -5;
        gate.ReleaseReaderLock();
        return x ^ gate.WriterSeqNum;
    }

    public static int InvalidUse(int x)
    {
        var gate = new ReaderWriterLock();
        try { gate.ReleaseReaderLock(); }
        catch (ApplicationException e) { x ^= e.HResult; }
        try { gate.ReleaseWriterLock(); }
        catch (ApplicationException e) { x ^= e.Message.Length; }
        LockCookie bad = default;
        try { gate.RestoreLock(ref bad); }
        catch (ApplicationException e) { x ^= e.HResult; }
        gate.AcquireReaderLock(0);
        try { gate.AcquireWriterLock(0); }
        catch (ApplicationException e) { x ^= e.HResult; }
        if (!gate.IsReaderLockHeld || gate.IsWriterLockHeld) return -1;
        var saved = gate.ReleaseLock();
        gate.AcquireWriterLock(0);
        try { gate.RestoreLock(ref saved); }
        catch (SynchronizationLockException e) { x ^= e.Message.Length; }
        gate.ReleaseWriterLock();
        gate.RestoreLock(ref saved);
        gate.ReleaseReaderLock();
        try { gate.RestoreLock(ref saved); }
        catch (ApplicationException e) { x ^= e.Message.Length; }
        return x;
    }

    public static int BadTimeout(int x)
    {
        var gate = new ReaderWriterLock();
        try { gate.AcquireReaderLock(-2); }
        catch (ArgumentOutOfRangeException e) { if (e.ParamName == "millisecondsTimeout") x ^= 1; }
        try { gate.AcquireWriterLock(TimeSpan.MinValue); }
        catch (ArgumentOutOfRangeException e) { if (e.ParamName == "timeout") x ^= 2; }
        try { gate.UpgradeToWriterLock(TimeSpan.MaxValue); }
        catch (ArgumentOutOfRangeException e) { if (e.ParamName == "timeout") x ^= 4; }
        if (gate.IsReaderLockHeld || gate.IsWriterLockHeld) return -1;
        return x;
    }
}
