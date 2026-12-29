using Base;

namespace First;

public static class Holder
{
    public static readonly string Copy;
    public static readonly string Alias;
    public static readonly string Local;
    public static readonly string Stable;
    public static readonly string Empty;
    public static string Current;

    static Holder()
    {
        Copy = Leaf.Seed;
        Alias = Leaf.Active;
        Local = new string('k', 9);
        Stable = Leaf.Stable;
        Empty = null;
        Current = Copy;
        ++Counter.Runs;
        Counter.Trace = Counter.Trace * 10 + 2;
    }
}

public sealed class Node
{
    public Node Next;
    public string Value;
    public object[] Bag;
}

public static class Vault
{
    public static readonly string Snapshot;
    private static readonly Node Anchor;

    static Vault()
    {
        Snapshot = Leaf.Seed;
        Anchor = new Node();
        Anchor.Next = new Node();
        Anchor.Next.Next = Anchor.Next;
        Anchor.Next.Value = Snapshot;
        Anchor.Bag = new object[] { Snapshot };
    }

    public static int Initial(int x) =>
        ReferenceEquals(Anchor.Next.Value, Snapshot) && ReferenceEquals(Anchor.Bag[0], Snapshot) ? 1 : 0;

    public static int Park(int x)
    {
        Anchor.Next.Value = Holder.Current;
        Holder.Current = null;
        return Anchor.Next.Value.Length;
    }

    public static int Reveal(int x)
    {
        Holder.Current = Anchor.Next.Value;
        return Holder.Current.Length;
    }

    public static int CollectStore(int x)
    {
        System.GC.Collect();
        return Anchor.Next.Value.Length;
    }

    public static int Release(int x)
    {
        Anchor.Next = null;
        return x;
    }

    public static int ParkArray(int x)
    {
        Anchor.Bag = new object[3];
        Anchor.Bag[1] = Holder.Current;
        Holder.Current = null;
        return x;
    }

    public static int ReleaseArray(int x)
    {
        Anchor.Bag = null;
        return x;
    }

    public static int ClearArray(int x)
    {
        Anchor.Bag[1] = null;
        return x;
    }
}
