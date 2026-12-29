using System;
using System.Threading;

static class Program
{
    static void Worker()
    {
        var thread = new Thread(() =>
        {
            int plain = Milliseconds.Quick(0);
            if (plain == 1) Milliseconds.Release(0);
            int taken = Milliseconds.Try(0);
            int state = Milliseconds.State(0);
            if (taken == 1) Milliseconds.Release(0);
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
                Milliseconds.Plain, Milliseconds.Field, Milliseconds.Nested,
                Milliseconds.NullFirst, Milliseconds.InvalidFirst, Milliseconds.Limits
            ];
            foreach (var fn in methods)
            {
                Console.Write($"Milliseconds\t{fn.Method.Name}");
                foreach (int key in new[] { 0, 1, -1, int.MinValue, int.MaxValue })
                    Console.Write($"\t{fn(key)}");
                Console.WriteLine();
            }
            return;
        }
        Console.WriteLine($"start {Milliseconds.Quick(12)} {Milliseconds.Try(-1)} {Milliseconds.State(0)}");
        Worker();
        Console.WriteLine($"release {Milliseconds.Release(0)}");
        Worker();
        Console.WriteLine($"release {Milliseconds.Release(0)}");
        Worker();
        Console.WriteLine($"recover {Milliseconds.Field(-2)} {Milliseconds.Plain(0)} {Milliseconds.State(0)}");
    }
}
