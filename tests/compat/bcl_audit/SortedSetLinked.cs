using System;
using System.Collections.Generic;

public static class Entry
{
    public static int InsertAndFind(int x)
    {
        var s = new SortedSet<int>();
        s.Add(x);
        s.Add(10);
        s.Add(-5);
        return s.Count * 100 + (s.Contains(10) ? 1 : 0) + (s.Add(x) ? 10 : 0);
    }

    public static int LiveRange(int x)
    {
        var s = new SortedSet<int>();
        for (int i = 0; i < 8; i++)
            s.Add(i * 10);
        var v = s.GetViewBetween(20, 60);
        s.Remove(30);
        v.Add(21 + (x & 3));
        int result = s.Count;
        foreach (int k in v.Reverse())
            result = unchecked(result * 31 + k);
        return result;
    }

    public static int TextOrder(int x)
    {
        var s = new SortedSet<string>();
        s.Add("delta");
        s.Add("alpha");
        s.Add("charlie");
        if (x < 0)
            s.Remove("delta");
        return s.Count * 10 + (s.Min == "alpha" ? 2 : 0) + (s.Max == "delta" ? 1 : 0);
    }

    public static int RedBlackDelete(int x)
    {
        var s = new SortedSet<int>();
        for (int i = 0; i < 47; i++)
            s.Add((i * 13 + (x & 15)) % 47);
        for (int i = 0; i < 47; i += 3)
            if (!s.Remove(i) || s.Remove(i))
                return -1;
        int result = s.Count;
        foreach (int item in s)
            result = unchecked(37 * result + item);
        s.Clear();
        return result + s.Count;
    }

    public static int SetAlgebra(int x)
    {
        var s = new SortedSet<int>();
        var t = new SortedSet<int>();
        s.Add(1);
        s.Add(7);
        t.Add(7);
        t.Add(3 + (x & 3));
        s.UnionWith(t);
        int result = s.Count;
        s.IntersectWith(t);
        result = 10 * result + s.Count;
        s.ExceptWith(t);
        return 10 * result + s.Count;
    }

    public static void Main()
    {
        int[] inputs = [0, 1, -1, int.MinValue, int.MaxValue];
        Converter<int, int>[] methods = [InsertAndFind, LiveRange, TextOrder, RedBlackDelete, SetAlgebra];
        foreach (var f in methods)
            Console.WriteLine($"Entry\t{f.Method.Name}\t" + string.Join("\t", Array.ConvertAll(inputs, f)));
    }
}
