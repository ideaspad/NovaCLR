using System;
using System.Collections.Generic;

public static class DictionaryCursorCases
{
    public static int Snapshot(int x)
    {
        var map = new Dictionary<int, int> { { x, ~x }, { ~x, x } };
        var cursor = map.GetEnumerator();
        var empty = cursor.Current;
        if (empty.Key != 0 || empty.Value != 0 || !cursor.MoveNext()) return -101;
        var copy = cursor;
        var first = cursor.Current;
        map[x] = 31;
        map[~x] = 47;
        cursor.Dispose();
        if (!cursor.MoveNext()) return -102;
        var second = cursor.Current;
        if (first.Key != x || first.Value != ~x || second.Key != ~x || second.Value != 47) return -103;
        if (copy.Current.Key != x || copy.Current.Value != ~x || !copy.MoveNext()) return -104;
        return copy.Current.Value ^ first.Key;
    }

    public static int Gaps(int x)
    {
        var map = new Dictionary<int, int> { { 11, x }, { 22, ~x }, { 33, 17 }, { 44, 29 } };
        var cursor = map.GetEnumerator();
        map.Remove(11);
        if (!cursor.MoveNext() || cursor.Current.Key != 22) return -105;
        map.Remove(22);
        map.Remove(33);
        if (cursor.Current.Value != ~x || !cursor.MoveNext()) return -106;
        var last = cursor.Current;
        map.Clear();
        if (cursor.MoveNext() || cursor.MoveNext() || cursor.Current.Key != 0 || cursor.Current.Value != 0)
            return -107;
        return (last.Value * last.Key) ^ x;
    }

    public static int ReusedSlot(int x)
    {
        var map = new Dictionary<int, int> { { x, 13 }, { ~x, 17 } };
        var cursor = map.GetEnumerator();
        if (!cursor.MoveNext()) return -108;
        map.Remove(x);
        map.Add(x, 23);
        try
        {
            cursor.MoveNext();
            return -109;
        }
        catch (InvalidOperationException)
        {
            if (cursor.Current.Value != 13 || cursor.Current.Key != x) return -110;
            var fresh = map.GetEnumerator();
            if (!fresh.MoveNext() || fresh.Current.Key != x) return -111;
            return fresh.Current.Value ^ x;
        }
    }

    public static int Empty(int x)
    {
        var map = new Dictionary<int, int>();
        var cursor = map.GetEnumerator();
        if (cursor.MoveNext() || cursor.Current.Value != 0 || cursor.Current.Key != 0) return -112;
        map.Add(x, ~x);
        try
        {
            cursor.MoveNext();
            return -113;
        }
        catch (InvalidOperationException)
        {
            cursor.Dispose();
            return x ^ 0x51;
        }
    }

    public static int Loop(int x)
    {
        var map = new Dictionary<int, int> { { 1, x }, { 2, ~x }, { 3, 19 } };
        int sum = x;
        foreach (var pair in map)
            sum = unchecked(sum * 31 + pair.Key + pair.Value);
        return sum;
    }

    public static int DefaultValue(int x)
    {
        Dictionary<int, int>.Enumerator cursor = default;
        if (cursor.Current.Key != 0 || cursor.Current.Value != 0) return -114;
        cursor.Dispose();
        try
        {
            cursor.MoveNext();
            return -115;
        }
        catch (NullReferenceException)
        {
            return ~x;
        }
    }
}
