using System;

namespace Reentry;

internal static class State
{
    internal static int Wraps;
    internal static int Attempts;
    internal static int Starts;
    internal static int Next;
    internal static TypeInitializationException Saved;

    internal static int Capture(TypeInitializationException error, int x)
    {
        GC.Collect();
        int result = 1000 * Attempts + x;
        if (Saved == error) result += 100;
        Saved = error;
        return result;
    }

    internal static int Init()
    {
        Attempts++;
        GC.Collect();
        int[] values = new int[Next];
        return Attempts + values[0];
    }
}

internal static class Left<T>
{
    internal static readonly int Number;

    static Left()
    {
        State.Starts++;
        Number = 11;
        GC.Collect();
        Number += Right<T>.Read();
    }

    internal static int Read() => Number;
}

internal static class Right<T>
{
    internal static readonly int Number;

    static Right()
    {
        State.Starts++;
        Number = 2 + Left<T>.Read();
    }

    internal static int Read() => Number;
}

internal static class Strict<T>
{
    internal static readonly int Number;

    static Strict()
    {
        Number = State.Init();
    }

    internal static int Ping(int x) => x + 100 * State.Attempts;
}

internal static class Relaxed<T>
{
    internal static readonly int Number = State.Init();
    internal static int Ping(int x) => x + 100 * State.Attempts;
}

internal static class Outer<T>
{
    static Outer()
    {
        State.Wraps++;
        Strict<T>.Ping(0);
    }

    internal static int Ping(int x) => State.Attempts * 1000 + 10 * State.Wraps + x;
}

public static class Entry
{
    public static int Forward(int x) => 10000 * State.Starts + Left<int>.Read() * 100 + Right<int>.Read() + x;
    public static int Reverse(int x) => 10000 * State.Starts + Right<uint>.Read() * 100 + Left<uint>.Read() + x;
    public static int Ping(int x) => Relaxed<int>.Ping(x);

    private static int Run<T>(int next, int x)
    {
        State.Next = next;
        try { return Strict<T>.Ping(x); }
        catch (TypeInitializationException error) { return State.Capture(error, x); }
    }

    public static int Fail(int x) => Run<int>(0, x);
    public static int Retry(int x) => Run<int>(1, x);
    public static int Recover(int x) => Run<uint>(1, x);
    public static int Other(int x) => Run<object>(0, x);
    public static int Independent(int x) => Run<string>(1, x);


    private static int Wrap<T>(int next, int x)
    {
        State.Next = next;
        try { return Outer<T>.Ping(x); }
        catch (TypeInitializationException error)
        {
            int same = State.Saved == error.InnerException ? 1 : 0;
            return State.Capture(error, x) + 10 * State.Wraps + same;
        }
    }

    public static int Around(int x) => Wrap<int>(1, x);
    public static int Fresh(int x) => Wrap<long>(0, x);
    public static int Inside(int x) => Run<long>(1, x);
    public static int Succeed(int x) => Wrap<ulong>(1, x);

    public static int Lazy(int x)
    {
        State.Next = x;
        try { return Relaxed<int>.Number; }
        catch (TypeInitializationException error) { return State.Capture(error, x); }
    }

    public static int Separate(int x)
    {
        State.Next = x;
        return Relaxed<uint>.Number;
    }
}

