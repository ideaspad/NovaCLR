extern alias Twin;

using System;
using Grid;
using Other = Twin::Grid;

public static class Graph
{
    public static int Control(int x) => x + 37;
    public static int Inner(int x) => new Node<int>(x).Get() - 53;

    public static int Direct(int x)
    {
        var holder = new Link<Node<int>>(new Node<int>(x));
        holder.Second = new Node<int>(x + 7);
        GC.Collect();
        holder.First.Set(x * 3);
        return holder.First.Value ^ holder.Second.Value;
    }

    public static int Methods(int x)
    {
        var other = new Node<int>(x + 13);
        var holder = new Link<Node<int>>(new Node<int>(x));
        holder.Put(other);
        var old = holder.Exchange(x, other);
        GC.Collect();
        if (holder.Current() != holder.Peek()) return -113;
        holder.Current().Set(old.Get() - 3);
        return holder.Peek().Get() ^ holder.Stamp;
    }

    private static Node<string> Read(Link<Node<string>> holder)
    {
        holder.Put(holder.Current());
        holder.First = null;
        GC.Collect();
        return holder.Peek();
    }

    public static int Returned(int x)
    {
        var holder = new Link<Node<string>>(new Node<string>("line"));
        var node = Read(holder);
        if (node != holder.Second || holder.Current() != null) return -127;
        return x + node.Get().Length;
    }

    public static int Identity(int x)
    {
        object holder = new Link<Node<int>>(new Node<int>(x));
        if (holder is Link<Node<string>> || holder is Link<Other.Node<int>>) return -131;
        if (holder is not Link<Node<int>> match) return -139;
        return match.Current().Value + 19;
    }

    public static int TwinCast(int x)
    {
        object holder = new Link<Other.Node<int>>(new Other.Node<int>(x));
        try
        {
            _ = (Link<Node<int>>)holder;
            return -149;
        }
        catch (InvalidCastException)
        {
            GC.Collect();
            return ((Link<Other.Node<int>>)holder).First.Get() ^ 17;
        }
    }

    public static int Vector(int x)
    {
        var link = new Link<Node<int[]>>(new Node<int[]>(new[] { x, 11 }));
        var node = link.Current();
        link.Second = node;
        link.First = null;
        GC.Collect();
        node.Get()[0] += node.Value[1];
        return link.Peek().Value[0];
    }

    private static object _saved;

    public static int Save(int x)
    {
        var link = new Link<Node<object>>(new Node<object>("stored"));
        link.Second = new Node<object>(new Node<int>(x));
        _saved = link;
        return link.First == link.Peek() ? -151 : x ^ 59;
    }

    public static int Restore(int x)
    {
        GC.Collect();
        if (_saved is not Link<Node<object>> slot) return -157;
        var previous = slot.Exchange(x, slot.First);
        var inner = (Node<int>)slot.Peek().Get();
        return inner.Get() - ((string)previous.Get()).Length + slot.Stamp;
    }

    public static int Reverse(int x)
    {
        var node = new Node<Link<string>>(new Link<string>("first"));
        node.Get().Put("second");
        GC.Collect();
        var initial = node.Value.Exchange(x, node.Get().Peek());
        return initial.Length + node.Get().Current().Length + node.Value.Stamp;
    }

    public static int SideBySide(int x)
    {
        var left = new Link<Node<int>>(new Node<int>(x));
        var right = new Link<Other.Node<int>>(new Other.Node<int>(~x));
        left.Put(left.First);
        right.Put(right.First);
        GC.Collect();
        right.Current().Set(x + 7);
        return left.Peek().Get() - right.Peek().Get();
    }

    public static void Main()
    {
        foreach (var test in new Func<int, int>[] {
            Control, Inner, Direct, Methods, Returned, Identity, TwinCast, Vector, Save, Restore,
            Reverse, SideBySide
        })
        {
            Console.Write("Graph\t" + test.Method.Name);
            foreach (int x in new[] { 0, 1, -1, int.MinValue, int.MaxValue })
                Console.Write("\t" + test(x));
            Console.WriteLine();
        }
    }
}
