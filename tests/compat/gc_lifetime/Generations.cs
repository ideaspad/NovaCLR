using System;
using System.Runtime.CompilerServices;

internal static class Generations
{
    private sealed class Node
    {
        public int[]? Child;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static WeakReference Install(Node owner)
    {
        owner.Child = [731];
        return new WeakReference(owner.Child);
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static void Inspect(Node owner)
    {
        Console.WriteLine($"child {GC.GetGeneration(owner)} {GC.GetGeneration(owner.Child!)} {owner.Child![0]}");
    }

    private static void Check(string label, Func<int> action)
    {
        try
        {
            Console.WriteLine($"{label} {action()}");
        }
        catch (Exception error) when (error is ArgumentException or NullReferenceException)
        {
            Console.WriteLine($"{label} {error.GetType().FullName}");
        }
    }

    public static void Run()
    {
        Console.WriteLine($"max {GC.MaxGeneration}");
        Check("null", () => GC.GetGeneration((object)null!));
        Check("negative", () => { GC.Collect(-1); return 0; });
        Check("count-negative", () => GC.CollectionCount(-1));
        Check("count-high", () => GC.CollectionCount(3));
        GC.Collect();
        var root = new Node();
        Console.WriteLine($"initial {GC.GetGeneration(root)}");
        foreach (int generation in new int[] { 0, 0, 1, 2, 3, int.MaxValue })
        {
            int c0 = GC.CollectionCount(0), c1 = GC.CollectionCount(1), c2 = GC.CollectionCount(2);
            GC.Collect(generation);
            Console.WriteLine($"collect {generation} {GC.GetGeneration(root)} " +
                              $"{GC.CollectionCount(0) - c0} {GC.CollectionCount(1) - c1} " +
                              $"{GC.CollectionCount(2) - c2}");
        }
        WeakReference weak = Install(root);
        Inspect(root);
        GC.Collect(0);
        Inspect(root);
        GC.Collect(1);
        Inspect(root);
        root.Child = null;
        foreach (int generation in new int[] { 0, 1, 2 })
        {
            GC.Collect(generation);
            Console.WriteLine($"drop {generation} {(weak.IsAlive ? 1 : 0)}");
        }
        GC.KeepAlive(root);
        object fresh = new object();
        GC.Collect();
        Console.WriteLine($"full {GC.GetGeneration(fresh)}");
        GC.KeepAlive(fresh);
    }
}
