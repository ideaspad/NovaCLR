using Parts;
namespace Shared;

public static class Shelf<T>
{
    public static Envelope Value;
    public static int Started;
    [System.ThreadStatic] public static Envelope Current;

    static Shelf()
    {
        ++Home.Left;
        Value.Item.Serial = 100;
        Value.Item.Tag = 11;
        Value.Item.Root = new Node(11);
        Value.Item.Root.Edge = new Link(30);
        Value.Item.Root.Edge.Back = Value.Item.Root;
        Value.Item.Label = "ready";
        Value.Item.Tag += Mirror<T>.Value.Item.Tag;
        Current = Value;
        Started = Value.Item.Tag;
    }
}

public static class Mirror<T>
{
    public static Envelope Value;
    static Mirror()
    {
        ++Home.Right;
        Value = Shelf<T>.Value;
        Value.Item.Tag += 5;
        Value.Item.Root.N += 7;
    }
}

public static class Refresh<T>
{
    public static Envelope Cached;

    static Refresh()
    {
        ++Home.Refreshes;
        Cached = Shelf<T>.Value;
        Cached.Item.Tag += 4;
        Cached.Item.Root.Edge.Back.N += 9;
        Shelf<T>.Value = Cached;
    }
}

public static class Journal<T>
{
    public static Envelope Snapshot;
}

public static class Broken<T>
{
    public static Envelope Value;
    static Broken()
    {
        ++Home.Failures;
        Value.Item.Tag = 9;
        Value.Item.Root = new Node(19);
        Value.Item.Root.Edge = new Link(37);
        Value.Item.Root.Edge.Back = Value.Item.Root;
        Journal<T>.Snapshot = Value;
        Value.Item.Tag = 42 / (Home.Failures - 1);
    }
}

public static class Detached<T>
{
    public static Envelope Value;
    static Detached()
    {
        ++Home.Blocked;
        Value.Item.Tag = new Spare(42).Value;
    }
}

public static class Number<T>
{
    public static int Tag;
    static Number()
    {
        ++Home.Blocked;
        Tag = new Spare(42).Value;
    }
}

public static class Collecting<T>
{
    public static Envelope Value;
    static Collecting()
    {
        ++Home.Blocked;
        Value.Item.Root = new Node(29);
        System.GC.Collect();
    }
}

public static class Home
{
    public static int Failures;
    public static int Blocked;
    public static int Refreshes;
    public static int Changes(int x) => Refreshes;
    public static int LocalRoot(int x) => Shelf<int>.Current.Item.Root.Edge.Back.N;
    public static int Label(int x) => ReferenceEquals(Shelf<int>.Value.Item.Label, Mirror<int>.Value.Item.Label) ? 1 : 0;
    public static int Fails(int x) => Failures;
    public static int Denied(int x) => Blocked;
    public static int Fail(int x) => Broken<int>.Value.Item.Tag;
    public static int Saved(int x) => Journal<int>.Snapshot.Item.Root.Edge.Back.N;
    public static int Cached(int x) => Refresh<int>.Cached.Item.Tag * 100 + Refresh<int>.Cached.Item.Root.Edge.Back.N;
    public static int Left;
    public static int Right;
    public static int Count(int x) => Left * 100 + Right;
    public static int Read(int x) => Shelf<int>.Value.Item.Tag * 100 + Shelf<int>.Value.Item.Root.Edge.Back.Next.N;
    public static int Copy(int x) => Mirror<int>.Value.Item.Tag * 100 + Mirror<int>.Value.Item.Root.Edge.Back.Next.N;
    public static int Alias(int x) => ReferenceEquals(Shelf<int>.Value.Item.Root, Mirror<int>.Value.Item.Root) ? 1 : 0;
    public static int Current(int x) => Shelf<int>.Current.Item.Tag;
    public static int Collect(int x)
    {
        System.GC.Collect();
        return (int)System.GC.GetTotalMemory(false);
    }
}
