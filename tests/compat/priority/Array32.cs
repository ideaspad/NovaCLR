using System;

public static class Array32Cases
{
    public static int ShapeSnapshot(int x)
    {
        int[] lengths = new int[2];
        lengths[0] = 2;
        lengths[1] = 3;
        Array a = Array.CreateInstance(typeof(int), lengths);
        lengths[0] = 1;
        lengths[1] = 2;
        a.SetValue(x, lengths);
        a.SetValue(~x, 0L, 2L);
        GC.Collect();
        return unchecked(a.Rank + 3 * a.GetLength(0) + 5 * (int)a.GetLongLength(1)
            + 7 * (int)a.GetValue(1, 2) + 11 * (int)a.GetValue(0, 2));
    }

    public static int WideShape(int x)
    {
        long[] sizes = new long[4];
        for (int i = 0; i < 4; ++i) sizes[i] = i + 1;
        Array a = Array.CreateInstance(typeof(int), sizes);
        int[] at = new int[4];
        for (int i = 0; i < 4; ++i)
        {
            sizes[i] = sizes[i] - 1;
            at[i] = (int)sizes[i];
        }
        a.SetValue(x, sizes);
        int result = (int)a.GetValue(at);
        sizes[2] = 0;
        a.SetValue(~x, sizes);
        GC.Collect();
        return unchecked(31 * result + (int)a.GetValue(sizes) + (int)a.LongLength + a.Rank);
    }

    public static int LowerBounds(int x)
    {
        int[] sizes = new int[2];
        sizes[0] = 2;
        sizes[1] = 3;
        int[] lower = new int[2];
        lower[0] = -2;
        lower[1] = 7;
        Array a = Array.CreateInstance(typeof(int), sizes, lower);
        a.SetValue(x, lower);
        lower[0]++;
        lower[1] += 2;
        a.SetValue(~x, lower);
        sizes[1] = 0;
        a.Initialize();
        GC.Collect();
        return unchecked((int)a.GetValue(-2, 7) + (int)a.GetValue(-1L, 9L) * 5
            + a.GetLowerBound(0) * 11 + a.GetUpperBound(0) * 13
            + a.GetLowerBound(1) * 17 + a.GetUpperBound(1) * 19);
    }

    public static int EnumerateRows(int x)
    {
        int[] lengths = new int[2];
        lengths[0] = 2;
        lengths[1] = 3;
        int[] lower = new int[2];
        lower[0] = 3;
        lower[1] = -5;
        Array a = Array.CreateInstance(typeof(int), lengths, lower);
        for (int i = 0; i < a.Length; ++i)
            a.SetValue(i ^ x, 3 + i / 3, -5 + i % 3);
        var it = a.GetEnumerator();
        int result = 0;
        try { _ = it.Current; } catch (InvalidOperationException) { result ^= 1; }
        GC.Collect();
        while (it.MoveNext()) result = unchecked(result * 31 + (int)it.Current);
        try { _ = it.Current; } catch (InvalidOperationException) { result ^= 2; }
        it.Reset();
        a.SetValue(~x, 3, -5);
        return it.MoveNext() ? result ^ (int)it.Current : -1;
    }

    public static int FirstDimensionOnly(int x)
    {
        int[] lengths = new int[1];
        lengths[0] = 2;
        int[] lower = new int[1];
        lower[0] = x < 0 ? int.MinValue : int.MaxValue - 1;
        Array a = Array.CreateInstance(typeof(int), lengths, lower);
        a.SetValue(x, lower[0]);
        a.SetValue(~x, lower[0] + 1);
        int result = unchecked((int)a.GetValue(lower) * 31 + (int)a.GetValue(lower[0] + 1));
        try { _ = a.GetValue(0); } catch (IndexOutOfRangeException) { result ^= 1; }
        try { a.SetValue(17, unchecked(lower[0] + 2)); }
        catch (IndexOutOfRangeException) { result ^= 2; }
        return result ^ a.GetLowerBound(0) ^ a.GetUpperBound(0);
    }

    public static int TypedVector(int x)
    {
        int[] lengths = new int[1];
        lengths[0] = 5;
        Array a = Array.CreateInstance(typeof(int), lengths, new int[1]);
        var data = (int[])a;
        var view = new ArraySegment<int>(data, 1, 3);
        view[0] = x;
        a.SetValue(~x, 3);
        ReadOnlyMemory<int> memory = data;
        GC.Collect();
        return unchecked((int)a.GetValue(1) + view[2] * 31 + memory.Span[3] + a.Length);
    }

    public static int RejectVectorCast(int x)
    {
        int[] sizes = new int[2];
        sizes[0] = 1;
        sizes[1] = 2;
        Array a = Array.CreateInstance(typeof(int), sizes);
        if (a is int[]) return -1;
        try { _ = (int[])a; } catch (InvalidCastException) { x ^= 13; }
        sizes = new int[1];
        sizes[0] = 2;
        Array b = Array.CreateInstance(typeof(int), sizes, sizes);
        if (b is int[]) return -2;
        try { _ = (int[])b; } catch (InvalidCastException) { x ^= 7; }
        return x;
    }

    public static int EmptyDimensions(int x)
    {
        int[] lengths = new int[3];
        lengths[0] = 3;
        lengths[2] = 5;
        int[] lower = new int[3];
        lower[1] = int.MinValue;
        Array a = Array.CreateInstance(typeof(int), lengths, lower);
        var it = a.GetEnumerator();
        int result = x ^ a.GetLowerBound(1) ^ a.GetUpperBound(1) ^ a.Length;
        if (it.MoveNext()) return -1;
        it.Reset();
        try { _ = it.Current; } catch (InvalidOperationException) { result ^= 256; }
        try { a.SetValue(x, lower); } catch (IndexOutOfRangeException) { result ^= 512; }
        return result;
    }

    public static int ShapeErrors(int x)
    {
        int[] sizes = new int[2];
        int[] bounds = new int[2];
        sizes[1] = 2;
        bounds[1] = int.MaxValue;
        try { _ = Array.CreateInstance(typeof(int), sizes, bounds); }
        catch (ArgumentOutOfRangeException) { x ^= 1; }
        try { _ = Array.CreateInstance(typeof(int), sizes, null); }
        catch (ArgumentNullException) { x ^= 2; }
        try { _ = Array.CreateInstance(typeof(int), sizes, new int[1]); }
        catch (ArgumentException) { x ^= 4; }
        try { _ = Array.CreateInstance(typeof(int), new int[33]); }
        catch (TypeLoadException) { x ^= 8; }
        try { _ = Array.CreateInstance(typeof(int), new long[33]); }
        catch (TypeLoadException) { x ^= 16; }
        return x;
    }

    public static int MaxRank(int x)
    {
        int[] sizes = new int[32];
        for (int i = 0; i < sizes.Length; ++i) sizes[i] = 1;
        Array a = Array.CreateInstance(typeof(int), sizes);
        a.SetValue(x, new int[32]);
        GC.Collect();
        return (int)a.GetValue(new long[32]) ^ a.GetLength(31) ^ a.Rank ^ a.Length;
    }
}