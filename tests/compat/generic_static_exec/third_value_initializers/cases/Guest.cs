using Parts;
using Shared;

public static class Guest
{
    public static int Start(int x) => Shelf<int>.Started;
    public static int Read(int x) => Shelf<int>.Value.Item.Tag * 100 + Shelf<int>.Value.Item.Root.Edge.Back.Next.N;
    public static int Copy(int x) => Mirror<int>.Value.Item.Tag * 100 + Mirror<int>.Value.Item.Root.Edge.Back.Next.N;
    public static int Other(int x) => Mirror<long>.Value.Item.Tag * 100 + Mirror<long>.Value.Item.Root.Edge.Back.Next.N;
    public static int Long(int x) => Shelf<long>.Value.Item.Tag * 100 + Shelf<long>.Value.Item.Root.Edge.Back.Next.N;
    public static int Edit(int x) => Shelf<int>.Value.Item.Root.Edge.Back.Next.N += x;
    public static int Local(int x) => Shelf<int>.Current.Item.Tag;
    public static int Work(int x)
    {
        Shelf<int>.Current.Item.Root = new Node(x + 20);
        Shelf<int>.Current.Item.Root.Edge = new Link(x);
        Shelf<int>.Current.Item.Root.Edge.Back = Shelf<int>.Current.Item.Root;
        Shelf<int>.Current.Item.Tag = x;
        return Shelf<int>.Current.Item.Root.Edge.Back.Next.N;
    }
    public static int Wide(int x)
    {
        ref long serial = ref Shelf<int>.Value.Item.Serial;
        serial += x;
        System.GC.Collect();
        ++serial;
        return (int)serial;
    }
    public static int Trigger(int x)
    {
        ref int tag = ref Shelf<int>.Value.Item.Tag;
        Node node = Shelf<int>.Value.Item.Root;
        node.N += x;
        System.GC.Collect();
        int copy = Refresh<int>.Cached.Item.Tag;
        tag += 2;
        System.GC.Collect();
        if (!ReferenceEquals(node, Refresh<int>.Cached.Item.Root.Edge.Back)) return -1;
        return tag * 10000 + copy * 100 + node.N;
    }
    public static int Alias(int x)
    {
        Node original = Shelf<int>.Value.Item.Root;
        System.GC.Collect();
        return ReferenceEquals(original, Mirror<int>.Value.Item.Root.Edge.Back) ? 1 : 0;
    }
    public static int FailLong(int x) => Broken<long>.Value.Item.Tag;
    public static int Fail(int x) => Broken<int>.Value.Item.Tag;
    public static int Saved(int x) => Journal<int>.Snapshot.Item.Root.Edge.Back.N;
    public static int Block(int x) => Collecting<int>.Value.Item.Tag;
    public static int Unrelated(int x) => Detached<int>.Value.Item.Tag;
    public static int DetachedNumber(int x) => Number<int>.Tag;
    public static int Collect(int x)
    {
        System.GC.Collect();
        return (int)System.GC.GetTotalMemory(false);
    }
    public static int ClearCached(int x) { Refresh<int>.Cached = default; return x; }
    public static int Drop(int x)
    {
        Shelf<int>.Value = default;
        Shelf<int>.Current = default;
        Mirror<int>.Value = default;
        return x;
    }
}
