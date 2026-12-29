using System;
using System.Threading;

internal static class Program
{
    static void Observe(string label, int role)
    {
        int visits = ThreadProbe.Visit(role);
        Console.WriteLine($"{label} {visits} {ThreadProbe.Query(0)} {ThreadProbe.Query(1)} " +
            $"{ThreadProbe.Query(2)} {ThreadProbe.Query(3)} {ThreadProbe.Query(4)} {ThreadProbe.Synchronized(role)} {ThreadProbe.Independent(0)}");
    }

    static void Cases()
    {
        int[] args = [0, 1, -1, int.MinValue, int.MaxValue];
        static void Row(string name, Func<int, int> run, int[] inputs)
        {
            Console.WriteLine($"ThreadProbe\t{name}\t{string.Join("\t", Array.ConvertAll(inputs, x => run(x)))}");
        }
        Row(nameof(ThreadProbe.Publish), ThreadProbe.Publish, args);
        Row(nameof(ThreadProbe.Recurse), ThreadProbe.Recurse, args);
        Row(nameof(ThreadProbe.State), ThreadProbe.State, args);
        Row(nameof(ThreadProbe.Retain), ThreadProbe.Retain, args);
        Row(nameof(ThreadProbe.Mark), ThreadProbe.Mark, args);
        Row(nameof(ThreadProbe.Synchronized), ThreadProbe.Synchronized, args);
        Row(nameof(ThreadProbe.Invalid), ThreadProbe.Invalid, args);
        Row(nameof(ThreadProbe.NullTarget), ThreadProbe.NullTarget, args);
        Row(nameof(ThreadProbe.Clear), ThreadProbe.Clear, args);
    }

    static void Main(string[] args)
    {
        if (args.Length != 0)
        {
            Cases();
            return;
        }
        for (int i = -1; i < 4; ++i)
        {
            using ManualResetEventSlim ready = new();
            using ManualResetEventSlim resume = new();
            bool noSlot = i < 0;
            Thread worker = new(() =>
            {
                if (noSlot) Console.WriteLine($"publish {ThreadProbe.Publish(1)}");
                else Observe("worker", 1);
                ready.Set();
                if (!resume.Wait(TimeSpan.FromSeconds(15))) throw new TimeoutException("resume");
                if (!noSlot) Observe("resumed", 2);
            });
            worker.Start();
            if (!ready.Wait(TimeSpan.FromSeconds(15))) throw new TimeoutException("ready");
            if (noSlot) Console.WriteLine($"alive {ThreadProbe.Publish(0)}");
            else Observe("waiting", 2);
            resume.Set();
            if (!worker.Join(TimeSpan.FromSeconds(15))) throw new TimeoutException("join");
            if (noSlot)
            {
                Console.WriteLine($"ended {ThreadProbe.Publish(0)} {ThreadProbe.Publish(-1)}");
                Observe("host", 0);
                continue;
            }
            Observe("retired", 2);
            Console.WriteLine($"joined {ThreadProbe.RetiredJoin(1)} {ThreadProbe.RetiredJoin(-1)}");
        }
        Console.WriteLine($"clear {ThreadProbe.Clear(0)}");
    }
}
