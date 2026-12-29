#nullable disable
using System;
using System.Runtime.CompilerServices;

public static class Rectangular32Cases
{
    public static int ConditionalWrite(int x)
    {
        int calls = 0;
        int[,] values = x == 1 ? null : new int[2, 3];
        values?[calls++, ++calls] = (x ^ 0x572) + ++calls;
        return calls + (values == null ? 0 : values[0, 2]);
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static int[,] Build(int x)
    {
        var cells = new int[2, 4];
        cells[0, 3] = x;
        cells[1, 0] = x + 11;
        GC.Collect();
        return cells;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static int[,] Touch(int[,] cells)
    {
        GC.Collect();
        cells[1, 2] = cells[0, 3] ^ (cells[1, 0] + 31);
        return cells;
    }

    public static int AcrossFrames(int x)
    {
        var cells = Build(x);
        var alias = Touch(cells);
        GC.Collect();
        return (cells == alias ? 17 : 19) + cells[1, 2] - alias[0, 3];
    }

    public static int Cuboid(int x)
    {
        var values = new int[2, 3, 4];
        values[0, 2, 3] = x;
        values[1, 0, 0] = 37;
        GC.Collect();
        return values[0, 2, 3] + values[1, 0, 0] + values.GetLength(2) + values.Rank + values.Length;
    }

    public static int Traverse(int x)
    {
        var matrix = new int[2, 3, 2, 2];
        matrix[0, 2, 1, 1] = x;
        matrix[1, 0, 0, 0] = x + 29;
        int hash = 0;
        foreach (int value in matrix)
            hash = hash * 17 + value;
        return hash;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static int Read(int[,] values) => values[0, 1];

    public static int NullReceiver(int x)
    {
        int[,] values = x == 1 ? Build(x) : null;
        try { return Read(values); }
        catch (NullReferenceException) { return 73; }
    }

    public static int Bounds(int x)
    {
        int[,] values = new int[2, 2];
        values[1, 1] = x;
        int failures = 0;
        try { values[2, 0] = 23; }
        catch (IndexOutOfRangeException) { failures += 11; }
        try { failures += values[1, -1]; }
        catch (IndexOutOfRangeException) { failures += 31; }
        return values[1, 1] + failures;
    }

    public static int Empty(int x)
    {
        int[,] cells = new int[0, 4];
        try { return cells[x, 0]; }
        catch (IndexOutOfRangeException) { return cells.GetUpperBound(0) + cells.GetLength(1); }
    }

    public static int Dimensions(int x)
    {
        int rows = x < 0 ? -1 : (x & 3);
        try
        {
            var values = new int[rows, 3];
            return values.Length;
        }
        catch (OverflowException) { return 47; }
    }

    public static int Erased(int x)
    {
        int[,] matrix = Build(x);
        Array array = matrix;
        array.SetValue(x + 31, 1, 0);
        GC.Collect();
        return matrix[1, 0] - (int)array.GetValue(0, 3);
    }

    public static int NonZeroBounds(int x)
    {
        Array array = Array.CreateInstance(typeof(int), new[] { 2, 3 }, new[] { -2, 7 });
        var values = (int[,])array;
        values[-1, 9] = x;
        GC.Collect();
        return values[-1, 9] + (int)array.GetValue(-1, 9) + values.GetLowerBound(1);
    }

    public static int RankCast(int x)
    {
        Array array = new int[3, 2];
        int result = array is int[,,] ? 7 : 31;
        try { return ((int[,,])array)[x, 0, 0]; }
        catch (InvalidCastException) { return result; }
    }
}
