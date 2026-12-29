using System;
using System.Diagnostics;
using System.Runtime.CompilerServices;
using Edi = System.Runtime.ExceptionServices.ExceptionDispatchInfo;

public static class Relay
{
    [MethodImpl(MethodImplOptions.NoInlining)]
    public static int Filter(Func<Edi, int> callback, Edi saved)
    {
        try { saved.Throw(); }
        catch (Exception current) when (current == saved.SourceException && callback(saved) > 0)
        {
            return current is DivideByZeroException ? 101 : 102;
        }
        catch (Exception) { throw; }
        return -10;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    public static int Observe(Func<Exception, int> callback, Exception error)
    {
        try { Edi.Throw(error); }
        catch (Exception current) when (error == current && callback(current) != 0) { return 103; }
        catch (Exception) { throw; }
        return -11;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    public static int Nested(Func<Edi, int> first, Func<Exception, int> next, Edi saved)
    {
        try
        {
            try { return first(saved); }
            catch (Exception current) when (next(current) == 1) { return 107; }
        }
        finally { if (saved.SourceException is DivideByZeroException) first(saved); }
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    public static int Scalar(Func<int, int> callback, int x)
    {
        try { return callback(x); }
        catch (DivideByZeroException) { return 42; }
        catch (Exception e) when (e is NullReferenceException && x < 0)
        {
            Edi.Capture(e).Throw();
            return -17;
        }
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    public static int Preserve(Func<Edi, int> raise, Func<Edi, int> filter, Edi saved)
    {
        Edi snapshot = null;
        try { return raise(saved); }
        catch (Exception e) when (filter(snapshot = Edi.Capture(e)) == -1) { return -90; }
        catch (Exception e)
        {
            if (snapshot.SourceException != e) return -91;
            snapshot.Throw();
            return -92;
        }
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    public static int Attach(Func<Exception, int> callback, Exception e)
    {
        try { callback(e); }
        catch (Exception current) when (current == e)
        {
            var captured = Edi.Capture(current);
            captured.Throw();
        }
        return -93;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    public static int Notify(Action<int> callback, int x)
    {
        Edi saved = null;
        try { callback(x); }
        catch (Exception e) when ((saved = Edi.Capture(e)) == null) { return -94; }
        catch (Exception e) when (saved.SourceException == e)
        {
            if (x < 0) throw;
            saved.Throw();
        }
        return 73;
    }
}
