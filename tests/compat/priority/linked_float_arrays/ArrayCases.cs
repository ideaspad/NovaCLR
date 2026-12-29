using System;
using System.Runtime.InteropServices;

public static class ArrayCases
{
    private static void LocalEcho(ref float a, ref double b) =>
        ArrayKernel.Echo(ref a, in a, ref b, in b);

    private static int LocalRead(in float a, in double b) => ArrayKernel.Observe(in a, in b);

    private static int CollectAndWrite(ref float a, ref double b, int divisor)
    {
        GC.Collect();
        int result;
        try { result = ArrayKernel.Forward(ref a, ref b, divisor); }
        catch (DivideByZeroException) { result = -5; }
        return result + (int)(a * 4 + b * 80);
    }

    // The C# in contract requires the readonly marker too.
    private static int Unmarked([In] ref float a, [In] ref double b) =>
        ArrayKernel.Observe(in a, in b);

    public static int SingleElement(int x)
    {
        float[] a = { (x & 1) == 0 ? -0f : 0f };
        double b = x < 0 ? 0d : -0d;
        ArrayKernel.Negate(ref a[0], ref b);
        return (1f / a[0] < 0 ? 1 : 0) + (1d / b < 0 ? 2 : 0);
    }

    public static int DoubleElement(int x)
    {
        float a = (x & 1) == 0 ? -0f : 0f;
        double[] b = { x < 0 ? 0d : -0d };
        ArrayKernel.Negate(ref a, ref b[0]);
        return (1f / a < 0 ? 1 : 0) + (1d / b[0] < 0 ? 2 : 0);
    }

    public static int DirectAlias(int x)
    {
        float[] a = { -7f, (x & 7) + 1.25f };
        double[] b = { (x & 7) + 2.125d, 11d };
        ArrayKernel.Echo(ref a[1], in a[1], ref b[0], in b[0]);
        return (int)(a[1] * 4 + b[0] * 80 + a[0] + b[1]);
    }

    public static int ForwardedAlias(int x)
    {
        float[] a = { -7f, (x & 7) + 1.25f };
        double[] b = { (x & 7) + 2.125d, 11d };
        ref float left = ref a[1];
        ref double right = ref b[0];
        LocalEcho(ref left, ref right);
        return (int)(left * 4 + right * 80 + a[0] + b[1]);
    }

    public static int DistinctIndices(int x)
    {
        float[] a = { (x & 7) + 1.25f, -7f };
        double[] b = { 11d, (x & 7) + 2.125d };
        ArrayKernel.Echo(ref a[0], in a[1], ref b[1], in b[0]);
        return (int)(a[0] * 4 + b[1] * 80 + a[1] + b[0]);
    }

    public static int IndexedOutput(int x)
    {
        float[] a = { (x & 7) + 1.25f, -7f };
        double[] b = { (x & 7) + 2.125d, 11d };
        int i = x & 1;
        ArrayKernel.Split(in a[0], in b[0], out a[i], out b[i]);
        return (int)(a[0] * 4 + b[0] * 80 + a[1] * 8 + b[1] * 160);
    }

    public static int Precision(int x)
    {
        float[] a = { 16777216f, (float)x };
        double[] b = { 16777216.25d + (x & 7) / 16d, (double)x };
        ArrayKernel.Split(in a[0], in b[0], out a[1], out b[1]);
        return (int)((b[1] - a[1]) * 16d);
    }

    public static int Read(int x)
    {
        float[] a = { 16777216f };
        double[] b = { 16777216.25d + (x & 7) / 16d };
        return LocalRead(in a[0], in b[0]);
    }

    public static int LocalMutation(int x)
    {
        float[] a = { (x & 7) + 1.25f };
        double[] b = { (x & 7) + 2.125d };
        ref float left = ref a[0];
        ref double right = ref b[0];
        left += 0.5f;
        right -= 0.125d;
        return LocalRead(in left, in right) + (int)(a[0] * 4 + b[0] * 80);
    }

    public static int DirectCatch(int x)
    {
        float[] a = { (x & 7) + 1.25f };
        double[] b = { (x & 7) + 2.125d };
        int result;
        try { result = ArrayKernel.Forward(ref a[0], ref b[0], x & 1); }
        catch (DivideByZeroException) { result = -5; }
        return result + (int)(a[0] * 4 + b[0] * 80);
    }

    // Neither array survives in a caller local during the collection.
    public static int ArrayRoots(int x) => CollectAndWrite(
        ref new[] { (x & 7) + 1.25f }[0], ref new[] { (x & 7) + 2.125d }[0], x & 1);

    public static int SingleBounds(int x)
    {
        float[] a = { (x & 7) + 1.25f };
        double[] b = { (x & 7) + 2.125d };
        if (x == int.MinValue) a = null;
        try { ArrayKernel.Echo(ref a[x], in a[0], ref b[0], in b[0]); }
        catch (NullReferenceException) { return -17; }
        catch (IndexOutOfRangeException) { return -31; }
        return (int)(a[0] * 4 + b[0] * 80);
    }

    public static int DoubleBounds(int x)
    {
        float[] a = { (x & 7) + 1.25f };
        double[] b = { (x & 7) + 2.125d };
        if (x == int.MinValue) b = null;
        try { ArrayKernel.Echo(ref a[0], in a[0], ref b[x], in b[0]); }
        catch (NullReferenceException) { return -17; }
        catch (IndexOutOfRangeException) { return -31; }
        return (int)(a[0] * 4 + b[0] * 80);
    }

    public static int DirectionControl(int x)
    {
        float[] a = { 16777216f };
        double[] b = { 16777216.25d + (x & 7) / 16d };
        return Unmarked(ref a[0], ref b[0]);
    }

    public static int Recover(int x) => x ^ 0x26315472;
}
