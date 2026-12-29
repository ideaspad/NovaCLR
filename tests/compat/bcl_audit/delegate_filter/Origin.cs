using System;
using System.Diagnostics;
using System.Runtime.CompilerServices;
using Edi = System.Runtime.ExceptionServices.ExceptionDispatchInfo;

public static class Origin
{
    [MethodImpl(MethodImplOptions.NoInlining)]
    public static int Raise(int x)
    {
        if (x == int.MaxValue) return 17;
        if (x == -1) return 1 / unchecked(x + 1);
        throw null;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    public static int Restore(Edi capture)
    {
        capture.Throw();
        return -41;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    public static int Replace(Exception e) => throw e;

    [MethodImpl(MethodImplOptions.NoInlining)]
    public static int Source(Edi capture) => capture.SourceException is DivideByZeroException ? 2 : 1;

    [MethodImpl(MethodImplOptions.NoInlining)]
    public static int IsKnown(Exception e) => e is DivideByZeroException ? 2 : 0;

    [MethodImpl(MethodImplOptions.NoInlining)]
    public static int Swallow(Edi capture)
    {
        try { capture.Throw(); }
        catch (Exception same) when (same == capture.SourceException)
        {
            return same is DivideByZeroException ? 2 : 1;
        }
        return -42;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    public static int Rethrow(Edi saved)
    {
        try { saved.Throw(); }
        catch (Exception e) when (e == saved.SourceException)
        {
            if (e is DivideByZeroException) return 29;
            throw;
        }
        return -12;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    public static int LocalCatch(Edi saved)
    {
        try { saved.Throw(); }
        catch (DivideByZeroException) { return 41; }
        catch (NullReferenceException) { return 42; }
        catch (Exception) { throw; }
        return -13;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    public static int LocalFinally(Edi saved)
    {
        try { return 13; }
        finally { saved.Throw(); }
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    public static int Fresh(int x)
    {
        try
        {
            if (x == 0) throw new InvalidOperationException();
            throw new ArgumentException();
        }
        catch (ArgumentException e) when (x == 1)
        {
            Edi.Capture(e).Throw();
            return -16;
        }
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    public static int Snapshot(Edi saved)
    {
        Edi copy = null;
        try { saved.Throw(); }
        catch (Exception e) when ((copy = Edi.Capture(e)) == null) { return -81; }
        catch (Exception e)
        {
            if (copy.SourceException != e || saved.SourceException != e) return -82;
            try { copy.Throw(); }
            finally { if (e is DivideByZeroException) saved.Throw(); }
        }
        return -83;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    public static int Any(Edi saved)
    {
        try { saved.Throw(); }
        catch { return 33; }
        return -84;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    public static void Signal(int x)
    {
        if (x == int.MaxValue) return;
        if (x == 1) throw new InvalidOperationException();
        throw null;
    }
}
