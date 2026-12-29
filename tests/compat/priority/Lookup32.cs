#nullable disable
using System;
using System.Linq;
using System.Linq.Expressions;

public static class Lookup32Cases
{
    public static int Deferred(int x)
    {
        var items = new[] { 0, 2, 3, 4 };
        var query = items.AsQueryable().Where(n => n > 0).Select(n => n * 3);
        int first = query.First();
        items[0] = (x & 7) + 1;
        return first + query.First() + query.Last() + query.Count();
    }

    public static int Indexed(int x)
    {
        IQueryable<int> q = new[] { x & 15, 9, 5, 4 }.AsQueryable();
        var filtered = q.Where((v, i) => i % 2 == 0).Select((v, i) => v + i);
        return filtered.Sum() + filtered.SkipWhile((v, i) => i < 1).Single()
            + q.TakeWhile((v, i) => i < 3).Count();
    }

    public static int Predicates(int x)
    {
        var q = new[] { x & 7, 8, 10 }.AsQueryable();
        if (!q.Any(v => v == 8) || !q.All(v => v < 11) || !q.Any()) return -1;
        return q.Count(v => v > 5) + (int)q.LongCount() + (int)q.LongCount(v => v < 8) +
            q.First(v => v < 8) + q.Last(v => v < 9) + q.Single(v => v == 10);
    }

    public static int Defaults(int x)
    {
        var q = new[] { x, 1 }.AsQueryable().Take(0);
        return q.FirstOrDefault() + q.LastOrDefault() + q.SingleOrDefault() +
            q.FirstOrDefault(1) + q.LastOrDefault(2) + q.SingleOrDefault(3) +
            q.FirstOrDefault(n => n > 0) + q.LastOrDefault(n => n > 0) + q.SingleOrDefault(n => n > 0) +
            q.FirstOrDefault(n => n > 0, 4) + q.LastOrDefault(n => n > 0, 5) + q.SingleOrDefault(n => n > 0, 6);
    }

    public static int Order(int x)
    {
        var q = new[] { x & 15, 7, 8, 3 }.AsQueryable();
        var a = q.OrderBy(v => v % 3).ThenByDescending(v => v);
        var b = q.OrderByDescending(v => v % 3).ThenBy(v => v);
        return a.First() + b.Last() + q.Order().First() + q.OrderDescending().First();
    }

    public static int Aggregate(int x)
    {
        var q = new[] { x & 7, 2, 3 }.AsQueryable();
        return q.Aggregate((a, b) => a + b) + q.Aggregate(2, (a, b) => a * b)
            + q.Aggregate(1, (a, b) => a + b, n => n * 2)
            + q.Sum(n => n * 3) + q.Min(n => n - 1) + q.Max(n => n + 1)
            + q.MinBy(n => n % 3) + q.MaxBy(n => n % 3) + q.Min() + q.Max()
            + (int)q.Average() + (int)q.Average(n => n + 3);
    }

    public static int Sets(int x)
    {
        var other = new[] { 4, 5 };
        var q = new[] { x & 7, 4, 4, 6 }.AsQueryable();
        if (!q.Contains(4) || !q.SequenceEqual(q)) return -1;
        return q.Distinct().Count() + q.Except(other).Count() + q.Union(other).Count()
            + q.Intersect(other).Count() + q.DistinctBy(n => n % 4).Count()
            + q.UnionBy(other, n => n % 4).Count() + q.ExceptBy(other, n => n % 4).Count()
            + q.IntersectBy(other, n => n % 4).Count();
    }

    public static int Positions(int x)
    {
        var q = new[] { x & 7, 4, 6, 1 }.AsQueryable();
        var a = q.Append(13).Prepend(3).Reverse().TakeLast(3).SkipLast(1);
        var b = q.Concat(new[] { 8 }).Skip(1).Take(3);
        return a.ElementAt(0) + a.ElementAtOrDefault(7) + b.ElementAt(^1) + b.ElementAtOrDefault(^2)
            + q.TakeWhile(n => n < 6).Count() + q.SkipWhile(n => n < 6).Count()
            + q.Take(0).DefaultIfEmpty().First() + q.Take(0).DefaultIfEmpty(10).Single();
    }

    public static int Pairs(int x)
    {
        var q = new[] { x & 7, 1, 3, 5 }.AsQueryable();
        var r = new[] { 1, 3, 1, 4 };
        return q.Join(r, a => a, b => b, (a, b) => a + b).Sum()
            + q.LeftJoin(r, a => a, b => b, (a, b) => a - b).Sum()
            + q.RightJoin(r, a => a, b => b, (a, b) => b - a).Sum()
            + q.Zip(r, (a, b) => a * b).Sum();
    }

    public static int ShortCircuit(int x)
    {
        var q = new[] { 2, 0 }.AsQueryable().Select(v => 8 / v);
        if (q.First() != 4) return -1;
        try { return q.Last(); }
        catch (DivideByZeroException) { return unchecked(x + 71); }
    }

    public static int PredicateDelegate(int x)
    {
        Expression<Func<int, bool>> isPositive = n => n > 0;
        Expression<Func<int, int, bool>> greater = (a, b) => a > b;
        return (isPositive.Compile()(x) ? 1 : 0) + (greater.Compile(true)(x, -1) ? 2 : 0);
    }

    public static int DefaultOrder(int x)
    {
        var q = new[] { x & 15, 7, 8, 3 }.AsQueryable();
        var a = q.OrderBy(v => v % 3, null).ThenByDescending(v => v, null);
        var b = q.OrderByDescending(v => v % 3, null).ThenBy(v => v, null);
        return a.First() + b.Last() + q.Order(null).First() + q.OrderDescending(null).First() +
            q.Max(null) + q.Min(null) + q.MinBy(v => v % 3, null) + q.MaxBy(v => v % 3, null);
    }

    public static int DefaultEquality(int x)
    {
        var other = new[] { 2, 1 };
        var q = new[] { x & 7, 4, 4, 6 }.AsQueryable();
        if (!q.Contains(4, null) || !q.SequenceEqual(q, null)) return -1;
        return q.Distinct(null).Count() + q.Except(other, null).Count() + q.Union(other, null).Count()
            + q.Intersect(other, null).Count() + q.DistinctBy(n => n % 4, null).Count()
            + q.UnionBy(other, n => n % 4, null).Count() + q.ExceptBy(other, n => n % 4, null).Count()
            + q.IntersectBy(other, n => n % 4, null).Count();
    }

    public static int DefaultJoin(int x)
    {
        var q = new[] { x & 7, 1, 3, 5 }.AsQueryable();
        var r = new[] { 1, 3, 1, 4 };
        return q.Join(r, a => a, b => b, (a, b) => a + b, null).Sum()
            + q.LeftJoin(r, a => a, b => b, (a, b) => a - b, null).Sum()
            + q.RightJoin(r, a => a, b => b, (a, b) => b - a, null).Sum();
    }

    public static int Slicing(int x)
    {
        var q = new[] { x, 1, 3, 5, 8 }.AsQueryable();
        var a = q.Take(1..^1).ToArray();
        var b = q.Take(^2..).ToList();
        return a[0] + a[2] + b[0] + b[1];
    }

    public static int Rejections(int x)
    {
        try { _ = Queryable.AsQueryable<int>(null); return -1; }
        catch (ArgumentNullException) { }
        var q = new[] { x, 2 }.AsQueryable();
        try { _ = Queryable.Where(q, (Expression<Func<int, bool>>)null); return -2; }
        catch (ArgumentNullException) { }
        try { return q.Single(); }
        catch (InvalidOperationException) { return unchecked(x + 2); }
    }

    public static int NonGeneric(int x)
    {
        var items = new[] { x & 15, 3, 4 };
        IQueryable raw = Queryable.AsQueryable((System.Collections.IEnumerable)items);
        if ((object)raw.ElementType != (object)typeof(int)) return -1;
        var typed = raw.Cast<int>();
        var matches = raw.OfType<int>();
        items[0] = x & 7;
        return typed.Sum() + matches.Where(n => n > 1).Sum();
    }

    public static int Construct(int x)
    {
        var items = new[] { 1, 2, 3 };
        var query = new EnumerableQuery<int>(items);
        var projected = query.Select(n => n * n);
        items[1] = x & 15;
        if ((object)projected.ElementType != (object)typeof(int)) return -1;
        return projected.Sum();
    }

    public static int Identity(int x)
    {
        var source = new[] { x & 15, 3, 4 };
        var q = source.AsQueryable();
        if ((object)q == (object)source || (object)q != (object)q.AsQueryable()) return -1;
        var filtered = q.Where(n => n < 8);
        if ((object)filtered == (object)q || (object)filtered != (object)filtered.AsQueryable()) return -2;
        if ((object)q.Skip(0) == (object)q) return -3;
        return filtered.Count();
    }
}
