using System;
using System.Runtime;
using System.Runtime.CompilerServices;
using System.Runtime.InteropServices;

internal static class Reference
{
    private static Item? saved;
    private static int calls;
    private static int sum;
    private static object? keyRoot;

    private sealed class Item
    {
        public readonly int[] Payload = [731];
        public bool Resurrect;
        public bool Rearm;

        ~Item()
        {
            ++calls;
            sum += Payload[0];
            if (Resurrect && calls == 1)
                saved = this;
            if (Rearm && calls == 1)
                GC.ReRegisterForFinalize(this);
        }
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static (WeakReference, WeakReference) Create(int scenario)
    {
        var item = new Item { Resurrect = scenario == 3, Rearm = scenario == 4 };
        if (scenario is 1 or 2)
        {
            GC.SuppressFinalize(item);
            GC.SuppressFinalize(item);
        }
        if (scenario == 2)
            GC.ReRegisterForFinalize(item);
        return (new WeakReference(item), new WeakReference(item, true));
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static void Report(int scenario, int round, WeakReference weak, WeakReference longer)
    {
        Console.WriteLine($"{scenario} {round} {calls} {sum} {(weak.IsAlive ? 1 : 0)} " +
                          $"{(longer.IsAlive ? 1 : 0)} {(saved == null ? 0 : 1)}");
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static void DropSaved()
    {
        if (saved != null)
            GC.ReRegisterForFinalize(saved);
        saved = null;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static (WeakReference, GCHandle) Pin()
    {
        int[] array = [42];
        return (new WeakReference(array), GCHandle.Alloc(array, GCHandleType.Pinned));
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static (DependentHandle, DependentHandle) Link()
    {
        var key = keyRoot = new object();
        var middle = new object();
        var tail = new object[] { key };
        var first = new DependentHandle(key, middle);
        var second = new DependentHandle(middle, tail);
        return (first, second);
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static void Inspect(DependentHandle first, DependentHandle second)
    {
        GC.Collect();
        Console.WriteLine($"dependent {(first.Target != null ? 1 : 0)} " +
                          $"{(second.Dependent != null ? 1 : 0)}");
    }

    public static void Main(string[] args)
    {
        if (args.Length == 1 && args[0] == "generations")
        {
            Generations.Run();
            return;
        }
        for (int scenario = 0; scenario < 5; ++scenario)
        {
            calls = sum = 0;
            var (weak, longer) = Create(scenario);
            for (int round = 1; round <= 4; ++round)
            {
                GC.Collect();
                GC.WaitForPendingFinalizers();
                Report(scenario, round, weak, longer);
                if (round == 2)
                    DropSaved();
            }
        }
        var (target, pin) = Pin();
        var address = pin.AddrOfPinnedObject();
        GC.Collect();
        Console.WriteLine($"pin {(target.IsAlive && address == pin.AddrOfPinnedObject() ? 1 : 0)}");
        pin.Free();
        GC.Collect();
        Console.WriteLine($"free {(target.IsAlive ? 1 : 0)}");
        var (first, second) = Link();
        Inspect(first, second);
        keyRoot = null;
        Inspect(first, second);
        first.Dispose();
        second.Dispose();
    }
}
