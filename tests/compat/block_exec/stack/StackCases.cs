using System;
public static class StackCases
{
    public static int Dynamic(int n)
    {
        Span<int> values = stackalloc int[n];
        if (values.IsEmpty) return -1;
        values[0] = n + 5;
        values[n - 1] = n * 7;
        return values[0] + values[n - 1];
    }

    public static int Nested(int n)
    {
        Span<int> values = stackalloc int[n + 2];
        values[1] = 5;
        Touch(values.Slice(1), n);
        return values[1] * 31 + values[n + 1];
    }

    private static void Touch(Span<int> target, int last)
    {
        Span<int> scratch = stackalloc int[2];
        scratch[0] = 11;
        target[0] += scratch[0];
        target[last] = target[0] + last;
    }

    public static int ReadOnly(int n)
    {
        ReadOnlySpan<int> values = stackalloc int[n];
        return values.Length;
    }

    public static int View(int n)
    {
        Span<int> values = stackalloc int[n + 1];
        ReadOnlySpan<int> view = values;
        values[n] = n * 11;
        return view.Slice(n)[0];
    }

    public static unsafe int Interior(int n)
    {
        int* p = stackalloc int[n + 1];
        p[n] = n * 11;
        return Last(new Span<int>(p + 1, n));
    }

    private static int Last(Span<int> tail) => tail[tail.Length - 1];

    public static unsafe int Pointer(int n)
    {
        int* p = stackalloc int[n];
        p[n-1] = n + 5;
        return p[n-1];
    }
}
