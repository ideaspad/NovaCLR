using System;
using System.Threading;

static class Program
{
    static void Worker()
    {
        var thread = new Thread(() =>
        {
            int plain = Durations.Quick(0);
            if (plain == 1) Durations.Release(0);
            int taken = Durations.Try(0);
            int state = Durations.State(0);
            if (taken == 1) Durations.Release(0);
            Console.WriteLine($"probe {plain} {taken} {state}");
        });
        thread.Start();
        if (!thread.Join(TimeSpan.FromSeconds(20))) throw new TimeoutException("worker");
    }

    static void Main(string[] args)
    {
        if (args.Length == 1 && args[0] == "cases")
        {
            Func<int, int>[] methods = [
                Durations.Plain, Durations.Field, Durations.Boundary,
                Durations.Rounded, Durations.Order, Durations.Recover
            ];
            foreach (var fn in methods)
            {
                Console.Write($"Durations\t{fn.Method.Name}");
                foreach (int key in new[] { 0, 1, -1, int.MinValue, int.MaxValue })
                    Console.Write($"\t{fn(key)}");
                Console.WriteLine();
            }
            return;
        }
        Console.WriteLine($"start {Durations.Quick(12)} {Durations.Try(-1)} {Durations.State(0)}");
        Worker();
        Console.WriteLine($"release {Durations.Release(0)}");
        Worker();
        Console.WriteLine($"release {Durations.Release(0)}");
        Worker();
        Console.WriteLine($"recover {Durations.Field(-2)} {Durations.Plain(0)} {Durations.State(0)}");
    }
}
