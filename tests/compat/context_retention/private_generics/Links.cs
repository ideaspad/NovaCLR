namespace Grid;

#if UNCONSTRAINED
public sealed class Link<T>
#else
public sealed class Link<T> where T : class
#endif
{
    public T Value;
    public Link(T value) => Value = value;
    public T Get() => Value;
    public T Swap(T other)
    {
        T prior = Value;
        Value = other;
        return prior;
    }
}

#if UNCONSTRAINED
public sealed class NewLink<T>
#else
public sealed class NewLink<T> where T : class, new()
#endif
{
    public T Value;
    public NewLink(T value) => Value = value;
    public T Get() => Value;
    public T Swap(T other)
    {
        T prior = Value;
        Value = other;
        return prior;
    }
}
