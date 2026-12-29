using System;
using System.Threading;

static class Program
{
    static void Other()
    {
        var thread = new Thread(() =>
        {
            int wrong = ExitCases.BadOwner(0);
            int probe = ExitCases.Probe(0);
            Console.WriteLine($"worker {wrong} {probe} {ExitCases.State(0)}");
        });
        thread.Start();
        if (!thread.Join(TimeSpan.FromSeconds(20))) throw new TimeoutException("worker");
    }

    static void Main(string[] args)
    {
        if (args.Length == 1 && args[0] == "cases")
        {
            Func<int, int>[] methods = [
                ExitCases.Recursive, ExitCases.Ownership, ExitCases.Unwind,
                ExitCases.Reliable, ExitCases.Finally, ExitCases.Alias
            ];
            foreach (var fn in methods)
            {
                Console.Write($"ExitCases\t{fn.Method.Name}");
                foreach (int key in new[] { 0, 1, -1, int.MinValue, int.MaxValue })
                    Console.Write($"\t{fn(key)}");
                Console.WriteLine();
            }
            return;
        }
        Console.WriteLine($"start {ExitCases.Enter(0)} {ExitCases.Enter(1)}");
        Other();
        Console.WriteLine($"release {ExitCases.Leave(0)}");
        Other();
        Console.WriteLine($"release {ExitCases.Leave(0)}");
        Other();
        Console.WriteLine($"recover {ExitCases.BadOwner(0)} {ExitCases.Unwind(-1)} {ExitCases.State(0)}");
    }
}
