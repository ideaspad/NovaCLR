using System;
using System.Collections.Generic;

public static class Entry
{
    private sealed class Holder
    {
        public List<int> Items;
        public uint Value;
        public bool Accept(int v)
        {
            GC.Collect();
            return v == (int)Value && Items[0] == v;
        }
    }

    private static Holder escaped;
    private static List<int> shared;
    private static bool Positive(int v) => v > 0;

    public static int Instance(int x)
    {
        var holder = new Holder { Items = new List<int> { x }, Value = (uint)x };
        var alias = holder;
        var previous = alias.Items;
        var listener = new Predicate<int>(holder.Accept);
        holder.Items = new List<int> { x, x + 1 };
        if (previous.FindIndex(listener) != 0) return -1;
        int result = alias.Items.FindIndex(listener);
        holder.Items = null;
        try { return alias.Items.FindIndex(listener); }
        catch (NullReferenceException) { return previous[0] + result; }
    }

    public static int Escape(int x)
    {
        var other = new List<int> { x };
        if (escaped == null) escaped = new Holder { Items = new List<int> { 27 } };
        else other.Add(42);
        GC.Collect();
        return escaped.Items[0] + other.Count;
    }

    public static int StaticField(int x)
    {
        shared = new List<int> { x };
        return shared.FindIndex(new Predicate<int>(Positive));
    }

    public static int FieldAddress(int x)
    {
        var holder = new Holder { Items = new List<int> { 1 } };
        ref var slot = ref holder.Items;
        slot = new List<int> { x };
        return holder.Items.FindIndex(new Predicate<int>(Positive));
    }

    public static int Filter(int x)
    {
        var holder = new Holder { Items = new List<int> { 2, 3, 4, x } };
        try { return holder.Items.RemoveAll(new Predicate<int>(Fail)); }
        catch (InvalidOperationException) when (holder.Items[0] == 3 && holder.Items.Count == 4)
        {
            return x;
        }
    }

    private static bool Fail(int value)
    {
        if (value == 4) throw new InvalidOperationException();
        return value == 2;
    }

    public static void Main()
    {
        if (Environment.Version.ToString() != "10.0.14" || IntPtr.Size != 8) throw new Exception();
        Console.Error.WriteLine(typeof(object).Assembly.Location);
        int[] input = [0, 1, -1, int.MinValue, int.MaxValue];
        foreach (var run in new Converter<int, int>[] { Instance, Escape, StaticField, FieldAddress, Filter })
            Console.WriteLine($"Entry\t{run.Method.Name}\t" + string.Join("\t", Array.ConvertAll(input, run)));
    }
}
