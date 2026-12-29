using System;
using System.Collections.Generic;
using System.Reflection;

public static class Entry
{
    private static int visits;
    private static bool Even(int v) { ++visits; return (v & 1) == 0; }
    private static bool Three(int v) { ++visits; return v == 3; }
    private static bool Reject(int v) { ++visits; return false; }
    private static bool Stop(int v)
    {
        ++visits;
        if (v == 4) throw new InvalidOperationException();
        return (v & 1) == 0;
    }

    public static int Scan(int x)
    {
        var a = new List<int>(15) { 1, 2, 3, 3, 4, 5, x };
        visits = 0;
        var match = new Predicate<int>(Three);
        int i = a.FindIndex(match);
        int j = a.FindIndex(3, match);
        int k = a.FindIndex(4, 2, match);
        return ((i * 17 + j) * 17 + k) * 17 + visits;
    }

    public static int ReverseScan(int x)
    {
        var a = new List<int>(15) { 1, 2, 3, 3, 4, 5, x };
        visits = 0;
        var match = new Predicate<int>(Three);
        return ((a.FindLastIndex(match) * 17 + a.FindLastIndex(2, match)) * 17 +
                a.FindLastIndex(5, 2, match)) * 17 + visits;
    }

    public static int Boolean(int x)
    {
        var a = new List<int>(6) { 1, 3, x };
        visits = 0;
        var match = new Predicate<int>(Three);
        return (a.Exists(match) ? 100 : 0) + (a.TrueForAll(match) ? 10 : 0) + visits;
    }

    public static int Values(int x)
    {
        var a = new List<int>(7) { 1, 2, x, 4 };
        visits = 0;
        var match = new Predicate<int>(Even);
        var skip = new Predicate<int>(Reject);
        return a.Find(match) + 17 * a.FindLast(match) + 31 * a.Find(skip) + 53 * a.FindLast(skip) + visits;
    }

    public static int Empty(int x)
    {
        var a = new List<int>(8);
        visits = 0;
        var match = new Predicate<int>(Even);
        return a.FindIndex(match) + a.FindLastIndex(match) + a.RemoveAll(match) +
               (a.TrueForAll(match) ? 31 : 0) + (a.Exists(match) ? 113 : 0) + visits;
    }

    public static int Compact(int x)
    {
        var a = new List<int>(11) { 2, 3, 4, 5, 6, 7, x };
        var alias = a;
        visits = 0;
        var cursor = a.GetEnumerator();
        if (!cursor.MoveNext() || a.RemoveAll(new Predicate<int>(Reject)) != 0 || !cursor.MoveNext()) return -1;
        int removed = alias.RemoveAll(new Predicate<int>(Even));
        try { cursor.MoveNext(); return -2; } catch (InvalidOperationException) { }
        return ((removed * 17 + a.Count) * 17 + visits) * 17 + a[0] + a[1] + a[2] + a.Capacity;
    }

    public static int Partial(int x)
    {
        var a = new List<int>(11) { 2, 3, 4, 5, x };
        var cursor = a.GetEnumerator();
        visits = 0;
        try { a.RemoveAll(new Predicate<int>(Stop)); return -1; }
        catch (InvalidOperationException)
        {
            if (!cursor.MoveNext() || cursor.Current != 3) return -2;
            return a.Count * 10000 + a[0] * 1000 + a[1] * 100 + a[2] * 10 + visits;
        }
    }

    private sealed class Worker
    {
        public List<int> Items;
        public int Calls;
        public bool Grow(int v)
        {
            ++Calls;
            if (Calls == 1) { Items.Add(8); Items.Add(9); GC.Collect(); }
            return (v & 1) == 0;
        }
        public bool Replace(int v)
        {
            ++Calls;
            if (Calls == 1) { Items.Clear(); Items.Add(17); GC.Collect(); }
            return v == 3;
        }
        public bool Nested(int v)
        {
            ++Calls;
            return Items.FindIndex(new Predicate<int>(Three)) >= 0 && v == 3;
        }
        public bool Shrink(int v)
        {
            Items.Clear();
            Items.Capacity = 0;
            return false;
        }
    }

    public static int ReenterRemove(int x)
    {
        var a = new List<int>(3) { 1, 2, 3 };
        var worker = new Worker { Items = a };
        int removed = a.RemoveAll(new Predicate<int>(worker.Grow));
        return removed * 10000 + worker.Calls * 1000 + a.Count * 100 + a[0] + a[1] + a[2];
    }

    public static int ReenterFind(int x)
    {
        var a = new List<int>(5) { 1, 2, 3 };
        var worker = new Worker { Items = a };
        int answer = a.FindIndex(new Predicate<int>(worker.Replace));
        return answer * 1000 + worker.Calls * 100 + a.Count * 10 + a[0];
    }

    public static int ReenterNested(int x)
    {
        var a = new List<int> { 1, 2, 3 };
        var worker = new Worker { Items = a };
        visits = 0;
        int answer = a.FindIndex(new Predicate<int>(worker.Nested));
        return answer * 1000 + worker.Calls * 100 + visits;
    }

    public static int ReenterShrink(int x)
    {
        var a = new List<int> { 1, 2, 3 };
        var worker = new Worker { Items = a };
        try { return a.FindIndex(new Predicate<int>(worker.Shrink)); }
        catch (IndexOutOfRangeException) { return 19 + a.Count; }
    }

    public static int Multi(int x)
    {
        var a = new List<int> { 1, 2, 3 };
        visits = 0;
        var match = new Predicate<int>(Even) + new Predicate<int>(Three);
        return a.FindIndex(match) * 10 + visits;
    }

    public static int BadStart(int x)
    {
        var a = new List<int> { x };
        try { return a.FindIndex(-1, null); }
        catch (ArgumentOutOfRangeException e) { return e.ParamName == "startIndex" ? e.Message.Length : -1; }
    }

    public static int BadCount(int x)
    {
        var a = new List<int> { x };
        try { return a.FindIndex(1, 1, null); }
        catch (ArgumentOutOfRangeException e) { return e.ParamName == "count" ? e.Message.Length : -1; }
    }

    public static int NullMatch(int x)
    {
        var a = new List<int> { x };
        try { return a.RemoveAll(null); }
        catch (ArgumentNullException e) { return e.ParamName == "match" ? e.Message.Length : -1; }
    }

    public static int ReverseNull(int x)
    {
        var a = new List<int> { x };
        try { return a.FindLastIndex(4, -1, null); }
        catch (ArgumentNullException e) { return e.ParamName == "match" ? e.Message.Length : -1; }
    }

    public static int NullList(int x)
    {
        List<int> a = null;
        try { return a.FindIndex(null); }
        catch (NullReferenceException) { return x; }
    }

    public static int UserThrow(int x) => new List<int> { 4, x }.FindIndex(new Predicate<int>(Stop));
    public static int MatchThrow(int x) => new List<int> { x }.FindIndex(null);
    public static int RangeThrow(int x) => new List<int> { x }.FindLastIndex(1, new Predicate<int>(Even));

    public static int ReverseValue(int x)
    {
        var a = new List<int>(10) { 1, x, 3, 1, 5, x, 1 };
        return (a.LastIndexOf(x) * 17 + a.LastIndexOf(x, 4)) * 17 + a.LastIndexOf(x, 3, 2);
    }

    public static int ReverseArray(int x)
    {
        int[] a = { x, 2, 3, x, 5, 2 };
        return (Array.LastIndexOf(a, x) * 17 + Array.LastIndexOf(a, x, 2)) * 17 +
               Array.LastIndexOf(a, x, 4, 2);
    }

    public static int ReverseEmpty(int x)
    {
        var a = new List<int>(6);
        return a.LastIndexOf(x) + a.LastIndexOf(x, -1) + a.LastIndexOf(x, 5, -8) + Array.LastIndexOf(new int[0], x);
    }

    public static int ReverseBounds(int x)
    {
        var a = new List<int> { x };
        try { return a.LastIndexOf(x, 1); }
        catch (ArgumentOutOfRangeException e) { return e.ParamName == "index" ? e.Message.Length : -1; }
    }

    public static int ReverseNegative(int x)
    {
        var a = new List<int> { x };
        try { return a.LastIndexOf(x, -1, 1); }
        catch (ArgumentOutOfRangeException e) { return e.ParamName == "index" ? e.Message.Length : -1; }
    }

    public static int ReverseCount(int x)
    {
        var a = new List<int> { x };
        try { return a.LastIndexOf(x, 0, -1); }
        catch (ArgumentOutOfRangeException e) { return e.ParamName == "count" ? e.Message.Length : -1; }
    }

    public static int ReverseBeyond(int x)
    {
        var a = new List<int> { x };
        try { return a.LastIndexOf(x, 0, 2); }
        catch (ArgumentOutOfRangeException e) { return e.ParamName == "count" ? e.Message.Length : -1; }
    }

    public static int ReverseHigh(int x)
    {
        var a = new List<int> { x };
        try { return a.LastIndexOf(x, 1, 1); }
        catch (ArgumentOutOfRangeException e) { return e.ParamName == "index" ? e.Message.Length : -1; }
    }

    public static int ReverseArrayNull(int x)
    {
        try { return Array.LastIndexOf<int>(null, x, 1); }
        catch (ArgumentNullException e) { return e.ParamName == "array" ? e.Message.Length : -1; }
    }

    private static void Matrix()
    {
        var version = typeof(List<int>).GetField("_version", BindingFlags.Instance | BindingFlags.NonPublic);
        var items = typeof(List<int>).GetField("_items", BindingFlags.Instance | BindingFlags.NonPublic);
        foreach (int n in new[] { 0, 1, 2, 3, 4, 5, 7, 8, 9, 12, 15, 16, 17, 31, 32, 33, 63, 64, 65, 127, 128,
                                  129, 255, 256, 257, 511, 512, 513, 1025 })
        for (int mode = 0; mode < 5; ++mode)
        for (int op = 0; op < 14; ++op)
        {
            var list = new List<int>(n + 3);
            int needle = mode == 0 ? int.MaxValue : mode == 1 ? int.MinValue : mode == 2 ? 5 : mode == 3 ? n : 3;
            for (int i = 0; i < n; ++i)
                list.Add(i % 7 == 5 ? int.MinValue : i == n - 1 && mode == 0 ? needle : i + 2);
            version.SetValue(list, mode == 0 ? int.MaxValue : mode == 2 ? -1 : n);
            var data = (int[])items.GetValue(list);
            for (int i = n; i < data.Length; ++i) data[i] = needle;
            bool reverse = op >= 4;
            int start = reverse ? n == 0 ? -1 : Math.Max(0, n - 1 - mode) : Math.Min(mode, n);
            int length = Math.Max(0, (reverse ? start + 1 : n - start) - 1);
            int calls = 0, hash = 0, error = 0, result = 0;
            Predicate<int> match = v =>
            {
                ++calls;
                hash = unchecked(hash * 31 + v);
                if (mode == 3 && calls == 3) throw new InvalidOperationException();
                return mode == 0 || (mode == 2 || mode == 3) && (v & 1) == 0 || mode == 4 && v == int.MinValue;
            };
            Console.Write($"{op} {mode} {n} {version.GetValue(list)} {needle} {start} {length} {string.Join(' ', data)} ");
            try
            {
                result = op switch
                {
                    0 => list.RemoveAll(match),
                    1 => list.FindIndex(match),
                    2 => list.FindIndex(start, match),
                    3 => list.FindIndex(start, length, match),
                    4 => list.FindLastIndex(match),
                    5 => list.FindLastIndex(start, match),
                    6 => list.FindLastIndex(start, length, match),
                    7 => list.Exists(match) ? 1 : 0,
                    8 => list.TrueForAll(match) ? 1 : 0,
                    9 => list.Find(match),
                    10 => list.FindLast(match),
                    11 => list.LastIndexOf(needle),
                    12 => list.LastIndexOf(needle, start),
                    _ => list.LastIndexOf(needle, start, length)
                };
            }
            catch (InvalidOperationException) { error = 1; }
            if (data != items.GetValue(list)) throw new Exception("unexpected replacement");
            Console.WriteLine($"{result} {error} {calls} {hash} {list.Count} {version.GetValue(list)} {string.Join(' ', data)}");
        }
    }

    public static void Main(string[] args)
    {
        if (Environment.Version.ToString() != "10.0.14" || IntPtr.Size != 8) throw new Exception();
        Console.Error.WriteLine(typeof(object).Assembly.Location);
        if (args.Length == 1 && args[0] == "matrix") { Matrix(); return; }
        if (args.Length != 0) throw new Exception();
        int[] input = [0, 1, -1, int.MinValue, int.MaxValue];
        foreach (var run in new Converter<int, int>[] { Scan, ReverseScan, Boolean, Values, Empty, Compact,
            Partial, ReenterRemove, ReenterFind, ReenterNested, ReenterShrink, Multi, BadStart, BadCount,
            NullMatch, ReverseNull, NullList, UserThrow, MatchThrow, RangeThrow, ReverseValue, ReverseArray,
            ReverseEmpty, ReverseBounds, ReverseNegative, ReverseCount, ReverseBeyond, ReverseHigh, ReverseArrayNull })
        {
            Console.WriteLine($"Entry\t{run.Method.Name}\t" + string.Join("\t", Array.ConvertAll(input, x => {
                try { return run(x); }
                catch (InvalidOperationException) when (run == UserThrow) { return 0; }
                catch (ArgumentNullException e) when (run == MatchThrow && e.ParamName == "match") { return 0; }
                catch (ArgumentOutOfRangeException e) when (run == RangeThrow && e.ParamName == "startIndex") { return 0; }
            })));
        }
    }
}
