using System;

public sealed class Cell
{
    public int Value;
    public Cell Next;
}

public sealed class Holder<T>
{
    public T Value;
    public Holder<T> Next;
}

public struct Part
{
    public int Count;
    public Cell Owner;
    public Cell[] Edges;
    public int[] Data;
    public string Text;
}

public struct Packet
{
    public long Wide;
    public Part Item;
}

public struct Erased
{
    public object Hidden;
}

public static class PlainSlots
{
    public static int Starts;
    [ThreadStatic] public static Packet LocalPacket;
    public static Packet SharedPacket;
    [ThreadStatic] public static readonly Packet FrozenPacket;
    [ThreadStatic] public static string[] LocalTexts;
    [ThreadStatic] public static Cell[] LocalCells;
    [ThreadStatic] public static Holder<int>[] LocalNodes;
    [ThreadStatic] public static Holder<int> LocalHolder;
    [ThreadStatic] public static readonly Holder<int> FrozenHolder;

    static PlainSlots()
    {
        int ticket = ++Starts;
        LocalPacket = LocalCases.BuildPacket(ticket + 2);
        SharedPacket = LocalCases.BuildPacket(ticket + 5);
        FrozenPacket = LocalCases.BuildPacket(ticket + 8);
        LocalTexts = new string[] { "alpha", "beta" };
        var c = new Cell { Value = 19 };
        c.Next = c;
        LocalCells = new Cell[] { c };
        var h = new Holder<int> { Value = 23 };
        h.Next = h;
        LocalNodes = new Holder<int>[] { h };
        LocalHolder = h;
        FrozenHolder = new Holder<int> { Value = 29 };
        FrozenHolder.Next = FrozenHolder;
    }
}

public static class RefusedSlots
{
    [ThreadStatic] public static Erased BadStruct;
    [ThreadStatic] public static object BadUntyped;

    public static int RejectErasedStruct(int x)
    {
        Erased value = default;
        BadStruct = value;
        return x;
    }

    public static int RejectUntypedObject(int x)
    {
        BadUntyped = null;
        return x;
    }
}

public static class LocalCases
{
    internal static Packet BuildPacket(int v)
    {
        Packet p = default;
        p.Wide = ((long)v << 32) | 0x55L;
        p.Item.Count = v;
        p.Item.Owner = new Cell { Value = v + 1 };
        p.Item.Owner.Next = p.Item.Owner;
        p.Item.Edges = new Cell[] { p.Item.Owner };
        p.Item.Data = new int[] { v + 2 };
        p.Item.Text = "ok";
        return p;
    }

    internal static int ScorePacket(Packet p)
    {
        GC.Collect();
        if (p.Item.Owner == null)
            return p.Wide == 0 && p.Item.Count == 0 && p.Item.Data == null &&
                p.Item.Edges == null && p.Item.Text == null ? -1 : -9;
        if ((int)p.Wide != 0x55 || !ReferenceEquals(p.Item.Edges[0], p.Item.Owner)) return -8;
        return (int)(p.Wide >> 32) * 10000 + p.Item.Count * 1000 +
            p.Item.Owner.Next.Value * 100 + p.Item.Data[0] * 10 + p.Item.Text.Length;
    }

    public static int InitAndRead(int x)
    {
        int a = ScorePacket(PlainSlots.LocalPacket);
        int b = ScorePacket(PlainSlots.SharedPacket);
        int c = ScorePacket(PlainSlots.FrozenPacket);
        int d = PlainSlots.FrozenHolder == null ? -1 : PlainSlots.FrozenHolder.Next.Value;
        return (a ^ (b << 1) ^ (c << 2) ^ (d << 3) ^ PlainSlots.Starts) ^ x;
    }

    private static int MutateInterior(ref int count, ref Cell owner, int v)
    {
        PlainSlots.LocalPacket = BuildPacket(v);
        GC.Collect();
        count += 3;
        var replacement = new Cell { Value = v + 7 };
        replacement.Next = replacement;
        owner = replacement;
        PlainSlots.LocalPacket.Item.Edges[0] = owner;
        GC.Collect();
        return ScorePacket(PlainSlots.LocalPacket);
    }

    public static int StructInteriorRefAcrossGC(int x)
    {
        int v = (x & 7) + 1;
        return MutateInterior(ref PlainSlots.LocalPacket.Item.Count, ref PlainSlots.LocalPacket.Item.Owner, v) ^ x;
    }

    public static int StringVectorAndRef(int x)
    {
        int v = (x & 3) + 1;
        ref string[] slot = ref PlainSlots.LocalTexts;
        GC.Collect();
        slot = new string[] { "x", "yz" };
        GC.Collect();
        return (PlainSlots.LocalTexts[0].Length * 10 + PlainSlots.LocalTexts[1].Length + v) ^ x;
    }

    public static int ClassVectorAndRef(int x)
    {
        int v = (x & 7) + 2;
        ref Cell[] slot = ref PlainSlots.LocalCells;
        GC.Collect();
        var c = new Cell { Value = v * 3 };
        c.Next = c;
        slot = new Cell[] { c };
        GC.Collect();
        return PlainSlots.LocalCells[0].Next.Value ^ x;
    }

    public static int ClosedVectorAndRef(int x)
    {
        int v = (x & 7) + 3;
        ref Holder<int>[] slot = ref PlainSlots.LocalNodes;
        GC.Collect();
        var h = new Holder<int> { Value = v * 5 };
        h.Next = h;
        slot = new Holder<int>[] { h };
        GC.Collect();
        return PlainSlots.LocalNodes[0].Next.Value ^ x;
    }

    public static int ClosedHolderAndRef(int x)
    {
        int v = (x & 7) + 4;
        ref Holder<int> slot = ref PlainSlots.LocalHolder;
        GC.Collect();
        var h = new Holder<int> { Value = v * 7 };
        h.Next = h;
        slot = h;
        GC.Collect();
        return PlainSlots.LocalHolder.Next.Value ^ x;
    }

    public static int FaultAndRecover(int x)
    {
        int v = (x & 7) + 1;
        int caught = 0;
        try
        {
            PlainSlots.LocalPacket = BuildPacket(v);
            PlainSlots.LocalPacket.Item.Count += 2;
            PlainSlots.LocalHolder = new Holder<int> { Value = v + 10 };
            PlainSlots.LocalHolder.Next = PlainSlots.LocalHolder;
            int zero = x - x;
            caught = 100 / zero;
        }
        catch (DivideByZeroException)
        {
            caught = 1;
        }
        return (ScorePacket(PlainSlots.LocalPacket) + PlainSlots.LocalHolder.Next.Value * 100 + caught) ^ x;
    }

    // Native multi-thread helper methods:
    public static int ThreadSnapshot(int x)
    {
        int p = ScorePacket(PlainSlots.LocalPacket);
        int fp = ScorePacket(PlainSlots.FrozenPacket);
        int sp = ScorePacket(PlainSlots.SharedPacket);
        int t = PlainSlots.LocalTexts == null ? 0 : PlainSlots.LocalTexts.Length;
        int c = PlainSlots.LocalCells == null ? 0 : PlainSlots.LocalCells[0].Next.Value;
        int n = PlainSlots.LocalNodes == null ? 0 : PlainSlots.LocalNodes[0].Next.Value;
        int h = PlainSlots.LocalHolder == null ? 0 : PlainSlots.LocalHolder.Next.Value;
        int fh = PlainSlots.FrozenHolder == null ? 0 : PlainSlots.FrozenHolder.Next.Value;
        int s = PlainSlots.Starts;
        return (p == -1 && fp == -1 && t == 0 && c == 0 && n == 0 && h == 0 && fh == 0)
            ? (sp * 10 + s) : (p + t + c + n + h + fh + s);
    }

    public static int ThreadWriteAll(int x)
    {
        PlainSlots.LocalPacket = BuildPacket(x);
        PlainSlots.LocalTexts = new string[] { "w" };
        var c = new Cell { Value = x + 10 };
        c.Next = c;
        PlainSlots.LocalCells = new Cell[] { c };
        var h = new Holder<int> { Value = x + 20 };
        h.Next = h;
        PlainSlots.LocalNodes = new Holder<int>[] { h };
        PlainSlots.LocalHolder = h;
        return ScorePacket(PlainSlots.LocalPacket) + PlainSlots.LocalCells[0].Value + PlainSlots.LocalHolder.Value;
    }

    public static int ClearAll(int x)
    {
        PlainSlots.LocalPacket = default;
        PlainSlots.SharedPacket = default;
        PlainSlots.LocalTexts = null;
        PlainSlots.LocalCells = null;
        PlainSlots.LocalNodes = null;
        PlainSlots.LocalHolder = null;
        return x;
    }

    public static int ReadOnlyPacket(int x) => ScorePacket(PlainSlots.LocalPacket);
    public static int ReadFrozenPacket(int x) => ScorePacket(PlainSlots.FrozenPacket);
    public static int ReadFrozenHolder(int x) => PlainSlots.FrozenHolder == null ? -1 : PlainSlots.FrozenHolder.Value;

    public static int RejectStructStore(int x)
    {
        PlainSlots.LocalPacket = BuildPacket(x);
        return x;
    }

    public static int RejectHolderStore(int x)
    {
        PlainSlots.LocalHolder = null;
        return x;
    }

    public static int LiveBytes(int x)
    {
        GC.Collect();
        return (int)GC.GetTotalMemory(false);
    }
}
