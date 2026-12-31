using System;

namespace Examples;

public static class ValueCells
{
    private sealed class Cell { public int Number; }

    public static object Create(int value) => new Cell { Number = value };
    public static object Alias(object value) => value;
    public static int Same(object left, object right) => left == right ? 1 : 0;

    public static int Add(object value, int delta) => ((Cell)value).Number += delta;

    public static int Read(object value)
    {
        GC.Collect();
        return ((Cell)value).Number;
    }

    public static double Mix(float x, long y, double z, int w, object value) =>
        x + (double)y + z + w + Read(value);
}
