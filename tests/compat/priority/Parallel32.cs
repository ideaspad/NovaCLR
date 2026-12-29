using System;
using System.Linq;
using System.Threading;

public static class Parallel32Cases
{
    sealed class Monitor
    {
        public int Calls;
        public bool Even(int x) { Calls++; return (x & 1) == 0; }
        public int Twice(int x) { Calls++; return x * 2; }
        public int Fail(int x) { Calls++; throw new ArgumentException(); }
        public int Cancel(int x) => throw new OperationCanceledException();
    }

    public static int Cursor(int x)
    {
        var input = AsyncEnumerable.Range(3, 2);
        var cursor = input.GetAsyncEnumerator();
        int value = cursor.Current;
        while (cursor.MoveNextAsync().GetAwaiter().GetResult())
            value = value * 10 + cursor.Current;
        value = value * 10 + cursor.Current;
        if (cursor.MoveNextAsync().Result) return -1;
        cursor.DisposeAsync().GetAwaiter().GetResult();
        return value * 10 + cursor.Current + x;
    }

    public static int Stop(int x)
    {
        var input = AsyncEnumerable.InfiniteSequence(3, 2);
        var cursor = input.GetAsyncEnumerator(new CancellationToken(true));
        if (!cursor.MoveNextAsync().Result) return -2;
        int result = cursor.Current;
        var end = cursor.DisposeAsync();
        if (!end.IsCompletedSuccessfully || cursor.MoveNextAsync().Result) return -3;
        cursor.DisposeAsync().GetAwaiter().GetResult();
        return result * 10 + cursor.Current - x;
    }

    public static int Live(int x)
    {
        var input = new[] { 2, 3, 5 };
        var monitor = new Monitor();
        var cursor = input.ToAsyncEnumerable().Where(monitor.Even).Select(monitor.Twice).GetAsyncEnumerator();
        if (monitor.Calls != 0) return -1;
        GC.Collect();
        var first = cursor.MoveNextAsync();
        if (!first.IsCompletedSuccessfully || !first.GetAwaiter().GetResult()) return -2;
        int result = cursor.Current;
        input[2] = x * 2;
        if (!cursor.MoveNextAsync().Result) return -3;
        result = result * 31 + cursor.Current;
        if (cursor.MoveNextAsync().Result) return -4;
        return result ^ monitor.Calls;
    }

    public static int Independent(int x)
    {
        var q = AsyncEnumerable.Range(x % 5, 7).Reverse().Distinct();
        var first = q.GetAsyncEnumerator();
        var second = q.GetAsyncEnumerator();
        if (!first.MoveNextAsync().Result || !second.MoveNextAsync().Result) return -1;
        GC.Collect();
        if (!second.MoveNextAsync().Result || !second.MoveNextAsync().Result) return -2;
        var result = first.Current * 101 + second.Current;
        first.DisposeAsync().GetAwaiter().GetResult();
        return second.MoveNextAsync().Result ? result + second.Current : -3;
    }

    public static int Fault(int x)
    {
        var monitor = new Monitor();
        var query = AsyncEnumerable.Repeat(x, 2).Select(monitor.Fail);
        var cursor = query.GetAsyncEnumerator();
        var pending = cursor.MoveNextAsync();
        if (!pending.IsFaulted || pending.IsCanceled) return -1;
        try { return pending.Result ? -2 : -3; }
        catch (ArgumentException)
        {
            if (cursor.MoveNextAsync().Result) return -4;
            cursor.DisposeAsync().GetAwaiter().GetResult();
            return x + monitor.Calls;
        }
    }

    public static int Cancel(int x)
    {
        var cursor = AsyncEnumerable.Range(3, 1).Select(new Monitor().Cancel).GetAsyncEnumerator();
        var pending = cursor.MoveNextAsync();
        if (!pending.IsCanceled || pending.IsFaulted) return -1;
        try { return pending.GetAwaiter().GetResult() ? -2 : -3; }
        catch (OperationCanceledException) { return x * 3; }
    }

    public static int Quantifiers(int x)
    {
        var monitor = new Monitor();
        var q = AsyncEnumerable.Range(x % 7, 5);
        var a = q.AnyAsync().Result;
        var b = q.AnyAsync(monitor.Even).GetAwaiter().GetResult();
        var c = q.AllAsync(monitor.Even).Result;
        var d = q.ContainsAsync(3).Result;
        var e = q.SequenceEqualAsync(q.Reverse()).GetAwaiter().GetResult();
        return (a ? 1 : 0) + (b ? 2 : 0) + (c ? 4 : 0) + (d ? 8 : 0) + (e ? 16 : 0) + monitor.Calls * 32;
    }
}

public static class ParallelQuery32Cases
{
    sealed class Functions
    {
        public int Calls;
        public int Twice(int x) { Calls++; return x * 2; }
        public int Key(int x) => x % 3;
        public int Add(int x, int y) => x + y;
        public bool Positive(int x) => x > 0;
        public bool Even(int x) => (x & 1) == 0;
        public bool Indexed(int x, int i) => i < 2;
        public int Fail(int x) => throw new ArgumentException();
    }

    public static int Deferred(int x)
    {
        var f = new Functions();
        var data = new[] { 3, 4, 5, 6, 7 };
        var q = data.AsParallel().AsOrdered().WithDegreeOfParallelism(1).Where(f.Even).Select(f.Twice);
        if (f.Calls != 0) return -1;
        data[0] = x % 7;
        GC.Collect();
        var first = q.ToArray();
        data[1] = 9;
        var second = q.ToList();
        return first[0] * 101 + first.Length * 31 + second[0] + f.Calls;
    }

    public static int Generators(int x)
    {
        var q = ParallelEnumerable.Range(x % 7, 6);
        var r = ParallelEnumerable.Repeat(2, 3);
        var s = ParallelEnumerable.Empty<int>();
        return q.Concat(r).Sum() + s.DefaultIfEmpty(7).Single() + s.DefaultIfEmpty().First() +
            q.AsSequential().First() * 13 + q.AsEnumerable().Last() * 31;
    }

    public static int Ordering(int x)
    {
        var f = new Functions();
        var q = ParallelEnumerable.Range(x % 5, 8);
        var a = q.OrderBy(f.Key).ThenByDescending(f.Twice);
        var b = q.OrderByDescending(f.Key, null).ThenBy(f.Twice, null);
        var c = q.OrderBy(f.Key, null).ThenByDescending(f.Twice, null);
        var d = q.OrderByDescending(f.Key).ThenBy(f.Twice);
        return a.First() * 101 + b.First() * 31 + c.ElementAt(2) * 7 + d.ElementAtOrDefault(3);
    }

    public static int Slices(int x)
    {
        var f = new Functions();
        var q = ParallelEnumerable.Range(x % 5, 7).AsOrdered();
        var a = q.Reverse().Skip(1).Take(4);
        var b = q.TakeWhile(f.Positive).SkipWhile(f.Even);
        var c = q.SkipWhile(f.Indexed).TakeWhile(f.Indexed);
        return a.Sum() * 31 + b.Sum() * 11 + c.Sum() + q.Select(f.Add).Where(f.Indexed).Sum();
    }

    public static int Distinct(int x)
    {
        var a = ParallelEnumerable.Range(-2, 6);
        var b = ParallelEnumerable.Range(x % 5, 4);
        var c = a.Union(b, null).Distinct(null).AsUnordered();
        return c.Sum() + a.Union(b).Distinct().Count() * 7 + a.Intersect(b).Sum() * 17 +
            a.Intersect(b, null).Count() * 31 + a.Except(b).Sum() * 73 + a.Except(b, null).Sum() * 101;
    }

    public static int Join(int x)
    {
        var f = new Functions();
        var a = ParallelEnumerable.Range(-3, 6).AsOrdered();
        var b = ParallelEnumerable.Range(x % 5, 4).AsOrdered();
        var c = a.Join(b, f.Key, f.Key, f.Add);
        var d = a.Join(b, f.Key, f.Key, f.Add, null);
        return c.Sum() + d.Sum() * 17 + a.Zip(b, f.Add).Sum() * 31;
    }

    public static int Check(int x)
    {
        var f = new Functions();
        var q = ParallelEnumerable.Range(x % 7, 5).AsOrdered();
        var r = ParallelEnumerable.Range(0, 5).AsOrdered();
        return (q.Any() ? 1 : 0) + (q.Any(f.Positive) ? 2 : 0) + (q.All(f.Positive) ? 4 : 0) +
            (q.Contains(2) ? 8 : 0) + (q.Contains(1, null) ? 16 : 0) +
            (q.SequenceEqual(r) ? 32 : 0) + (q.SequenceEqual(r, null) ? 64 : 0);
    }

    public static int Predicates(int x)
    {
        var f = new Functions();
        var q = ParallelEnumerable.Range(x % 7, 2).AsOrdered();
        return q.First(f.Even) * 101 + q.Last(f.Even) * 31 + q.Single(f.Even) +
            q.Count(f.Even) * 13 + (int)q.LongCount(f.Positive) * 7 + (int)q.LongCount();
    }

    public static int Fallback(int x)
    {
        var f = new Functions();
        var q = ParallelEnumerable.Repeat(x, x & 1);
        return q.FirstOrDefault() + q.LastOrDefault() + q.SingleOrDefault() + q.FirstOrDefault(f.Even) +
            q.LastOrDefault(f.Even) + q.SingleOrDefault(f.Even);
    }

    public static int Numeric(int x)
    {
        var f = new Functions();
        var q = ParallelEnumerable.Range(x % 7, 5);
        return q.Max() + q.Min() * 3 + (int)q.Average() * 7 + q.Sum(f.Twice) * 11 +
            q.Min(f.Twice) * 17 + q.Max(f.Twice) * 31 + (int)q.Average(f.Twice) * 41;
    }

    public static int Generic(int x)
    {
        var f = new Functions();
        var q = ParallelEnumerable.Range(x % 7, 5);
        return q.Max<int>() + q.Min<int>() * 3 + q.Max<int, int>(f.Twice) * 7 + q.Min<int, int>(f.Twice) * 11;
    }

    public static int Aggregate(int x)
    {
        var f = new Functions();
        var q = ParallelEnumerable.Range(x % 7, 5).WithDegreeOfParallelism(1);
        return q.Aggregate(f.Add) + q.Aggregate(2, f.Add) * 7 + q.Aggregate(3, f.Add, f.Twice) * 11;
    }

    public static int Cancel(int x)
    {
        var f = new Functions();
        var token = new CancellationToken(true);
        var q = ParallelEnumerable.Range(0, 3).WithCancellation(token).Select(f.Twice);
        try { return q.Sum(); }
        catch (OperationCanceledException e) { return e.CancellationToken == token ? x + f.Calls : -1; }
    }

    public static int Failure(int x)
    {
        var f = new Functions();
        var q = ParallelEnumerable.Repeat(x, 1).WithDegreeOfParallelism(1).Select(f.Fail);
        try { return q.Sum(); }
        catch (AggregateException e) { return e.InnerException is ArgumentException ? x + 1 : -1; }
    }

    public static int Rules(int x)
    {
        int flags = 0;
        var q = ParallelEnumerable.Range(x % 7, 3);
        try { _ = q.WithDegreeOfParallelism(0); }
        catch (ArgumentOutOfRangeException) { flags |= 1; }
        try { _ = q.WithDegreeOfParallelism(1).WithDegreeOfParallelism(1); }
        catch (InvalidOperationException) { flags |= 2; }
        try { _ = q.Take(1).AsOrdered(); }
        catch (InvalidOperationException) { flags |= 4; }
        try { _ = q.WithCancellation(default).WithCancellation(default); }
        catch (InvalidOperationException) { flags |= 8; }
        var token = new CancellationToken(true);
        try { _ = q.WithCancellation(token).WithCancellation(token); }
        catch (InvalidOperationException) { flags |= 16; }
        try { _ = q.WithCancellation(token).WithCancellation(default); }
        catch (InvalidOperationException) { flags |= 32; }
        return flags;
    }
}

public static class ParallelNumber32Cases
{
    sealed class Projections
    {
        public long Wide(int x) => x * 4097L;
        public float Single(int x) => x * .5f;
        public double Real(int x) => x * .125;
        public decimal Money(int x) => x * .25m;
        public int? Narrow(int x) => x == 0 ? null : x * 17;
        public long? Long(int x) => x == 0 ? null : x * 12345L;
        public float? Small(int x) => x == 0 ? null : x * .5f;
        public double? Fraction(int x) => x == 0 ? null : x * .125;
        public decimal? Price(int x) => x == 0 ? null : x * .25m;
        public long Huge(int x) => long.MaxValue;
    }

    public static int Wide(int x)
    {
        var p = new Projections();
        var values = new[] { x % 13, 3, -4, 0 };
        var q = values.AsParallel().WithDegreeOfParallelism(1);
        var projection = q.Select(p.Wide);
        int before = (int)(q.Min<int>(p.Wide) * 8) * 101 +
            (int)(q.Max<int>(p.Wide) * 8) * 37 +
            (int)(q.Sum<int>(p.Wide) * 8) * 11 +
            (int)(q.Average<int>(p.Wide) * 8) * 3;
        values[1] = 2;
        GC.Collect();
        int after = (int)(projection.Min() * 8) * 101 +
            (int)(projection.Max() * 8) * 37 +
            (int)(projection.Sum() * 8) * 11 +
            (int)(projection.Average() * 8) * 3;
        return before * 7 + after;
    }

    public static int Single(int x)
    {
        var p = new Projections();
        var values = new[] { x % 13, 3, -4, 0 };
        var q = values.AsParallel().WithDegreeOfParallelism(1);
        var projection = q.Select(p.Single);
        int before = (int)(q.Min<int>(p.Single) * 8) * 101 +
            (int)(q.Max<int>(p.Single) * 8) * 37 +
            (int)(q.Sum<int>(p.Single) * 8) * 11 +
            (int)(q.Average<int>(p.Single) * 8) * 3;
        values[1] = 2;
        GC.Collect();
        int after = (int)(projection.Min() * 8) * 101 +
            (int)(projection.Max() * 8) * 37 +
            (int)(projection.Sum() * 8) * 11 +
            (int)(projection.Average() * 8) * 3;
        return before * 7 + after;
    }

    public static int Real(int x)
    {
        var p = new Projections();
        var values = new[] { x % 13, 3, -4, 0 };
        var q = values.AsParallel().WithDegreeOfParallelism(1);
        var projection = q.Select(p.Real);
        int before = (int)(q.Min<int>(p.Real) * 8) * 101 +
            (int)(q.Max<int>(p.Real) * 8) * 37 +
            (int)(q.Sum<int>(p.Real) * 8) * 11 +
            (int)(q.Average<int>(p.Real) * 8) * 3;
        values[1] = 2;
        GC.Collect();
        int after = (int)(projection.Min() * 8) * 101 +
            (int)(projection.Max() * 8) * 37 +
            (int)(projection.Sum() * 8) * 11 +
            (int)(projection.Average() * 8) * 3;
        return before * 7 + after;
    }

    public static int Money(int x)
    {
        var p = new Projections();
        var values = new[] { x % 13, 3, -4, 0 };
        var q = values.AsParallel().WithDegreeOfParallelism(1);
        var projection = q.Select(p.Money);
        int before = (int)(q.Min<int>(p.Money) * 8) * 101 +
            (int)(q.Max<int>(p.Money) * 8) * 37 +
            (int)(q.Sum<int>(p.Money) * 8) * 11 +
            (int)(q.Average<int>(p.Money) * 8) * 3;
        values[1] = 2;
        GC.Collect();
        int after = (int)(projection.Min() * 8) * 101 +
            (int)(projection.Max() * 8) * 37 +
            (int)(projection.Sum() * 8) * 11 +
            (int)(projection.Average() * 8) * 3;
        return before * 7 + after;
    }

    public static int Narrow(int x)
    {
        var p = new Projections();
        var values = new[] { x % 13, 3, -4, 0 };
        var q = values.AsParallel().WithDegreeOfParallelism(1);
        var projection = q.Select(p.Narrow);
        int before = (int)(q.Min<int>(p.Narrow).GetValueOrDefault() * 8) * 101 +
            (int)(q.Max<int>(p.Narrow).GetValueOrDefault() * 8) * 37 +
            (int)(q.Sum<int>(p.Narrow).GetValueOrDefault() * 8) * 11 +
            (int)(q.Average<int>(p.Narrow).GetValueOrDefault() * 8) * 3;
        values[1] = 2;
        GC.Collect();
        int after = (int)(projection.Min().GetValueOrDefault() * 8) * 101 +
            (int)(projection.Max().GetValueOrDefault() * 8) * 37 +
            (int)(projection.Sum().GetValueOrDefault() * 8) * 11 +
            (int)(projection.Average().GetValueOrDefault() * 8) * 3;
        return before * 7 + after;
    }

    public static int Long(int x)
    {
        var p = new Projections();
        var values = new[] { x % 13, 3, -4, 0 };
        var q = values.AsParallel().WithDegreeOfParallelism(1);
        var projection = q.Select(p.Long);
        int before = (int)(q.Min<int>(p.Long).GetValueOrDefault() * 8) * 101 +
            (int)(q.Max<int>(p.Long).GetValueOrDefault() * 8) * 37 +
            (int)(q.Sum<int>(p.Long).GetValueOrDefault() * 8) * 11 +
            (int)(q.Average<int>(p.Long).GetValueOrDefault() * 8) * 3;
        values[1] = 2;
        GC.Collect();
        int after = (int)(projection.Min().GetValueOrDefault() * 8) * 101 +
            (int)(projection.Max().GetValueOrDefault() * 8) * 37 +
            (int)(projection.Sum().GetValueOrDefault() * 8) * 11 +
            (int)(projection.Average().GetValueOrDefault() * 8) * 3;
        return before * 7 + after;
    }

    public static int Small(int x)
    {
        var p = new Projections();
        var values = new[] { x % 13, 3, -4, 0 };
        var q = values.AsParallel().WithDegreeOfParallelism(1);
        var projection = q.Select(p.Small);
        int before = (int)(q.Min<int>(p.Small).GetValueOrDefault() * 8) * 101 +
            (int)(q.Max<int>(p.Small).GetValueOrDefault() * 8) * 37 +
            (int)(q.Sum<int>(p.Small).GetValueOrDefault() * 8) * 11 +
            (int)(q.Average<int>(p.Small).GetValueOrDefault() * 8) * 3;
        values[1] = 2;
        GC.Collect();
        int after = (int)(projection.Min().GetValueOrDefault() * 8) * 101 +
            (int)(projection.Max().GetValueOrDefault() * 8) * 37 +
            (int)(projection.Sum().GetValueOrDefault() * 8) * 11 +
            (int)(projection.Average().GetValueOrDefault() * 8) * 3;
        return before * 7 + after;
    }

    public static int Fraction(int x)
    {
        var p = new Projections();
        var values = new[] { x % 13, 3, -4, 0 };
        var q = values.AsParallel().WithDegreeOfParallelism(1);
        var projection = q.Select(p.Fraction);
        int before = (int)(q.Min<int>(p.Fraction).GetValueOrDefault() * 8) * 101 +
            (int)(q.Max<int>(p.Fraction).GetValueOrDefault() * 8) * 37 +
            (int)(q.Sum<int>(p.Fraction).GetValueOrDefault() * 8) * 11 +
            (int)(q.Average<int>(p.Fraction).GetValueOrDefault() * 8) * 3;
        values[1] = 2;
        GC.Collect();
        int after = (int)(projection.Min().GetValueOrDefault() * 8) * 101 +
            (int)(projection.Max().GetValueOrDefault() * 8) * 37 +
            (int)(projection.Sum().GetValueOrDefault() * 8) * 11 +
            (int)(projection.Average().GetValueOrDefault() * 8) * 3;
        return before * 7 + after;
    }

    public static int Price(int x)
    {
        var p = new Projections();
        var values = new[] { x % 13, 3, -4, 0 };
        var q = values.AsParallel().WithDegreeOfParallelism(1);
        var projection = q.Select(p.Price);
        int before = (int)(q.Min<int>(p.Price).GetValueOrDefault() * 8) * 101 +
            (int)(q.Max<int>(p.Price).GetValueOrDefault() * 8) * 37 +
            (int)(q.Sum<int>(p.Price).GetValueOrDefault() * 8) * 11 +
            (int)(q.Average<int>(p.Price).GetValueOrDefault() * 8) * 3;
        values[1] = 2;
        GC.Collect();
        int after = (int)(projection.Min().GetValueOrDefault() * 8) * 101 +
            (int)(projection.Max().GetValueOrDefault() * 8) * 37 +
            (int)(projection.Sum().GetValueOrDefault() * 8) * 11 +
            (int)(projection.Average().GetValueOrDefault() * 8) * 3;
        return before * 7 + after;
    }

    public static int Checked(int x)
    {
        var q = ParallelEnumerable.Range(0, 2).WithDegreeOfParallelism(1);
        var p = new Projections();
        try { return (int)q.Sum(p.Huge); }
        catch (AggregateException e) { return e.InnerException is OverflowException ? x + 1 : x - 2; }
    }
}
