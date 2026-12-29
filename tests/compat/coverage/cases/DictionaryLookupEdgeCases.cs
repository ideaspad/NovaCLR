using System;
using System.Collections.Generic;

public static class DictionaryLookupEdgeCases
{
    public static int Missing(int x)
    {
        var map = new Dictionary<int, int>(3);
        map.Add(x ^ 1, x);
        try
        {
            return map[x];
        }
        catch (KeyNotFoundException error)
        {
            return error.Message.Length ^ error.HResult ^ map[x ^ 1];
        }
    }

    public static int Null(int x)
    {
        var value = x ^ 29;
        Dictionary<int, int> map = null;
        try
        {
            return map.TryGetValue(x, out value) ? 1 : 2;
        }
        catch (NullReferenceException)
        {
            return value;
        }
    }

    public static int Trim(int x)
    {
        var map = new Dictionary<int, int>(3);
        map.Add(0, x);
        map.Add(3, x + 1);
        map.Add(6, x + 2);
        map.Remove(3);
        map.EnsureCapacity(31);
        int code = map.TryGetValue(3, out int old) ? 1 : old;
        map.Add(37, x + 3);
        map.Add(68, x + 4);
        map.Remove(37);
        map.TrimExcess();
        code += map[0] ^ map[6] ^ map[68];
        var copy = new Dictionary<int, int>(map);
        map.Clear();
        return code + (map.ContainsKey(0) ? 1 : 0) + (copy.TryGetValue(68, out int value) ? value : 2);
    }

    public static int Values(int x)
    {
        var map = new Dictionary<int, int>(3, EqualityComparer<int>.Default);
        var keys = map.Keys;
        map.Add(0, int.MinValue);
        map.Add(3, x);
        map.Add(6, int.MaxValue);
        bool before = keys.Contains(0);
        map.Clear();
        bool after = keys.Contains(3);
        map.Add(9, x + 7);
        map[9] = x ^ 31;
        return (before && !after && keys.Contains(9) ? 8 : 0) + map[9];
    }

    public static int Probe(int x)
    {
        var map = new Dictionary<int, int>(17);
        for (int i = 0; i < 16; ++i)
            map.Add(i * 17, i ^ x);
        int result = 0;
        for (int i = 0; i < 16; i += 3)
        {
            result += map[i * 17];
            map.Remove(i * 17);
        }
        for (int i = 0; i < 18; ++i)
            result += map.TryGetValue(i * 17, out int value) ? value : value + 41;
        return result;
    }
}
