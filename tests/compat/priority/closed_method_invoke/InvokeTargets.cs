using System;
using System.Reflection;

#if EAST
[assembly: AssemblyVersion("1.2.0.0")]
#else
[assembly: AssemblyVersion("2.4.0.0")]
#endif

namespace Invoked;

public sealed class Cell<T>
{
    private T field;

    public Cell(T seed) => field = seed;
    public T Read(T ignored)
    {
        GC.Collect();
        return field;
    }
    public T Echo(T value) => value;
    public T Peek() => field;
    public void Set(T value) => field = value;
    public T Fail(T value) => throw null!;
#if EAST
    public T Stamp(T value) => value;
#else
    public T Stamp(T value) => field;
#endif

    public int Offset(T ignored, int value) => unchecked(value + 3);
    public T Select(string marker, T value) => value;
    public object Mark(T ignored, object marker) => marker;

    public T FailAfter(T value)
    {
        try { throw null!; }
        finally { field = value; }
    }
}

public class Parent<T>
{
    public T Echo(T value) => value;
}

public sealed class Arithmetic
{
    public int Checked(int value) => checked(value + 1);
    public int Add(int left, int right) => unchecked(left + right);
}
