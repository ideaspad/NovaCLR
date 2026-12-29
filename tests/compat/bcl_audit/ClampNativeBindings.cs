using System;

public static class Entry
{
    // Each method has exactly one external call. An unrelated BitConverter
    // operation must not mask the direct fallback when references are missing.
    public static int SingleRange(int x) => (int)float.ClampNative(x, -2f, 3f);
    public static int DoubleRange(int x) => (int)double.ClampNative(x, -2d, 3d);

    public static void Main()
    {
        if (Environment.Version.ToString() != "10.0.14") throw new InvalidOperationException();
        foreach (var f in new Func<int, int>[] { SingleRange, DoubleRange })
            Console.WriteLine($"Entry\t{f.Method.Name}\t{f(0)}\t{f(1)}\t{f(-1)}\t{f(int.MinValue)}\t{f(int.MaxValue)}");
    }
}
