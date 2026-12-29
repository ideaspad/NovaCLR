using System;
using System.Collections.Generic;

public static class SetContractCases
{
    public static int Writable(int x)
    {
        ISet<int> set = new HashSet<int> { 31 };
        ICollection<int> edit = set;
        int score = set.IsReadOnly ? -1 : 1;
        edit.Add(x);
        edit.Add(31);
        return score + (edit.IsReadOnly ? 4 : 7) + set.Count * 10;
    }

    public static int Reuse(int x)
    {
        var keys = new HashSet<int> { 0, 31, 63 };
        ISet<int> add = keys;
        IReadOnlySet<int> lookup = keys;
        keys.Remove(31);
        int empty = lookup.Contains(31) ? 8 : 0;
        bool added = add.Add(x);
        bool repeated = add.Add(x);
        ICollection<int> collection = add;
        collection.Add(x);
        collection.Add(7);
        return (lookup.Contains(x) ? 1 : 0) + (added ? 2 : 0) + (repeated ? 4 : 0)
            + empty + (collection.Contains(7) ? 16 : 0) + (lookup.Contains(0) ? 32 : 0)
            + lookup.Count * 100 + collection.Count * 1000;
    }

    public static int Recovery(int x)
    {
        ISet<int> write = null;
        try
        {
            return write.IsReadOnly ? -2 : -3;
        }
        catch (NullReferenceException)
        {
            write = new HashSet<int>();
            bool added = write.Add(x);
            return (added ? 1 : 0) + (write.IsReadOnly ? 2 : 4) + write.Count * 10;
        }
    }

    public static int OtherReceiver(int x)
    {
        var map = new Dictionary<int, int> { { x, 8 } };
        ICollection<int> keys = map.Keys;
        ICollection<int> values = new HashSet<int> { x };
        return (keys.IsReadOnly ? 1 : 0) + (values.IsReadOnly ? 2 : 0)
            + (keys.Contains(x) ? 4 : 0) + (values.Contains(x) ? 8 : 0)
            + keys.Count * 10 + values.Count * 100;
    }
}
