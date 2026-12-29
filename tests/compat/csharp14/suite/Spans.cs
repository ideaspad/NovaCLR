using System;

public static class BufferExtensions
{
    public static int Head(this ReadOnlySpan<int> source) => source[0];
    public static void IncrementFirst(this Span<int> source) => source[0]++;
}

public static partial class Language14
{
    private static T SelectFirst<T>(ReadOnlySpan<T> source) => source[0];

    public static int SpanReadOnly() => new int[] { 11 }.Head();
    public static int SpanInference() => SelectFirst(new int[] { 12 });

    public static int SpanWritable()
    {
        int[] values = { 30 };
        values.IncrementFirst();
        return values[0];
    }

    public static int SpanEmpty()
    {
        try
        {
            return new int[0].Head();
        }
        catch (IndexOutOfRangeException)
        {
            return 41;
        }
    }
}
