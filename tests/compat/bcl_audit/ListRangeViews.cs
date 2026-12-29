using System;
using System.Collections.Generic;
using System.Linq;

public static class Entry
{
    private static int Fingerprint(List<int> values)
    {
        int result = values.Count * 31 + values.Capacity;
        for (int i = 0; i < values.Count; ++i)
        {
            result = unchecked(result * 167 + values[i]);
        }
        return result;
    }

    public static int AppendRange(int x)
    {
        var values = new List<int>();
        var cursor = values.GetEnumerator();
        values.AddRange(Enumerable.Range((x & 15) - 7, 5));
        try { cursor.MoveNext(); return -1; }
        catch (InvalidOperationException) { return Fingerprint(values); }
    }

    public static int InsertRange(int x)
    {
        var values = new List<int>(9) { x, 3, ~x };
        values.InsertRange(1, Enumerable.Range(int.MaxValue - 4, 5));
        return Fingerprint(values);
    }

    public static int AppendRepeat(int x)
    {
        var values = new List<int>(1) { ~x };
        values.AddRange(Enumerable.Repeat(x, 7));
        return Fingerprint(values);
    }

    public static int InsertRepeat(int x)
    {
        var values = new List<int>(2) { 9, 31 };
        values.InsertRange(1, Enumerable.Repeat(x, 5));
        return Fingerprint(values);
    }

    public static int Partition(int x)
    {
        var values = new List<int>();
        values.AddRange(Enumerable.Range(11, 9).Skip(2).Take(5));
        values.InsertRange(2, Enumerable.Repeat(x, 9).Take(8).Skip(3));
        return Fingerprint(values);
    }

    public static int LiveList(int x)
    {
        var source = new List<int>(2) { 43, 5 };
        var view = source.AsReadOnly();
        source[0] = x;
        source.Add(7);
        var values = new List<int>(1) { ~x };
        values.AddRange(view);
        source[1] = ~x;
        values.InsertRange(1, view);
        return Fingerprint(values) ^ Fingerprint(source);
    }

    public static int LiveArray(int x)
    {
        int[] source = new int[3];
        source[0] = 11;
        source[1] = 5;
        var view = Array.AsReadOnly(source);
        source[2] = x;
        var values = new List<int>(8) { 19 };
        values.InsertRange(0, view);
        source[0] = ~x;
        source = null;
        GC.Collect();
        values.AddRange(view);
        return Fingerprint(values) ^ view[0];
    }

    public static int AliasGrow(int x)
    {
        var values = new List<int>(3) { x, 5, 11 };
        values.InsertRange(1, values.AsReadOnly());
        return Fingerprint(values);
    }

    public static int AliasSpare(int x)
    {
        var values = new List<int>(8) { x, 5, 11 };
        values.InsertRange(1, values.AsReadOnly());
        return Fingerprint(values);
    }

    public static int AliasAppend(int x)
    {
        var values = new List<int>(3) { 5, x, 11 };
        values.AddRange(values.AsReadOnly());
        return Fingerprint(values);
    }

    public static int Empty(int x)
    {
        var values = new List<int>(1) { x };
        var cursor = values.GetEnumerator();
        values.AddRange(Enumerable.Range(x, 0));
        values.InsertRange(1, Enumerable.Repeat(x, 0));
        values.AddRange(new List<int>().AsReadOnly());
        values.InsertRange(0, Array.AsReadOnly(new int[0]));
        values.AddRange(Enumerable.Range(1, 3).Skip(9));
        return cursor.MoveNext() ? cursor.Current ^ values.Capacity : -1;
    }

    public static int Guards(int x)
    {
        var values = new List<int>(1) { x };
        var cursor = values.GetEnumerator();
        int flags = 0;
        try { values.InsertRange(-1, Enumerable.Repeat(x, int.MaxValue)); }
        catch (ArgumentOutOfRangeException e) { if (e.ParamName == "index") flags |= 1; }
        try { values.InsertRange(2, values.AsReadOnly()); }
        catch (ArgumentOutOfRangeException e) { if (e.ParamName == "index") flags |= 2; }
        try { values.InsertRange(-1, null); }
        catch (ArgumentNullException e) { if (e.ParamName == "collection") flags |= 4; }
        if (cursor.MoveNext() && cursor.Current == x) flags |= 8;
        values.AddRange(Enumerable.Repeat(x, 5));
        return Fingerprint(values) ^ flags;
    }

    public static int Overflow(int x)
    {
        var values = new List<int>(1) { x };
        try { values.AddRange(Enumerable.Repeat(x, int.MaxValue)); return -1; }
        catch (OverflowException) { return Fingerprint(values); }
    }

    public static int OverflowInsert(int x)
    {
        var values = new List<int>(1) { x };
        try { values.InsertRange(0, Enumerable.Repeat(x, int.MaxValue)); return -1; }
        catch (OverflowException) { return Fingerprint(values); }
    }

    public static int EscapedOverflow(int x)
    {
        var values = new List<int>(1) { x };
        values.InsertRange(1, Enumerable.Repeat(x, int.MaxValue));
        return -1;
    }

    public static int Escapes(int x)
    {
        var values = new List<int>(1) { x };
        values.InsertRange(2, Enumerable.Range(3, 4));
        return -1;
    }

    public static int Recovery(int x)
    {
        var values = new List<int>();
        values.AddRange(Enumerable.Repeat(x, 5));
        values.InsertRange(0, Array.AsReadOnly(new int[] { ~x }));
        return Fingerprint(values);
    }

    public static void Main()
    {
        if (Environment.Version.ToString() != "10.0.14" || IntPtr.Size != 8) throw new Exception();
        Console.Error.WriteLine(typeof(object).Assembly.Location);
        int[] inputs = [0, 1, -1, int.MinValue, int.MaxValue];
        Converter<int, int>[] methods = [
            AppendRange, InsertRange, AppendRepeat, InsertRepeat, Partition, LiveList, LiveArray,
            AliasGrow, AliasSpare, AliasAppend, Empty, Guards, Overflow, OverflowInsert, EscapedOverflow, Escapes, Recovery
        ];
        foreach (var run in methods)
        {
            var outputs = Array.ConvertAll(inputs, x =>
            {
                try { return run(x); }
                catch (OverflowException) when (run == EscapedOverflow) { return 0; }
                catch (ArgumentOutOfRangeException e) when (run == Escapes && e.ParamName == "index") { return 0; }
            });
            Console.WriteLine($"Entry\t{run.Method.Name}\t" + string.Join("\t", outputs));
        }
    }
}
