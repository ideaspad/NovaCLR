using System;

public static class IndexMoreCases
{
    public static int BoxedIndex(int x)
    {
        int n = x & int.MaxValue;
        Index a = Index.FromEnd(n);
        return (a.Equals((object)Index.FromEnd(n)) ? 1 : 0) |
               (a.Equals((object)Index.FromStart(n)) ? 2 : 0) |
               (a.Equals((object)Range.All) ? 4 : 0) |
               (a.Equals(null) ? 8 : 0);
    }

    public static int BoxedRange(int x)
    {
        int n = x & int.MaxValue;
        Range a = n..^n;
        return (a.Equals((object)new Range(n, ^n)) ? 1 : 0) |
               (a.Equals((object)new Range(n, n)) ? 2 : 0) |
               (a.Equals((object)Index.Start) ? 4 : 0) |
               (a.Equals(null) ? 8 : 0);
    }

    public static int EnumeratorCopy(int x)
    {
        var a = new int[4];
        a[1] = x;
        var v = new ArraySegment<int>(a, 1, 2);
        var it = v.GetEnumerator();
        if (!it.MoveNext()) return 0;
        var copy = it;
        a[2] = ~x;
        if (!it.MoveNext()) return 1;
        int result = unchecked(it.Current * 3 + copy.Current);
        if (it.MoveNext() || it.MoveNext()) return 2;
        it.Dispose();
        return result;
    }

    public static int BeforeStart(int x)
    {
        var it = new ArraySegment<int>(new int[1]).GetEnumerator();
        try { return it.Current; }
        catch (InvalidOperationException) { return x; }
    }

    public static int AfterEnd(int x)
    {
        var it = ArraySegment<int>.Empty.GetEnumerator();
        if (it.MoveNext()) return x;
        try { return it.Current; }
        catch (InvalidOperationException) { return ~x; }
    }

    public static int DefaultSegment(int x)
    {
        ArraySegment<int> v = default;
        try
        {
            var it = v.GetEnumerator();
            return it.MoveNext() ? x : 0;
        }
        catch (InvalidOperationException) { return ~x; }
    }
}
