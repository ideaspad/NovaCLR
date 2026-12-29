using System;
using System.Collections.Generic;

public static class PairCollectionCases
{
    public static int Projection(int x)
    {
        var map = new Dictionary<int, int> { { 1, 12 }, { 4, 8 } };
        ICollection<KeyValuePair<int, int>> entries = map;
        int before = entries.Count;
        map.Remove(4);
        int after = entries.Count;
        return (entries.IsReadOnly ? 1 : 0) + before * 10 + after * 100 + x % 7;
    }

    public static int Insert(int x)
    {
        var map = new Dictionary<int, int>();
        ICollection<KeyValuePair<int, int>> entries = map;
        entries.Add(new KeyValuePair<int, int>(x, ~x));
        try
        {
            entries.Add(new KeyValuePair<int, int>(x, x));
            return -1;
        }
        catch (ArgumentException)
        {
            entries.Add(new KeyValuePair<int, int>(~x, x));
            return unchecked(entries.Count * 31 + map[x] - map[~x]);
        }
    }

    public static int Match(int x)
    {
        var map = new Dictionary<int, int> { { x, ~x } };
        ICollection<KeyValuePair<int, int>> entries = map;
        int score = entries.Contains(new KeyValuePair<int, int>(x, ~x)) ? 1 : 0;
        score += entries.Contains(new KeyValuePair<int, int>(x, x)) ? 2 : 0;
        score += entries.Contains(new KeyValuePair<int, int>(~x, ~x)) ? 4 : 0;
        map[x] = x;
        return score + (entries.Contains(new KeyValuePair<int, int>(x, x)) ? 8 : 0);
    }

    public static int Erase(int x)
    {
        var map = new Dictionary<int, int> { { x, ~x }, { ~x, x } };
        ICollection<KeyValuePair<int, int>> entries = map;
        int score = entries.Remove(new KeyValuePair<int, int>(x, x)) ? 1 : 0;
        score += entries.Remove(new KeyValuePair<int, int>(x, ~x)) ? 2 : 0;
        score += entries.Remove(new KeyValuePair<int, int>(x, ~x)) ? 4 : 0;
        return score + entries.Count * 10 + (map.ContainsKey(~x) ? 100 : 0);
    }

    public static int Recover(int x)
    {
        ICollection<KeyValuePair<int, int>> entries = null;
        try
        {
            return entries.Count;
        }
        catch (NullReferenceException)
        {
            entries = new Dictionary<int, int>();
            entries.Add(new KeyValuePair<int, int>(x, 0));
            return entries.Count + (entries.IsReadOnly ? 1 : 2);
        }
    }
}
