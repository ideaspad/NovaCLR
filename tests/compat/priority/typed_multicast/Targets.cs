using System;

namespace Projects;

#if MISMATCH
public delegate TResult Route<T, TResult>(TResult value);
#elif ORDINARY
public sealed class Route<T, TResult> { }
#else
public delegate TResult Route<T, TResult>(T value);
#endif
public delegate TResult Opaque<T, TResult>(T value);
public delegate TResult Hidden<T, TResult>(T value);

public sealed class Mailbox<T>
{
    private T state;
    public Mailbox(T seed) => state = seed;
    public T Read<U>(T value) => state;
    public T Write<U>(T value)
    {
        state = value;
        GC.Collect();
        return state;
    }

    public int Divide<U>(int value) => 127 / value;
    public int Apply<U>(int value)
    {
#if WEST
        return value ^ 79;
#else
        return value ^ 13;
#endif
    }
}
