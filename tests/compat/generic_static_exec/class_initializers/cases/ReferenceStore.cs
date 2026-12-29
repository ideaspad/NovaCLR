using System;

namespace Shared;

public sealed class Node
{
    public int Value;
    public Node Link;
    public readonly Node[] Edges;

    public Node(int n)
    {
        Value = n;
        Link = this;
        Edges = new Node[2];
        Edges[0] = this;
    }
}

public static class Counts
{
    public static int Starts, Peers, Attempts, Divisor, Wrappers, FailModule;
}

public static class Branch<T>
{
    public static readonly Node Root;
    public static readonly Node Copy;
    public static readonly int First;

    static Branch()
    {
        int ticket = ++Counts.Starts;
        Root = new Node(ticket * 10);
        Copy = Peer<T>.Seen;
        First = Peer<T>.First;
        Root.Value += 5;
    }
}

public static class Peer<T>
{
    public static readonly Node Seen;
    public static readonly int First;

    static Peer()
    {
        ++Counts.Peers;
        Seen = Branch<T>.Root;
        First = Seen.Value;
        Seen.Link = new Node(First + 1);
        Seen.Edges[1] = Seen.Link;
        Seen.Link.Edges[1] = Seen;
    }
}

public static class Witness<T>
{
    public static Node Last;
}

public static class Risk<T>
{
    public static readonly Node Root;
    static Risk()
    {
        Root = new Node(++Counts.Attempts);
        // Both caller and defining image already have a view of this node.
        // Commit observable changes even when the division below fails.
        Root.Edges[1] = Branch<int>.Root.Link;
        Root.Edges[1].Value += Root.Value;
        Witness<T>.Last = Root;
        Root.Value += 84 / Counts.Divisor;
    }
}

public static class Wrap<T>
{
    public static readonly Node Alias;
    static Wrap()
    {
        ++Counts.Wrappers;
        Alias = Risk<T>.Root;
    }
}

public static class Deferred<T>
{
    public static readonly int Initial;
    public static readonly Node Shared;

    static Deferred()
    {
        Shared = Branch<int>.Root;
        Initial = Shared.Link.Value;
        Shared.Link.Value += 20;
    }
}

public static class Denied<T>
{
    public static readonly Node Root;
    static Denied()
    {
        ++Counts.Attempts;
        Root = new Node(17);
        GC.Collect();
    }
}

public static class Indirect<T>
{
    public static readonly Node Root = Denied<T>.Root;
}

public static class Home
{
    public static int Arm(int n) => Counts.FailModule = n;
    public static int Count(int n) =>
        Counts.Starts * 1000 + Counts.Peers * 100 + Counts.Attempts * 10 + Counts.Wrappers;

    public static int Change(int n)
    {
        GC.Collect();
        Node current = Branch<int>.Root;
        current.Edges[1].Value += n;
        return current.Link.Value + 100 * current.Value;
    }

    public static int Observe(int n)
    {
        GC.Collect();
        Node root = Witness<int>.Last;
        return root.Value + 100 * root.Edges[1].Value;
    }

    public static int Fail(int n)
    {
        try { return Risk<int>.Root.Value; }
        catch (TypeInitializationException e)
        {
            return e.InnerException is DivideByZeroException ? -Counts.Attempts : -80;
        }
    }

    public static int Alias(int n)
    {
        GC.Collect();
        return ReferenceEquals(Wrap<double>.Alias, Witness<double>.Last)
            ? Risk<double>.Root.Edges[0].Value : -90;
    }
}
