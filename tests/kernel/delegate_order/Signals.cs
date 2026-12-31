using System;

namespace Signals;

public delegate int Step(int value);
public delegate int OpenStep(Counter receiver, int value);
public delegate Parent Convert(Child child);
public delegate void Edit(ref int first, ref int alias, int delta);

public class Parent { public int Number; }
public sealed class Child : Parent { }

public sealed class Counter
{
    public int Value;
    public int Add(int amount) => Value += amount;
}

public static class Pipeline
{
    public static Step First, Second, Current;
    public static OpenStep Open;
    public static Edit Earlier, Later, Updates;
    private static int trace;

    private static int Shift(this Counter counter, int value) => counter == null ? -value : counter.Add(value);
    private static Child Copy(Parent item) => new Child { Number = item.Number + 11 };

    public static int Bound(int value)
    {
        Counter counter = value == 0 ? null : new Counter { Value = value };
        Step run = counter.Shift;
        GC.Collect();
        return run(3);
    }

    public static int Variance(int value)
    {
        Convert conversion = Copy;
        return conversion(new Child { Number = value }).Number;
    }

    public static int OpenCall(int value) => Open(new Counter { Value = value }, 7);

    public static int Save(int value)
    {
        First = amount =>
        {
            trace = 10 * trace + 1;
            value += amount;
            GC.Collect();
            return value;
        };
        Second = Middle;
        return 0;
    }

    private static int Middle(int amount)
    {
        trace = 10 * trace + 2;
        GC.Collect();
        if (amount < 0) throw null;
        return 99;
    }

    public static int Invoke(int value)
    {
        First = Second = null;
        trace = 0;
        int result;
        try { result = Current(value); }
        catch (NullReferenceException) { result = -7; }
        GC.Collect();
        return 1000 * trace + result;
    }

    public static int BindEdits(int amount)
    {
        Earlier = (ref int first, ref int alias, int delta) =>
        {
            first += amount;
            alias = first * 3 + delta;
            GC.Collect();
        };
        Later = Change;
        return 0;
    }

    private static void Change(ref int first, ref int alias, int delta)
    {
        first += delta;
        GC.Collect();
        alias *= 2;
        if (delta < 0) throw null;
    }

    public static int EditCall(int value)
    {
        Earlier = Later = null;
        int slot = 7;
        try { Updates(ref slot, ref slot, value); }
        catch (NullReferenceException) { return -slot; }
        return slot;
    }

    public static int Combine(int value)
    {
        Save(10);
        Current = First + Second + First;
        return Invoke(value);
    }
}
