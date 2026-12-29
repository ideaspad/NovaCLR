using System;
using System.Threading;

static class Program
{
    static void Worker()
    {
        var thread = new Thread(() =>
        {
            foreach (int key in new[] { 0, 1, -1, int.MinValue, int.MaxValue })
                Console.Write($"{Conditions.NoOwner(key)} ");
            Console.WriteLine($"{Conditions.Probe(0)} {Conditions.State(0)}");
        });
        thread.Start();
        if (!thread.Join(TimeSpan.FromSeconds(20))) throw new TimeoutException("monitor");
    }

    static void Main(string[] args)
    {
        if (args.Length == 1 && args[0] == "cases")
        {
            Func<int, int>[] methods = [
                Conditions.NoOwner, Conditions.Recursion, Conditions.Alias,
                Conditions.NullOrder, Conditions.Invalid, Conditions.Span
            ];
            foreach (var fn in methods)
            {
                Console.Write($"Conditions\t{fn.Method.Name}");
                foreach (int key in new[] { 0, 1, -1, int.MinValue, int.MaxValue })
                    Console.Write($"\t{fn(key)}");
                Console.WriteLine();
            }
            return;
        }
        Console.WriteLine($"start {Conditions.Enter(0)} {Conditions.Enter(0)}");
        Worker();
        Console.WriteLine($"nested {Conditions.Signal(0)} {Conditions.Wait(0)} {Conditions.Exit(0)}");
        Worker();
        Console.WriteLine($"outer {Conditions.Signal(1)} {Conditions.Duration(0)} {Conditions.Exit(0)}");
        Worker();
        Console.WriteLine($"recover {Conditions.Recursion(1)} {Conditions.State(0)}");
    }
}
