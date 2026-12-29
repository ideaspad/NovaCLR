using System;
using System.Globalization;
using System.IO;
using System.Runtime.CompilerServices;

public static class FrameRoots
{
    public sealed class Owner
    {
        public int Value;
    }

    public struct Aggregate
    {
        public int[] Cells;
        public int Offset;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static int Collect(int k)
    {
        GC.Collect();
        return k;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static int[] Allocate(int x) => new int[] { x ^ 71 };

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static int Read(int[] a, int extra) => unchecked(a[0] + extra);

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static int Bump(ref int x, int extra) => unchecked(x += extra);

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static Aggregate Create(int x)
    {
        Aggregate a;
        a.Cells = Allocate(x);
        a.Offset = 9;
        return a;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static int ReadAggregate(Aggregate a, int extra) =>
        unchecked(a.Cells[0] + a.Offset + extra);

    // Matching signatures and stack heights, different roots while Collect runs.
    public static int ArrayRoot(int x) => Read(Allocate(x), Collect(unchecked(x + 1)));

    public static int InteriorField(int x) =>
        Bump(ref new Owner { Value = x }.Value, Collect(unchecked(x + 3)));

    public static int ViaAggregate(int x) => ReadAggregate(Create(x), Collect(unchecked(x + 4)));

    public static int Cleanup(int x)
    {
        ref int y = ref Allocate(x)[0];
        try
        {
            y = unchecked(y + Collect(7));
        }
        finally
        {
            GC.Collect();
        }
        return y;
    }

    public static int Catch(int x)
    {
        int[] values = Allocate(x);
        try
        {
            return 251 / unchecked(x - x);
        }
        catch (DivideByZeroException)
        {
            GC.Collect();
            return values[0];
        }
    }

    public static int Merge(int x) =>
        Read(x < 0 ? Allocate(x) : Allocate(x ^ 17), Collect(11));

    // The allocating frame must return before the weak-only control collects.
    [MethodImpl(MethodImplOptions.NoInlining)]
    private static WeakReference<int[]> MakeWeak(int x) => new WeakReference<int[]>(Allocate(x));

    public static int WeakGone(int x)
    {
        WeakReference<int[]> holder = MakeWeak(x);
        GC.Collect();
        return holder.TryGetTarget(out _) ? 7 : 23;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static int Observe(int[] owner, WeakReference<int[]> witness)
    {
        GC.Collect();
        bool live = witness.TryGetTarget(out var cells);
        return live && cells == owner ? owner[0] : 73;
    }

    public static int WeakLive(int x)
    {
        int[] cells = Allocate(x);
        return Observe(cells, new WeakReference<int[]>(cells));
    }

    private static class StaticProbe
    {
        static StaticProbe()
        {
            GC.Collect();
        }

        internal static int ReadFirst(int[] cells) => cells[0];
    }

    public static int StaticEntry(int x) => StaticProbe.ReadFirst(Allocate(x));

    public static int ViaSpan(int x)
    {
        ReadOnlySpan<int> values = Allocate(x);
        GC.Collect();
        return values[0];
    }

    public static int InteriorJoin(int x)
    {
        ref int y = ref (x > 0 ? ref Allocate(x)[0] : ref new Owner { Value = x }.Value);
        GC.Collect();
        return unchecked(++y);
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static int Down(ref int y, int count)
    {
        if (count > 0)
        {
            return unchecked(Down(ref y, count - 1) + count);
        }
        GC.Collect();
        return unchecked(y += 5);
    }

    public static int RefRecursion(int x) => Down(ref Allocate(x)[0], 7);

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static bool Filter(int x)
    {
        GC.Collect();
        return x != 97;
    }

    public static int ViaFilter(int x)
    {
        int[] cells = Allocate(x);
        try
        {
            return 331 / unchecked(x - x);
        }
        catch (DivideByZeroException) when (Filter(x))
        {
            return cells[0];
        }
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static int[] Watch(int x, WeakReference<int[]> witness)
    {
        int[] cells = Allocate(x);
        witness.SetTarget(cells);
        return cells;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static Aggregate WatchAggregate(int x, WeakReference<int[]> witness)
    {
        Aggregate value;
        value.Cells = Watch(x, witness);
        value.Offset = 13;
        return value;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static int ThrowInside(int x) => 431 / unchecked(x - x);

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static bool ObserveFilter(WeakReference<int[]> witness, int mode, ref int seen)
    {
        GC.Collect();
        seen = witness.TryGetTarget(out var cells) ? cells[0] : -911;
        if (mode == 2)
        {
            seen = unchecked(seen + 101);
            throw new InvalidOperationException();
        }
        return mode == 0;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static bool ConfirmFilter(int[] guard, int x, bool accepted) =>
        guard[0] == (~x ^ 71) && accepted;

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static int DuringFilter(int x, int mode, WeakReference<int[]> witness)
    {
        int seen = -733;
        try
        {
            // Only the unconsumed first argument holds the array during the search.
            if (mode == 0)
            {
                return Read(Watch(x, witness), ThrowInside(x));
            }
            if (mode == 1)
            {
                return Bump(ref Watch(x, witness)[0], ThrowInside(x));
            }
            return ReadAggregate(WatchAggregate(x, witness), ThrowInside(x));
        }
        // The filter's own stack holds a different array and an integer across GC.
        catch (DivideByZeroException) when
            (ConfirmFilter(Allocate(~x), x, ObserveFilter(witness, mode, ref seen)))
        {
            return seen ^ 0x51;
        }
        catch (DivideByZeroException)
        {
            return seen ^ 0x37;
        }
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static int AfterFilter(int x, int mode)
    {
        var witness = new WeakReference<int[]>(new int[0]);
        int result = DuringFilter(x, mode, witness);
        GC.Collect();
        return witness.TryGetTarget(out _) ? -779 : result;
    }

    public static int FilterTrue(int x) => AfterFilter(x, 0);

    public static int FilterFalse(int x) => AfterFilter(x, 1);

    public static int FilterThrows(int x) => AfterFilter(x, 2);

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static int HoldUntilUnwind(int x, bool fail, WeakReference<int[]> witness)
    {
        ref int cell = ref Watch(x, witness)[0];
        try
        {
            return fail ? ThrowInside(x) : x ^ 13;
        }
        finally
        {
            GC.Collect();
            // Only the exceptional exit reads the interior pointer.
            if (fail && cell != (x ^ 71))
            {
                throw new InvalidOperationException();
            }
        }
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static int CheckExit(int x, bool fail)
    {
        var witness = new WeakReference<int[]>(new int[0]);
        int seen = -733;
        int result;
        try
        {
            result = HoldUntilUnwind(x, fail, witness);
        }
        catch (DivideByZeroException) when (ObserveFilter(witness, 0, ref seen) && seen == (x ^ 71))
        {
            result = seen ^ 0x51;
        }
        GC.Collect();
        if (witness.TryGetTarget(out _))
        {
            throw new InvalidOperationException();
        }
        return result;
    }

    public static int UnwindInterior(int x) => CheckExit(x, true);

    public static int ReturnInterior(int x) => CheckExit(x, false);

    // Only an interior pointer into one array element survives the return.
    // The weak target is reachable through the other element.
    public struct Envelope
    {
        public Aggregate Payload;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static ref int ReturnOffset(int x, WeakReference<int[]> witness)
    {
        var items = new Envelope[2];
        items[1].Payload.Cells = Watch(x, witness);
        items[0].Payload.Offset = x ^ 0x16;
        return ref items[0].Payload.Offset;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static ref Envelope ReturnEnvelope(int x, WeakReference<int[]> witness)
    {
        var items = new Envelope[2];
        items[0].Payload.Cells = Watch(x, witness);
        items[1].Payload.Offset = x ^ 0x31;
        return ref items[1];
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static ref Aggregate ReturnPayload(int x, WeakReference<int[]> witness)
    {
        return ref ReturnEnvelope(x, witness).Payload;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static int CheckSibling(int x, WeakReference<int[]> witness)
    {
        GC.Collect();
        if (!witness.TryGetTarget(out var live) || live[0] != (x ^ 71))
        {
            throw new InvalidOperationException();
        }
        return live[0];
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static int ViaReturnedOffset(int x, WeakReference<int[]> witness) =>
        Bump(ref ReturnOffset(x, witness), CheckSibling(x, witness));

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static int ViaReturnedPayload(int x, WeakReference<int[]> witness)
    {
        ref Aggregate payload = ref ReturnPayload(x, witness);
        int extra = CheckSibling(x, witness);
        payload.Offset = unchecked(payload.Offset + extra);
        GC.Collect();
        return payload.Offset;
    }

    public static int ReturnedOffset(int x)
    {
        var witness = new WeakReference<int[]>(new int[0]);
        int result = ViaReturnedOffset(x, witness);
        GC.Collect();
        if (witness.TryGetTarget(out _)) throw new InvalidOperationException();
        return result;
    }

    public static int ReturnedPayload(int x)
    {
        var witness = new WeakReference<int[]>(new int[0]);
        int result = ViaReturnedPayload(x, witness);
        GC.Collect();
        if (witness.TryGetTarget(out _)) throw new InvalidOperationException();
        return result;
    }

    public static void Main(string[] args)
    {
        CultureInfo.CurrentCulture = CultureInfo.InvariantCulture;
        Console.WriteLine($"Microsoft.NETCore.App {Environment.Version} {IntPtr.Size * 8}-bit");
        using var output = new StreamWriter(args[0]);
        foreach (string name in new[] {
            nameof(ArrayRoot), nameof(ViaAggregate), nameof(InteriorField), nameof(Cleanup),
            nameof(Catch), nameof(Merge), nameof(WeakGone), nameof(WeakLive), nameof(StaticEntry),
            nameof(ViaSpan), nameof(InteriorJoin), nameof(RefRecursion),
            nameof(ViaFilter), nameof(FilterTrue), nameof(FilterFalse), nameof(FilterThrows),
            nameof(UnwindInterior), nameof(ReturnInterior),
            nameof(ReturnedOffset), nameof(ReturnedPayload)
        })
        {
            var run = typeof(FrameRoots).GetMethod(name)!.CreateDelegate<Func<int, int>>();
            foreach (int x in new[] { int.MinValue, -13, 0, 37, int.MaxValue })
            {
                output.WriteLine($"{name}\t{x}\t{run(x)}");
            }
        }
    }
}
