using System;
using System.Threading;

internal static class Program
{
    static void Probe(string label, int key)
    {
        Console.WriteLine($"{label} {Gate.Held(key)} {Gate.Attempts(key)} {Gate.Signals(key)} " +
            $"{Gate.Leave(key)} {Gate.Held(key)}");
    }

    static void Main()
    {
        Console.WriteLine($"start {Gate.Held(0)} {Gate.Acquire(0)} {Gate.Acquire(0)}");
        using ManualResetEventSlim ready = new();
        using ManualResetEventSlim resume = new();
        Thread worker = new(() =>
        {
            Probe("worker-foreign", 0);
            Console.WriteLine($"worker-acquire {Gate.Acquire(1)}");
            ready.Set();
            if (!resume.Wait(TimeSpan.FromSeconds(20))) throw new TimeoutException("resume");
            Probe("worker-own", 1);
            Probe("worker-free", 0);
            Console.WriteLine($"abandon {Gate.Acquire(2)}");
        });
        worker.Start();
        if (!ready.Wait(TimeSpan.FromSeconds(20))) throw new TimeoutException("ready");
        Probe("host-foreign", 1);
        Console.WriteLine($"nested-lazy {Gate.Initialize(0)} {Gate.Initialize(1)} {Gate.Calls(0)}");
        Probe("host-nested", 0);
        Probe("host-release", 0);
        resume.Set();
        if (!worker.Join(TimeSpan.FromSeconds(20))) throw new TimeoutException("join");
        Probe("host-free", 1);
        Console.WriteLine($"free-lazy {Gate.Initialize(0)} {Gate.Initialize(1)} {Gate.Calls(0)}");
        Probe("host-ended", 2);
        try { Gate.EnterThenThrow(0); }
        catch (InvalidOperationException) { Probe("host-fault", 0); }
        Console.WriteLine($"current {LocalGate.ThreadObject(1)} {LocalGate.ThreadObject(0)} {LocalGate.ThreadObject(2)}");
        Console.WriteLine($"literal {LocalGate.Literal(1)} {LocalGate.Literal(0)} {LocalGate.Literal(2)}");
    }
}
