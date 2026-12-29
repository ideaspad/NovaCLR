using System;

#if BAD_COLLECT
public sealed class Tracked
{
    public static int Seen;
    ~Tracked() { ++Seen; }
}

public static class BadWorker
{
    public static int FinalizerCollect(int x)
    {
        var item = new Tracked();
        GC.Collect();
        return item != null ? x ^ 5 : x;
    }

    public static int WaitFinalizers(int x)
    {
        GC.WaitForPendingFinalizers();
        return x ^ 7;
    }
}
#else
using Grid;
public static class Worker
{
    private static object _saved;
    private static object _savedNode;

    public static int Control(int x) => x + 3;

    public static int Simple(int x) => new Node<int>(x).Mark(x);

    public static int Run(int x)
    {
        var root = new Link<Node<int>>(new Node<int>(x));
        var prior = root.Swap(new Node<int>(x ^ 37));
        GC.Collect();
        if (root.Get() == prior || root.Get().Get() != (x ^ 37)) return -211;
        return prior.Mark(prior.Value);
    }

    public static int Arities(int x)
    {
        object n0 = new Node(3);
        object n1i = new Node<int>(x);
        object n1s = new Node<string>("s");
        object n2is = new Node<int, string>(x, "s");
        object n2si = new Node<string, int>("s", x);
        var l0 = new Link<Node>(new Node(3));
        var l1 = new Link<Node<int>>(new Node<int>(x));
        object ol0 = l0;
        object ol1 = l1;
        GC.Collect();
        int mask = 0;
        if (n0 is Node && n0 is not Node<int> && n0 is not Node<int, string>) mask |= 1;
        if (n1i is Node<int> && n1i is not Node && n1i is not Node<string> && n1i is not Node<int, string>) mask |= 2;
        if (n2is is Node<int, string> && n2is is not Node<string, int> && n2is is not Node<int>) mask |= 4;
        if (n2si is Node<string, int> && n2si is not Node<int, string>) mask |= 8;
        if (ol0 is Link<Node> && ol0 is not Link<Node<int>> && ol1 is Link<Node<int>> && ol1 is not Link<Node>) mask |= 16;
        try
        {
            _ = (Link<Node<int>>)ol0;
        }
        catch (InvalidCastException)
        {
            mask |= 32;
        }
        int expected0 = ((Node)n0).Mark(x);
        int expected1 = ((Node<int>)n1i).Mark(x);
        int expected2 = ((Node<int, string>)n2is).Mark(x);
        if (l0.Get().Mark(x) == expected0 && l1.Get().Mark(x) == expected1 &&
            ((Node<int, string>)n2is).GetFirst() == x && ((Node<int, string>)n2is).GetSecond() == "s" &&
            expected2 == (x ^ (((expected1 ^ x) == 73) ? 83 : 29)))
        {
            mask |= 64;
        }
        return x ^ mask;
    }

    public static int Save(int x)
    {
        var root = new Link<Node<int>>(new Node<int>(x));
        var leaf = new Link<Node>(new Node(5));
        _saved = root;
        _savedNode = leaf;
        return root.Value.Mark(x);
    }

    public static int Read(int x)
    {
        GC.Collect();
        if (_saved is not Link<Node<int>> root || _saved is Link<Node>) return x;
        if (_savedNode is not Link<Node> leaf || _savedNode is Link<Node<int>>) return x ^ 1;
        if (leaf.Get().Value != 5) return x ^ 2;
        return root.Get().Mark(root.Get().Get());
    }
}
#endif
