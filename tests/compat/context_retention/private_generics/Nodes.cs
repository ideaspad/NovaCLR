using System.Reflection;

#if NEWER
[assembly: AssemblyVersion("2.0.0.0")]
#else
[assembly: AssemblyVersion("1.0.0.0")]
#endif

namespace Grid;

public sealed class Node
{
    public int Value;
    public Node(int value) => Value = value;
#if NEWER
    public int Mark(int x) => x ^ Value ^ 41;
#else
    public int Mark(int x) => x ^ Value ^ 11;
#endif
}

public sealed class Node<T>
{
    public T Value;
    public Node(T value) => Value = value;
    public T Get() => Value;
    public void Set(T value) => Value = value;
#if NEWER
    public int Mark(int x) => x ^ 73;
#else
    public int Mark(int x) => x ^ 19;
#endif
}

public sealed class Node<T, U>
{
    public T First;
    public U Second;
    public Node(T first, U second)
    {
        First = first;
        Second = second;
    }
    public T GetFirst() => First;
    public U GetSecond() => Second;
#if NEWER
    public int Mark(int x) => x ^ 83;
#else
    public int Mark(int x) => x ^ 29;
#endif
}

public class Pair<T, U>
{
    public T First;
    public U Second;
    public Pair(T first, U second)
    {
        First = first;
        Second = second;
    }
#if NEWER
    public int Mark(int x) => x ^ 89;
#else
    public int Mark(int x) => x ^ 31;
#endif
}

public sealed class DefaultNode
{
    public int Seed;
    public DefaultNode() => Seed = 5;
#if NEWER
    public int Mark(int x) => x ^ Seed ^ 97;
#else
    public int Mark(int x) => x ^ Seed ^ 37;
#endif
}
