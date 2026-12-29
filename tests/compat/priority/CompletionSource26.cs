using System;
using System.Collections.Generic;
using System.Threading.Tasks;

public static class CompletionSource26Cases
{
    public static int State(int x)
    {
        object state = x;
        var a = new TaskCompletionSource(state);
        var b = new TaskCompletionSource<int>(state);
        state = null;
        GC.Collect();
        if (a.Task.AsyncState != b.Task.AsyncState) return -1;
        a.SetResult();
        b.SetResult(~x);
        GC.Collect();
        return (int)b.Task.AsyncState + b.Task.Result ^ (int)a.Task.AsyncState;
    }

    public static int Linked(int x)
    {
        var source = new TaskCompletionSource<int>((object)x, TaskCreationOptions.AttachedToParent);
        var task = source.Task;
        source.SetResult(7);
        source = null;
        GC.Collect();
        return task.CreationOptions == TaskCreationOptions.AttachedToParent ?
            task.Result ^ (int)task.AsyncState : -2;
    }

    public static int Flags(int x)
    {
        var flags = TaskCreationOptions.RunContinuationsAsynchronously | TaskCreationOptions.AttachedToParent;
        var a = new TaskCompletionSource(flags);
        var b = new TaskCompletionSource<int>(flags);
        var c = new TaskCompletionSource((object)x, flags);
        a.SetResult();
        b.SetResult(9);
        c.SetResult();
        return a.Task.CreationOptions == flags && b.Task.CreationOptions == flags &&
            c.Task.CreationOptions == flags && a.Task.AsyncState == null && b.Task.AsyncState == null ?
            b.Task.Result ^ (int)c.Task.AsyncState : -3;
    }

    public static int BadFlags(int x)
    {
        try
        {
            if (x < 0) _ = new TaskCompletionSource<int>(TaskCreationOptions.LongRunning);
            else _ = new TaskCompletionSource(null, (TaskCreationOptions)128);
        }
        catch (ArgumentOutOfRangeException e) { return x ^ e.ParamName.Length; }
        return -4;
    }

    public static int FaultSnapshot(int x)
    {
        var cause = new InvalidOperationException();
        var other = new Exception();
        var causes = new Exception[] {cause, other, cause};
        var a = new TaskCompletionSource();
        var b = new TaskCompletionSource<int>();
        a.SetException(causes);
        b.SetException(causes);
        causes[0] = null;
        causes[1] = cause;
        GC.Collect();
        if (a.Task.Exception.InnerExceptions.Count != 3 || b.Task.Exception.InnerExceptions[1] != other) return -5;
        try { b.Task.GetAwaiter().GetResult(); }
        catch (InvalidOperationException e) { return e == cause && a.Task.Exception.InnerException == cause ? x ^ 11 : -6; }
        return -7;
    }

    public static int Repeated(int x)
    {
        var a = new TaskCompletionSource();
        var b = new TaskCompletionSource<int>();
        var causes = new Exception[] {new Exception(), new InvalidOperationException()};
        if (!a.TrySetException(causes) || !b.TrySetException(causes)) return -8;
        if (a.TrySetException(causes) || b.TrySetException(causes)) return -9;
        try { b.SetException(causes); }
        catch (InvalidOperationException) { return a.Task.IsFaulted && b.Task.IsFaulted ? x ^ 13 : -10; }
        return -11;
    }

    public static int Empty(int x)
    {
        var a = new TaskCompletionSource();
        a.SetResult();
        try
        {
            if (x < 0) a.TrySetException(new Exception[0]);
            else a.SetException(new Exception[] {new Exception(), null});
        }
        catch (ArgumentException e) { return a.Task.IsCompletedSuccessfully ? x ^ e.ParamName.Length : -12; }
        return -13;
    }

    public static int Missing(int x)
    {
        var a = new TaskCompletionSource<int>();
        try { a.TrySetException((IEnumerable<Exception>)null); }
        catch (ArgumentNullException e)
        {
            a.SetResult(x);
            return a.Task.Result ^ e.ParamName.Length;
        }
        return -14;
    }

    public static int NullWait(int x)
    {
        try
        {
            if (x < 0) Task.WaitAll((Task[])null, -2);
            else Task.WaitAny((Task[])null, 0);
        }
        catch (ArgumentNullException e) { return x ^ e.ParamName.Length; }
        return -15;
    }
}
