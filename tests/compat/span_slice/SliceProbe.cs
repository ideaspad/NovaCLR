using System;

public static class SliceProbe
{
    public static int Tail(int start)
    {
        var root = new Span<int>(new int[6]);
        var tail = root.Slice(start);
        return tail.IsEmpty ? -1 : tail.Length;
    }

    public static int Window(int start, int length)
    {
        var root = new Span<int>(new int[6]);
        var parent = root.Slice(1, 3);
        var child = parent.Slice(start, length);
        return child.IsEmpty ? -1 : child.Length;
    }

    public static int Range(int start, int length)
    {
        var array = new int[6];
        array[1] = 12;
        array[3] = 34;
        array[5] = 56;
        var window = new Span<int>(array, start, length);
        return window.IsEmpty ? -1 : window[0] + window.Length;
    }

    public static int NullRange(int start, int length)
    {
        var window = new Span<int>(null, start, length);
        return window.IsEmpty ? -1 : window.Length;
    }

    public static int Null(int start)
    {
        var root = new Span<int>((int[])null);
        var tail = root.Slice(start);
        return tail.IsEmpty ? -1 : tail.Length;
    }

    public static int Empty(int start)
    {
        var root = new Span<int>(new int[0]);
        var tail = root.Slice(start);
        return tail.IsEmpty ? -1 : tail.Length;
    }

    public static int ReadOnlyTail(int start)
    {
        var root = new ReadOnlySpan<int>(new int[6]);
        var tail = root.Slice(start);
        return tail.IsEmpty ? -1 : tail.Length;
    }

    public static int ReadOnlyWindow(int start, int length)
    {
        var root = new ReadOnlySpan<int>(new int[6]);
        var parent = root.Slice(1, 3);
        var child = parent.Slice(start, length);
        return child.IsEmpty ? -1 : child.Length;
    }

    public static int ReadOnlyRange(int start, int length)
    {
        var array = new int[6];
        array[1] = 12;
        array[3] = 34;
        array[5] = 56;
        var window = new ReadOnlySpan<int>(array, start, length);
        return window.IsEmpty ? -1 : window[0] + window.Length;
    }

    public static int ReadOnlyNullRange(int start, int length)
    {
        var window = new ReadOnlySpan<int>(null, start, length);
        return window.IsEmpty ? -1 : window.Length;
    }

    public static int ReadOnlyNull(int start)
    {
        var root = new ReadOnlySpan<int>((int[])null);
        var tail = root.Slice(start);
        return tail.IsEmpty ? -1 : tail.Length;
    }

    public static int ReadOnlyEmpty(int start)
    {
        var root = new ReadOnlySpan<int>(new int[0]);
        var tail = root.Slice(start);
        return tail.IsEmpty ? -1 : tail.Length;
    }

    public static int Alias(int index, int value)
    {
        var array = new int[6];
        var root = new Span<int>(array);
        var tail = root.Slice(1);
        var child = tail.Slice(2, 2);
        child[index] = value;
        return array[3 + index];
    }

    public static int ReadOnlyAlias(int index, int value)
    {
        var array = new int[6];
        var root = new ReadOnlySpan<int>(array);
        var parent = root.Slice(1, 4);
        var child = parent.Slice(2);
        array[3] = value;
        array[4] = unchecked(value + 1);
        return child[index];
    }
}
