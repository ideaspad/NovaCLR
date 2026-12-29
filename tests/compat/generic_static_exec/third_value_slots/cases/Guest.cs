using Parts;
using Shared;

public static class Guest
{
    public static int Collect(int x)
    {
        System.GC.Collect();
        return (int)System.GC.GetTotalMemory(false);
    }
    public static int Set(int x)
    {
        Shelf<int>.Value.First.Tag = x;
        Shelf<int>.Value.First.Root = new Node(x + 7);
        Shelf<int>.Value.First.Label = "linked";
        Shelf<int>.Value.Second = Shelf<int>.Value.First;
        return x;
    }
    public static int SetLocal(int x)
    {
        Shelf<int>.Local.Item.Tag = x;
        Shelf<int>.Local.Item.Root = new Node(x + 10);
        Shelf<int>.Local.Other.Tag = x + 1;
        Shelf<int>.Local.Other.Root = new Node(x + 11);
        return x;
    }
    public static int ReadLocal(int x) => Shelf<int>.Local.Item.Tag * 100 + Shelf<int>.Local.Item.Root.Next.N;
    public static int Read(int x) => Shelf<int>.Value.First.Tag * 100 + Shelf<int>.Value.First.Root.Next.N;
    public static int Move(int x) { Shelf<int>.Backup = Shelf<int>.Value; return x; }
    public static int MoveLocal(int x) { Shelf<int>.Local.Item = Shelf<int>.Value.First; return x; }
    public static int Assign(int x) { Shelf<int>.Local.Item = Shelf<int>.Local.Other; return x; }
    public static int Frozen(int x) => Shelf<int>.Local.Frozen.Tag;
    public static int Twin(int x) => Shelf<int>.Local.SameLayout.Tag;
    public static int Edit(int x) => Shelf<int>.Backup.Second.Root.N += x;
    public static int Long(int x) => Shelf<long>.Local.Item.Tag = x;
    public static int Interior(int x)
    {
        ref int item = ref Shelf<int>.Local.Item.Tag;
        Shelf<int>.Local.Item = Shelf<int>.Value.First;
        item += x;
        return Shelf<int>.Local.Item.Tag;
    }
    public static int Fault(int x)
    {
        Shelf<int>.Local.Item.Tag = 41;
        Shelf<int>.Local.Item.Root = new Node(81);
        return 10 / x;
    }
    public static int LocalThread(int x)
    {
        Shelf<int>.Private.Item.Tag = x;
        Shelf<int>.Private.Item.Root = new Node(x + 40);
        return Shelf<int>.Private.Item.Root.Next.N;
    }
    public static int Thread(int x)
    {
        Shelf<int>.Current.First.Tag = x;
        Shelf<int>.Current.First.Root = new Node(x + 50);
        return Shelf<int>.Current.First.Root.Next.N;
    }
    public static int Transfer(int x)
    {
        Crate<int>.Value = Shelf<int>.Value;
        Shelf<int>.Value = default;
        System.GC.Collect();
        return Crate<int>.Value.First.Root.Next.N;
    }
    public static int Release(int x) { Crate<int>.Value = default; return x; }
    public static int ReleaseFirst(int x) { Shelf<int>.Local.Item = default; return Shelf<int>.Local.Other.Root.N; }
    public static int Drop(int x) { Shelf<int>.Backup = default; Shelf<int>.Value = default; return x; }
    public static int DropLocal(int x) { Shelf<int>.Local = default; return x; }
}
