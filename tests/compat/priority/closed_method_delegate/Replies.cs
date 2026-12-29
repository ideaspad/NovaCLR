namespace Values;

public sealed class Replies<T>
{
    private readonly T state;
    public Replies(T seed) => state = seed;
    public T Read(T ignored) => state;
    public T Echo(T input) => input;
    public T Peek() => state;
}

public class Parent<T>
{
    public T Echo(T input) => input;
}
