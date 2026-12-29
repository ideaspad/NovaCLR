using Microsoft.Win32.SafeHandles;
using System;
using System.Runtime.CompilerServices;
using System.Runtime.InteropServices;

public static class HandleLifetime32Cases
{
    private static int released;

    private sealed class Owned : SafeHandle
    {
        internal Owned(int value, bool owns) : base(-3, owns) => SetHandle(value);
        public override bool IsInvalid => handle == -3;
        protected override bool ReleaseHandle()
        {
            released += (int)handle + (IsClosed ? 101 : 17);
            handle = -3;
            return true;
        }
    }

    private sealed class Critical : CriticalHandle
    {
        internal Critical(int value) : base(-4) => SetHandle(value);
        public override bool IsInvalid => handle == -4;
        protected override bool ReleaseHandle()
        {
            released += (int)handle + (IsClosed ? 59 : 13);
            return false;
        }
    }

    private sealed class Minus : SafeHandleMinusOneIsInvalid
    {
        internal Minus(int value) : base(true) => SetHandle(value);
        protected override bool ReleaseHandle() { released += 3; return true; }
    }

    private sealed class Zero : SafeHandleZeroOrMinusOneIsInvalid
    {
        internal Zero(int value) : base(true) => SetHandle(value);
        protected override bool ReleaseHandle() { released += 7; return true; }
    }

    private sealed class CriticalMinus : CriticalHandleMinusOneIsInvalid
    {
        internal CriticalMinus(int value) => SetHandle(value);
        protected override bool ReleaseHandle() { released += 11; return true; }
    }

    private sealed class CriticalZero : CriticalHandleZeroOrMinusOneIsInvalid
    {
        internal CriticalZero(int value) => SetHandle(value);
        protected override bool ReleaseHandle() { released += 13; return true; }
    }

    public static int SentinelBases(int x)
    {
        released = 0;
        var minus = new Minus(x);
        var zero = new Zero(x);
        var criticalMinus = new CriticalMinus(x);
        var criticalZero = new CriticalZero(x);
        int invalid = (minus.IsInvalid ? 1 : 0) + (zero.IsInvalid ? 2 : 0) +
            (criticalMinus.IsInvalid ? 4 : 0) + (criticalZero.IsInvalid ? 8 : 0);
        minus.Close();
        zero.Dispose();
        criticalMinus.Close();
        criticalZero.Dispose();
        return released * 17 + invalid;
    }

    public static int ClosedReferences(int x)
    {
        released = 0;
        var item = new Owned(x, true);
        bool acquired = false;
        item.Close();
        int result = 0;
        try { item.DangerousAddRef(ref acquired); }
        catch (ObjectDisposedException) { result += 5; }
        try { item.DangerousRelease(); }
        catch (ObjectDisposedException) { result += 7; }
        return released + result + (acquired ? 1 : 0);
    }

    public static int Owner(int x)
    {
        released = 0;
        SafeHandle item = new Owned(x, true);
        int value = (int)item.DangerousGetHandle();
        item.Close();
        item.Dispose();
        return released + value + (item.IsClosed && item.IsInvalid ? 1 : 0);
    }

    public static int InvalidOrBorrowed(int x)
    {
        released = 0;
        var a = new Owned(-3, true);
        var b = new Owned(x, false);
        a.Dispose();
        b.Dispose();
        return released + (a.IsInvalid && b.IsClosed ? (int)b.DangerousGetHandle() : 8);
    }

    public static int MarkedInvalid(int x)
    {
        released = 0;
        var a = new Owned(x, true);
        var b = new Critical(x);
        a.SetHandleAsInvalid();
        b.SetHandleAsInvalid();
        a.Dispose();
        b.Close();
        return released + (a.IsClosed && b.IsClosed ? 7 : 9);
    }

    public static int CriticalLifetime(int x)
    {
        released = 0;
        CriticalHandle mark = new Critical(-4);
        mark.Close();
        CriticalHandle item = new Critical(x);
        item.Dispose();
        item.Close();
        return released + (mark.IsInvalid && item.IsClosed ? 7 : 3);
    }

    public static int HoldAcrossDispose(int x)
    {
        released = 0;
        var item = new Owned(x, true);
        bool first = false, second = false;
        item.DangerousAddRef(ref first);
        item.DangerousAddRef(ref second);
        item.Dispose();
        item.Dispose();
        item.DangerousRelease();
        int before = released + (item.IsClosed ? -7 : 17);
        item.DangerousRelease();
        return before + released + (first && second && item.IsClosed ? 23 : 19);
    }

    public static int UsingCritical(int x)
    {
        released = 0;
        using (var item = new Critical(x))
        {
            GC.Collect();
            if (item.IsClosed) return 47;
        }
        return released;
    }

    private sealed class Collecting : SafeHandle
    {
        internal Collecting(int value) : base(-1, true) => SetHandle(value);
        public override bool IsInvalid
        {
            get
            {
                GC.Collect();
                return handle == -1;
            }
        }

        protected override bool ReleaseHandle()
        {
            GC.Collect();
            released += (int)handle + 37;
            Dispose();
            return true;
        }
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static void DropCollecting(int x)
    {
        var item = new Collecting(x);
        item.SetHandleAsInvalid();
        _ = new Collecting(x);
    }

    public static int FinalizerCollection(int x)
    {
        released = 0;
        DropCollecting(x);
        GC.Collect();
        GC.WaitForPendingFinalizers();
        return released;
    }

    public static int DelayedClose(int x)
    {
        released = 0;
        var item = new Collecting(x);
        bool first = false, second = false;
        item.DangerousAddRef(ref first);
        item.Dispose();
        item.DangerousAddRef(ref second);
        item.DangerousRelease();
        int before = item.IsClosed ? 3 : 7;
        item.DangerousRelease();
        return released + before + (first && second ? 9 : -7);
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static void Drop(int x)
    {
        _ = new Owned(x, true);
        _ = new Critical(x);
        _ = new Owned(x, false);
    }

    public static int WaitForHandles(int x)
    {
        released = 0;
        Drop(x);
        GC.Collect();
        GC.WaitForPendingFinalizers();
        GC.Collect();
        GC.WaitForPendingFinalizers();
        return released;
    }
}
