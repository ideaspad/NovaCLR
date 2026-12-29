namespace Borrow;

public static class Middle
{
    public static void Step(ref int slot, int amount) => Leaf.Step(ref slot, amount);
    public static void Edit(ref int slot, out int old, in int delta) => Leaf.Edit(ref slot, out old, in delta);
    public static int Pair(ref int left, ref int right) => Leaf.Pair(ref left, ref right);
    public static int Observe(ref int slot, in int other) => Leaf.Observe(ref slot, in other);
    public static void Fault(ref int slot, int x) => Leaf.Fault(ref slot, x);
    public static ref int Return(ref int slot) => ref Leaf.Return(ref slot);

    public static int Owned(int x)
    {
        int value = x ^ 11;
        Leaf.Edit(ref value, out int old, in x);
        return unchecked(value + old * 13);
    }

    [System.Runtime.CompilerServices.MethodImpl(System.Runtime.CompilerServices.MethodImplOptions.NoInlining)]
    public static int Raise(ref int slot, int x) => Leaf.Raise(ref slot, x);

    public static int Location(ref int slot, ref readonly int other) => Leaf.Location(ref slot, in other);

    public static uint Unsigned(ref uint slot, out uint old, in uint other) =>
        Leaf.Unsigned(ref slot, out old, in other);

    public static long Wide(ref long slot, out long old, in long other) =>
        Leaf.Wide(ref slot, out old, in other);

    public static ulong Wide(ref ulong slot, out ulong old, in ulong other) =>
        Leaf.Wide(ref slot, out old, in other);

    public static ulong Mixed(ref long slot, out ulong history, in long view, ref ulong peer)
    {
        ulong seen = Leaf.Mixed(ref slot, out history, in view, ref peer);
        return seen ^ (peer >> 15);
    }
}
