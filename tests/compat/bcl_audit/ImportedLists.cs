using System;
using System.Collections.Generic;

namespace Other;

public static class Operations
{
    public static List<int> Echo(List<int> values) => values;

    public static List<int> Append(List<int> values, int value)
    {
        values.Add(value);
        GC.Collect();
        return values;
    }

    public static List<int> Make(int value)
    {
        var result = new List<int> { value, 19 };
        GC.Collect();
        return result;
    }

    public static int Observe(List<int> values) => values.Count + values[0];

    public static void Fail(List<int> values, int value)
    {
        values.Add(value);
        GC.Collect();
        throw new InvalidOperationException();
    }

    public static List<T> Append<T>(List<T> values, T value)
    {
        values.Add(value);
        GC.Collect();
        return values;
    }

    public static T Last<T>(List<T> values) where T : struct => values[values.Count - 1];

    public static void Fail<T>(List<T> values, T value)
    {
        values.Add(value);
        GC.Collect();
        throw new InvalidOperationException();
    }
}

public static class Bucket<T> where T : struct
{
    public static List<T> Append(List<T> values, T value)
    {
        values.Add(value);
        GC.Collect();
        return values;
    }

    public static T Last(List<T> values) => values[values.Count - 1];

    public static List<T> Pair<U>(List<T> first, List<U> second, U value) where U : struct
    {
        second.Add(value);
        GC.Collect();
        if (first.Count == 0) throw new InvalidOperationException();
        return first;
    }
}

public sealed class Relay<T>
{
    public static List<T> Keep(List<T> values) => values;
}

public sealed class Pocket<T> where T : struct
{
    private List<T> held;

    public List<T> Set(List<T> values)
    {
        held = values;
        GC.Collect();
        return held;
    }

    public List<T> Read() => held;

    public List<T> Push(T value)
    {
        held.Add(value);
        GC.Collect();
        return Read();
    }

    public List<T> Replace(List<T> next, T value)
    {
        Set(next);
        return Push(value);
    }

    public void Fail(T value)
    {
        held.Add(value);
        GC.Collect();
        throw new InvalidOperationException();
    }
}

public sealed class Concrete
{
    private List<int> held;

    public List<int> Set(List<int> values)
    {
        held = values;
        GC.Collect();
        return held;
    }

    public List<int> Read() => held;
}

public sealed class Walker
{
    private List<int> items;
    public void Store(List<int> values) => items = values;
    public List<int> Read() => items;

    public int Sum()
    {
        int result = 0;
        foreach (int value in Read())
        {
            GC.Collect();
            result += value;
        }
        return result;
    }

    public int Copy()
    {
        var first = items.GetEnumerator();
        if (!first.MoveNext()) return -1;
        var second = first;
        GC.Collect();
        if (!first.MoveNext()) return -2;
        int snapshot = second.Current;
        if (!second.MoveNext()) return -3;
        int next = second.Current;
        first.Dispose();
        second.Dispose();
        return snapshot + next * 3 + first.Current;
    }

    public void Mutate(int value)
    {
        foreach (var item in items)
        {
            items.Add(item + value);
            GC.Collect();
        }
    }
}

public sealed class GenericWalker<T> where T : struct
{
    private List<T> items;
    public void Store(List<T> values) => items = values;
    public List<T> Read() => items;

    public T LastOr(T fallback)
    {
        foreach (var value in Read())
        {
            GC.Collect();
            fallback = value;
        }
        return fallback;
    }
}
