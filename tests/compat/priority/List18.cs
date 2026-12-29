#nullable disable
using System;
using System.Collections.Generic;

public static class List18Cases
{
    private sealed class Visitor
    {
        public int Key;
        public int Calls;
        public int Sum;

        public void Record(int n)
        {
            Calls++;
            Sum = unchecked(Sum * 17 + n);
        }

        public bool Match(int n)
        {
            Record(n);
            return n == Key;
        }

        public int Map(int n)
        {
            Record(n);
            return unchecked(3 * n + Key);
        }

        public int Compare(int a, int b)
        {
            Record(unchecked(a + 11 * b));
            return a < b ? -1 : a > b ? 1 : 0;
        }

        public int FailCompare(int a, int b) => throw new FormatException();

        public bool FailAt(int n)
        {
            if (n == Key) throw new FormatException();
            Record(n);
            return false;
        }
    }

    private static int[] Data(int x)
    {
        var data = new int[5];
        data[0] = 17;
        data[1] = x;
        data[2] = 7;
        data[3] = x;
        data[4] = -11;
        return data;
    }

    public static int Selection(int x)
    {
        var values = new List<int>(Data(x));
        var visitor = new Visitor { Key = x };
        Predicate<int> predicate = visitor.Match;
        int flags = values.Exists(predicate) ? 1 : 0;
        if (!values.TrueForAll(predicate)) flags |= 2;
        int first = values.Find(predicate);
        int last = values.FindLast(predicate);
        visitor.Key = 42;
        int miss = values.Find(predicate);
        return unchecked(3 * first + 5 * last + flags + 7 * miss + visitor.Sum + 13 * visitor.Calls);
    }

    public static int ForwardAndBack(int x)
    {
        var values = new List<int>(Data(x));
        var visitor = new Visitor { Key = x };
        Predicate<int> predicate = visitor.Match;
        int forward = values.FindIndex(predicate) + 7 * values.FindIndex(2, predicate) +
                      11 * values.FindIndex(2, 1, predicate);
        int back = values.FindLastIndex(predicate) + 17 * values.FindLastIndex(2, predicate) +
                   29 * values.FindLastIndex(2, 1, predicate);
        return unchecked(forward + 31 * back + visitor.Sum + visitor.Calls);
    }

    public static int Transform(int x)
    {
        var values = new List<int>(Data(x));
        var visitor = new Visitor { Key = x };
        var mapped = values.ConvertAll<int>(visitor.Map);
        var selected = values.FindAll(visitor.Match);
        mapped[1] = 29;
        selected[0] = 13;
        values.ForEach(visitor.Record);
        return unchecked(visitor.Sum + 19 * visitor.Calls + 3 * mapped[3] + 7 * values[1] +
                         11 * mapped.Capacity + 13 * selected.Capacity + 17 * selected[1]);
    }

    public static int RemoveMatches(int x)
    {
        var values = new List<int>(Data(x));
        var visitor = new Visitor { Key = 19 };
        var it = values.GetEnumerator();
        int count = values.RemoveAll(visitor.Match);
        if (it.MoveNext()) count += 31;
        visitor.Key = x;
        count += values.RemoveAll(visitor.Match);
        try { it.MoveNext(); }
        catch (InvalidOperationException) { count += 127; }
        return unchecked(visitor.Sum + 3 * values[0] + 5 * values[1] + 11 * values[2] + count);
    }

    public static int Compare(int x)
    {
        var values = new List<int>(Data(x));
        var visitor = new Visitor();
        values.Sort(visitor.Compare);
        int mask = 0;
        try { values.Sort(visitor.FailCompare); }
        catch (InvalidOperationException) { mask = 1; }
        return unchecked(mask + 3 * values[0] + 5 * values[2] + 7 * values[4] + visitor.Sum + visitor.Calls);
    }

    public static int EmptyAndErrors(int x)
    {
        var values = new List<int>();
        var visitor = new Visitor { Key = x };
        Predicate<int> predicate = visitor.Match;
        int flags = values.TrueForAll(predicate) ? 1 : 0;
        if (values.FindLastIndex(-1, 0, predicate) == -1) flags |= 2;
        try { values.FindIndex(1, 0, null); }
        catch (ArgumentOutOfRangeException) { flags |= 4; }
        try { values.FindLastIndex(0, 0, null); }
        catch (ArgumentNullException) { flags |= 8; }
        try { values.RemoveAll(null); }
        catch (ArgumentNullException) { flags |= 16; }
        try { values.ConvertAll<int>(null); }
        catch (ArgumentNullException) { flags |= 32; }
        values.AddRange(Data(x));
        try { values.Find(visitor.FailAt); }
        catch (FormatException) { flags |= 64; }
        return flags ^ visitor.Sum ^ visitor.Calls;
    }

    public static int ReadOnly(int x)
    {
        var values = new List<int>(Data(x));
        var read = values.AsReadOnly();
        values[0] = 19;
        values.Add(31);
        int flags = read.Contains(31) ? 1 : 0;
        int[] target = new int[7];
        read.CopyTo(target, 1);
        values.RemoveAt(0);
        if (read[0] == x) flags |= 2;
        if (values.AsReadOnly() != read) flags |= 4;
        try { flags += read[5]; }
        catch (ArgumentOutOfRangeException) { flags |= 8; }
        return unchecked(flags + 17 * read.Count + target[1] + target[6] + 13 * read.IndexOf(31));
    }

    public static int Sequences(int x)
    {
        var values = new List<int>(Data(x));
        IEnumerable<int> source = x < 0 ? values : Data(~x);
        var copy = new List<int>(source);
        IEnumerable<int> view = values.AsReadOnly();
        values[0] = 53;
        copy.AddRange(view);
        var arrayView = Array.AsReadOnly(Data(x));
        copy.InsertRange(1, arrayView);
        var duplicate = new List<int>(arrayView);
        return unchecked(copy[1] + 3 * copy[2] + 5 * copy[6] + 7 * copy[10] + 13 * duplicate[3]);
    }
}
