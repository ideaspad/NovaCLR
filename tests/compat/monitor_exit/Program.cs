using System;
using System.Threading;

static class Program
{
    static void Run(int k, int depth, int release, bool dropLive)
    {
        using ManualResetEventSlim ready = new();
        using ManualResetEventSlim resume = new();
        Thread worker = new(() =>
        {
            int initial = ExitGate.Begin(k);
            int held = ExitGate.Take(depth);
            int left = ExitGate.Release(release);
            Console.WriteLine($"take {initial} {held} {left} {ExitGate.Owner(0)} {ExitGate.Attempt(0)}");
            if (dropLive) ExitGate.Drop(0);
            ready.Set();
            if (!resume.Wait(TimeSpan.FromSeconds(20))) throw new TimeoutException("resume");
            int identity = ExitGate.Owner(0);
            int attempt = ExitGate.Attempt(0);
            int drained = k == 2 && dropLive ? ExitGate.Drain(5) : -1;
            Console.WriteLine($"resume {identity} {attempt} {drained}");
        });
        worker.Start();
        if (!ready.Wait(TimeSpan.FromSeconds(20))) throw new TimeoutException("ready");
        Probe("live");
        resume.Set();
        if (!worker.Join(TimeSpan.FromSeconds(20))) throw new TimeoutException("worker");
        Probe("ended");
        Thread next = new(() => Probe("next"));
        next.Start();
        if (!next.Join(TimeSpan.FromSeconds(20))) throw new TimeoutException("next");
        ExitGate.Drop(0);
        Probe("forgot");
        ExitGate.Drop(0);
        Probe("cleared");
    }

    static void Probe(string label)
    {
        Console.WriteLine($"{label} {ExitGate.Owner(0)} {ExitGate.Collect(0)} " +
            $"{ExitGate.Attempt(0)} {ExitGate.WrongExit(0)}");
    }

    static void Main()
    {
        Run(0, 0, 0, false);
        Run(0, 1, 0, false);
        Run(0, 3, 0, false);
        Run(0, 3, 2, false);
        Run(0, 3, 3, false);
        Run(0, 3, 0, true);
        Run(1, 2, 1, false);
        Run(2, 3, 1, false);
        Run(2, 3, 1, true);
        Run(3, 3, 1, true);
        Run(4, 3, 2, true);
    }
}
