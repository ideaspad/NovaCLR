using Parts;
namespace Shared;

public struct Layer
{
    public long Count;
    public Packet Item;
    public Packet Other;
    public readonly Packet Frozen;
    public Twin SameLayout;
}

public static class Shelf<T>
{
    public static Layer Local;
    public static Envelope Value;
    public static Envelope Backup;
    [System.ThreadStatic] public static Envelope Current;
    [System.ThreadStatic] public static Layer Private;
    static Shelf() { ++Home.Starts; }
}

public static class Home
{
    public static int Starts;
    public static int Count(int x) => Starts;
    public static int Read(int x) => Shelf<int>.Value.First.Tag * 100 + Shelf<int>.Value.First.Root.Next.N;
    public static int ReadLocal(int x) => Shelf<int>.Local.Item.Tag * 100 + Shelf<int>.Local.Item.Root.Next.N;
    public static int ReadOther(int x) => Shelf<int>.Local.Other.Tag * 100 + Shelf<int>.Local.Other.Root.Next.N;
    public static int Saved(int x) => Shelf<int>.Backup.First.Tag * 100 + Shelf<int>.Backup.First.Root.Next.N;
    public static int Long(int x) => Shelf<long>.Local.Item.Tag;
    public static int Current(int x) => Shelf<int>.Current.First.Tag;
    public static int Private(int x) => Shelf<int>.Private.Item.Tag;
    public static int PrivateNode(int x) => Shelf<int>.Private.Item.Root.Next.N;
    public static int Edit(int x) => Shelf<int>.Local.Item.Root.Next.N += x;
    public static int Alias(int x) => ReferenceEquals(Shelf<int>.Value.First.Root, Shelf<int>.Local.Item.Root) ? 1 : 0;
    public static int Label(int x) => ReferenceEquals(Shelf<int>.Value.First.Label, Shelf<int>.Local.Item.Label) ? 1 : 0;
    public static int Put(int x)
    {
        Shelf<int>.Local.Item.Tag = x;
        Shelf<int>.Local.Item.Root = new Node(x + 19);
        return x;
    }
    public static int Collect(int x)
    {
        System.GC.Collect();
        return (int)System.GC.GetTotalMemory(false);
    }
}
