namespace Shared;

public sealed class Cell<T>
{
#if HIDDEN
    private T Value;
#else
    public T Value;
#endif
    public int Stamp;

    public Cell(T value) => Value = value;
    public T Read() => Value;
    public void Write(T value) => Value = value;
    public T Choose(int index, T other) => index == 0 ? Value : other;
    public T Assign(T first, T second)
    {
        Value = second;
        return first;
    }
}

public sealed class Frame<T>
{
    public T Current;

    public Frame(T value) => Current = value;
    public T Exchange(T value)
    {
        T previous = Current;
        Current = value;
        return previous;
    }
}
