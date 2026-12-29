using System;
using System.Collections.Generic;
using System.Reflection;

public static class Entry
{
    public static int Empty(int x)
    {
        var a = new List<int>();
        return (a.Contains(x) ? 1 : 0) + a.IndexOf(x) * 7 + (a.Remove(x) ? 31 : 0) + a.IndexOf(x, 0, 0);
    }

    public static int Prefix(int x)
    {
        var a = new List<int>(11) { x, ~x, x, 73, x };
        a.Clear();
        a.Add(~x);
        return a.IndexOf(x) + 7 * a.IndexOf(~x) + (a.Contains(73) ? 113 : 0) +
               (a.Remove(x) ? 201 : 0) + 101 * a.Count;
    }

    public static int Slice(int x)
    {
        var a = new List<int>(10) { x, ~x, x, 35, x };
        return a.IndexOf(x) + 7 * a.IndexOf(x, 1) + 31 * a.IndexOf(x, 3, 2) +
               113 * a.IndexOf(x, 3, 1) + 997 * a.IndexOf(x, a.Count, 0) + (a.Contains(x) ? 301 : 0);
    }

    public static int Mutate(int x)
    {
        var a = new List<int>(13) { x, ~x, x, 35, x };
        var alias = a;
        var cursor = a.GetEnumerator();
        if (!cursor.MoveNext() || alias.Remove(777) || !cursor.MoveNext() || cursor.Current != ~x) return -1;
        if (!alias.Remove(x)) return -2;
        try { cursor.MoveNext(); return -3; } catch (InvalidOperationException) { }
        if (a[0] != ~x || a[1] != x || a[2] != 35 || a[3] != x || !a.Remove(35)) return -4;
        return unchecked((a.IndexOf(x) * 31 + a.Count) * 31 + alias.Capacity + a[0]);
    }

    public static int Last(int x)
    {
        var a = new List<int>(3) { ~x, x };
        if (!a.Remove(x) || a.Contains(x) || a.Remove(x)) return -1;
        return a.Count * 31 + a.Capacity + a.IndexOf(~x);
    }

    public static int Blocks(int x)
    {
        var a = new List<int>(145);
        for (int i = 0; i < 131; ++i) a.Add(unchecked(i + x));
        int before = a.IndexOf(unchecked(x + 128));
        int hit = a.IndexOf(unchecked(x + 127), 3, 126);
        int missing = a.IndexOf(~x, 59, 17);
        if (!a.Remove(unchecked(x + 3)) || !a.Contains(unchecked(x + 130))) return -1;
        return unchecked((before * 31 + hit) * 31 + missing + a[3]);
    }

    public static int Plain(int x)
    {
        var a = new List<int>(4) { 8, x, 8 };
        GC.Collect();
        return a.Contains(8) ? a.IndexOf(x) : -1;
    }

    public static int Negative(int x)
    {
        var a = new List<int>(8) { x };
        try { return a.IndexOf(x, x | int.MinValue); }
        catch (ArgumentOutOfRangeException e) { return e.ParamName == "startIndex" ? e.Message.Length : -2; }
    }

    public static int Beyond(int x)
    {
        var a = new List<int>(8) { x };
        try { return a.IndexOf(x, 2); }
        catch (ArgumentOutOfRangeException e) { return e.ParamName == "index" ? e.Message.Length : -2; }
    }

    public static int CountFault(int x)
    {
        var a = new List<int>(8) { x };
        try { return a.IndexOf(x, 1, 1); }
        catch (ArgumentOutOfRangeException e) { return e.ParamName == "count" ? e.Message.Length : -2; }
    }

    public static int Mixed(int x)
    {
        var a = new List<int>(8) { x };
        try { return a.IndexOf(x, -1, -1); }
        catch (ArgumentOutOfRangeException e) { return e.ParamName == "count" ? e.Message.Length : -2; }
    }

    public static int Missing(int x)
    {
        List<int> a = null;
        try { a.Remove(x); return -1; } catch (NullReferenceException) { }
        try { a.Contains(x); return -2; } catch (NullReferenceException) { }
        try { return a.IndexOf(x); } catch (NullReferenceException) { return 79; }
    }

    public static int StartThrow(int x) => new List<int>(7) { x }.IndexOf(3, -1);
    public static int IndexThrow(int x) => new List<int>(7) { x }.IndexOf(3, 2);
    public static int CountThrow(int x) => new List<int>(7) { x }.IndexOf(3, 0, -1);

    public static int ArrayFull(int x)
    {
        int[] a = [x, ~x, x, 17];
        return Array.IndexOf(a, ~x) + 17 * Array.IndexOf(a, x, 1) + 31 * Array.IndexOf(a, x, 1, 1);
    }

    public static int ArrayInvalid(int x)
    {
        int[] a = [x];
        try { return Array.IndexOf(a, x, -1, -1); }
        catch (ArgumentOutOfRangeException e) { return e.ParamName == "startIndex" ? e.Message.Length : -2; }
    }

    public static int ArrayNull(int x)
    {
        try { return Array.IndexOf<int>(null, x); }
        catch (ArgumentNullException e) { return e.ParamName == "array" ? e.Message.Length : -2; }
    }

    public static int ArrayThrow(int x) => Array.IndexOf(new[] { x }, x, 0, 2);

    private static void Matrix()
    {
        var flags = BindingFlags.NonPublic | BindingFlags.Instance;
        var items = typeof(List<int>).GetField("_items", flags);
        var version = typeof(List<int>).GetField("_version", flags);
        foreach (int n in new[] { 0, 1, 2, 3, 4, 5, 7, 8, 9, 12, 15, 16, 17, 31, 32, 33, 63, 64, 65, 127, 128,
                                  129, 255, 256, 257, 511, 512, 513, 1025 })
        foreach (int pos in new HashSet<int> { -1, 0, 1, 2, 3, 4, 5, 6, 7, n / 2, n - 1, n })
        foreach (int op in new[] { 0, 1, 2, 3, 4 })
        {
            var list = new List<int>(n + 3);
            int needle = pos < 0 ? int.MinValue : int.MaxValue;
            for (int i = 0; i < n; ++i) list.Add(i == pos || (i > pos && pos >= 0 && i == n - 1) ? needle : i);
            version.SetValue(list, pos == 1 ? int.MaxValue : pos == 2 ? -1 : n);
            var data = (int[])items.GetValue(list);
            for (int i = n; i < data.Length; ++i) data[i] = needle;
            int start = n > 3 ? 3 : n;
            int length = Math.Max(0, n - start - 1);
            Console.Write($"{op} {n} {version.GetValue(list)} {needle} {start} {length} {string.Join(' ', data)} ");
            int result = op switch
            {
                0 => list.Contains(needle) ? 1 : 0,
                1 => list.Remove(needle) ? 1 : 0,
                2 => list.IndexOf(needle),
                3 => list.IndexOf(needle, start),
                _ => list.IndexOf(needle, start, length)
            };
            if (data != items.GetValue(list)) throw new Exception("unexpected replacement");
            Console.WriteLine($"{result} {list.Count} {version.GetValue(list)} {string.Join(' ', data)}");
        }
    }

    public static void Main(string[] args)
    {
        if (Environment.Version.ToString() != "10.0.14" || IntPtr.Size != 8) throw new Exception();
        Console.Error.WriteLine(typeof(object).Assembly.Location);
        if (args.Length == 1 && args[0] == "matrix") { Matrix(); return; }
        if (args.Length != 0) throw new Exception();
        int[] input = [0, 1, -1, int.MinValue, int.MaxValue];
        foreach (var run in new Converter<int, int>[] { Empty, Prefix, Slice, Mutate, Last, Blocks, Plain, Negative,
            Beyond, CountFault, Mixed, Missing, StartThrow, IndexThrow, CountThrow, ArrayFull, ArrayInvalid,
            ArrayNull, ArrayThrow })
        {
            Console.WriteLine($"Entry\t{run.Method.Name}\t" + string.Join("\t", Array.ConvertAll(input, x => {
                try { return run(x); }
                catch (ArgumentOutOfRangeException e) when (
                    (run == StartThrow && e.ParamName == "startIndex") || (run == IndexThrow && e.ParamName == "index") ||
                    ((run == CountThrow || run == ArrayThrow) && e.ParamName == "count")) { return 0; }
            })));
        }
    }
}
