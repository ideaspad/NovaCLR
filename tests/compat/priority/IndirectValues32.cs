using System;

public static unsafe class IndirectValues32Cases
{
    private static long WideLeft(long value, int count) => unchecked(value * 137 - count);
    private static long WideRight(long value, int count) => unchecked((value >> 21) ^ count);
    private static double Blend(double a, float b, int c) => a * 4 - b + c;
    private static float Step(float x) => x + 0.5f;
    private static string Append(string a, string b) => a + b;
    private static object Choose(object a, bool choose) => choose ? a : null;
    private static int[] NewArray(int value)
    {
        var result = new int[1];
        result[0] = value;
        return result;
    }
    private static int[] Echo(int[] values)
    {
        GC.Collect();
        values[0] ^= 37;
        return values;
    }
    private static int Sum(int a, int b, int c, int d) => unchecked(a + (b - c) * d);
    private static long Origin() => 0x4321234567654321;
    private static int marked;
    private static void Notice(long value)
    {
        marked = unchecked((int)(value >> 32));
        if ((int)value < 0) throw new ArgumentException();
    }

    private static long SignedShift(long x) => x >> 3;
    private static ulong UnsignedShift(ulong x) => x >> 3;

    public static int Signedness(int x)
    {
        delegate* managed<long, long> signed = &SignedShift;
        delegate* managed<ulong, ulong> unsigned = &UnsignedShift;
        long bits = unchecked(((long)x << 32) + x);
        return (int)((signed(bits) >> 32) ^ (long)(unsigned((ulong)bits) >> 32));
    }

    public static int WideJoin(int x)
    {
        delegate* managed<long, int, long> p;
        if (x < 0) p = &WideLeft;
        else p = &WideRight;
        long y = p(((long)x << 32) + 7, x);
        return unchecked((int)(y ^ (y >> 32)));
    }

    public static int Floating(int x)
    {
        delegate* managed<float, float> step = &Step;
        delegate* managed<double, float, int, double> blend = &Blend;
        return (int)blend(x & 255, step(x & 31), 17);
    }

    public static int Strings(int x)
    {
        delegate* managed<string, string, string> f = &Append;
        string r = f(x < 0 ? "first" : "top", f(null, "next"));
        return r.Length ^ r[0] ^ x;
    }

    public static int Objects(int x)
    {
        delegate* managed<object, bool, object> f = &Choose;
        object o = new object();
        object other = f(o, x < 0);
        return other == o ? x ^ 1 : other == null ? x ^ 2 : -7;
    }

    public static int ArrayGraph(int x)
    {
        delegate* managed<int, int[]> create = &NewArray;
        delegate* managed<int[], int[]> echo = &Echo;
        int[] data = create(x);
        int[] result = echo(data);
        return data == result ? data[0] : -31;
    }

    public static int FourAndEmpty(int x)
    {
        delegate* managed<int, int, int, int, int> add = &Sum;
        delegate* managed<long> origin = &Origin;
        return add(x, (int)origin(), x >> 7, 3);
    }

    public static int ExceptionPath(int x)
    {
        delegate* managed<long, void> record = &Notice;
        marked = 0;
        try { record(((long)(x ^ 11) << 32) | (long)(uint)x); }
        catch (ArgumentException) { marked ^= 31; }
        finally { marked += 5; }
        return marked;
    }
}
