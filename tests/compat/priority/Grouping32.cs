#nullable disable
using System;
using System.Linq;
using System.Collections.Generic;

public static class Grouping32Cases
{
    public static int Lookup(int x)
    {
        var items = new[] { x & 7, 1, 2, 4, 7 };
        ILookup<int, int> lookup = items.ToLookup(i => i % 2);
        items[0] = 44;
        if (lookup.Count != 2 || !lookup.Contains(0) || lookup.Contains(9)) return -1;
        if (lookup[5].Any() || (object)lookup[0] != (object)lookup[0]) return -2;
        return lookup[1].Sum() + lookup[0].First() * 10 + lookup[0].Count();
    }

    public static int Projection(int x)
    {
        var items = new[] { x & 7, 1, 2, 3 };
        var a = items.ToLookup(i => i % 2, (IEqualityComparer<int>)null);
        var b = items.ToLookup(i => i % 3, i => i * 4);
        var c = items.ToLookup(i => i / 2, i => i * i, null);
        return a[0].Count() + b[1].Sum() + c[1].First() + c[1].Last();
    }

    public static int Order(int x)
    {
        var items = new[] { 4, 5, 3, 1, 2, x & 7 };
        var groups = items.GroupBy(n => n % 3);
        var first = groups.First();
        var middle = groups.ElementAt(1);
        var last = groups.Last();
        if (groups.Count() != 3 || first.Key != 1 || middle.Key != 2 || last.Key != 0) return -1;
        return first.Sum() + 10 * middle.Count() + 100 * last.Last();
    }

    public static int Deferred(int x)
    {
        var source = new[] { 0, 3, 6, 9 };
        var groups = source.GroupBy(v => v % 3, v => v + 1, null);
        IGrouping<int, int> before = groups.Single();
        source[0] = x & 7;
        var after = groups.First();
        return before.Sum() + after.Sum() + after.Key + groups.Count() * 100;
    }

    public static int DistinctKeys(int x)
    {
        var items = new[] { x, 0, x, 1, int.MinValue, int.MaxValue };
        var groups = items.GroupBy(v => v, (IEqualityComparer<int>)null);
        var projected = items.GroupBy(v => v, v => v & 7);
        return groups.Count() + projected.First().Sum() + groups.First().Count() * 100;
    }

    public static int Query(int x)
    {
        var groups = Enumerable.Range(0, (x & 7) + 5).Where(i => i % 2 == 1).ToLookup(i => i / 4, i => i + 9);
        var first = groups.First();
        return first.Key + groups.Count + first.Skip(1).Sum() + groups[1].Select(i => i + 1).Sum();
    }

    public static int Empty(int x)
    {
        var data = new int[0];
        var lookup = data.ToLookup(i => i);
        var groups = data.GroupBy(i => i % 3);
        if (lookup.Count != 0 || lookup.Contains(0) || lookup[0].Any() || groups.Any()) return -1;
        if (groups.FirstOrDefault() != null || groups.SingleOrDefault() != null) return -2;
        try { return groups.Last().Key; }
        catch (InvalidOperationException) { return unchecked(x + 17); }
    }

    public static int Snapshot(int x)
    {
        var items = new List<int> { 1, 2, 3 };
        var snapshot = items.ToLookup(i => i % 2, i => i + 1);
        var query = items.GroupBy(i => i % 2);
        var first = query.First();
        items.Add(x & 7);
        if ((object)snapshot[1] != snapshot.First()) return -1;
        if ((object)query.First() == first) return -2;
        return first.Sum() + snapshot[1].Sum() * 10 + query.Last().Sum() * 100;
    }

    public static int Bounds(int x)
    {
        var groups = new[] { 1, x & 7, 2 }.GroupBy(i => i % 2);
        if (groups.ElementAtOrDefault(-1) != null || groups.ElementAtOrDefault(3) != null) return -1;
        try { return groups.ElementAt(2).Sum(); }
        catch (ArgumentOutOfRangeException) { return groups.LastOrDefault().Sum(); }
    }

    public static int Reevaluate(int x)
    {
        var divisor = x & 7;
        var items = new[] { 1, 2, 3 };
        var groups = items.GroupBy(i => i / divisor);
        try { return groups.First().Key + groups.Count(); }
        catch (DivideByZeroException) { return 111; }
    }

    public static int Set(int x)
    {
        var items = new[] { 1, 2, 1, x & 7 };
        var snapshot = items.ToHashSet();
        items[0] = 11;
        if (snapshot.Contains(11) || !snapshot.Add(9)) return -1;
        var another = items.Where(i => i > 0).ToHashSet(null);
        return snapshot.Count * 100 + another.Count * 10 + (another.Contains(11) ? 1 : 0);
    }

    public static int Pending(int x)
    {
        int calls = 0;
        var data = new[] { -1, 2, x & 7 };
        var groups = data.GroupBy(i => { calls++; return i % 2; }, i => i + 2);
        if (calls != 0 || !groups.Any() || calls != 3) return -1;
        if (groups.First().Key != -1 || calls != 6) return -2;
        var lookup = data.ToLookup(i => { calls++; return i; });
        if (calls != 9 || !lookup.Contains(-1) || lookup[-1].First() != -1) return -3;
        return calls + groups.Count() * 10 + calls * 100;
    }

    public static int Nested(int x)
    {
        int divisor = (x & 7) + 1;
        var lookup = Enumerable.Range(-7, 16).ToLookup(i => i % divisor, i => i + 23);
        var groups = lookup[0].GroupBy(i => i / 7);
        int first = groups.First().First();
        var last = groups.Last();
        return first + last.ToHashSet().Count * 100 + last.Last() * 10;
    }

    public static int NullArguments(int x)
    {
        IEnumerable<int> source = null;
        try { _ = source.GroupBy(i => i); return -1; }
        catch (ArgumentNullException) { }
        try { _ = source.ToHashSet(); return -2; }
        catch (ArgumentNullException) { }
        try { _ = new[] { x }.ToLookup(i => i, (Func<int, int>)null); return -3; }
        catch (ArgumentNullException) { return unchecked(x - 123); }
    }

    public static int Reject(int x)
    {
        var items = new[] { 1, 2, 3 };
        try { _ = items.ToLookup((Func<int, int>)null); return -1; }
        catch (ArgumentNullException) { }
        try { _ = items.GroupBy(i => i, (Func<int, int>)null); return -2; }
        catch (ArgumentNullException) { }
        try { return items.GroupBy(i => i).Single().Key; }
        catch (InvalidOperationException) { return unchecked(x + 19); }
    }
}
