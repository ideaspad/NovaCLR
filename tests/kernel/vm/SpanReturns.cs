namespace Nova.Tests;

using System;

public static class SpanReturns
{
    public static int Mutable(int count)
    {
        Span<int> text = new int[count];
        GC.Collect();
        return text.Length;
    }

    public static int Frozen(int count)
    {
        ReadOnlySpan<char> text = new char[count];
        GC.Collect();
        return new string(text).Length;
    }

    public static int Narrowed(int count)
    {
        Span<char> data = new char[count];
        ReadOnlySpan<char> text = data;
        GC.Collect();
        return new string(text).Length;
    }

    public static int Slice(int count)
    {
        Span<int> data = new int[count];
        ReadOnlySpan<int> text = data;
        var tail = text.Slice(0);
        GC.Collect();
        return tail.Length;
    }

    // This method has no authenticated lifetime proof in the runtime.
    private static Span<int> Identity(Span<int> input) => input;

    public static int Untrusted(int count)
    {
        Span<int> data = new int[count];
        return Identity(data).Length;
    }
}
