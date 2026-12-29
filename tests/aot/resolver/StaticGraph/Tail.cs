#pragma warning disable CA2255
using System;
using System.Runtime.CompilerServices;

public static class TailBootLog
{
    // No .cctor on this type: TailBootstrap.Start writes ModuleHits BEFORE TailState..cctor runs.
    public static int ModuleHits;
}

public static class TailBootstrap
{
    [ModuleInitializer]
    public static void Start()
    {
        TailBootLog.ModuleHits = unchecked(TailBootLog.ModuleHits + 1);
    }
}

public static class TailPlain
{
    // No .cctor on this type; accessing these fields still triggers Tail.<Module>..cctor
    // and enforces narrow storage truncation (I2 sign-extend, U1 zero-extend).
    public static short Tag;
    public static byte Flags;
}

public static class TailState
{
    public static readonly int Base;
    public static int Counter;
    public static long Total;
    public static double Scale;
    public static nint NativeAcc;
    public static int InitCount;

    static TailState()
    {
        InitCount = unchecked(InitCount + 1);
        Base = unchecked(TailBootLog.ModuleHits * 100 + 7);
        Counter = 5;
        Total = 1000L;
        Scale = 1.5;
        NativeAcc = 11;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    public static int Bump(int delta)
    {
        Counter = unchecked(Counter + delta);
        return Counter;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    public static long ReadWide(int x)
    {
        Total = unchecked(Total + (long)x * 13L + Base);
        return Total;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    public static double ScaleFloat(double v)
    {
        Scale = Scale + v * 0.25;
        return Scale;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    public static nint NativeMix(nint x, nint y)
    {
        nint prod = checked(x * y);
        NativeAcc = checked(NativeAcc + prod);
        return NativeAcc;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    public static int Divide(int a, int b) => a / b;
}

public static class TailLazy
{
    // BeforeFieldInit: no explicit static constructor; .cctor runs lazily on first field access.
    public static readonly int Seed = TailState.Bump(3);

    [MethodImpl(MethodImplOptions.NoInlining)]
    public static int Choose(int flag) => flag == 0 ? 71 : unchecked(Seed + flag);
}
