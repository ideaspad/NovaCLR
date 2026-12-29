using System;

namespace Shared;

public sealed class Node
{
    public int Value;
    public Node Next;

    public Node(int value)
    {
        Value = value;
        Next = this;
    }
}

public struct Packet
{
    public int Tag;
    public Node Root;
    public string Label;
}

public struct Twin
{
    public int Tag;
    public Node Root;
    public string Label;
}

public struct Numbers
{
    public long Total;
    public double Scale;
}

public struct UnsafeSlot
{
    public object Payload;
}

public static class Cell<T>
{
    public static T Value;
}

public static class Box<T>
{
    public static Packet Value;
    public static Packet Backup;
    public static readonly Packet Frozen;
    [ThreadStatic] public static Packet Local;
    public static Node Alias;
    public static Twin Other;
    public static Numbers Pair;
    public static UnsafeSlot Unstable;

    static Box()
    {
        ++Home.Starts;
        Value.Tag = 10;
        Value.Root = new Node(7);
        Value.Label = "sample";
        Backup = Value;
        Alias = Backup.Root;
    }
}

public static class Bootstrap<T>
{
    public static Packet Saved;

    static Bootstrap()
    {
        Saved = Box<int>.Value;
        Box<int>.Value.Tag += 9;
        Box<int>.Value.Root = new Node(91);
    }
}

public struct Layer
{
    public int Cookie;
    public Packet First;
    public Packet Second;
    public readonly Packet Frozen;
    public Twin SameSize;
}

public struct Envelope
{
    public long Sequence;
    public Layer Data;
}

public static class Shelf<T>
{
    public static Envelope Value;
    public static Envelope Backup;
    [ThreadStatic] public static Envelope Local;
    public static Node Alias;

    static Shelf()
    {
        ++Home.Shelves;
        Value.Sequence = 7000000000L;
        Value.Data.Cookie = 8;
        Value.Data.First.Tag = 31;
        Value.Data.First.Root = new Node(20);
        Value.Data.First.Label = "nested";
        Value.Data.Second = Value.Data.First;
        Value.Data.Second.Tag = 47;
        Value.Data.Second.Root = new Node(12);
        Alias = Value.Data.First.Root;
        Backup = Value;
    }
}

public static class Home
{
    public static int Shelves;
    public static int ShelfCount(int x) => Shelves;
    public static int Nested(int x) => Shelf<int>.Value.Data.First.Tag * 100 + Shelf<int>.Value.Data.First.Root.Next.Value;
    public static int Saved(int x) => Shelf<int>.Backup.Data.First.Tag * 100 + Shelf<int>.Backup.Data.First.Root.Value;
    public static int Second(int x) => Shelf<int>.Value.Data.Second.Tag * 100 + Shelf<int>.Value.Data.Second.Root.Value;
    public static int NestedLocal(int x) => Shelf<int>.Local.Data.Second.Tag;
    public static int NestedNode(int x) => Shelf<int>.Local.Data.Second.Root.Next.Value;
    public static int ResetLocal(int x) { Shelf<int>.Local = default; return x; }
    public static int GenericNested(int x) => Cell<Envelope>.Value.Data.Second.Root.Next.Value;
    public static int Starts;
    public static int Count(int x) => Starts;
    public static int Read(int x) => Box<int>.Value.Tag * 100 + Box<int>.Value.Root.Next.Value;
    public static int Backup(int x) => Box<int>.Backup.Tag * 100 + Box<int>.Backup.Root.Value;
    public static int Edit(int x) => Box<int>.Value.Root.Value += x;
    public static int Alias(int x) => Box<int>.Alias.Value;
    public static int Generic(int x) => Cell<Packet>.Value.Tag * 100 + Cell<Packet>.Value.Root.Value;
    public static int Pair(int x) => (int)(Box<int>.Pair.Total - 4294967296L + Box<int>.Pair.Scale);
    public static int LocalTag(int x) => Box<int>.Local.Tag;
    public static int Local(int x) => Box<int>.Local.Root.Next.Value;
    public static int ClearLocal(int x) { Box<int>.Local = default; return x; }
    public static int Collect(int x)
    {
        GC.Collect();
        return (int)GC.GetTotalMemory(false);
    }
}
