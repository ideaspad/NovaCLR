using System;
using System.Threading;

static class Program
{
    static void Probe()
    {
        Console.WriteLine($"probe {Taken.Probe(0)} {Taken.Probe(1)} {Taken.State(0)}");
    }

    static void Worker()
    {
        Thread worker = new(Probe);
        worker.Start();
        if (!worker.Join(TimeSpan.FromSeconds(20))) throw new TimeoutException("worker");
    }

    static void Main(string[] args)
    {
        if (args.Length == 1 && args[0] == "cases")
        {
            Func<int, int>[] methods = [
                Taken.Local, Taken.Handoff, Taken.Field, Taken.Owner,
                Taken.Invalid, Taken.Null, Taken.Integer, Taken.Interior,
                Taken.Bound, Taken.Interval
            ];
            foreach (var fn in methods)
                foreach (int value in new[] { 0, 1, -1, int.MinValue, int.MaxValue })
                    Console.WriteLine($"Taken\t{fn.Method.Name}\t{value}\t{fn(value)}");
            return;
        }
        Console.WriteLine($"start {Taken.Acquire(0)} {Taken.Acquire(0)}");
        Probe();
        Worker();
        Console.WriteLine($"release {Taken.Release(0)}");
        Worker();
        Console.WriteLine($"release {Taken.Release(0)}");
        Worker();
        try { Taken.Bad(0); }
        catch (ArgumentException e) when (e.ParamName == "lockTaken")
        {
            Console.WriteLine($"recover {Taken.State(0)} {Taken.Probe(0)} {Taken.State(0)}");
        }
    }
}
