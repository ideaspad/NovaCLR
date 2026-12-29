using System;

public sealed class Node<T>
{
    public int Count;
    public Node<T> Next;

    public Node(int value)
    {
        Count = value;
        Next = this;
    }
}

public sealed class Token
{
    public int Count;
}

public static class Shelf<T>
{
    [ThreadStatic] public static T[] Values;
    [ThreadStatic] public static T Raw;
    [ThreadStatic] public static Token[] Local;
    public static T[] Shared;
}

public static class Slot<T>
{
    [ThreadStatic] public static Node<T>[] Items;
    public static readonly int Initial;

    static Slot()
    {
        int ticket = ++Probe.Starts;
        Items = new Node<T>[2];
        Items[0] = new Node<T>(ticket);
        Items[1] = Items[0];
        Initial = Mirror<T>.Seen;
        Items[1].Count += 10;
    }

    public static int Read()
    {
        GC.Collect();
        return Items == null ? -1 : Items[0].Next.Count + Items[1].Count * 100;
    }
}

public static class Mirror<T>
{
    public static readonly int Seen;

    static Mirror()
    {
        // Re-enter the still running Slot<T> initializer through a method
        // and an exact field read. Force collection with only the slot live.
        ++Probe.Visits;
        Seen = Slot<T>.Read() + Slot<T>.Items[0].Count;
    }
}

public static class Failure<T>
{
    [ThreadStatic] public static Node<T>[] Values;
    public static int Result;

    static Failure()
    {
        ++Probe.Attempts;
        Values = new Node<T>[1];
        Values[0] = new Node<T>(84);
        GC.Collect();
        Result = Values[0].Count / Probe.Divisor;
    }
}

public static class Probe
{
    internal static int Starts, Visits, Attempts, Divisor;

    public static int Read(int x) => Slot<int>.Read();
    public static int Other(int x) => Slot<string>.Read();
    public static int First(int x) => Slot<int>.Initial;
    public static int Second(int x) => Slot<string>.Initial;
    public static int StartsAndVisits(int x) => Starts * 10 + Visits;

    private static Node<int>[] Make(int x)
    {
        GC.Collect();
        if (x < 0) return null;
        var pair = new Node<int>[2];
        pair[0] = new Node<int>(x);
        pair[1] = pair[0];
        return pair;
    }

    public static int Ref(int x)
    {
        ((x & 1) == 0 ? ref Slot<int>.Items : ref Shelf<Node<int>>.Values) = Make(x);
        return Indirect(x);
    }

    public static int Indirect(int x)
    {
        GC.Collect();
        ref Node<int>[] selected = ref ((x & 1) == 0 ? ref Slot<int>.Items : ref Shelf<Node<int>>.Values);
        Node<int>[] pair = selected;
        return pair == null ? -1 : pair[0].Next.Count * 100 + pair[1].Count;
    }

    public static int Publish(int x)
    {
        Shelf<Node<int>>.Shared = Shelf<Node<int>>.Values;
        return Published(x);
    }

    public static int Published(int x)
    {
        GC.Collect();
        var pair = Shelf<Node<int>>.Shared;
        if (pair == null) return -1;
        pair[1].Count += x;
        return pair[0].Next.Count;
    }

    public static int Import(int x)
    {
        Shelf<Node<int>[]>.Raw = Shelf<Node<int>>.Shared;
        Shelf<Node<int>>.Shared = null;
        return Imported(x);
    }

    public static int Imported(int x)
    {
        GC.Collect();
        var pair = Shelf<Node<int>[]>.Raw;
        return pair == null ? -1 : pair[0].Next.Count;
    }

    public static int Local(int x)
    {
        if (x != 0)
        {
            Shelf<Token>.Values = new Token[1];
            Shelf<Token>.Values[0] = new Token { Count = x };
            Shelf<int>.Local = Shelf<Token>.Values;
        }
        GC.Collect();
        return Shelf<int>.Local == null ? -1 : Shelf<int>.Local[0].Count + Shelf<Token>.Values[0].Count;
    }

    public static int Fail(int x)
    {
        Divisor = x;
        return Failure<int>.Result;
    }

    public static int Recover(int x)
    {
        Divisor = x;
        return Failure<string>.Result;
    }

    public static int Tries(int x) => Attempts;

    public static int Clear(int x)
    {
        Slot<int>.Items = null;
        Slot<string>.Items = null;
        Shelf<Node<int>>.Values = null;
        Shelf<Node<int>[]>.Raw = null;
        Shelf<Token>.Values = null;
        Shelf<int>.Local = null;
        return StartsAndVisits(x);
    }

    public static int Nested(int x) => Slot<Node<int>>.Read();

    public static int MoveNested(int x)
    {
        if (x != 0)
        {
            Shelf<Node<Node<int>>>.Values = Slot<Node<int>>.Items;
            Slot<Node<int>>.Items = null;
            Shelf<Node<Node<int>>>.Values[1].Count += x;
        }
        GC.Collect();
        var pair = Shelf<Node<Node<int>>>.Values;
        return pair == null ? -1 : pair[0].Next.Count;
    }

    public static int LiveBytes(int x)
    {
        GC.Collect();
        return (int)GC.GetTotalMemory(false);
    }

    public static int Jagged(int x)
    {
        Starts = x;
        Shelf<int[]>.Values = null;
        return x;
    }
}
