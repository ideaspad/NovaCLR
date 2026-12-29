using System;
using Shared;

public static class Guest
{
    private static WeakReference node;
    private static WeakReference vector;
    private static object[] saved;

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
        var a = Frozen<int>.Head;
        a.Initial[1].Value += n;
        GC.Collect();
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
        var head = Shelf<int>.Head;
        GC.Collect();
        return head.Children[0].Value + head.Children[1].Value * 100
            + (ReferenceEquals(head.Children[0].Children, head.Children) ? 10000 : 0)
            + (ReferenceEquals(head.Initial, head.Mirror) ? 100000 : 0);
    }

    public static int Watch(int n)
    {
        var head = Shelf<int>.Head;
        node = new WeakReference(head.Children[0]);
        vector = new WeakReference(head.Children);
        return Alive(0);
    }

    public static int Alive(int n)
    {
        GC.Collect();
        return (node.IsAlive ? 1 : 0) + (vector.IsAlive ? 10 : 0);
    }

    public static int Hold(int n)
    {
        saved = Shelf<int>.Head.Children;
        return saved.Length;
    }

    public static int Release(int n)
    {
        saved = null;
        return n;
    }

    public static int Replace(int n)
    {
        var head = Shelf<int>.Head;
        var next = new Node[2];
        next[0] = head.Children[0];
        next[1] = head;
        head.Children = next;
        next[0].Children = next;
        next[0].Value += n;
        GC.Collect();
        return ReferenceEquals(next, head.Children[0].Children) ? next[0].Value : -1;
    }

    public static int Fault(int n)
    {
        Shelf<int>.Head.Children[0] = new Node(62);
        return 23 / n;
    }

    public static int WrongType(int n)
    {
        object[] view = Shelf<int>.Head.Children;
        view[1] = new Other(n);
        return n;
    }

    public static int ClearMirror(int n)
    {
        Shelf<int>.Head.Mirror = null;
        return n;
    }

    public static int FirstLength(int n) => Shelf<int>.Head.Initial.Length;
}
