using System;

public static class ArrayProbe
{
    private static int[] Source()
    {
        var a = new int[5];
        a[0] = 1;
        a[1] = 2;
        a[2] = 3;
        a[3] = 4;
        a[4] = 5;
        return a;
    }

    private static int Pack(int[] a) =>
        a[0] * 10000 + a[1] * 1000 + a[2] * 100 + a[3] * 10 + a[4];

    public static int Prefix(int count)
    {
        var destination = new int[5];
        Array.Copy(Source(), destination, count);
        return Pack(destination);
    }

    public static int Separate(int from, int to, int count)
    {
        var destination = new int[5];
        Array.Copy(Source(), from, destination, to, count);
        return Pack(destination);
    }

    public static int Overlap(int from, int to, int count)
    {
        var a = Source();
        Array.Copy(a, from, a, to, count);
        return Pack(a);
    }

    public static int ClearRange(int index, int count)
    {
        var a = Source();
        Array.Clear(a, index, count);
        return Pack(a);
    }

    public static int ClearAll()
    {
        var a = Source();
        Array.Clear(a);
        return Pack(a);
    }

    public static int CopyEmpty(int count)
    {
        Array.Copy(new int[0], new int[0], count);
        return 0;
    }

    public static int ClearEmpty(int index, int count)
    {
        Array.Clear(new int[0], index, count);
        return 0;
    }

    public static int NullSource(int count)
    {
        Array.Copy(null, Source(), count);
        return 0;
    }

    public static int NullDestination(int count)
    {
        Array.Copy(Source(), null, count);
        return 0;
    }

    public static int NullSourceRange(int index, int count)
    {
        Array.Copy(null, index, Source(), 0, count);
        return 0;
    }

    public static int NullDestinationRange(int index, int count)
    {
        Array.Copy(Source(), index, null, 0, count);
        return 0;
    }

    public static int NullClearRange(int index, int count)
    {
        Array.Clear(null, index, count);
        return 0;
    }

    public static int NullClear()
    {
        Array.Clear(null);
        return 0;
    }

    public static int ReverseAll()
    {
        var a = Source();
        Array.Reverse(a);
        return Pack(a);
    }

    public static int ReverseRange(int index, int count)
    {
        var a = Source();
        Array.Reverse(a, index, count);
        return Pack(a);
    }

    public static int ReverseArrayAll()
    {
        var a = Source();
        Array.Reverse((Array)a);
        return Pack(a);
    }

    public static int ReverseArrayRange(int index, int count)
    {
        var a = Source();
        Array.Reverse((Array)a, index, count);
        return Pack(a);
    }

    public static int ReverseEmpty(int index, int count)
    {
        Array.Reverse(new int[0], index, count);
        return 0;
    }

    public static int ReverseArrayEmpty(int index, int count)
    {
        Array.Reverse((Array)new int[0], index, count);
        return 0;
    }

    public static int ReverseNull()
    {
        Array.Reverse((int[])null);
        return 0;
    }

    public static int ReverseArrayNull()
    {
        Array.Reverse((Array)null);
        return 0;
    }

    public static int ReverseNullRange(int index, int count)
    {
        Array.Reverse((int[])null, index, count);
        return 0;
    }

    public static int ReverseArrayNullRange(int index, int count)
    {
        Array.Reverse((Array)null, index, count);
        return 0;
    }

    private static int[] CachedEmpty() => Array.Empty<int>();

    public static int EmptyIdentity()
    {
        var a = Array.Empty<int>();
        if (a != CachedEmpty()) return -1;
        if (a == new int[0]) return -2;
        return a.Length;
    }

    public static int FillAll(int value)
    {
        var a = Source();
        Array.Fill(a, value);
        return Pack(a);
    }

    public static int FillRange(int value, int start, int count)
    {
        var a = Source();
        Array.Fill(a, value, start, count);
        return Pack(a);
    }

    public static int FillEmpty(int start, int count)
    {
        Array.Fill(CachedEmpty(), 7, start, count);
        return 0;
    }

    public static int FillNull()
    {
        Array.Fill((int[])null, 7);
        return 0;
    }

    public static int FillNullRange(int start, int count)
    {
        Array.Fill((int[])null, 7, start, count);
        return 0;
    }

    private static int[] Repeated()
    {
        var a = new int[5];
        a[0] = 2;
        a[1] = int.MinValue;
        a[2] = 2;
        a[3] = int.MaxValue;
        a[4] = 2;
        return a;
    }

    public static int FindAll(int value) => Array.IndexOf(Repeated(), value);
    public static int FindStart(int value, int start) => Array.IndexOf(Repeated(), value, start);
    public static int FindRange(int value, int start, int count) =>
        Array.IndexOf(Repeated(), value, start, count);
    public static int FindEmptyStart(int start) => Array.IndexOf(CachedEmpty(), 2, start);
    public static int FindEmpty(int start, int count) => Array.IndexOf(CachedEmpty(), 2, start, count);
    public static int FindNull() => Array.IndexOf((int[])null, 2);
    public static int FindNullStart(int start) => Array.IndexOf((int[])null, 2, start);
    public static int FindNullRange(int start, int count) => Array.IndexOf((int[])null, 2, start, count);

    public static int LastAll(int value) => Array.LastIndexOf(Repeated(), value);
    public static int LastStart(int value, int start) => Array.LastIndexOf(Repeated(), value, start);
    public static int LastRange(int value, int start, int count) =>
        Array.LastIndexOf(Repeated(), value, start, count);
    public static int LastEmptyStart(int start) => Array.LastIndexOf(CachedEmpty(), 2, start);
    public static int LastEmpty(int start, int count) => Array.LastIndexOf(CachedEmpty(), 2, start, count);
    public static int LastNull() => Array.LastIndexOf((int[])null, 2);
    public static int LastNullStart(int start) => Array.LastIndexOf((int[])null, 2, start);
    public static int LastNullRange(int start, int count) => Array.LastIndexOf((int[])null, 2, start, count);
}
