using System;
using System.Linq;

public static class AsyncQuery32Cases
{
    sealed class Selector
    {
        public int Calls;
        public long Wide(int x) { Calls++; return ((long)x << 33) + 11; }
        public double Real(int x) { Calls++; return x / 4.0; }
        public float Single(int x) { Calls++; return x * 0.5f; }
        public decimal Money(int x) { Calls++; return x / 4m; }
        public int? MaybeInt(int x) { Calls++; return x == 0 ? null : x * 3; }
        public long? MaybeWide(int x) { Calls++; return x == 0 ? null : ((long)x << 31) + 17; }
        public double? MaybeReal(int x) { Calls++; return x == 0 ? null : x * 0.25; }
        public float? MaybeSingle(int x) { Calls++; return x == 0 ? null : x * 0.125f; }
        public decimal? MaybeMoney(int x) { Calls++; return x == 0 ? null : x * 0.75m; }
        public long Overflow(int x) { Calls++; return x == 0 ? long.MaxValue : 1L; }
        public double Special(int x) { Calls++; return x == 0 ? double.NaN : x; }
        public double Zero(int x) { Calls++; return x < 0 ? -0d : 0d; }
        public decimal TooBig(int x) { Calls++; return x == 0 ? decimal.MaxValue : 1m; }
    }

    public static int WideSelector(int x)
    {
        var selector = new Selector();
        var input = new[] { x % 31, -7, 0, 11 };
        var a = input.Min<int>(selector.Wide);
        var b = input.Max<int>(selector.Wide);
        var c = input.Sum<int>(selector.Wide);
        var d = input.Average<int>(selector.Wide);
        return unchecked((int)(a ^ (a >> 32)) * 31 ^
                         (int)(b ^ (b >> 32)) * 31 ^
                         (int)(c ^ (c >> 32)) * 31 ^
                         (int)(d * 16) ^ selector.Calls);
    }

    public static int RealProjection(int x)
    {
        var selector = new Selector();
        var input = new[] { x % 31, -7, 0, 11 };
        var query = input.Select(selector.Real);
        if (selector.Calls != 0) return -1;
        input[3] = x % 17;
        GC.Collect();
        var a = query.Min();
        var b = query.Max();
        var c = query.Sum();
        var d = query.Average();
        return unchecked((int)(a * 16) * 31 ^
                         (int)(b * 16) * 31 ^
                         (int)(c * 16) * 31 ^
                         (int)(d * 16) ^ selector.Calls);
    }

    public static int RealSelector(int x)
    {
        var selector = new Selector();
        var input = new[] { x % 31, -7, 0, 11 };
        var a = input.Min<int>(selector.Real);
        var b = input.Max<int>(selector.Real);
        var c = input.Sum<int>(selector.Real);
        var d = input.Average<int>(selector.Real);
        return unchecked((int)(a * 16) * 31 ^
                         (int)(b * 16) * 31 ^
                         (int)(c * 16) * 31 ^
                         (int)(d * 16) ^ selector.Calls);
    }

    public static int SingleProjection(int x)
    {
        var selector = new Selector();
        var input = new[] { x % 31, -7, 0, 11 };
        var query = input.Select(selector.Single);
        if (selector.Calls != 0) return -1;
        input[3] = x % 17;
        GC.Collect();
        var a = query.Min();
        var b = query.Max();
        var c = query.Sum();
        var d = query.Average();
        return unchecked((int)(a * 16) * 31 ^
                         (int)(b * 16) * 31 ^
                         (int)(c * 16) * 31 ^
                         (int)(d * 16) ^ selector.Calls);
    }

    public static int SingleSelector(int x)
    {
        var selector = new Selector();
        var input = new[] { x % 31, -7, 0, 11 };
        var a = input.Min<int>(selector.Single);
        var b = input.Max<int>(selector.Single);
        var c = input.Sum<int>(selector.Single);
        var d = input.Average<int>(selector.Single);
        return unchecked((int)(a * 16) * 31 ^
                         (int)(b * 16) * 31 ^
                         (int)(c * 16) * 31 ^
                         (int)(d * 16) ^ selector.Calls);
    }

    public static int MoneyProjection(int x)
    {
        var selector = new Selector();
        var input = new[] { x % 31, -7, 0, 11 };
        var query = input.Select(selector.Money);
        if (selector.Calls != 0) return -1;
        input[3] = x % 17;
        GC.Collect();
        var a = query.Min();
        var b = query.Max();
        var c = query.Sum();
        var d = query.Average();
        return unchecked((int)(a * 16) * 31 ^
                         (int)(b * 16) * 31 ^
                         (int)(c * 16) * 31 ^
                         (int)(d * 16) ^ selector.Calls);
    }

    public static int MoneySelector(int x)
    {
        var selector = new Selector();
        var input = new[] { x % 31, -7, 0, 11 };
        var a = input.Min<int>(selector.Money);
        var b = input.Max<int>(selector.Money);
        var c = input.Sum<int>(selector.Money);
        var d = input.Average<int>(selector.Money);
        return unchecked((int)(a * 16) * 31 ^
                         (int)(b * 16) * 31 ^
                         (int)(c * 16) * 31 ^
                         (int)(d * 16) ^ selector.Calls);
    }

    public static int MaybeIntProjection(int x)
    {
        var selector = new Selector();
        var input = new[] { x % 31, -7, 0, 11 };
        var query = input.Select(selector.MaybeInt);
        if (selector.Calls != 0) return -1;
        input[3] = x % 17;
        GC.Collect();
        var a = query.Min();
        var b = query.Max();
        var c = query.Sum();
        var d = query.Average();
        return unchecked((int)(a.GetValueOrDefault() * 16) * 31 ^
                         (int)(b.GetValueOrDefault() * 16) * 31 ^
                         (int)(c.GetValueOrDefault() * 16) * 31 ^
                         (int)(d.GetValueOrDefault() * 16) ^ selector.Calls);
    }

    public static int MaybeIntSelector(int x)
    {
        var selector = new Selector();
        var input = new[] { x % 31, -7, 0, 11 };
        var a = input.Min<int>(selector.MaybeInt);
        var b = input.Max<int>(selector.MaybeInt);
        var c = input.Sum<int>(selector.MaybeInt);
        var d = input.Average<int>(selector.MaybeInt);
        return unchecked((int)(a.GetValueOrDefault() * 16) * 31 ^
                         (int)(b.GetValueOrDefault() * 16) * 31 ^
                         (int)(c.GetValueOrDefault() * 16) * 31 ^
                         (int)(d.GetValueOrDefault() * 16) ^ selector.Calls);
    }

    public static int MaybeWideProjection(int x)
    {
        var selector = new Selector();
        var input = new[] { x % 31, -7, 0, 11 };
        var query = input.Select(selector.MaybeWide);
        if (selector.Calls != 0) return -1;
        input[3] = x % 17;
        GC.Collect();
        var a = query.Min();
        var b = query.Max();
        var c = query.Sum();
        var d = query.Average();
        return unchecked((int)(a.GetValueOrDefault() ^ (a.GetValueOrDefault() >> 32)) * 31 ^
                         (int)(b.GetValueOrDefault() ^ (b.GetValueOrDefault() >> 32)) * 31 ^
                         (int)(c.GetValueOrDefault() ^ (c.GetValueOrDefault() >> 32)) * 31 ^
                         (int)(d.GetValueOrDefault() * 16) ^ selector.Calls);
    }

    public static int MaybeWideSelector(int x)
    {
        var selector = new Selector();
        var input = new[] { x % 31, -7, 0, 11 };
        var a = input.Min<int>(selector.MaybeWide);
        var b = input.Max<int>(selector.MaybeWide);
        var c = input.Sum<int>(selector.MaybeWide);
        var d = input.Average<int>(selector.MaybeWide);
        return unchecked((int)(a.GetValueOrDefault() ^ (a.GetValueOrDefault() >> 32)) * 31 ^
                         (int)(b.GetValueOrDefault() ^ (b.GetValueOrDefault() >> 32)) * 31 ^
                         (int)(c.GetValueOrDefault() ^ (c.GetValueOrDefault() >> 32)) * 31 ^
                         (int)(d.GetValueOrDefault() * 16) ^ selector.Calls);
    }

    public static int MaybeRealProjection(int x)
    {
        var selector = new Selector();
        var input = new[] { x % 31, -7, 0, 11 };
        var query = input.Select(selector.MaybeReal);
        if (selector.Calls != 0) return -1;
        input[3] = x % 17;
        GC.Collect();
        var a = query.Min();
        var b = query.Max();
        var c = query.Sum();
        var d = query.Average();
        return unchecked((int)(a.GetValueOrDefault() * 16) * 31 ^
                         (int)(b.GetValueOrDefault() * 16) * 31 ^
                         (int)(c.GetValueOrDefault() * 16) * 31 ^
                         (int)(d.GetValueOrDefault() * 16) ^ selector.Calls);
    }

    public static int MaybeRealSelector(int x)
    {
        var selector = new Selector();
        var input = new[] { x % 31, -7, 0, 11 };
        var a = input.Min<int>(selector.MaybeReal);
        var b = input.Max<int>(selector.MaybeReal);
        var c = input.Sum<int>(selector.MaybeReal);
        var d = input.Average<int>(selector.MaybeReal);
        return unchecked((int)(a.GetValueOrDefault() * 16) * 31 ^
                         (int)(b.GetValueOrDefault() * 16) * 31 ^
                         (int)(c.GetValueOrDefault() * 16) * 31 ^
                         (int)(d.GetValueOrDefault() * 16) ^ selector.Calls);
    }

    public static int MaybeSingleProjection(int x)
    {
        var selector = new Selector();
        var input = new[] { x % 31, -7, 0, 11 };
        var query = input.Select(selector.MaybeSingle);
        if (selector.Calls != 0) return -1;
        input[3] = x % 17;
        GC.Collect();
        var a = query.Min();
        var b = query.Max();
        var c = query.Sum();
        var d = query.Average();
        return unchecked((int)(a.GetValueOrDefault() * 16) * 31 ^
                         (int)(b.GetValueOrDefault() * 16) * 31 ^
                         (int)(c.GetValueOrDefault() * 16) * 31 ^
                         (int)(d.GetValueOrDefault() * 16) ^ selector.Calls);
    }

    public static int MaybeSingleSelector(int x)
    {
        var selector = new Selector();
        var input = new[] { x % 31, -7, 0, 11 };
        var a = input.Min<int>(selector.MaybeSingle);
        var b = input.Max<int>(selector.MaybeSingle);
        var c = input.Sum<int>(selector.MaybeSingle);
        var d = input.Average<int>(selector.MaybeSingle);
        return unchecked((int)(a.GetValueOrDefault() * 16) * 31 ^
                         (int)(b.GetValueOrDefault() * 16) * 31 ^
                         (int)(c.GetValueOrDefault() * 16) * 31 ^
                         (int)(d.GetValueOrDefault() * 16) ^ selector.Calls);
    }

    public static int MaybeMoneyProjection(int x)
    {
        var selector = new Selector();
        var input = new[] { x % 31, -7, 0, 11 };
        var query = input.Select(selector.MaybeMoney);
        if (selector.Calls != 0) return -1;
        input[3] = x % 17;
        GC.Collect();
        var a = query.Min();
        var b = query.Max();
        var c = query.Sum();
        var d = query.Average();
        return unchecked((int)(a.GetValueOrDefault() * 16) * 31 ^
                         (int)(b.GetValueOrDefault() * 16) * 31 ^
                         (int)(c.GetValueOrDefault() * 16) * 31 ^
                         (int)(d.GetValueOrDefault() * 16) ^ selector.Calls);
    }

    public static int MaybeMoneySelector(int x)
    {
        var selector = new Selector();
        var input = new[] { x % 31, -7, 0, 11 };
        var a = input.Min<int>(selector.MaybeMoney);
        var b = input.Max<int>(selector.MaybeMoney);
        var c = input.Sum<int>(selector.MaybeMoney);
        var d = input.Average<int>(selector.MaybeMoney);
        return unchecked((int)(a.GetValueOrDefault() * 16) * 31 ^
                         (int)(b.GetValueOrDefault() * 16) * 31 ^
                         (int)(c.GetValueOrDefault() * 16) * 31 ^
                         (int)(d.GetValueOrDefault() * 16) ^ selector.Calls);
    }

    public static int Missing(int x)
    {
        var selector = new Selector();
        var empty = new int[0];
        var absent = new[] { 0, 0 };
        if (empty.Min<int>(selector.MaybeWide).HasValue ||
            absent.Max<int>(selector.MaybeReal).HasValue ||
            absent.Average<int>(selector.MaybeInt).HasValue ||
            empty.Average<int>(selector.MaybeSingle).HasValue) return -2;
        var sum = absent.Sum<int>(selector.MaybeMoney);
        return sum.HasValue ? x ^ (int)sum.Value ^ selector.Calls : -3;
    }

    public static int Checked(int x)
    {
        var selector = new Selector();
        int[] values = { 0, 1, -1 };
        try
        {
            if (x < 0) values.Sum<int>(selector.Overflow);
            else if (x == 0) values.Average<int>(selector.Overflow);
            else values.Sum<int>(selector.TooBig);
        }
        catch (OverflowException) { return x ^ selector.Calls; }
        return -4;
    }

    public static int NaNs(int x)
    {
        var selector = new Selector();
        var values = new[] { x % 17, 0, 5, 8 };
        var minimum = values.Min<int>(selector.Special);
        int stops = selector.Calls;
        var maximum = values.Max<int>(selector.Special);
        if (!double.IsNaN(minimum)) return -5;
        return (int)maximum ^ (stops << 8) ^ selector.Calls;
    }

    public static int SignedZero(int x)
    {
        var selector = new Selector();
        var values = new[] { x, ~x }.Select(selector.Zero);
        double min = values.Min();
        double max = values.Max();
        return (BitConverter.DoubleToInt64Bits(min) < 0 ? 3 : 0) ^
               (BitConverter.DoubleToInt64Bits(max) < 0 ? 7 : 0);
    }

    public static int Empty(int x)
    {
        var selector = new Selector();
        try
        {
            if (x < 0) Enumerable.Empty<int>().Average<int>(selector.Real);
            else if (x > 0) new int[0].Select(selector.Money).Max();
            else new int[0].Min<int>(selector.Single);
        }
        catch (InvalidOperationException) { return selector.Calls ^ x; }
        return -6;
    }

    public static int Deferred(int x)
    {
        var selector = new Selector();
        var query = Enumerable.Range(x % 7, 4).Select(selector.Real);
        GC.Collect();
        return unchecked((int)(query.Sum() * 4 + query.Average() * 16) ^ selector.Calls);
    }
}

public static class AsyncFlow32Cases
{
    sealed class Fn
    {
        public int Calls;
        public int Key(int x) => x % 3;
        public int Transform(int x) { Calls++; return x * 3 - 1; }
        public bool Even(int x) => (x & 1) == 0;
        public bool Below(int x) => x < 3;
        public bool Indexed(int x, int i) => i < 3;
        public int Pair(int x, int y) => x * 2 + y;
        public int Fail(int x) { Calls++; throw new ArgumentException(); }
        public int Cancel(int x) => throw new OperationCanceledException();
    }

    public static int Pull(int x)
    {
        var fn = new Fn();
        var data = new[] { 1, 2, 3, 4, 5 };
        var q = data.ToAsyncEnumerable().Where(fn.Even).Select(fn.Transform);
        data[0] = x % 4;
        GC.Collect();
        var first = q.FirstAsync().GetAwaiter().GetResult();
        var count = fn.Calls;
        data[1] = 3;
        return first + count * 101 + q.CountAsync().Result * 37 + fn.Calls;
    }

    public static int Sequence(int x)
    {
        var values = AsyncEnumerable.Sequence(-3, 7, 2);
        var infinite = AsyncEnumerable.InfiniteSequence(x % 11, -2);
        return values.Skip(1).Take(3).SumAsync().Result + infinite.Take(5).SumAsync().Result;
    }

    public static int Slice(int x)
    {
        var q = AsyncEnumerable.Range(x % 7, 10).Reverse().TakeLast(8).SkipLast(1);
        return q.Take(1..^2).Prepend(3).Append(-2).SumAsync().Result;
    }

    public static int Default(int x)
    {
        var empty = AsyncEnumerable.Empty<int>();
        return empty.DefaultIfEmpty().Concat(empty.DefaultIfEmpty(x)).SingleOrDefaultAsync(new Fn().Below, 3).IsFaulted ? 4 : x;
    }

    public static int Filters(int x)
    {
        var f = new Fn();
        var q = AsyncEnumerable.Range(x % 3, 7);
        var r = q.Where(f.Indexed).Select(f.Pair).SkipWhile(f.Below);
        var s = q.TakeWhile(f.Below).Concat(q.SkipWhile(f.Indexed).TakeWhile(f.Indexed));
        return r.SumAsync().Result * 17 + s.SumAsync().Result;
    }

    public static int Ordered(int x)
    {
        var f = new Fn();
        var q = AsyncEnumerable.Range(x % 4, 8);
        var a = q.OrderBy(f.Key).ThenByDescending(f.Transform);
        var b = q.OrderByDescending(f.Key).ThenBy(f.Transform);
        return a.FirstAsync().Result * 31 + b.LastAsync().Result * 13 +
            q.Order().LastAsync().Result + q.OrderDescending().LastAsync().Result;
    }

    public static int Sets(int x)
    {
        var a = AsyncEnumerable.Range(1, 6).Append(3);
        var b = AsyncEnumerable.Range(x % 4, 5);
        return a.Distinct().Union(b).SumAsync().Result * 53 +
            a.Intersect(b).SumAsync().Result * 11 + a.Except(b).SumAsync().Result;
    }

    public static int ByKey(int x)
    {
        var f = new Fn();
        var a = AsyncEnumerable.Range(1, 6);
        var b = AsyncEnumerable.Range(x % 4, 2);
        return b.UnionBy(a, f.Key).DistinctBy(f.Key).SumAsync().Result * 101 +
            a.IntersectBy(b, f.Key).SumAsync().Result * 31 + a.ExceptBy(b, f.Key).SumAsync().Result;
    }

    public static int Joins(int x)
    {
        var f = new Fn();
        var a = AsyncEnumerable.Range(1, 2);
        var b = AsyncEnumerable.Range(x % 4, 4);
        return a.Join(b, f.Key, f.Key, f.Pair).SumAsync().Result * 101 +
            a.LeftJoin(b, f.Key, f.Key, f.Pair).SumAsync().Result * 31 +
            a.RightJoin(b, f.Key, f.Key, f.Pair).SumAsync().Result * 13 +
            a.Zip(b, f.Pair).SumAsync().Result;
    }

    public static int Extrema(int x)
    {
        var f = new Fn();
        var a = AsyncEnumerable.Range(x % 4, 4);
        return a.MaxAsync().Result * 101 + a.MinAsync().Result * 31 +
            a.MaxByAsync(f.Key).Result * 13 + a.MinByAsync(f.Key).Result;
    }

    public static int Fold(int x)
    {
        var f = new Fn();
        var a = AsyncEnumerable.Range(x % 4, 4);
        return a.AggregateAsync(f.Pair).Result * 101 + a.AggregateAsync(11, f.Pair).Result * 31 +
            a.AggregateAsync(3, f.Pair, f.Transform).Result;
    }

    public static int Indices(int x)
    {
        var a = AsyncEnumerable.Range(x % 7, 5);
        return a.ElementAtAsync(2).Result * 101 + a.ElementAtAsync(^2).Result * 31 +
            a.ElementAtOrDefaultAsync(7).Result * 13 + a.ElementAtOrDefaultAsync(^1).Result;
    }

    public static int Predicate(int x)
    {
        var f = new Fn();
        var a = AsyncEnumerable.Range(x % 7, 2);
        return a.FirstAsync(f.Even).Result * 101 + a.LastAsync(f.Even).Result * 31 +
            a.SingleAsync(f.Even).Result * 13 + a.CountAsync(f.Even).Result + a.Take(1).SingleAsync().Result;
    }

    public static int FirstFallback(int x)
    {
        var f = new Fn();
        var a = AsyncEnumerable.Repeat(x % 7, x & 1);
        return a.FirstOrDefaultAsync().Result * 101 + a.FirstOrDefaultAsync(-5).Result * 31 +
            a.FirstOrDefaultAsync(f.Even).Result * 13 + a.FirstOrDefaultAsync(f.Even, 7).Result;
    }

    public static int LastFallback(int x)
    {
        var f = new Fn();
        var a = AsyncEnumerable.Repeat(x % 7, x & 1);
        return a.LastOrDefaultAsync().Result * 101 + a.LastOrDefaultAsync(-5).Result * 31 +
            a.LastOrDefaultAsync(f.Even).Result * 13 + a.LastOrDefaultAsync(f.Even, 7).Result;
    }

    public static int SingleFallback(int x)
    {
        var f = new Fn();
        var a = AsyncEnumerable.Repeat(x % 7, x & 1);
        return a.SingleOrDefaultAsync().Result * 101 + a.SingleOrDefaultAsync(-5).Result * 31 +
            a.SingleOrDefaultAsync(f.Even).Result * 13 + a.SingleOrDefaultAsync(f.Even, 7).Result;
    }

    public static int Failure(int x)
    {
        var fn = new Fn();
        var q = AsyncEnumerable.Repeat(x, 3);
        var result = q.Select(fn.Fail).SumAsync();
        if (!result.IsFaulted || !result.IsCompleted) return -1;
        try { return result.Result; }
        catch (ArgumentException) { return fn.Calls + x; }
    }

    public static int Canceled(int x)
    {
        var fn = new Fn();
        var q = AsyncEnumerable.Repeat(x, 1);
        var value = q.Select(fn.Cancel).FirstAsync();
        return value.IsCanceled ? q.FirstAsync(new System.Threading.CancellationToken(true)).Result : -1;
    }

    public static int Invalid(int x)
    {
        var q = AsyncEnumerable.Empty<int>();
        var result = q.ElementAtAsync(x);
        if (!result.IsFaulted || !q.FirstAsync().IsFaulted) return -1;
        try { return result.Result; }
        catch (ArgumentOutOfRangeException e) { return e.ParamName == "index" ? 1 : 2; }
    }

    public static int Validation(int x)
    {
        int flags = 0;
        try { _ = AsyncEnumerable.FirstAsync<int>(null!); }
        catch (ArgumentNullException e) { if (e.ParamName == "source") flags |= 1; }
        try { _ = AsyncEnumerable.Range(int.MaxValue, 2); }
        catch (ArgumentOutOfRangeException e) { if (e.ParamName == "count") flags |= 2; }
        try { _ = AsyncEnumerable.Sequence(2, 3, -1); }
        catch (ArgumentOutOfRangeException e) { if (e.ParamName == "endInclusive") flags |= 4; }
        try { _ = AsyncEnumerable.Range(1, 2).LastAsync((Func<int, bool>)null!); }
        catch (ArgumentNullException e) { if (e.ParamName == "predicate") flags |= 8; }
        var overflow = AsyncEnumerable.Repeat(int.MaxValue, 2).SumAsync();
        return overflow.IsFaulted ? flags ^ x : 0;
    }
}
