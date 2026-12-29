using System;

namespace Projects;

// Both images define the same TypeDef and MethodDef rows.
public delegate TResult Route<T, TResult>(T item);
public delegate TResult Join<T, U, TResult>(T first, U second);
public delegate TResult Hidden<T, TResult>(T item);

public sealed class Mailbox<T>
{
    private T state;
    public Mailbox(T value) => state = value;
#if PRIVATE
    private T Read<U>(T value) => state;
#elif SUBSTITUTED
    public U Read<U>(U value) => value;
#elif CONSTRAINED
    public T Read<U>(T value) where U : class => state;
#else
    public T Read<U>(T value) => state;
#endif

    public U Echo<U>(U value) => value;
    public T Return<U>(U ignored) where U : class => state;

    public T ThroughGC<U>(T value)
    {
        GC.Collect();
        return state;
    }

    public T Update<U>(T value)
    {
        state = value;
        GC.Collect();
        return state;
    }

    public T Forward<U>(T value) => ThroughGC<U>(value);
    public T First<A, B>(T value) => state;
    public T Both<A, B>(A left, B right) => state;

    public int Divide<U>(int number) => 127 / number;

    public int Adjust<U>(int input)
    {
#if WEST
        return input ^ 79;
#else
        return input ^ 13;
#endif
    }
}

public class Open<T>
{
    private readonly T seed;
    public Open(T value) => seed = value;
    public T Read<U>(T value) => seed;
#if NONVIRTUAL
    public T Virtual<U>(T value) => value;
#else
    public virtual T Virtual<U>(T value) => value;
#endif
}

public class PlainOwner<T>
{
    private readonly T seed;
    public PlainOwner(T value) => seed = value;
    public T Project<U>(T value) => seed;
}
