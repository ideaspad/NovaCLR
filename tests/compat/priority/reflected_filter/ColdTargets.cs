namespace Imported;

public sealed class Cell<T>
{
    private T field;

    public Cell(T seed) => field = seed;
    public T Peek() => field;

    public T Trip(T value)
    {
        try { throw null!; }
        finally { field = value; }
    }

    public T Pair(T value, int extra)
    {
        try { throw null!; }
        finally { field = value; }
    }

    public T Other(T value)
    {
        try { throw null!; }
        finally { field = value; }
    }

    public T Wrapped(T value)
    {
        try { throw null!; }
        finally { field = value; }
    }
}
