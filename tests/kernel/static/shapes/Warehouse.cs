using System;

namespace Evidence;

public struct Manifest
{
    public Pair Items;
    public int Fee;
}

public static class Warehouse
{
    public static void Pack(out Manifest cargo, int n, ref int state)
    {
        cargo.Items.First = new Cell { Number = n };
        GC.Collect();
        state = cargo.Items.First.Number + 1;
        if (n == 0)
            throw null;
        cargo.Items.Second = new Cell { Number = n + 2 };
        cargo.Fee = n < 0 ? 4 : 9;
    }
}
