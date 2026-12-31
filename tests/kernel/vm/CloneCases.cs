using System;

namespace Independent;

public static class CloneCases
{
    sealed class Node
    {
        public static int Constructors;
        public int Number;
        public Node Shared;

        public Node(int value)
        {
            Constructors++;
            Number = value;
        }

        public Node Copy() => (Node)MemberwiseClone();
    }

    struct Pair
    {
        public Node First;
        public Node Last;
    }

    public static int Class(int value)
    {
        var source = new Node(value) { Shared = new Node(value) };
        int before = Node.Constructors;
        var target = source.Copy();
        target.Number++;
        target.Shared.Number += 2;
        if (source == target || source.Shared != target.Shared || Node.Constructors != before)
            return -1;
        GC.Collect();
        return source.Number + target.Number + source.Shared.Number;
    }

    public static int Numbers(int value)
    {
        var source = new[] { value };
        var target = (int[])source.Clone();
        target[0]++;
        return source == target ? -1 : source[0] + target[0];
    }

    public static int Empty(int value)
    {
        var source = new int[0];
        var target = (int[])source.Clone();
        return source == target ? -1 : value + target.Length;
    }

    public static int References(int value)
    {
        var source = new[] { new Node(value) };
        var target = (Node[])source.Clone();
        target[0].Number++;
        target[0] = null;
        return source == target ? -1 : source[0].Number;
    }

    public static int Batches(int value)
    {
        // 1025 * 16 bytes: two barrier calls, with roots live at the poll.
        var source = new Pair[1025];
        source[0].First = new Node(value);
        source[1024].Last = new Node(value + 1);
        var target = (Pair[])source.Clone();
        source[0].First = null;
        source[1024].Last = null;
        source = null;
        GC.Collect();
        return target[0].First.Number + target[1024].Last.Number;
    }
}
