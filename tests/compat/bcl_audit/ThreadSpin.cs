using System;
using System.Threading;

public static class Entry
{
    public static int Direct(int x)
    {
        Thread.SpinWait(x);
        return x;
    }

    public static int Short(int x)
    {
        Thread.SpinWait(x <= 0 ? x : x % 1024);
        return x;
    }

    public static int Boundary(int x)
    {
        Thread.SpinWait(x < 0 ? 1023 : 1024);
        return x;
    }

    public static int Mixed(int x)
    {
        int id = Environment.CurrentManagedThreadId;
        Thread.SpinWait(1025);
        Thread.Yield();
        GC.Collect();
        Thread.Sleep(0);
        Thread.SpinWait(1);
        return id == Environment.CurrentManagedThreadId ? x : ~x;
    }

    public static int Canceled(int x)
    {
        var source = new CancellationTokenSource();
        var token = source.Token;
        source.Cancel();
        Thread.SpinWait(1024);
        try { token.ThrowIfCancellationRequested(); }
        catch (OperationCanceledException) { return x; }
        return ~x;
    }

    // Only the NovaCLR cooperative timer probe assumes a precise polling point.
    public static int Timer(int mode)
    {
        var source = new CancellationTokenSource();
        var token = source.Token;
        source.CancelAfter(mode < 0 ? 60000 : 0);
        if (mode < 0) source.CancelAfter(-1);
        Thread.SpinWait(mode == 0 ? 0 : 1025);
        try { token.ThrowIfCancellationRequested(); }
        catch (OperationCanceledException) { return 1; }
        return 0;
    }

    private sealed class Listener
    {
        public int Identity;

        public void Observe()
        {
            GC.Collect();
            Thread.SpinWait(1);
            Identity = Environment.CurrentManagedThreadId;
        }
    }

    public static int TimerGc(int iterations)
    {
        var source = new CancellationTokenSource();
        var listener = new Listener();
        source.Token.Register(new Action(listener.Observe));
        source.CancelAfter(0);
        Thread.SpinWait(iterations);
        return listener.Identity;
    }

    public static void Main()
    {
        int[] values = [0, 1, -1, int.MinValue, int.MaxValue];
        foreach (int x in new int[] { int.MinValue, -1, 0, 1, 1023, 1024, 1025, 8192 })
            if (Direct(x) != x) throw new Exception("SpinWait changed the caller value");
        foreach (Func<int, int> test in new Func<int, int>[] { Short, Boundary, Mixed, Canceled })
        {
            int[] results = Array.ConvertAll(values, value => test(value));
            Console.WriteLine("Entry\t" + test.Method.Name + "\t" + string.Join("\t", results));
        }
    }
}
