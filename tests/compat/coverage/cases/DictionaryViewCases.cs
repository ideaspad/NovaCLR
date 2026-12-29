using System;
using System.Collections.Generic;

public static class DictionaryViewCases
{
    public static int Aliases(int x)
    {
        var map = new Dictionary<int, int>();
        var keys = map.Keys;
        var values = map.Values;
        if (keys != map.Keys || values != map.Values || keys.Count != 0 || values.Count != 0) return -101;
        map.Add(11, x);
        map.Add(22, ~x);
        map.Remove(11);
        if (keys.Count != 1 || values.Count != 1) return -102;
        var key = keys.GetEnumerator();
        var value = values.GetEnumerator();
        if (!key.MoveNext() || !value.MoveNext()) return -103;
        map.Clear();
        if (keys.Count != 0 || values.Count != 0) return -104;
        return key.Current ^ value.Current;
    }

    public static int Copies(int x)
    {
        var map = new Dictionary<int, int> { { x, 17 }, { ~x, 31 } };
        var keys = map.Keys.GetEnumerator();
        var values = map.Values.GetEnumerator();
        if (keys.Current != 0 || values.Current != 0 || !keys.MoveNext() || !values.MoveNext()) return -105;
        var a = keys;
        var b = values;
        map[~x] = 53;
        keys.Dispose();
        values.Dispose();
        if (!keys.MoveNext() || !values.MoveNext() || keys.Current != ~x || values.Current != 53) return -106;
        if (a.Current != x || b.Current != 17 || !a.MoveNext() || !b.MoveNext()) return -107;
        return a.Current ^ b.Current;
    }

    public static int Holes(int x)
    {
        var map = new Dictionary<int, int> { { 11, x }, { 22, ~x }, { 33, x }, { 44, ~x } };
        var keys = map.Keys.GetEnumerator();
        var values = map.Values.GetEnumerator();
        map.Remove(11);
        map.Remove(33);
        if (!keys.MoveNext() || !values.MoveNext()) return -108;
        int sum = keys.Current * 31 + values.Current;
        map.Remove(22);
        if (!keys.MoveNext() || !values.MoveNext()) return -109;
        sum = unchecked(sum * 13 + keys.Current + values.Current);
        map.Clear();
        if (keys.MoveNext() || values.MoveNext() || keys.Current != 0 || values.Current != 0) return -110;
        return sum;
    }

    public static int Mixed(int x)
    {
        var map = new Dictionary<int, int> { { 7, x }, { 3, ~x }, { 11, 9 } };
        int sum = x;
        foreach (var key in map.Keys) sum = unchecked(sum * 37 + key);
        foreach (var value in map.Values) sum = unchecked(sum * 37 + value);
        foreach (var pair in map) sum = unchecked(sum * 37 + pair.Key - pair.Value);
        return sum;
    }

    public static int Invalidate(int x)
    {
        var map = new Dictionary<int, int> { { 13, x }, { 17, ~x } };
        var keys = map.Keys.GetEnumerator();
        var values = map.Values.GetEnumerator();
        if (!keys.MoveNext() || !values.MoveNext()) return -111;
        map.Remove(13);
        map.Add(13, ~x);
        int result;
        try
        {
            keys.MoveNext();
            return -112;
        }
        catch (InvalidOperationException error)
        {
            result = keys.Current + error.Message.Length;
        }
        try
        {
            values.MoveNext();
            return -113;
        }
        catch (InvalidOperationException error)
        {
            return result ^ values.Current ^ error.HResult;
        }
    }

    public static int Manual(int x)
    {
        var map = new Dictionary<int, int> { { x, 19 } };
        var keys = new Dictionary<int, int>.KeyCollection(map);
        var values = new Dictionary<int, int>.ValueCollection(map);
        if (keys == map.Keys || values == map.Values) return -114;
        var key = keys.GetEnumerator();
        var value = values.GetEnumerator();
        if (!key.MoveNext() || !value.MoveNext() || key.MoveNext() || value.MoveNext()) return -115;
        if (key.Current != 0 || value.Current != 0 || key.MoveNext() || value.MoveNext()) return -116;
        return (keys.Count * 31 + values.Count) ^ x;
    }
}
