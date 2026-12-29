#if GC_INTERACTIONS
using System;
using System.Runtime;
using System.Runtime.CompilerServices;

internal static class Interactions
{
    private static int mode;
    private static int calls;
    private static Item? saved;
    private static WeakReference shortRef = null!, longRef = null!;
    private static WeakReference shortChild = null!, longChild = null!;
    private static DependentHandle edge;

    private sealed class Item
    {
        ~Item()
        {
            if (++calls != 1)
                return;
            if (mode == 3)
                saved = this;
            if (mode == 4 || mode == 5)
                GC.SuppressFinalize(this);
            if (mode == 2)
                GC.ReRegisterForFinalize(this);
            if (mode is 2 or 3 or 5 or 6)
                GC.ReRegisterForFinalize(this);
        }
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static void Setup()
    {
        var item = new Item();
        var child = new object();
        shortRef = new WeakReference(item);
        longRef = new WeakReference(item, true);
        shortChild = new WeakReference(child);
        longChild = new WeakReference(child, true);
        edge = new DependentHandle(item, child);
        if (mode is 0 or 1 or 4 or 5 or 6)
            GC.ReRegisterForFinalize(item);
        if (mode is 0 or 1)
            GC.ReRegisterForFinalize(item);
        if (mode == 1)
        {
            GC.SuppressFinalize(item);
            GC.SuppressFinalize(item);
        }
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static void Report(int generation)
    {
        int age = longRef.Target is object item ? GC.GetGeneration(item) : -1;
        Console.WriteLine($"{mode} {generation} {calls} {age} {(shortRef.IsAlive ? 1 : 0)} " +
                          $"{(longRef.IsAlive ? 1 : 0)} {(shortChild.IsAlive ? 1 : 0)} " +
                          $"{(longChild.IsAlive ? 1 : 0)} {(edge.Target == null ? 0 : 1)} " +
                          $"{(edge.Dependent == null ? 0 : 1)} {(saved == null ? 0 : 1)}");
    }

    public static void Main()
    {
        for (mode = 0; mode < 7; ++mode)
        {
            GC.Collect();
            GC.WaitForPendingFinalizers();
            calls = 0;
            Setup();
            foreach (int generation in new[] { 0, 0, 1, 1, 2, 2 })
            {
                GC.Collect(generation);
                GC.WaitForPendingFinalizers();
                Report(generation);
                if (generation == 1)
                    saved = null;
            }
            edge.Dispose();
        }
    }
}
#endif
