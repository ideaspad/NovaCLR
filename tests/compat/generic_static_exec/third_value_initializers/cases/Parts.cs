namespace Parts;

public sealed class Spare
{
    public int Value;
    public Spare(int n) { Value = n; }
}

public sealed class Link
{
    public int Mark;
    public Node Back;
    public Link(int n) { Mark = n; }
}

public sealed class Node
{
    public int N;
    public Link Edge;
    public Node Next;
    public Node(int n) { N = n; Next = this; }
}

public struct Packet
{
    public long Serial;
    public int Tag;
    public Node Root;
    public string Label;
}

public struct Envelope
{
    public Packet Item;
}

public static class Home
{
    public static int Collect(int x)
    {
        System.GC.Collect();
        return (int)System.GC.GetTotalMemory(false);
    }
}
