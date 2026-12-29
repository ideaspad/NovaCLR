using System;
using System.Collections.Generic;

public static class ListSpan23Cases
{
    public static int Append(int x)
    {
        var list = new List<int>(1);
        list.Add(~x);
        var input = new int[5];
        input[1] = 31;
        input[2] = x;
        input[3] = x + 4;
        CollectionExtensions.AddRange<int>(list, input.AsSpan(1, 3));
        input[2] = 7;
        GC.Collect();
        return list.Capacity + list.Count * 3 + list[0] * 5 + list[1] * 7 + list[2] * 11 + list[3] * 13;
    }

    public static int Insert(int x)
    {
        var list = new List<int>();
        list.Add(3);
        list.Add(5);
        Span<int> values = stackalloc int[3];
        values[0] = ~x;
        values[1] = x;
        values[2] = 19;
        CollectionExtensions.InsertRange<int>(list, 1, values);
        CollectionExtensions.InsertRange<int>(list, 0, values.Slice(1, 1));
        CollectionExtensions.InsertRange<int>(list, list.Count, values.Slice(2));
        int code = list.Capacity;
        for (int i = 0; i < list.Count; ++i) code = 31 * code + list[i];
        return code;
    }

    public static int Copy(int x)
    {
        var list = new List<int>();
        list.Add(41);
        list.Add(x);
        int[] dest = new int[5];
        dest[0] = 7;
        dest[3] = 11;
        CollectionExtensions.CopyTo<int>(list, dest.AsSpan(1, 3));
        Span<int> stack = stackalloc int[2];
        CollectionExtensions.CopyTo<int>(list, stack);
        list[1] = 3;
        return dest[0] + 3 * dest[1] + 7 * dest[2] + 13 * dest[3] + 17 * stack[0] + 19 * stack[1];
    }

    public static int ShortTarget(int x)
    {
        var list = new List<int>();
        list.Add(17);
        list.Add(x);
        var target = new int[1];
        target[0] = x ^ 5;
        try { CollectionExtensions.CopyTo<int>(list, target); }
        catch (ArgumentException) { return target[0]; }
        return -1;
    }

    public static int Empty(int x)
    {
        var list = new List<int>();
        list.Add(x);
        var iter = list.GetEnumerator();
        CollectionExtensions.AddRange<int>(list, default);
        CollectionExtensions.InsertRange<int>(list, 0, default);
        CollectionExtensions.CopyTo<int>(new List<int>(), default);
        return iter.MoveNext() ? iter.Current : 42;
    }

    public static int Changed(int x)
    {
        var list = new List<int>();
        var iter = list.GetEnumerator();
        var values = new int[1];
        values[0] = x;
        if (x > 0) CollectionExtensions.AddRange<int>(list, values);
        else CollectionExtensions.InsertRange<int>(list, 0, values);
        try { iter.MoveNext(); }
        catch (InvalidOperationException) { return list[0] + list.Count; }
        return -1;
    }

    public static int Bounds(int x)
    {
        var list = new List<int>();
        list.Add(x);
        try { CollectionExtensions.InsertRange<int>(list, x < 0 ? -1 : 2, default); }
        catch (ArgumentOutOfRangeException) { return list[0] ^ 13; }
        return -1;
    }

    public static int NullList(int x)
    {
        int mask = 0;
        try { CollectionExtensions.AddRange<int>(null, default); }
        catch (ArgumentNullException) { mask += 1; }
        try { CollectionExtensions.InsertRange<int>(null, -1, default); }
        catch (ArgumentNullException) { mask += 2; }
        try { CollectionExtensions.CopyTo<int>(null, default); }
        catch (ArgumentNullException) { mask += 4; }
        return x ^ mask;
    }
}
