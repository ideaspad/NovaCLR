using System;
using System.Threading;

static class Program
{
    static void Worker()
    {
        var thread = new Thread(() =>
        {
            int quick = MonitorEdges.Quick(0);
            if (quick != 0) MonitorEdges.Release(0);
            int tried = MonitorEdges.Try(0);
            int state = MonitorEdges.State(0);
            if (tried != 0) MonitorEdges.Release(0);
            Console.WriteLine($"worker {quick} {tried} {state}");
        });
        thread.Start();
        if (!thread.Join(TimeSpan.FromSeconds(20))) throw new TimeoutException("worker");
    }

    static void Main(string[] args)
    {
        if (args.Length == 1 && args[0] == "cases")
        {
            Func<int, int>[] methods = [
                MonitorEdges.Reentrant, MonitorEdges.NullName, MonitorEdges.SameThread, MonitorEdges.ArrayOwner,
                Taken.Local, Taken.Handoff, Taken.Field, Taken.Owner, Taken.Invalid,
                Taken.Null, Taken.Integer, Taken.Interior, Taken.Bound, Taken.Interval
            ];
            foreach (var fn in methods)
            {
                Console.Write($"{fn.Method.DeclaringType.Name}\t{fn.Method.Name}");
                foreach (int value in new[] { 0, 1, -1, int.MinValue, int.MaxValue })
                    Console.Write($"\t{fn(value)}");
                Console.WriteLine();
            }
            return;
        }
        Console.WriteLine($"start {MonitorEdges.Plain(0)} {MonitorEdges.Enter(0)} {MonitorEdges.State(0)}");
        Worker();
        Console.WriteLine($"release {MonitorEdges.Release(0)}");
        Worker();
        Console.WriteLine($"release {MonitorEdges.Release(0)}");
        Worker();
        try { MonitorEdges.Invalid(0); }
        catch (ArgumentException error) when (error.ParamName == "lockTaken")
        {
            Console.WriteLine($"recover {MonitorEdges.State(0)} {MonitorEdges.Try(0)} {MonitorEdges.Release(0)}");
        }
    }
}
