using System;
using Shared;

public static class Guest
{
    private static WeakReference observer;
    private static object[] hidden;

    public static int Watch(int n)
    {
        observer = new WeakReference(Shelf<Leaf>.Item);
        return observer.IsAlive ? 1 : 0;
    }

    public static int Make(int n)
    {
        var x = new Branch(n);
        Shelf<int>.Current = x;
        Shelf<Branch>.Item = x;
        Shelf<Leaf>.Item = x.First;
        return Watch(0);
    }

    public static int Inspect(int n)
    {
        GC.Collect();
        var x = Shelf<int>.Current;
        if (x == null) return -1;
        return (ReferenceEquals(x, x.Parent) ? 1000000 : 0)
            + (ReferenceEquals(x, Shelf<Branch>.Item) ? 100000 : 0)
            + (ReferenceEquals(x.Left, x.Right) ? 10000 : 0)
            + (ReferenceEquals(x.First, Shelf<Leaf>.Item) ? 1000 : 0)
            + (ReferenceEquals(x.First, x.First.Next) ? 100 : 0) + x.First.Value;
    }

    public static int Chains(int n)
    {
        var x = Shelf<Branch>.Item;
        GC.Collect();
        return (ReferenceEquals(x.Right.Next, x.First) ? 100000 : 0)
            + (ReferenceEquals(x.First.Next, x.Right) ? 10000 : 0)
            + (x.Left == null ? 1000 : 0) + x.Right.Value * 10 + x.First.Initial;
    }

    public static int Replace(int n)
    {
        var x = Shelf<int>.Current;
        var y = new Leaf(n);
        x.Right = y;
        y.Next = x.First;
        x.First.Next = y;
        x.Left = null;
        x.First.Value += n;
        GC.Collect();
        return ReferenceEquals(x.First.Next, y) ? x.Right.Value : -1;
    }

    public static int Fault(int n)
    {
        var x = Shelf<int>.Current;
        x.Right = new Leaf(33);
        x.Right.Next = x.First;
        x.First.Next = x.Right;
        return 19 / n;
    }

    public static int Alive(int n)
    {
        GC.Collect();
        return observer.IsAlive ? 1 : 0;
    }

    public static int Same(int n)
    {
        GC.Collect();
        return ReferenceEquals(observer.Target, Shelf<Leaf>.Item) ? 1 : 0;
    }

    public static int Hide(int n)
    {
        hidden = new object[2];
        hidden[0] = Shelf<Leaf>.Item;
        hidden[1] = Shelf<Leaf>.Item;
        hidden[0] = null;
        return n;
    }

    public static int Release(int n)
    {
        hidden[1] = null;
        return n;
    }

    public static int ReadFrozen(int n)
    {
        var x = Frozen<int>.Root;
        x.First.Value += n;
        Plain.Instance.Value += n;
        GC.Collect();
        return (ReferenceEquals(Frozen<int>.Alias, x.First) ? 10000 : 0)
            + (ReferenceEquals(x.First, Frozen<double>.Alias) ? 1000 : 0)
            + Frozen<int>.Alias.Value + Plain.Instance.Value * 10;
    }

    public static int RejectRoot(int n)
    {
        Shelf<int>.Current = null;
        return n;
    }

    public static int RejectInitializer(int n)
    {
        Shelf<int>.Current = null;
        return WithCollection<int>.Root.Initial;
    }

    public static int RejectStore(int n)
    {
        Shelf<int>.Current.Left = null;
        return n;
    }

    public static int ReadFirst(int n) => Shelf<int>.Current.First.Value;
}
