using System;
using Shared;

public static class Guest
{
    public static int Alias(int x) => Box<int>.Alias.Next.Value;
    public static int Read(int x) => Box<int>.Value.Tag * 100 + Box<int>.Value.Root.Next.Value;
    public static int Edit(int x) => Box<int>.Alias.Next.Value += x;
    public static int Direct(int x) => Box<int>.Value.Root.Value += x;
    public static int Clear(int x) { Box<int>.Value = default; return x; }
    public static int Copy(int x) { Box<int>.Value = Box<int>.Backup; return x; }
    public static int Frozen(int x) => Box<int>.Frozen.Tag;
    public static int Other(int x) => Box<int>.Other.Tag;
    public static int Long(int x) => Box<long>.Value.Tag * 100 + Box<long>.Value.Root.Value;
    public static int Mutate(int x) => Box<int>.Value.Tag += x;
    public static int Label(int x) => ReferenceEquals(Box<int>.Value.Label, Box<int>.Backup.Label) ? 1 : 0;
    public static int Stage(int x)
    {
        Box<int>.Value.Tag = x;
        int saved = Bootstrap<int>.Saved.Tag;
        return Box<int>.Value.Tag * 100 + saved;
    }
    public static int Isolate(int x)
    {
        Box<int>.Value.Root = new Node(x);
        Box<int>.Value.Tag = 3;
        Box<int>.Backup = default;
        Box<int>.Alias = null;
        return x;
    }
    public static int Hold(int x)
    {
        Cell<Packet>.Value = Box<int>.Value;
        Box<int>.Value = default;
        GC.Collect();
        return Cell<Packet>.Value.Root.Next.Value;
    }
    public static int Drop(int x) { Cell<Packet>.Value = default; return x; }
    public static int Pair(int x)
    {
        Box<int>.Pair.Total = 4294967296L + x;
        Box<int>.Pair.Scale = 2.5;
        return (int)(Box<int>.Pair.Total >> 32);
    }
    public static int Thread(int x)
    {
        Box<int>.Local.Tag = x;
        Box<int>.Local.Root = new Node(x + 100);
        return Box<int>.Local.Root.Value;
    }
    public static int Fault(int x)
    {
        Box<int>.Value.Tag = 17;
        Box<int>.Value.Root = new Node(34);
        return 1 / x;
    }
    public static int Reject(int x) { Box<int>.Unstable = default; return x; }

    public static int Nested(int x) => Shelf<int>.Value.Data.First.Tag * 100 + Shelf<int>.Value.Data.First.Root.Next.Value;
    public static int NestedLong(int x) => Shelf<long>.Value.Data.First.Root.Value;
    public static int NestedAlias(int x) => Shelf<int>.Alias.Next.Value += x;
    public static int NestedTag(int x) => Shelf<int>.Value.Data.First.Tag += x;
    public static int NestedClear(int x) { Shelf<int>.Value.Data.First = default; return x; }
    public static int NestedCopy(int x) { Shelf<int>.Value.Data.First = Shelf<int>.Value.Data.Second; return x; }
    public static int NestedFrozen(int x) => Shelf<int>.Value.Data.Frozen.Tag;
    public static int NestedTwin(int x) => Shelf<int>.Value.Data.SameSize.Tag;
    public static int NestedRestore(int x)
    {
        ref int interior = ref Shelf<int>.Value.Data.First.Tag;
        Shelf<int>.Value = Shelf<int>.Backup;
        interior += x;
        return Shelf<int>.Value.Data.First.Tag;
    }
    public static int NestedLabel(int x) =>
        ReferenceEquals(Shelf<int>.Value.Data.First.Label, Shelf<int>.Backup.Data.First.Label) ? 1 : 0;
    public static int NestedThread(int x)
    {
        Shelf<int>.Local.Data.Second.Tag = x;
        Shelf<int>.Local.Data.Second.Root = new Node(x + 60);
        return Shelf<int>.Local.Data.Second.Root.Next.Value;
    }
    public static int NestedMove(int x)
    {
        Cell<Envelope>.Value = Shelf<int>.Value;
        Shelf<int>.Value = default;
        Shelf<int>.Backup = default;
        Shelf<int>.Alias = null;
        GC.Collect();
        return Cell<Envelope>.Value.Data.First.Root.Next.Value;
    }
    public static int NestedReleaseFirst(int x)
    {
        Cell<Envelope>.Value.Data.First = default;
        return Cell<Envelope>.Value.Data.Second.Root.Next.Value;
    }
    public static int NestedDrop(int x) { Cell<Envelope>.Value = default; return x; }
    public static int NestedFault(int x)
    {
        Shelf<int>.Value.Data.First.Tag = 24;
        Shelf<int>.Value.Data.First.Root = new Node(58);
        return 10 / x;
    }
}
