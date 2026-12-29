using System;
using System.Runtime.CompilerServices;

internal sealed class Payload
{
    internal readonly int Id;
    internal Payload(int x) => Id = x;
}

internal struct Cell
{
    internal Payload Item;
    internal int Tag;
}

internal struct Pair<T>
{
    internal T Data;
    internal Payload Item;
}

internal struct Witness
{
    internal WeakReference<Payload> Watch;
}

public static class NullableCalls
{
    private static Cell Make(int x)
    {
        Cell c;
        c.Item = new Payload(x);
        c.Tag = x;
        return c;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static Cell? Lift(Cell cell) => new Cell?(cell);

    public static int Direct(int x)
    {
        Cell? value = new Cell?(Make(x));
        return value.HasValue ? value.Value.Item.Id ^ 11 : -1;
    }

    public static int Create(int x)
    {
        return Lift(Make(x)).GetValueOrDefault().Item.Id ^ 13;
    }

    public static int Empty(int x)
    {
        Cell? missing = default;
        return !missing.HasValue && missing.GetValueOrDefault().Item == null
            ? missing.GetValueOrDefault(Make(x)).Item.Id ^ 17 : -2;
    }

    public static int Fallback(int x)
    {
        Cell? filled = Make(x);
        return filled.GetValueOrDefault(Make(~x)).Tag ^ 19;
    }

    public static int Missing(int x)
    {
        Cell? missing = default;
        try { return missing.Value.Tag; }
        catch (InvalidOperationException) { return x ^ 23; }
    }

    public static int Closed(int x)
    {
        Pair<int> pair;
        pair.Data = x;
        pair.Item = new Payload(x);
        Pair<int>? filled = pair;
        return filled.HasValue ? filled.Value.Item.Id ^ 29 : -3;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static T Get<T>(T? value) where T : struct => value.Value;

    public static int Generic(int x) => Get(Lift(Make(x))).Tag ^ 31;

    public static int Message(int x)
    {
        try { return Get<Cell>(null).Tag; }
        catch (InvalidOperationException error)
        {
            int hash = 0;
            foreach (char ch in error.Message) hash = unchecked(hash * 31 + ch);
            return x ^ hash;
        }
    }

    public static int Zero(int x)
    {
        Cell? full = new Cell?(default(Cell));
        return full.HasValue && full.Value.Item == null && (object)full != null ? x ^ 37 : -4;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static T? Wrap<T>(T item) where T : struct => new T?(item);

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static T Or<T>(T? item, T fallback) where T : struct => item.GetValueOrDefault(fallback);

    public static int Separate(int x)
    {
        Pair<int> pair;
        pair.Data = ~x;
        pair.Item = new Payload(x);
        var left = Wrap(Make(x));
        var right = Wrap(pair);
        if (Get(right).Data != ~x || Get(left).Item.Id != x) return -5;
        if (Or(right, default).Item != pair.Item || Or(left, default).Tag != x) return -6;
        return x ^ 41;
    }

    private static void Collect()
    {
        GC.Collect();
        GC.WaitForPendingFinalizers();
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static Cell? Seed(ref Witness witness, int x)
    {
        Cell value = Make(x);
        witness.Watch = new WeakReference<Payload>(value.Item);
        return new Cell?(value);
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static bool Inspect(Cell value, ref Witness witness, int x) =>
        witness.Watch.TryGetTarget(out var item) && item == value.Item && item.Id == x && value.Tag == x;

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static bool Released(ref Witness witness)
    {
        Collect();
        return !witness.Watch.TryGetTarget(out var item) && item == null;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static bool Hold(ref Witness witness, int x)
    {
        Cell? lifted = Seed(ref witness, x);
        Collect();
        if (!lifted.HasValue || !Inspect(lifted.Value, ref witness, x)) return false;
        Cell copy = lifted.GetValueOrDefault();
        lifted = default;
        Collect();
        return !lifted.HasValue && Inspect(copy, ref witness, x);
    }

    public static int Roots(int x)
    {
        Witness witness = default;
        if (!Hold(ref witness, x)) return -7;
        return Released(ref witness) ? x ^ 43 : -8;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static void Raise(ref Witness witness, int x)
    {
        Cell? lifted = Seed(ref witness, x);
        Cell? empty = default;
        try { Get(empty); }
        finally
        {
            Collect();
            if (!Inspect(lifted.Value, ref witness, x)) throw new ArgumentException();
        }
    }

    public static int Unwind(int x)
    {
        Witness witness = default;
        try { Raise(ref witness, x); }
        catch (InvalidOperationException) { return Released(ref witness) ? x ^ 47 : -9; }
        return -10;
    }

    public static int Mixed(int x)
    {
        Cell? cell = x < 0 ? null : Make(x);
        return cell.GetValueOrDefault(Make(~x)).Tag;
    }
}
