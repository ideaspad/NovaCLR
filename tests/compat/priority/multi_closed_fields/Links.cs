namespace Grid;

public sealed class Link<T>
#if CONSTRAINED
    where T : class, new()
#else
    where T : class
#endif
{
    public T First;
#if PRIVATE
    private T Second;
#else
    public T Second;
#endif
    public int Stamp;

    public Link(T first) => First = first;
    public T Current() => First;
    public void Put(T item) => Second = item;
    public T Peek() => Second;
    public T Exchange(int stamp, T replacement)
    {
        T old = First;
        First = replacement;
        Stamp = stamp;
        return old;
    }
}
