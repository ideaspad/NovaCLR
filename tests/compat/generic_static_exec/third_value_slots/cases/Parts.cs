namespace Parts;

public sealed class Node
{
    public int N;
    public Node Next;
    public Node(int n) { N = n; Next = this; }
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

public struct Envelope
{
    public long Id;
    public Packet First;
    public Packet Second;
}

public static class Crate<T>
{
    public static Envelope Value;
}

public static class Home
{
    public static int Read(int x) => Crate<int>.Value.First.Tag * 100 + Crate<int>.Value.First.Root.Next.N;
    public static int Collect(int x)
    {
        System.GC.Collect();
        return (int)System.GC.GetTotalMemory(false);
    }
}
