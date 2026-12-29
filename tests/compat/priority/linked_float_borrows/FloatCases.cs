using System;
using System.Runtime.InteropServices;

public sealed class Holder
{
    public float A;
    public double B;
}

public static class FloatCases
{
    private static float savedA;
    private static double savedB;

    private static void LocalAlias(ref float a, ref double b) =>
        FloatKernel.Echo(ref a, in a, ref b, in b);

    private static void LocalSplit(in float a, in double b, out float nextA, out double nextB) =>
        FloatKernel.Split(in a, in b, out nextA, out nextB);

    private static int LocalRead(in float a, in double b) => FloatKernel.Observe(in a, in b);

    private static int LocalWrite(ref float a, ref double b, int divisor) =>
        FloatKernel.Forward(ref a, ref b, divisor);

    // Param.In without a readonly marker is not the C# in contract.
    private static int Unmarked([In] ref float a, [In] ref double b) =>
        FloatKernel.Observe(in a, in b);

    public static int DirectAlias(int x)
    {
        float a = (x & 7) + 1.25f;
        double b = (x & 7) + 2.125d;
        FloatKernel.Echo(ref a, in a, ref b, in b);
        return (int)(a * 4 + b * 80);
    }

    public static int ForwardedAlias(int x)
    {
        float a = (x & 7) + 1.25f;
        double b = (x & 7) + 2.125d;
        LocalAlias(ref a, ref b);
        return (int)(a * 4 + b * 80);
    }

    public static int AliasedOutput(int x)
    {
        float a = (x & 7) + 1.25f;
        double b = (x & 7) + 2.125d;
        LocalSplit(in a, in b, out a, out b);
        return (int)(a * 4 + b * 80);
    }

    public static int SeparateOutput(int x)
    {
        float a = 16777216f;
        double b = 16777216.25d + (x & 7) / 16d;
        LocalSplit(in a, in b, out float c, out double d);
        return (int)((d - c) * 16d);
    }

    public static int Read(int x)
    {
        float a = 16777216f;
        double b = 16777216.25d + (x & 7) / 16d;
        return LocalRead(in a, in b);
    }

    public static int LocalCatch(int x)
    {
        float a = (x & 7) + 1.25f;
        double b = (x & 7) + 2.125d;
        int result;
        try { result = LocalWrite(ref a, ref b, x & 1); }
        catch (DivideByZeroException) { result = -5; }
        return result + (int)(a * 4 + b * 80);
    }

    public static int StaticAlias(int x)
    {
        savedA = (x & 7) + 1.25f;
        savedB = (x & 7) + 2.125d;
        FloatKernel.Echo(ref savedA, in savedA, ref savedB, in savedB);
        return (int)(savedA * 4 + savedB * 80);
    }

    public static int StaticCatch(int x)
    {
        savedA = (x & 7) + 1.25f;
        savedB = (x & 7) + 2.125d;
        int result;
        try { result = LocalWrite(ref savedA, ref savedB, x & 1); }
        catch (DivideByZeroException) { result = -5; }
        return result + (int)(savedA * 4 + savedB * 80);
    }

    public static int FieldOutput(int x)
    {
        var pair = new Holder { A = (x & 7) + 1.25f, B = (x & 7) + 2.125d };
        LocalSplit(in pair.A, in pair.B, out pair.A, out pair.B);
        return (int)(pair.A * 4 + pair.B * 80);
    }

    public static int FieldCatch(int x)
    {
        var pair = new Holder { A = (x & 7) + 1.25f, B = (x & 7) + 2.125d };
        int result;
        try { result = FloatKernel.Forward(ref pair.A, ref pair.B, x & 1); }
        catch (DivideByZeroException) { result = -5; }
        return result + (int)(pair.A * 4 + pair.B * 80);
    }

    private static int CollectAndWrite(ref float a, ref double b, int divisor)
    {
        GC.Collect();
        int result;
        try { result = FloatKernel.Forward(ref a, ref b, divisor); }
        catch (DivideByZeroException) { result = -5; }
        return result + (int)(a * 4 + b * 80);
    }

    // The caller retains neither holder in a local. Each argument must
    // keep its own receiver alive while the forwarding frame collects.
    public static int FieldRoots(int x) => CollectAndWrite(
        ref new Holder { A = (x & 7) + 1.25f }.A,
        ref new Holder { B = (x & 7) + 2.125d }.B, x & 1);

    public static int DirectionControl(int x)
    {
        float a = 16777216f;
        double b = 16777216.25d + (x & 7) / 16d;
        return Unmarked(ref a, ref b);
    }

    public static int Recover(int x) => x ^ 0x26315472;
}
