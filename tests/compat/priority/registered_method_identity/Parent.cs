using System.Runtime.CompilerServices;
namespace Shared;

public class Parent<T>
{
    [MethodImpl(MethodImplOptions.NoInlining)]
    public T Pass(T item) => item;

    [MethodImpl(MethodImplOptions.NoInlining)]
    public T Fail(T item) => throw null;
}

public sealed class Child : Parent<int> {}
public sealed class Branch<T> : Parent<T> {}
public class Plain
{
    public int Echo(int x) => x;
}

public class Pair<T, U>
{
    public U Other(T left, U right) => right;
}
