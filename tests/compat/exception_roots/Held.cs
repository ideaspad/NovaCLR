using System;
using System.Runtime.CompilerServices;
using System.Runtime.ExceptionServices;
using System.Threading;

public static class Held
{
    [ThreadStatic] private static int[] threadCell;

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static int[] Cells(WeakReference<int[]> weak, int x)
    {
        int[] cells = new int[1];
        cells[0] = x ^ 71;
        weak.SetTarget(cells);
        return cells;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static bool Alive(WeakReference<int[]> weak, int x)
    {
        GC.Collect();
        return weak.TryGetTarget(out var cells) && cells[0] == (x ^ 71);
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static InvalidOperationException Make(WeakReference<int[]> weak, int x)
    {
        var error = new InvalidOperationException("payload");
        error.Data["cells"] = Cells(weak, x);
        return error;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static string Key(WeakReference<int[]> weak, int x) => Alive(weak, x) ? "cells" : "lost";

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static int Read(Exception fault, bool alive) =>
        alive ? ((int[])fault.Data["cells"])[0] : -701;

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static int Argument(WeakReference<int[]> weak, int x) =>
        Read(Make(weak, x), Alive(weak, x));

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static int Receiver(WeakReference<int[]> weak, int x) =>
        ((int[])Make(weak, x).Data[Key(weak, x)])[0];

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static int Chain(WeakReference<int[]> weak, int x)
    {
        var outer = new Exception("outer", Make(weak, x));
        return Read(outer.InnerException, Alive(weak, x));
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static int Captured(WeakReference<int[]> weak, int x)
    {
        var edi = ExceptionDispatchInfo.Capture(Make(weak, x));
        GC.Collect();
        return Read(edi.SourceException, Alive(weak, x));
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static int Cycle(WeakReference<int[]> weak, int x)
    {
        var first = new Exception("first");
        var second = Make(weak, x);
        first.Data["next"] = second;
        second.Data["next"] = first;
        GC.Collect();
        return Read((Exception)first.Data["next"], Alive(weak, x));
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static int ArraySlot(WeakReference<int[]> weak, int x)
    {
        Exception[] errors = new Exception[1];
        errors[0] = Make(weak, x);
        GC.Collect();
        return Read(errors[0], Alive(weak, x));
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static void Raise(WeakReference<int[]> weak, int x) => throw Make(weak, x);

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static bool Mark(WeakReference<int[]> weak, int x, ref int order, int digit)
    {
        order = order * 10 + (Alive(weak, x) ? digit : 9);
        return digit == 3;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static void Rethrow(WeakReference<int[]> weak, int x, ref int order)
    {
        try { Raise(weak, x); }
        catch (InvalidOperationException) when (Mark(weak, x, ref order, 1)) { order = -701; }
        catch (InvalidOperationException)
        {
            Mark(weak, x, ref order, 2);
            throw;
        }
        finally { Mark(weak, x, ref order, 4); }
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static int Recover(WeakReference<int[]> weak, int x)
    {
        int order = 0;
        int result = -702;
        try { Rethrow(weak, x, ref order); }
        catch (Exception e) when (Mark(weak, x, ref order, 3))
        {
            Mark(weak, x, ref order, 5);
            result = Read(e, true);
        }
        finally
        {
            order = order * 10 + 6;
        }
        return result ^ order;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static int Swallowed(WeakReference<int[]> weak, int x)
    {
        int order = 0;
        try
        {
            try { Raise(weak, x); }
            finally { Mark(weak, x, ref order, 4); }
        }
        catch (Exception) when (Mark(weak, x, ref order, 1)) { return -703; }
        catch (Exception) { Mark(weak, x, ref order, 5); }
        finally { order = order * 10 + 6; }
        return order;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static int Pin(WeakReference<int[]> weak, int x)
    {
        try { Raise(weak, x); }
        catch (Exception fault)
        {
            threadCell = (int[])fault.Data["cells"];
            return Thread.CurrentThread.ManagedThreadId == Environment.CurrentManagedThreadId ? 1 : -1;
        }
        return -2;
    }

    public static int Operand(int x)
    {
        var weak = new WeakReference<int[]>(new int[0]);
        int result = Argument(weak, x);
        return Alive(weak, x) ? -901 : result;
    }

    public static int Table(int x)
    {
        var weak = new WeakReference<int[]>(new int[0]);
        int result = Receiver(weak, x);
        return Alive(weak, x) ? -902 : result;
    }

    public static int Nested(int x)
    {
        var weak = new WeakReference<int[]>(new int[0]);
        int result = Chain(weak, x);
        return Alive(weak, x) ? -903 : result;
    }

    public static int Dispatch(int x)
    {
        var weak = new WeakReference<int[]>(new int[0]);
        int result = Captured(weak, x);
        return Alive(weak, x) ? -904 : result;
    }

    public static int Cyclic(int x)
    {
        var weak = new WeakReference<int[]>(new int[0]);
        int result = Cycle(weak, x);
        return Alive(weak, x) ? -905 : result;
    }

    public static int Vector(int x)
    {
        var weak = new WeakReference<int[]>(new int[0]);
        int result = ArraySlot(weak, x);
        return Alive(weak, x) ? -906 : result;
    }

    public static int Search(int x)
    {
        var weak = new WeakReference<int[]>(new int[0]);
        int result = Recover(weak, x);
        return Alive(weak, x) ? -907 : result;
    }

    public static int Reject(int x)
    {
        var weak = new WeakReference<int[]>(new int[0]);
        int result = Swallowed(weak, x);
        return Alive(weak, x) ? -908 : result;
    }

    public static int Local(int x)
    {
        var weak = new WeakReference<int[]>(new int[0]);
        int tag = Pin(weak, x);
        bool held = Alive(weak, x);
        threadCell = null;
        return Alive(weak, x) ? -909 : held ? tag : -709;
    }
    private sealed class Envelope
    {
        public int[] Body;
        public int Tag;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static Exception Boxed(WeakReference<int[]> weak, int x)
    {
        var error = new Exception();
        var envelope = new Envelope();
        envelope.Body = Cells(weak, x);
        envelope.Tag = x ^ 29;
        error.Data["box"] = envelope;
        return error;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static int ReadBox(WeakReference<int[]> weak, int x)
    {
        var fault = Boxed(weak, x);
        GC.Collect();
        var envelope = (Envelope)fault.Data["box"];
        return envelope.Body[0] ^ envelope.Tag;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static void StoreKey(Exception fault, WeakReference<int[]> weak, int x) =>
        fault.Data[Cells(weak, x)] = "key";

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static int KeyOnly(WeakReference<int[]> weak, int x)
    {
        var fault = new Exception();
        StoreKey(fault, weak, x);
        bool held = Alive(weak, x);
        fault.Data.Clear();
        return Alive(weak, x) ? -710 : held ? 13 : -711;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static int ViaTask(WeakReference<int[]> weak, int x)
    {
        var task = System.Threading.Tasks.Task.FromException<int>(Make(weak, x));
        GC.Collect();
        return Read(task.Exception.InnerException, Alive(weak, x));
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static int ViaEvent(WeakReference<int[]> weak, int x)
    {
        var args = new FirstChanceExceptionEventArgs(Make(weak, x));
        GC.Collect();
        return Read(args.Exception, Alive(weak, x));
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static int ViaUnhandled(WeakReference<int[]> weak, int x)
    {
        var args = new UnhandledExceptionEventArgs(Make(weak, x), false);
        GC.Collect();
        return Read((Exception)args.ExceptionObject, Alive(weak, x));
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static int ViaTaskEvent(WeakReference<int[]> weak, int x)
    {
        var args = new System.Threading.Tasks.UnobservedTaskExceptionEventArgs(new AggregateException(Make(weak, x)));
        GC.Collect();
        return Read(args.Exception.InnerException, Alive(weak, x));
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static int ViaList(WeakReference<int[]> weak, int x)
    {
        var list = new AggregateException(Make(weak, x)).InnerExceptions;
        GC.Collect();
        return Read(list[0], Alive(weak, x));
    }

    private static int observed;

    private static bool Visit(Exception fault)
    {
        GC.Collect();
        if (fault is InvalidOperationException) observed ^= ((int[])fault.Data["cells"])[0];
        else observed = 91;
        return true;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static int Temporary(WeakReference<int[]> weak, int x)
    {
        observed = 0;
        new AggregateException(new Exception[] { new Exception(), Make(weak, x) })
            .Handle(new Func<Exception, bool>(Visit));
        return observed;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static int NestedCleanup(WeakReference<int[]> weak, int x)
    {
        int order = 0;
        try
        {
            try { Raise(weak, x); }
            finally
            {
                try { throw new ArgumentException(); }
                catch (ArgumentException) { Mark(weak, x, ref order, 2); }
                Mark(weak, x, ref order, 4);
            }
        }
        catch (Exception error) when (Mark(weak, x, ref order, 3))
        {
            Mark(weak, x, ref order, 5);
            return Read(error, true) ^ order;
        }
        return -718;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static int Intercept(WeakReference<int[]> weak, int x)
    {
        try
        {
            try { Raise(weak, x); }
            finally { throw new ArgumentException(); }
        }
        catch (ArgumentException) { return x ^ 17; }
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static int Deep(WeakReference<int[]> weak, int x)
    {
        Exception current = Make(weak, x);
        for (int i = 0; i < 1024; ++i) current = new Exception("layer", current);
        GC.Collect();
        for (int i = 0; i < 1024; ++i) current = current.InnerException;
        return Read(current, Alive(weak, x));
    }

    public static int Field(int x)
    {
        var weak = new WeakReference<int[]>(new int[0]);
        int result = ReadBox(weak, x);
        return Alive(weak, x) ? -910 : result;
    }

    public static int KeyReference(int x)
    {
        var weak = new WeakReference<int[]>(new int[0]);
        int result = KeyOnly(weak, x);
        return Alive(weak, x) ? -911 : result;
    }

    public static int FailedTask(int x)
    {
        var weak = new WeakReference<int[]>(new int[0]);
        int result = ViaTask(weak, x);
        return Alive(weak, x) ? -912 : result;
    }

    public static int Event(int x)
    {
        var weak = new WeakReference<int[]>(new int[0]);
        int result = ViaEvent(weak, x);
        return Alive(weak, x) ? -913 : result;
    }

    public static int Unhandled(int x)
    {
        var weak = new WeakReference<int[]>(new int[0]);
        int result = ViaUnhandled(weak, x);
        return Alive(weak, x) ? -914 : result;
    }

    public static int TaskEvent(int x)
    {
        var weak = new WeakReference<int[]>(new int[0]);
        int result = ViaTaskEvent(weak, x);
        return Alive(weak, x) ? -915 : result;
    }

    public static int Children(int x)
    {
        var weak = new WeakReference<int[]>(new int[0]);
        int result = ViaList(weak, x);
        return Alive(weak, x) ? -916 : result;
    }

    public static int Handler(int x)
    {
        var weak = new WeakReference<int[]>(new int[0]);
        int result = Temporary(weak, x);
        return Alive(weak, x) ? -917 : result;
    }

    public static int Cleanup(int x)
    {
        var weak = new WeakReference<int[]>(new int[0]);
        int result = NestedCleanup(weak, x);
        return Alive(weak, x) ? -918 : result;
    }

    public static int Replace(int x)
    {
        var weak = new WeakReference<int[]>(new int[0]);
        int result = Intercept(weak, x);
        return Alive(weak, x) ? -919 : result;
    }

    public static int Depth(int x)
    {
        var weak = new WeakReference<int[]>(new int[0]);
        int result = Deep(weak, x);
        return Alive(weak, x) ? -920 : result;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static bool FaultingFilter(WeakReference<int[]> weak, int x, ref int order)
    {
        Mark(weak, x, ref order, 1);
        throw new ArgumentException();
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static void Unwind(WeakReference<int[]> weak, int x, ref int order)
    {
        try
        {
            try { Raise(weak, x); }
            finally { Mark(weak, x, ref order, 4); }
        }
        finally { Mark(weak, x, ref order, 6); }
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static int Both(WeakReference<int[]> weak, int x)
    {
        int order = 0;
        try { Unwind(weak, x, ref order); }
        catch (Exception) when (FaultingFilter(weak, x, ref order)) { return -723; }
        catch (Exception e) { return Read(e, Alive(weak, x)) ^ order; }
        return -724;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static ExceptionDispatchInfo Save(WeakReference<int[]> weak, int x)
    {
        try { Raise(weak, x); }
        catch (Exception e) { return ExceptionDispatchInfo.Capture(e); }
        return null;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static int Replay(WeakReference<int[]> weak, int x)
    {
        var stored = Save(weak, x);
        GC.Collect();
        try { stored.Throw(); }
        catch (InvalidOperationException e)
        {
            return Read(e, Alive(weak, x)) ^ TraceCode(e.StackTrace);
        }
        return -725;
    }

    private static int TraceCode(string trace)
    {
        int result = 17;
        for (int i = 0; i < trace.Length; ++i) result = unchecked(result * 31 + trace[i]);
        return result;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static void Report(WeakReference witness) => throw new ArgumentException();

    public static int UntypedTrace(int x)
    {
        var weak = new WeakReference(new int[1]);
        try { Report(weak); }
        catch (ArgumentException error) { return TraceCode(error.StackTrace) ^ x; }
        return -726;
    }

    public static int TwoCleanups(int x)
    {
        var weak = new WeakReference<int[]>(new int[0]);
        int result = Both(weak, x);
        return Alive(weak, x) ? -921 : result;
    }

    public static int DispatchThrow(int x)
    {
        var weak = new WeakReference<int[]>(new int[0]);
        int result = Replay(weak, x);
        return Alive(weak, x) ? -922 : result;
    }

    internal static int Set(int x)
    {
        var weak = new WeakReference<int[]>(new int[0]);
        int tag = Pin(weak, x);
        return tag == 1 && Alive(weak, x) ? threadCell[0] : -721;
    }

    internal static int Current(int x)
    {
        GC.Collect();
        return threadCell == null ? x : threadCell[0];
    }

    internal static int Clear(int x)
    {
        threadCell = null;
        return Current(x);
    }
}

public static class Worker
{
    public static int Set(int x) => Held.Set(x);
    public static int Current(int x) => Held.Current(x);
    public static int Clear(int x) => Held.Clear(x);
    public static int Id(int x) => Thread.CurrentThread.ManagedThreadId;
    public static int Failing(int x)
    {
        if (Held.Set(x) < 0) return -722;
        throw new InvalidOperationException();
    }
    public static int Bytes(int x) => (int)GC.GetTotalMemory(true);
}
