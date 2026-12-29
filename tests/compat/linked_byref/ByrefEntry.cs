using System;
using System.Runtime.CompilerServices;

namespace Borrow;

public static class Entry
{
    public static int Direct(int x)
    {
        int value = x ^ 37;
        Leaf.Step(ref value, x);
        return value;
    }

    public static int Argument(int x)
    {
        Middle.Step(ref x, 17);
        return x;
    }

    public static int Local(int x)
    {
        int slot = unchecked(x + 17);
        int delta = x ^ 87;
        Middle.Edit(ref slot, out int old, in delta);
        return unchecked(slot + (old << 3) - delta);
    }

    public static int Aliased(int x)
    {
        int item = x ^ 73;
        int seen = Middle.Pair(ref item, ref item);
        return unchecked(seen + item * 3);
    }

    public static int ReadOnlyAlias(int x)
    {
        int item = x ^ 57;
        int seen = Middle.Observe(ref item, in item);
        return unchecked(seen * 3 + item);
    }

    public static int Element(int x)
    {
        int[] items = new int[3];
        int index = 1 + (x & 1);
        items[0] = 31;
        items[index] = x;
        int observed = Middle.Observe(ref items[index], in items[0]);
        return unchecked(items[index] + (items[0] << 3) - observed);
    }

    public static int OutElement(int x)
    {
        int[] items = new int[3];
        items[0] = x ^ 91;
        items[1] = unchecked(x - 17);
        Middle.Edit(ref items[1], out items[2], in items[0]);
        return unchecked(items[1] + items[2] * 3 - items[0]);
    }

    public static int Nested(int x) => Middle.Owned(x);

    public static int Caught(int x)
    {
        int slot = -33;
        try
        {
            Middle.Fault(ref slot, x);
            return unchecked(slot + 9);
        }
        catch (OverflowException)
        {
            return slot;
        }
    }

    public static int Uncaught(int x)
    {
        int slot = -49;
        Middle.Fault(ref slot, x);
        return slot;
    }

    public static int Returned(int x)
    {
        Middle.Return(ref x) = x ^ 39;
        return x;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static int[] Watch(WeakReference<int[]> witness)
    {
        int[] cells = new int[2];
        witness.SetTarget(cells);
        return cells;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static bool Observe(WeakReference<int[]> witness, int x, ref int before)
    {
        GC.Collect();
        before = witness.TryGetTarget(out var cells) ? cells[1] : -801;
        return (x & 1) != 0;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static int Search(int x, WeakReference<int[]> witness)
    {
        int before = -802, branch;
        try
        {
            // No local in this method retains the array. The only strong
            // path at filter time is through the borrowed element address.
            int result = Middle.Raise(ref Watch(witness)[1], x);
            return witness.TryGetTarget(out var normal) ? result ^ normal[1] : -805;
        }
        catch (DivideByZeroException) when (Observe(witness, x, ref before))
        {
            branch = 11;
        }
        catch (DivideByZeroException)
        {
            branch = 37;
        }
        if (!witness.TryGetTarget(out var cells) || cells[1] != unchecked(before + 5))
            return -803;
        return before ^ branch;
    }

    public static int FilterRoot(int x)
    {
        var witness = new WeakReference<int[]>(new int[0]);
        int value = Search(x, witness);
        GC.Collect();
        return witness.TryGetTarget(out _) ? -804 : value;
    }

    public static int LocationAlias(int x)
    {
        int cell = x ^ 83;
        int seen = Middle.Location(ref cell, in cell);
        return unchecked(seen * 5 + cell);
    }

    public static int UnsignedAlias(int x)
    {
        uint cell = unchecked((uint)x ^ 0x80000003u);
        uint observed = Middle.Unsigned(ref cell, out uint old, in cell);
        return unchecked((int)(observed ^ (cell >> 3) ^ old));
    }

    public static int WideSigned(int x)
    {
        long cell = ((long)x << 32) ^ 0x7654321012345678L;
        long observed = Middle.Wide(ref cell, out long old, in cell);
        return unchecked((int)(observed ^ (cell >> 32) ^ (old >> 19)));
    }

    public static int WideUnsigned(int x)
    {
        ulong cell = ((ulong)(uint)x << 32) ^ 0xf654321012345678UL;
        ulong observed = Middle.Wide(ref cell, out ulong old, in cell);
        return unchecked((int)(observed ^ (cell >> 32) ^ (old >> 19)));
    }

    public static int MixedAlias(int x)
    {
        long cell = ((long)x << 32) ^ 0x34567890abcdef12L;
        ulong history = 0x9123456789abcdefUL;
        ulong seen = Middle.Mixed(ref cell, out history, in cell, ref history);
        return unchecked((int)(seen ^ (history >> 32) ^ (ulong)(cell >> 27) * 3UL));
    }
}
