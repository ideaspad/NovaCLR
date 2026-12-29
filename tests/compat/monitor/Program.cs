using System;
using System.Threading;

static class Program
{
    static string Observe(Func<bool> operation)
    {
        try
        {
            return operation() ? "ok" : "timeout";
        }
        catch (Exception ex) when (ex is SynchronizationLockException or ArgumentOutOfRangeException
            or ThreadInterruptedException)
        {
            return ex.GetType().Name;
        }
    }

    static void Require(bool value)
    {
        if (!value) throw new Exception("Monitor invariant failed");
    }

    static void Main()
    {
        object gate = new();
        Monitor.Enter(gate);
        Monitor.Enter(gate);
        Console.WriteLine("recursive " + Observe(() => Monitor.TryEnter(gate, 0)));
        Console.WriteLine("invalid-enter " + Observe(() => Monitor.TryEnter(gate, -2)));
        Console.WriteLine("invalid-wait " + Observe(() => Monitor.Wait(gate, -2)));
        Monitor.Pulse(gate);
        Monitor.PulseAll(gate);
        Console.WriteLine("empty " + Observe(() => Monitor.Wait(gate, 0)));
        Console.WriteLine("finite " + Observe(() => Monitor.Wait(gate, 10)));
        Thread outsider = new(() =>
        {
            Require(!Monitor.IsEntered(gate));
            Console.WriteLine("busy " + Observe(() => Monitor.TryEnter(gate, 0)));
            Console.WriteLine("busy-timed " + Observe(() => Monitor.TryEnter(gate, 10)));
            Console.WriteLine("exit " + Observe(() => { Monitor.Exit(gate); return true; }));
            Console.WriteLine("wait " + Observe(() => Monitor.Wait(gate, 0)));
            Console.WriteLine("pulse " + Observe(() => { Monitor.Pulse(gate); return true; }));
            Console.WriteLine("all " + Observe(() => { Monitor.PulseAll(gate); return true; }));
        });
        outsider.Start();
        outsider.Join();
        for (int i = 0; i < 3; ++i)
        {
            Monitor.Exit(gate);
            Console.WriteLine($"release-{i} {(Monitor.IsEntered(gate) ? 1 : 0)}");
        }

        using AutoResetEvent ready = new(false);
        using AutoResetEvent resumed = new(false);
        Thread[] workers = new Thread[3];
        int mask = 0;
        for (int i = 0; i < workers.Length; ++i)
        {
            int index = i;
            workers[i] = new Thread(() =>
            {
                Monitor.Enter(gate);
                Monitor.Enter(gate);
                ready.Set();
                Require(Monitor.Wait(gate, index == 0 ? -1 : 30000));
                Monitor.Exit(gate);
                Require(Monitor.IsEntered(gate));
                mask |= 1 << index;
                resumed.Set();
                Monitor.Exit(gate);
                Require(!Monitor.IsEntered(gate));
            });
            workers[i].Start();
            Require(ready.WaitOne(30000));
            Monitor.Enter(gate);
            Monitor.Exit(gate);
        }
        Monitor.Enter(gate);
        Monitor.Pulse(gate);
        Console.WriteLine($"held {mask}");
        Monitor.Exit(gate);
        Require(resumed.WaitOne(30000));
        Monitor.Enter(gate);
        Console.WriteLine($"one {mask}");
        Monitor.PulseAll(gate);
        Monitor.Exit(gate);
        foreach (Thread worker in workers) worker.Join();
        Console.WriteLine($"all-done {mask}");
        Interruptions();
    }

    static void Interruptions()
    {
        object gate = new();
        Thread pending = new(() =>
        {
            Monitor.Enter(gate);
            Thread.CurrentThread.Interrupt();
            Thread.CurrentThread.Interrupt();
            string recurse = Observe(() => Monitor.TryEnter(gate, 0));
            string wait = Observe(() => Monitor.Wait(gate, 50));
            Monitor.Exit(gate);
            string again = Observe(() => Monitor.Wait(gate, 0));
            Thread.CurrentThread.Interrupt();
            string invalid = Observe(() => Monitor.Wait(gate, -2));
            string zero = Observe(() => Monitor.Wait(gate, 0));
            string finite = Observe(() => Monitor.Wait(gate, 10));
            Monitor.Exit(gate);
            Console.WriteLine($"pre-interrupt {recurse} {wait} {again}");
            Console.WriteLine($"zero-interrupt {invalid} {zero} {finite}");
        });
        pending.Start();
        pending.Join();

        Monitor.Enter(gate);
        Thread contender = new(() =>
        {
            Thread.CurrentThread.Interrupt();
            string immediate = Observe(() => Monitor.TryEnter(gate, 0));
            string blocked = Observe(() => Monitor.TryEnter(gate, 1000));
            string again = Observe(() => Monitor.TryEnter(gate, 10));
            Console.WriteLine($"enter-interrupt {immediate} {blocked} {again} {(Monitor.IsEntered(gate) ? 1 : 0)}");
        });
        contender.Start();
        contender.Join();
        Monitor.Exit(gate);

        using AutoResetEvent ready = new(false);
        Thread worker = new(() =>
        {
            Monitor.Enter(gate);
            Monitor.Enter(gate);
            ready.Set();
            string interrupted = Observe(() => Monitor.Wait(gate, 30000));
            Require(Monitor.IsEntered(gate));
            Monitor.Exit(gate);
            Console.WriteLine($"wait-interrupt {interrupted} {(Monitor.IsEntered(gate) ? 1 : 0)}");
            ready.Set();
            string resumed = Observe(() => Monitor.Wait(gate, 30000));
            Monitor.Exit(gate);
            Console.WriteLine($"after-interrupt {resumed} {(Monitor.IsEntered(gate) ? 1 : 0)}");
        });
        worker.Start();
        Require(ready.WaitOne(30000));
        Monitor.Enter(gate);
        worker.Interrupt();
        Monitor.Exit(gate);
        Require(ready.WaitOne(30000));
        Monitor.Enter(gate);
        Monitor.Pulse(gate);
        Monitor.Exit(gate);
        worker.Join();
    }
}
