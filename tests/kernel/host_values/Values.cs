using System;
using System.Runtime.InteropServices;

namespace Independent;

public static class Values
{
    private sealed class Cell { public int Number; }

    [DllImport("NCR_HOST", EntryPoint = "invoke_i32", ExactSpelling = true, CallingConvention = CallingConvention.Cdecl)]
    public static extern int Map(int x);

    [DllImport("NCR_OTHER", EntryPoint = "invoke_i32", ExactSpelling = true, CallingConvention = CallingConvention.Cdecl)]
    public static extern int Other(int x);

    public static object Make(int x) => new Cell { Number = x };

    public static object Echo(object value)
    {
        GC.Collect();
        return value;
    }

    public static int Read(object value)
    {
        GC.Collect();
        return value == null ? -1 : ((Cell)value).Number;
    }

    public static int Same(object a, object b) => a == b ? 1 : 0;

    public static int Update(object value, int x)
    {
        var cell = (Cell)value;
        cell.Number += x;
        GC.Collect();
        return cell.Number;
    }

    public static int Apply(int x) => Map(x) + 7;
    public static int Denied(int x) => Other(x);
    public static int Twice(int x) => Map(Map(x));
    public static long Long(long n, int delta) => unchecked(n + delta);
    public static float Single(float x) => x;
    public static double Double(double x) => x;
    public static double Mix(float x, long y, double z, int w, object cell) => x + y + z + w + Read(cell);

    public static int Raise(int x)
    {
        if (x != 0) throw null;
        return 97;
    }

    public static int Inspect(object value)
    {
        GC.Collect();
        return value is NullReferenceException ? 1 : 0;
    }

    public static int Sweep(int x)
    {
        GC.Collect();
        return x;
    }
}
