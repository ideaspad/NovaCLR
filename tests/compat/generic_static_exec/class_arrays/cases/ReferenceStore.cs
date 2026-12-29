using System;

namespace Shared;

public sealed class Node
{
    public int Value;
    public readonly Node[] Initial;
    public Node[] Children;
    public Node[] Mirror;
    public Node[] Empty;

    public Node(int value)
    {
        Value = value;
        Initial = new Node[3];
        Initial[1] = this;
        Children = Initial;
        Mirror = Children;
        Empty = new Node[0];
    }
}

public sealed class Other
{
    public int Value;
    public Other(int value) { Value = value; }
}

public sealed class Group
{
    public readonly Node[] Entries;
    public Node[] Second;

    public Group(int value)
    {
        Entries = new Node[3];
        Entries[0] = new Node(value);
        Entries[2] = Entries[0];
        Second = Entries;
    }
}

public static class SharedGroup
{
    public static Group Current;
}

public static class Shelf<T>
{
    public static Node Head;
}

public static class Frozen<T>
{
    public static readonly Node Head = new Node(22);
}

public static class Home
{
    private static WeakReference node;
    private static WeakReference vector;

    public static int ReadGroup(int n)
    {
        GC.Collect();
        var group = SharedGroup.Current;
        if (group == null) return -1;
        return (ReferenceEquals(group.Entries, group.Second) ? 10000 : 0)
            + (ReferenceEquals(group.Entries[0], group.Entries[2]) ? 1000 : 0)
            + (group.Entries[1] == null ? 100 : 0) + group.Entries[0].Initial[1].Value;
    }

    public static int MakeGroup(int n)
    {
        SharedGroup.Current = new Group(n);
        return ReadGroup(0);
    }

    public static int ModifyGroup(int n)
    {
        var group = SharedGroup.Current;
        group.Second[0].Value += n;
        group.Entries[1] = group.Entries[0];
        return ReadGroup(0);
    }

    public static int FrozenValue(int n)
    {
        GC.Collect();
        var a = Frozen<int>.Head;
        return a.Initial[1].Value + 100 * Frozen<double>.Head.Children[1].Value
            + (ReferenceEquals(a.Initial, a.Children) ? 10000 : 0);
    }

    public static int Make(int n)
    {
        var head = new Node(n);
        var child = new Node(n + 1);
        head.Children[0] = child;
        head.Children[2] = child;
        child.Children[0] = head;
        Shelf<int>.Head = head;
        Shelf<double>.Head = new Node(n);
        node = new WeakReference(child);
        vector = new WeakReference(head.Children);
        return Inspect(0);
    }

    public static int Inspect(int n)
    {
        GC.Collect();
        var head = Shelf<int>.Head;
        if (head == null) return -1;
        return head.Value + head.Children.Length * 100 + head.Empty.Length
            + (ReferenceEquals(head.Initial, head.Children) ? 1000 : 0)
            + (ReferenceEquals(head.Mirror, head.Children) ? 10000 : 0)
            + (ReferenceEquals(head.Children[1], head) ? 100000 : 0)
            + (ReferenceEquals(head.Initial[0], head.Initial[2]) ? 1000000 : 0)
            + (ReferenceEquals(head.Empty, Shelf<double>.Head.Empty) ? 10000000 : 0);
    }

    public static int Read(int n)
    {
        GC.Collect();
        var head = Shelf<int>.Head;
        return head.Children[0].Value + head.Children[1].Value * 100
            + (ReferenceEquals(head.Children[0].Children, head.Children) ? 10000 : 0)
            + (ReferenceEquals(head.Initial, head.Mirror) ? 100000 : 0);
    }

    public static int Shift(int n)
    {
        var head = Shelf<int>.Head;
        head.Children[1].Value += n;
        head.Children[0].Value += 2;
        head.Mirror = null;
        return Read(0);
    }

    public static int Alive(int n)
    {
        GC.Collect();
        return (node.IsAlive ? 1 : 0) + (vector.IsAlive ? 10 : 0);
    }

    public static int Clear(int n)
    {
        Shelf<int>.Head = null;
        Shelf<double>.Head = null;
        return n;
    }
}
