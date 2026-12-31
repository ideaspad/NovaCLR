using System;

namespace Pending;

public sealed class Cell
{
    public int Value;
}

internal static class Events
{
    public static int Starts;
    public static int Writes;
    public static int Failures;
}

internal interface ICount
{
    int Consume(Cell cell);
}

internal struct Stamp<T> : ICount
{
    public int Seed;
    public Stamp(int seed) { Seed = seed; }

    static Stamp()
    {
        Events.Starts++;
        GC.Collect();
    }

    public int Consume(Cell cell)
    {
        Events.Writes++;
        return cell.Value + 100 * Events.Starts + 1000 * Events.Writes;
    }
}

internal interface ICounter
{
    static ICounter()
    {
        Events.Starts++;
        GC.Collect();
    }

    int Consume(Cell c)
    {
        Events.Writes++;
        return c.Value + 100 * Events.Starts + 1000 * Events.Writes;
    }
}

internal sealed class Inherited : ICounter {}
internal sealed class Explicit : ICounter
{
    public int Consume(Cell c) => c.Value + 100 * Events.Starts;
}

internal struct Broken
{
    public int Seed;
    public Broken(int seed) { Seed = seed; }

    static Broken()
    {
        Events.Failures++;
        GC.Collect();
        int[] data = new int[0];
        Events.Writes += data[0];
    }

    internal int Call(Cell c) => ++Events.Writes + c.Value;
}

internal static class Anchor
{
    public static IAlias Slot;
}

internal interface IAlias
{
    static IAlias()
    {
        Anchor.Slot = new Changed();
        GC.Collect();
    }

    int Tag();
    int Echo(Cell c) => Tag() + c.Value;
}

internal sealed class Kept : IAlias
{
    public int Tag() => 100;
}

internal sealed class Changed : IAlias
{
    public int Tag() => 900;
    public int Echo(Cell c) => -1;
}

internal interface IBad
{
    static IBad()
    {
        Events.Failures++;
        GC.Collect();
        int[] empty = new int[0];
        Events.Writes += empty[0];
    }

    int Execute(Cell c) => -1;
}

internal sealed class Failed : IBad {}

public static class Entry
{
    private static Cell Make(int x)
    {
        Events.Writes++;
        return new Cell { Value = x };
    }

    public static int Direct(int x) => default(Stamp<int>).Consume(Make(x));

    private static int Via<T>(ref T data, Cell c) where T : ICount => data.Consume(c);

    public static int Constrained(int x)
    {
        Stamp<long> local = default;
        return Via(ref local, Make(x));
    }

    public static int Boxed(int x)
    {
        ICount view = default(Stamp<string>);
        return view.Consume(Make(x));
    }

    public static int DefaultBody(int x)
    {
        ICounter view = new Inherited();
        return view.Consume(Make(x));
    }

    public static int Override(int x)
    {
        ICounter view = new Explicit();
        return view.Consume(Make(x));
    }

    public static int Failure(int x)
    {
        try
        {
            return default(Broken).Call(Make(x));
        }
        catch (TypeInitializationException)
        {
            return 100 * Events.Failures + 1000 * Events.Writes + x;
        }
    }

    private static int Through<T>(ref T data, Cell c) where T : IAlias => data.Echo(c);

    public static int Alias(int x)
    {
        Anchor.Slot = new Kept();
        return Through(ref Anchor.Slot, Make(x)) + Anchor.Slot.Tag();
    }

    public static int VirtualFailure(int x)
    {
        IBad first = new Failed();
        try
        {
            return first.Execute(Make(x));
        }
        catch (TypeInitializationException)
        {
            ICounter fallback = new Explicit();
            return 1000 * Events.Failures + fallback.Consume(Make(x));
        }
    }
}
