namespace Borrow;

public static class Leaf
{
    public static void Step(ref int slot, int amount) => slot = unchecked(slot * 9 + amount);

#if MISMATCH
    public static void Edit(int slot, out int old, in int delta)
#else
    public static void Edit(ref int slot, out int old, in int delta)
#endif
    {
        old = slot;
        slot = unchecked(slot * 7 + delta);
    }

#if MISMATCH
    public static int Pair(ref long left, ref int right)
#else
    public static int Pair(ref int left, ref int right)
#endif
    {
        left = unchecked(left + 3);
        right = unchecked(right * 5);
        return unchecked((int)left - (right << 1));
    }

    public static int Observe(ref int slot, in int other)
    {
        slot = unchecked(slot - 11);
        return other;
    }

    public static void Fault(ref int slot, int x)
    {
        slot = x ^ 61;
        slot = checked(x + 1);
    }

    public static ref int Return(ref int slot) => ref slot;

    [System.Runtime.CompilerServices.MethodImpl(System.Runtime.CompilerServices.MethodImplOptions.NoInlining)]
    public static int Raise(ref int slot, int x)
    {
        slot = x ^ 61;
        try
        {
            return 41 / (x == 0 ? 1 : 0);
        }
        finally
        {
            // Keep the interior pointer live through the first-pass search.
            slot = unchecked(slot + 5);
        }
    }

    [return: System.Diagnostics.CodeAnalysis.NotNull]
    public static int Location(ref int slot, ref readonly int other)
    {
        slot = unchecked(slot + 23);
        return other;
    }

#if MISMATCH
    public static uint Unsigned(ref int slot, out uint old, in uint other)
#else
    public static uint Unsigned(ref uint slot, out uint old, in uint other)
#endif
    {
        old = unchecked((uint)slot);
        slot = unchecked(slot + 31);
        return other >> 1;
    }

#if MISMATCH
    public static long Wide(ref ulong slot, out long old, in long other)
    {
        old = unchecked((long)slot);
        slot = unchecked(slot + 0x100000001UL);
#else
    public static long Wide(ref long slot, out long old, in long other)
    {
        old = slot;
        slot = unchecked(slot + 0x100000001L);
#endif
        return other >> 37;
    }

#if MISMATCH
    public static ulong Wide(ref long slot, out ulong old, in ulong other)
    {
        old = unchecked((ulong)slot);
        slot = unchecked(slot - 0x300000001L);
#else
    public static ulong Wide(ref ulong slot, out ulong old, in ulong other)
    {
        old = slot;
        slot = unchecked(slot - 0x300000001UL);
#endif
        return other >> 37;
    }

#if MISMATCH
    public static ulong Mixed(ref long slot, out long history, in long view, ref ulong peer)
    {
        history = slot;
#else
    public static ulong Mixed(ref long slot, out ulong history, in long view, ref ulong peer)
    {
        history = unchecked((ulong)slot);
#endif
        slot = unchecked(slot + 0x500000007L);
        peer = unchecked(peer + (ulong)(view >> 29));
        return unchecked((ulong)history >> 11);
    }
}
