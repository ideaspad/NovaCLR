using System;
using System.Collections.Generic;

public static class DictionaryLookupCases
{
    public static int Empty(int x)
    {
        var map = new Dictionary<int, int>();
        int result = 73;
        if (map.TryGetValue(x, out result) || result != 0 || map.ContainsKey(x)) return -101;
        map.EnsureCapacity(7);
        result = 97;
        if (map.TryGetValue(~x, out result) || result != 0 || map.ContainsKey(~x)) return -102;
        map.Add(x, 0);
        if (!map.TryGetValue(x, out result) || result != 0) return -103;
        return map.ContainsKey(x) ? x ^ 19 : -104;
    }

    public static int Chains(int x)
    {
        var map = new Dictionary<int, int>(7) { { 3, x }, { 10, ~x }, { 17, 0 }, { 24, x ^ 53 } };
        if (!map.TryGetValue(3, out int first) || !map.TryGetValue(10, out int second)) return -105;
        if (!map.TryGetValue(17, out int zero) || zero != 0 || !map.TryGetValue(24, out int last)) return -106;
        int other = x;
        if (map.TryGetValue(31, out other) || other != 0 || map.ContainsKey(31)) return -107;
        return unchecked(first * 13 + second * 31 + last);
    }

    public static int Relink(int x)
    {
        var map = new Dictionary<int, int>(7) { { 0, 7 }, { 7, 9 }, { 14, 15 }, { 21, 22 } };
        map.Remove(7);
        map.Remove(21);
        map.Add(28, x);
        map.Add(35, ~x);
        if (map.ContainsKey(7) || map.ContainsKey(21) || !map.ContainsKey(0)) return -108;
        if (!map.TryGetValue(14, out int a) || !map.TryGetValue(35, out int b)) return -109;
        map[28] = a ^ b;
        map.Remove(0);
        if (!map.TryGetValue(28, out int c) || map.TryGetValue(0, out a) || a != 0) return -110;
        return c;
    }

    public static int OutSlots(int x)
    {
        var map = new Dictionary<int, int> { { x, ~x } };
        var data = new int[] { 31, 41, 59 };
        if (!map.TryGetValue(x, out x)) return -111;
        if (!map.TryGetValue(~x, out data[1]) || map.TryGetValue(x, out data[0])) return -112;
        if (data[0] != 0 || data[1] != x || data[2] != 59) return -113;
        return x;
    }

    public static int Resize(int x)
    {
        var map = new Dictionary<int, int> { { 0, x }, { -1, ~x }, { int.MinValue, 19 }, { int.MaxValue, 41 } };
        map.EnsureCapacity(127);
        map.Remove(0);
        map.Remove(int.MaxValue);
        map.TrimExcess();
        if (!map.TryGetValue(int.MinValue, out int a) || !map.TryGetValue(-1, out int b)) return -114;
        var copy = new Dictionary<int, int>(map);
        map.Clear();
        if (map.TryGetValue(-1, out int empty) || empty != 0 || !copy.TryGetValue(-1, out int c)) return -115;
        return a + b + c;
    }

    public static int Shared(int x)
    {
        var map = new Dictionary<int, int>(7) { { 1, x }, { 8, ~x }, { 15, 13 } };
        ICollection<KeyValuePair<int, int>> entries = map;
        var pair = new KeyValuePair<int, int>(1, x);
        if (!entries.Contains(pair) || !entries.Remove(pair) || entries.Contains(pair)) return -116;
        if (map.TryGetValue(1, out int miss) || miss != 0 || !map.Keys.Contains(8)) return -117;
        return map[8];
    }
}
