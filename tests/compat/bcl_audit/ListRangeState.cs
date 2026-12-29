using System;
using System.Collections;
using System.Collections.Generic;
using System.Linq;

sealed class Source : IEnumerable<int>, IEnumerator<int>
{
    readonly int mode;
    readonly int seed;
    int count;
    public int Trace;

    public Source(int x, int m) { seed = x; mode = m; }
    public IEnumerator<int> GetEnumerator()
    {
        Trace = Trace * 7 + 1;
        if (mode == 1) throw new ArgumentException();
        return this;
    }
    IEnumerator IEnumerable.GetEnumerator() => GetEnumerator();
    public bool MoveNext()
    {
        Trace = Trace * 7 + 2;
        ++count;
        if ((mode == 2 && count == 1) || ((mode == 3 || mode == 7) && count == 3))
            throw new ArgumentException();
        return count <= 3;
    }
    public int Current
    {
        get
        {
            Trace = Trace * 7 + 3;
            if ((mode == 4 && count == 1) || (mode == 5 && count == 2))
                throw new ArgumentException();
            return seed + count;
        }
    }
    object IEnumerator.Current => Current;
    public void Reset() => throw new NotSupportedException();
    public void Dispose()
    {
        Trace = Trace * 7 + 4;
        if (mode == 6 || mode == 7) throw new InvalidOperationException();
    }

    public bool Matches(int x)
    {
        Trace = Trace * 7 + x;
        ++count;
        if (mode == 8) GC.Collect();
        if (mode == 11)
        {
            var nested = new List<int>();
            nested.AddRange(new int[] { seed });
            Trace ^= nested[0];
        }
        if (count == mode) throw new ArgumentException();
        return mode != 9 && (mode != 10 || count == 3);
    }

    public int Map(int x)
    {
        Trace = Trace * 7 + x;
        if (++count == mode) throw new ArgumentException();
        return x + seed;
    }
}

public static class Entry
{
    static int Fingerprint(List<int> values)
    {
        int result = values.Count * 31 + values.Capacity;
        for (int i = 0; i < values.Count; ++i)
            result = unchecked(result * 167 + values[i]);
        return result;
    }



    static int Run(List<int> values, IEnumerable<int> items, int index, bool append, Source probe)
    {
        var cursor = values.GetEnumerator();
        cursor.MoveNext();
        int flags = 0;
        try
        {
            if (items == null)
            {
                if (append) values.AddRange(probe);
                else values.InsertRange(index, probe);
            }
            else if (append) values.AddRange(items);
            else values.InsertRange(index, items);
        }
        catch (ArgumentOutOfRangeException e) { flags = e.ParamName == "index" ? 1 : 2; }
        catch (ArgumentException) { flags = 3; }
        catch (InvalidOperationException) { flags = 4; }

        flags = flags * 41 + cursor.Current;
        try { flags = flags * 67 + (cursor.MoveNext() ? cursor.Current : 61); }
        catch (InvalidOperationException) { flags = flags * 71 + cursor.Current; }
        flags = (flags * 73) ^ probe.Trace;
        flags = flags * 79 + Fingerprint(values);
        var next = values.GetEnumerator();
        int last = 0;
        while (next.MoveNext()) last = last * 83 + next.Current;
        values.InsertRange(1, new int[] { 17 });
        return (flags * 89 + last) ^ Fingerprint(values);
    }

    public static int SelfAppend(int x)
    {
        var values = new List<int>((x & 1) == 0 ? 3 : 9) { 17, x, -31 };
        return Run(values, values, 0, true, new Source(x, 0));
    }
    public static int SelfInsert(int x)
    {
        var values = new List<int>((x & 1) == 0 ? 3 : 9) { 17, x, -31 };
        return Run(values, values, (x & 3) ^ 2, false, new Source(x, 0));
    }
    public static int SharedAppend(int x)
    {
        var values = new List<int>((x & 1) == 0 ? 3 : 9) { 17, x, -31 };
        return Run(values, values.AsReadOnly(), 0, true, new Source(x, 0));
    }
    public static int SharedInsert(int x)
    {
        var values = new List<int>((x & 1) == 0 ? 3 : 9) { 17, x, -31 };
        return Run(values, values.AsReadOnly(), (x & 3) ^ 2, false, new Source(x, 0));
    }
    public static int PartitionAppend(int x)
    {
        var values = new List<int>((x & 1) == 0 ? 3 : 9) { 17, x, -31 };
        return Run(values, values.Skip(1), 0, true, new Source(x, 0));
    }
    public static int PartitionInsert(int x)
    {
        var values = new List<int>((x & 1) == 0 ? 3 : 9) { 17, x, -31 };
        return Run(values, values.Take(2), 1, false, new Source(x, 0));
    }
    public static int Negative(int x)
    {
        var values = new List<int>((x & 1) == 0 ? 3 : 9) { 17, x, -31 };
        return Run(values, values.AsReadOnly(), x | int.MinValue, false, new Source(x, 0));
    }
    static int Fault(int x, int mode, bool append, int index)
    {
        var probe = new Source(x, mode);
        return Run(new List<int>((x & 1) == 0 ? 3 : 9) { 17, x, -31 }, null, index, append, probe);
    }
    public static int NegativeOpen(int x) => Fault(x, 1, false, x | int.MinValue);
    public static int ThrowOpen(int x) => Fault(x, 1, true, 1);
    public static int ThrowFirstMove(int x) => Fault(x, 2, false, 2);
    public static int ThrowNextMove(int x) => Fault(x, 3, true, 1);
    public static int ThrowFirstRead(int x) => Fault(x, 4, true, 1);
    public static int ThrowNextRead(int x) => Fault(x, 5, false, 1);
    public static int ThrowDispose(int x) => Fault(x, 6, true, 1);
    public static int ThrowMasked(int x) => Fault(x, 7, false, 2);

    public static int AliasFilter(int x)
    {
        var values = new List<int>((x & 1) == 0 ? 3 : 9) { 17, x, -31 };
        var probe = new Source(x, 0);
        return Run(values, values.Where(probe.Matches), 0, true, probe);
    }
    public static int LastFilter(int x)
    {
        var values = new List<int>((x & 1) == 0 ? 3 : 9) { 17, x, -31 };
        var probe = new Source(x, 10);
        return Run(values, values.Where(probe.Matches), 1, false, probe);
    }
    public static int AliasSelect(int x)
    {
        var values = new List<int>((x & 1) == 0 ? 3 : 9) { 17, x, -31 };
        var probe = new Source(x, 0);
        return Run(values, values.Select(probe.Map), 2, false, probe);
    }
    public static int FirstFilter(int x)
    {
        var probe = new Source(x, 1);
        return Run(new List<int>((x & 1) == 0 ? 3 : 9) { 17, x, -31 }, new List<int>(3) { 17, ~x, -31 }.Where(probe.Matches), 2, false, probe);
    }
    public static int NextFilter(int x)
    {
        var probe = new Source(x, 3);
        return Run(new List<int>((x & 1) == 0 ? 3 : 9) { 17, x, -31 }, new List<int>(3) { 17, ~x, -31 }.Where(probe.Matches), 0, true, probe);
    }
    public static int NextSelect(int x)
    {
        var probe = new Source(x, 2);
        return Run(new List<int>((x & 1) == 0 ? 3 : 9) { 17, x, -31 }, new List<int>(3) { 17, ~x, -31 }.Select(probe.Map), 1, false, probe);
    }
    public static int SkipFilter(int x)
    {
        var probe = new Source(x, 9);
        var values = new List<int>((x & 1) == 0 ? 3 : 9) { 17, x, -31 };
        return Run(values, values.Where(probe.Matches), 0, true, probe);
    }
    public static int CollectFilter(int x)
    {
        var probe = new Source(x, 8);
        return Run(new List<int>((x & 1) == 0 ? 3 : 9) { 17, x, -31 }, new List<int>(3) { 17, ~x, -31 }.Where(probe.Matches), 1, false, probe);
    }
    public static int NegativeFilter(int x)
    {
        var probe = new Source(x, 1);
        return Run(new List<int>((x & 1) == 0 ? 3 : 9) { 17, x, -31 }, new List<int>(3) { 17, ~x, -31 }.Where(probe.Matches), x | int.MinValue, false, probe);
    }
    public static int ReentrantFilter(int x)
    {
        var probe = new Source(x, 11);
        return Run(new List<int>(1) { x }, Enumerable.Range(-2, 3).Where(probe.Matches), 1, true, probe);
    }
    public static int DelayedFilter(int x)
    {
        var probe = new Source(x, 2);
        var values = new List<int>(3) { x, 83, ~x };
        return Run(values, Enumerable.Range(4, 5).Where(probe.Matches), 2, false, probe);
    }
    public static int PartitionFilter(int x)
    {
        var probe = new Source(x, 3);
        var values = new List<int>(3) { x, 17, ~x };
        return Run(values, new int[] { 1, 2, 3, 4 }.Where(probe.Matches).Skip(1), 1, true, probe);
    }
    public static int Recovery(int x)
    {
        var values = new List<int>((x & 1) == 0 ? 3 : 9) { 17, x, -31 };
        return Run(values, new int[] { x }, 0, false, new Source(x, 0));
    }

    public static void Main()
    {
        if (Environment.Version.ToString() != "10.0.14" || IntPtr.Size != 8) throw new Exception();
        Console.Error.WriteLine(typeof(object).Assembly.Location);
        int[] inputs = [0, 1, -1, int.MinValue, int.MaxValue];
        Converter<int, int>[] methods = [
            SelfAppend, SelfInsert, SharedAppend, SharedInsert, PartitionAppend, PartitionInsert,
            Negative, NegativeOpen, ThrowOpen, ThrowFirstMove, ThrowNextMove, ThrowFirstRead,
            ThrowNextRead, ThrowDispose, ThrowMasked, AliasFilter, LastFilter, AliasSelect,
            FirstFilter, NextFilter, NextSelect, SkipFilter, CollectFilter, NegativeFilter,
            ReentrantFilter, DelayedFilter, PartitionFilter, Recovery
        ];
        foreach (var run in methods)
            Console.WriteLine($"Entry\t{run.Method.Name}\t" + string.Join("\t", Array.ConvertAll(inputs, run)));
    }
}
