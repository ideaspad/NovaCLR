using System;
using System.Collections.Generic;
using System.Runtime.CompilerServices;

namespace Nova.Tests;

public static class KernelCases
{
    public static int Clamp(int x) => x < 0 ? 0 : x > 10 ? 10 : x;

    public static int Wrap(int x) => unchecked(x + 1);

    private struct Cell<T>
    {
        public T Value;
    }

    private sealed class Node
    {
        public int Id;
    }

    private static class State<T>
    {
        internal static int Count;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static int Bump<T>() => ++State<T>.Count;

    // Call twice in a fresh context, without reloading between calls.
    public static int Statics(int _) => 100 * Bump<int>() + 10 * Bump<uint>() + Bump<int>();

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static int ReadAfterCollection(ref Node slot)
    {
        GC.Collect();
        return slot.Id;
    }

    public static int Interior(int x)
    {
        var storage = new Cell<Node>[2];
        storage[1].Value = new Node { Id = x };
        return ReadAfterCollection(ref storage[1].Value);
    }

    public static int Fill(int x)
    {
        var node = new Node { Id = x };
        var cells = new Cell<Node>[4];
        Array.Fill(cells, new Cell<Node> { Value = node }, 1, 2);
        cells[1].Value.Id++;
        return cells[0].Value is null && cells[3].Value is null
            && ReferenceEquals(cells[1].Value, cells[2].Value) ? cells[2].Value.Id : -1;
    }

    public static int Dispatch(int x)
    {
        ICollection<Cell<int>> values = new List<Cell<int>>();
        values.Add(new Cell<int> { Value = x });
        int sum = values.Count;
        foreach (var item in values) sum += item.Value;
        return sum;
    }

    private static int writes;

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static int Touch(int x)
    {
        ++writes;
        return checked(x + 1);
    }

    public static int Unwind(int x)
    {
        writes = 0;
        int result;
        try { result = Touch(x); }
        catch (OverflowException) when (writes == 1) { result = 40; }
        finally { writes += 10; }
        return result + writes;
    }
}
