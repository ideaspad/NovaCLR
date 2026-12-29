using System;

public static class Arrays
{
    public static int Select(int first, int second, int index) =>
        Forward(new int[] { first, second }, index);

    private static int Forward(int[] values, int index) => Read(values, index);
    private static int Read(ReadOnlySpan<int> values, int index) => values[index];

    public static int Unsupported(int n) => n > 0 ? Select(n, 2, 0) : n;
}
