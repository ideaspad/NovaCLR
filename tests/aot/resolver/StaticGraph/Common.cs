#pragma warning disable CA2255
using System;
using System.Runtime.CompilerServices;

public static class CommonBootLog
{
    // No .cctor on this type: CommonBootstrap.Init writes ModuleRuns/ModuleBootValue BEFORE CommonState..cctor runs.
    public static int ModuleRuns;
    public static int ModuleBootValue;
}

public static class CommonBootstrap
{
    [ModuleInitializer]
    public static void Init()
    {
        // Cross-assembly call from [ModuleInitializer] into Tail.
        int booted = TailState.Bump(2);
        CommonBootLog.ModuleRuns = unchecked(CommonBootLog.ModuleRuns + 1);
        CommonBootLog.ModuleBootValue = booted;
    }
}

public static class CommonState
{
    public static readonly long Seed;
    public static int Shared;
    public static float Bias;
    public static bool Flag;
    public static int InitCount;
    public static int BrokenCalls;
    public static int LazyBrokenCalls;

    static CommonState()
    {
        InitCount = unchecked(InitCount + 1);
        Seed = TailState.ReadWide(5);
        Shared = unchecked(CommonBootLog.ModuleBootValue + 19);
        Bias = 2.5f;
        Flag = true;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    public static int AddShared(int delta)
    {
        Shared = unchecked(Shared + delta);
        // Direct cross-assembly ldsfld/stsfld into TailState and TailPlain.
        TailState.Counter = unchecked(TailState.Counter + 1);
        TailPlain.Tag = unchecked((short)(Shared * 327 + delta));
        TailPlain.Flags = unchecked((byte)(Shared + delta));
        return unchecked(Shared + TailState.Counter + TailPlain.Tag + TailPlain.Flags);
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    public static float ReadFloat(float x)
    {
        Bias = Bias + x * 0.5f;
        Flag = !Flag;
        return Flag ? Bias : -Bias;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    public static long MixWide(long a, int b)
    {
        long next = unchecked(Seed + a + TailState.Total + b);
        TailState.Total = unchecked(TailState.Total + b * 7L);
        return next;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    public static double MixDouble(double d)
    {
        return TailState.ScaleFloat(d) + (double)Bias;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    public static nint MixNative(nint x, nint y)
    {
        return TailState.NativeMix(x, y);
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    public static int ReadTailLazy(int flag) => TailLazy.Choose(flag);
}

public static class CommonBroken
{
    public static readonly int Value;

    static CommonBroken()
    {
        CommonState.BrokenCalls = unchecked(CommonState.BrokenCalls + 1);
        Value = TailState.Divide(17, 0);
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    public static int Read(int x) => unchecked(Value + x);
}

public static class CommonLazyBroken
{
    // BeforeFieldInit with a failing initializer; Choose(0) must not trigger it.
    public static readonly int Bad = Trigger();

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static int Trigger()
    {
        CommonState.LazyBrokenCalls = unchecked(CommonState.LazyBrokenCalls + 1);
        int max = int.MaxValue;
        return checked(max + 1);
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    public static int Choose(int flag) => flag == 0 ? 83 : unchecked(Bad + flag);
}
