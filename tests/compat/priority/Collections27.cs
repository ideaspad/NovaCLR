#nullable disable
using System;
using System.Collections.Generic;

public static class Collections27Cases
{
    private static int Fold(SortedList<int, int> map)
    {
        int h = map.Capacity;
        for (int i = 0; i < map.Count; ++i)
            h = unchecked(h * 31 + map.GetKeyAtIndex(i) * 17 + map.GetValueAtIndex(i));
        return h;
    }

    public static int SortedInsertion(int x)
    {
        var map = new SortedList<int, int>();
        map.Add(7, 5);
        map.Add(-9, x);
        map.Add(x, 3);
        map[4] = -3;
        map[7] = x;
        GC.Collect();
        int h = unchecked(Fold(map) + map[x]);
        map.SetValueAtIndex(1, 17);
        return unchecked(h * 11 + Fold(map));
    }

    public static int SortedLookup(int x)
    {
        var map = new SortedList<int, int>(2);
        map.Add(x, 19);
        map.Add(8, 19);
        map.Add(-4, x);
        int h = map.IndexOfKey(x) * 13 + map.IndexOfValue(19);
        h += map.IndexOfKey(42) * 37 + map.IndexOfValue(42);
        if (map.ContainsKey(x)) h += 1;
        if (map.ContainsValue(x)) h += 2;
        bool yes = map.TryGetValue(-4, out int found);
        bool no = map.TryGetValue(12, out int absent);
        return unchecked(h * 31 + found + absent + (yes ? 5 : 0) + (no ? 7 : 0));
    }

    public static int SortedGrowth(int x)
    {
        var map = new SortedList<int, int>(1);
        int h = 0;
        for (int i = 0; i < 12; ++i)
        {
            map.Add(unchecked(x + i), 17 - i);
            h = unchecked(h * 31 + map.Capacity);
        }
        if (map.Remove(x)) h += 7;
        if (map.Remove(x)) h += 13;
        map.RemoveAt(2);
        map.Capacity = 24;
        h = unchecked(h * 13 + Fold(map));
        map.TrimExcess();
        h = unchecked(h * 13 + Fold(map));
        map.Clear();
        return unchecked(h + map.Count + map.Capacity);
    }

    public static int SortedComparer(int x)
    {
        var a = new SortedList<int, int>(Comparer<int>.Default);
        var b = new SortedList<int, int>(7, Comparer<int>.Default);
        a.Add(7, x);
        b.Add(-7, x);
        if (a.Comparer == null || b.Comparer == null) return 0;
        return unchecked(Fold(a) + Fold(b));
    }

    public static int SortedErrors(int x)
    {
        var map = new SortedList<int, int>();
        map.Add(x, 7);
        int h = 0;
        try { map.Add(x, 10); }
        catch (ArgumentException) { h += 1; }
        try { h += map[9]; }
        catch (KeyNotFoundException) { h += 2; }
        try { map.Capacity = 0; }
        catch (ArgumentOutOfRangeException) { h += 4; }
        try { map.RemoveAt(1); }
        catch (ArgumentOutOfRangeException) { h += 8; }
        try { map.SetValueAtIndex(-1, 0); }
        catch (ArgumentOutOfRangeException) { h += 16; }
        return unchecked(h + Fold(map));
    }
}
