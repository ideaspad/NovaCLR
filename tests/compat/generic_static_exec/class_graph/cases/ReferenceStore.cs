using System;

namespace Shared;

public sealed class Leaf
{
    public int Value;
    public readonly int Initial;
    public Leaf Next;

    public Leaf(int n)
    {
        Value = n;
        Initial = n;
        Next = this;
    }
}

public sealed class Branch
{
    public readonly Leaf First;
    public Leaf Left;
    public Leaf Right;
    public Branch Parent;

    public Branch(int n)
    {
        First = new Leaf(n);
        Left = First;
        Right = First;
        Parent = this;
    }
}

public sealed class Carrier
{
    public Carrier Loop;
    public Leaf Child;
}

public static class Shelf<T>
{
    public static T Item;
    public static Branch Current;
}

public static class Frozen<T>
{
    public static readonly Branch Root = new Branch(16);
    public static readonly Leaf Alias = Root.First;
}

public static class Plain
{
    public static readonly Leaf Instance = new Leaf(22);
}

public static class WithCollection<T>
{
    public static readonly Leaf Root;

    static WithCollection()
    {
        Root = new Leaf(71);
        GC.Collect();
    }
}

public sealed class Keeper<T>
{
    public static Keeper<T> Head;
    public T Item;
}

public static class Home
{
    private static Carrier hidden;
    private static WeakReference observer;

    public static int HideTyped(int n)
    {
        Keeper<Leaf>.Head = new Keeper<Leaf>();
        Keeper<Leaf>.Head.Item = Shelf<Leaf>.Item;
        return Clear(n);
    }

    public static int RevealTyped(int n)
    {
        Shelf<Leaf>.Item = Keeper<Leaf>.Head.Item;
        Keeper<Leaf>.Head = null;
        return Shelf<Leaf>.Item.Value;
    }

    public static int Make(int n)
    {
        var x = new Branch(n);
        Shelf<int>.Current = x;
        Shelf<Branch>.Item = x;
        Shelf<Leaf>.Item = x.First;
        observer = new WeakReference(x.First);
        return Inspect(0);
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

    public static int Adjust(int n)
    {
        var x = Shelf<Branch>.Item;
        x.First.Value += n;
        x.Right = new Leaf(n);
        x.Right.Next = x.First;
        x.First.Next = x.Right;
        x.Left = null;
        GC.Collect();
        return x.Right.Initial + 100 * x.First.Value;
    }

    public static int Chains(int n)
    {
        GC.Collect();
        var x = Shelf<Branch>.Item;
        return (ReferenceEquals(x.Right.Next, x.First) ? 100000 : 0)
            + (ReferenceEquals(x.First.Next, x.Right) ? 10000 : 0)
            + (x.Left == null ? 1000 : 0) + x.Right.Value * 10 + x.First.Initial;
    }

    public static int Hide(int n)
    {
        hidden = new Carrier();
        hidden.Loop = hidden;
        hidden.Child = Shelf<Leaf>.Item;
        return Clear(n);
    }

    public static int Reveal(int n)
    {
        Shelf<Leaf>.Item = hidden.Child;
        hidden = null;
        return Shelf<Leaf>.Item.Value;
    }

    public static int Clear(int n)
    {
        Shelf<int>.Current = null;
        Shelf<Branch>.Item = null;
        Shelf<Leaf>.Item = null;
        return n;
    }

    public static int Alive(int n)
    {
        GC.Collect();
        return observer.IsAlive ? 1 : 0;
    }

    public static int ReadFrozen(int n)
    {
        GC.Collect();
        var value = Frozen<int>.Alias;
        return (ReferenceEquals(value, Frozen<int>.Root.First) ? 10000 : 0)
            + (ReferenceEquals(value, Frozen<double>.Alias) ? 1000 : 0)
            + value.Value + Plain.Instance.Value * 10;
    }
}
