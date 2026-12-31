using System;

namespace Initializers;

public static class Log
{
    public static int Count;
    public static int Order;
}

public interface IRun
{
    int Run(int x);
}

public struct Stamp<T> : IRun
{
    public int Value;
    private static int writes;

    static Stamp()
    {
        Log.Count++;
        GC.Collect();
    }

    public int Run(int x) => 100 * Log.Count + Value + x;
    public static int Add(int x) => writes += x;
}

public struct Relaxed<T>
{
    private static readonly int Saved = ++Log.Count;
    public int Value;
    public int Run(int x) => x + Value + 100 * Log.Count;
    public int Read(int x) => x + 100 * Saved;
}

public interface IDefault<T>
{
    static IDefault()
    {
        Log.Count++;
        GC.Collect();
    }

    int Run(int x) => x + 100 * Log.Count;
}

public class Parent<T>
{
    static Parent()
    {
        Log.Order = 10 * Log.Order + 2;
        GC.Collect();
    }

    public Parent() => Log.Order = 10 * Log.Order + 3;
    public virtual int Run(int x) => x + Log.Order;
}
