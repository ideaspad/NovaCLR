using System;

namespace Kernel.Delegates;

public delegate int Unary(int value);

public sealed class Counter
{
    private int count;
    public Counter(int value) => count = value;
    public int Step(int amount) => count += amount;
}

public interface IMap { int Read(int value); }

public class Parent : IMap
{
    public virtual int Read(int value) => value - 13;
}

public sealed class Child : Parent, IMap
{
    public override int Read(int value) => value + 23;
    int IMap.Read(int value) => value * 3;
}

public sealed class Ordinary
{
    private readonly int seed;
    public Ordinary(int value) => seed = value;
    public int Invoke(int value) => seed + value + 71;
}

public static class Entry
{
    private static Unary saved;
    private static int Twice(int value) => value * 2;
    // The method group must select the one-argument overload.
    private static int Twice(int x, int y) => x + y;
    private static int Throw(int value) => value < 0 ? throw null : value;

    private static int Via(Unary callback, int value)
    {
        GC.Collect();
        return callback(value);
    }

    private static Unary Capture(int value)
    {
        var counter = new Counter(value);
        return amount => counter.Step(amount);
    }

    public static int Direct(int x) => new Unary(Twice)(x);
    public static int StaticGroup(int x) => Via(Twice, x);

    public static int Instance(int x)
    {
        Func<int, int> next = new Counter(x).Step;
        GC.Collect();
        return 3 * next(17) + 7 * next(-9);
    }

    public static int Virtual(int x)
    {
        Parent receiver = x < 0 ? new Parent() : new Child();
        Unary fn = receiver.Read;
        return Via(fn, x);
    }

    public static int Interface(int x)
    {
        IMap receiver = x < 0 ? new Parent() : new Child();
        Func<int, int> fn = receiver.Read;
        GC.Collect();
        return fn(x);
    }

    public static int Closure(int x)
    {
        Unary first = Capture(x);
        Unary second = Capture(x + 1);
        return Via(first, 4) + 10 * Via(second, 5) + 100 * Via(first, 2);
    }

    public static int Saved(int x)
    {
        saved ??= Capture(x);
        GC.Collect();
        return saved(x);
    }

    public static int Release(int x)
    {
        saved = null;
        GC.Collect();
        return x;
    }

    public static int Bubble(int x)
    {
        try { return Via(new Unary(Throw), x); }
        catch (NullReferenceException) { return x + 31; }
    }

    public static int NullReceiver(int x)
    {
        Parent receiver = x == 0 ? new Parent() : null;
        try { return Via(receiver.Read, x); }
        catch (NullReferenceException) { return x + 41; }
    }

    public static int NullInvoke(int x)
    {
        Unary callback = x == 0 ? new Unary(Twice) : null;
        try { return callback(++x); }
        catch (NullReferenceException) { return x + 51; }
    }

    public static int Pressure(int x)
    {
        int total = 0;
        for (int i = 0; i < 96; ++i)
        {
            Unary next = new Counter(x + i).Step;
            total += next(3);
        }
        return total;
    }

    public static int Lookalike(int x) => new Ordinary(x).Invoke(x);

    // The last handler supplies the return value.
    public static int Multi(int x)
    {
        Unary both = new Unary(Twice);
        both += new Counter(30).Step;
        return both(x);
    }
}
