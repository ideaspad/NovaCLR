using System;
using System.Threading;

public static class Gate
{
    static readonly object main = new object();
    static readonly object other = new object();
    static readonly object abandoned = new object();

    static object Select(int key)
    {
        if (key == 0) return main;
        if (key == 1) return other;
        return abandoned;
    }

    public static int Acquire(int key)
    {
        object item = Select(key);
        Monitor.Enter(item);
        return Monitor.IsEntered(item) ? 1 : 0;
    }

    public static int Held(int key)
    {
        GC.Collect();
        return Monitor.IsEntered(Select(key)) ? 1 : 0;
    }

    public static int Leave(int key)
    {
        try
        {
            Monitor.Exit(Select(key));
            return 1;
        }
        catch (SynchronizationLockException)
        {
            return 0;
        }
    }

    public static int Attempts(int key)
    {
        object item = Select(key);
        int result = 0;
        if (Monitor.TryEnter(item))
        {
            ++result;
            Monitor.Exit(item);
        }
        if (Monitor.TryEnter(item, 0))
        {
            result += 2;
            Monitor.Exit(item);
        }
        bool taken = false;
        Monitor.TryEnter(item, ref taken);
        if (taken)
        {
            result += 4;
            Monitor.Exit(item);
        }
        taken = false;
        Monitor.TryEnter(item, TimeSpan.Zero, ref taken);
        if (taken)
        {
            result += 8;
            Monitor.Exit(item);
        }
        return result;
    }

    public static int Signals(int key)
    {
        object item = Select(key);
        int result = 0;
        try
        {
            Monitor.Pulse(item);
            ++result;
        }
        catch (SynchronizationLockException) { }
        try
        {
            Monitor.PulseAll(item);
            result += 2;
        }
        catch (SynchronizationLockException) { }
        try
        {
            if (!Monitor.Wait(item, 0)) result += 4;
        }
        catch (SynchronizationLockException) { }
        return result;
    }

    public static int EnterThenThrow(int key)
    {
        Monitor.Enter(Select(key));
        throw new InvalidOperationException();
    }

    static int calls;

    static object Create()
    {
        ++calls;
        GC.Collect();
        return Monitor.IsEntered(main) ? main : other;
    }

    static object Fail()
    {
        ++calls;
        if (Monitor.IsEntered(main)) throw new InvalidOperationException();
        return other;
    }

    public static int Calls(int key) => calls;

    public static int Initialize(int mode)
    {
        object gate = main;
        object value = null;
        bool before = Monitor.IsEntered(main);
        try
        {
            object result = mode == 0
                ? LazyInitializer.EnsureInitialized(ref value, ref gate, new Func<object>(Create))
                : LazyInitializer.EnsureInitialized(ref value, ref gate, new Func<object>(Fail));
            if (mode != 0 || !ReferenceEquals(result, main)) return -1;
        }
        catch (InvalidOperationException)
        {
            if (mode != 1 || value != null) return -2;
        }
        return Monitor.IsEntered(main) == before ? 1 : -3;
    }

    public static int Timed(int key)
    {
        object item = Select(key);
        if (!Monitor.TryEnter(item, 10)) return 0;
        Monitor.Exit(item);
        return 1;
    }
}

public static class LocalGate
{
    // No static field can force the lifetime of these execution plans.
    public static int ThreadObject(int step)
    {
        Thread current = Thread.CurrentThread;
        if (step == 1) Monitor.Enter(current);
        if (step == 2) Monitor.Exit(current);
        return Monitor.IsEntered(current) ? 1 : 0;
    }

    public static int Literal(int step)
    {
        string text = "monitor-example";
        if (step == 1) Monitor.Enter(text);
        if (step == 2) Monitor.Exit(text);
        return Monitor.IsEntered(text) ? 1 : 0;
    }
}
