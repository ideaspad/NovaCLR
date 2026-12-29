using System;
using System.Threading.Tasks;

public static class TaskSourceGuard
{
    sealed class Box
    {
        public TaskCompletionSource<int> Typed;
        public TaskCompletionSource Plain;
    }

    sealed class Outer
    {
        public Box Inner;
    }

    static Box direct;
    static Outer nested;

    // Every entry allocates the same two source shapes in the same order.
    // Reusing an invocation-local table index would select the new value.
    static Box Fresh(int x)
    {
        var box = new Box { Typed = new TaskCompletionSource<int>(), Plain = new TaskCompletionSource() };
        box.Typed.SetResult(x);
        box.Plain.SetResult();
        return box;
    }

    public static int Seed(int x)
    {
        direct = Fresh(x);
        nested = new Outer { Inner = direct };
        GC.Collect();
        return nested.Inner.Plain.Task.IsCompletedSuccessfully ? direct.Typed.Task.Result : x ^ 1;
    }

    public static int Direct(int x)
    {
        var current = Fresh(x ^ 7);
        GC.Collect();
        return direct.Typed.Task.Result ^ current.Typed.Task.Result;
    }

    public static int Nested(int x)
    {
        var current = Fresh(x ^ 11);
        GC.Collect();
        return nested.Inner.Plain.Task == current.Plain.Task ? 0 : 1;
    }

    public static int Recover(int x)
    {
        var current = Fresh(x);
        direct.Typed = current.Typed;
        nested.Inner.Plain = current.Plain;
        GC.Collect();
        return direct.Plain.Task == current.Plain.Task ? nested.Inner.Typed.Task.Result : x ^ 1;
    }
}
