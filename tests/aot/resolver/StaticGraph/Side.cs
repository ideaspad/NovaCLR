using System;
using System.Runtime.CompilerServices;

#if LEFT
namespace Left;
#else
namespace Right;
#endif

public static class Side
{
#if LEFT
    private const int SeedOffset = 11;
    private const double ScaleDelta = 1.25;
#else
    private const int SeedOffset = -13;
    private const double ScaleDelta = -0.75;
#endif

    public static readonly int Offset;
    public static int Hits;
    public static long Accum;
    public static int InitCount;
    public static int OuterAttempts;

    static Side()
    {
        InitCount = unchecked(InitCount + 1);
        Offset = SeedOffset;
        Hits = SeedOffset;
        Accum = SeedOffset * 100L;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    public static int Step(int x, int y)
    {
        Hits = unchecked(Hits + 1);
        CommonState.Shared = unchecked(CommonState.Shared + Offset);
        int shared = CommonState.AddShared(unchecked(x + y));
        return unchecked(shared + Hits + Offset);
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    public static long WideStep(long a, int b)
    {
        Accum = unchecked(Accum + a + Offset);
        return unchecked(CommonState.MixWide(Accum, b) ^ Offset);
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    public static double FloatStep(double d, float f)
    {
        float bf = CommonState.ReadFloat(f);
        double sd = CommonState.MixDouble(d + ScaleDelta);
        return sd + (double)bf;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    public static nint NativeStep(nint x, nint y)
    {
        return CommonState.MixNative(x, y);
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    public static int ReadLazy(int a, int b)
    {
        int t = CommonState.ReadTailLazy(a);
        int c = CommonLazyBroken.Choose(b);
        return unchecked(t * 31 + c + Offset);
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    public static int TriggerBroken(int x) => CommonBroken.Read(x);

    [MethodImpl(MethodImplOptions.NoInlining)]
    public static int TriggerOuterBroken(int x) => OuterBroken.Read(x);

    [MethodImpl(MethodImplOptions.NoInlining)]
    public static int ReadOrder(int x)
    {
        int rec = RecA.Read(x);
        return unchecked(rec + InitCount * 1000 + CommonState.InitCount * 100 +
                         CommonBootLog.ModuleRuns * 10 + CommonBootLog.ModuleBootValue);
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    public static int ReadBrokenSummary()
    {
        return unchecked(CommonState.BrokenCalls * 100 + CommonState.LazyBrokenCalls * 10 + OuterAttempts);
    }

    // Negative test targets (rejected by --static-graph verifier).
    public static int ReadBadRef() => BadRef.Obj == null ? 0 : 1;
    public static int ReadBadTls() => BadTls.Tls;
    public static int ReadBadGeneric() => BadGeneric<int>.Val;
}

public static class OuterBroken
{
    public static readonly int Value;

    static OuterBroken()
    {
        Side.OuterAttempts = unchecked(Side.OuterAttempts + 1);
        Value = CommonBroken.Read(1);
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    public static int Read(int x) => unchecked(Value + x);
}

public static class RecA
{
#if LEFT
    private const int BaseA = 7;
#else
    private const int BaseA = 13;
#endif
    public static readonly int First;
    public static readonly int Second;

    static RecA()
    {
        First = BaseA;
        Second = RecB.Read(3);
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    public static int Read(int x) => unchecked(First * 100 + Second + x);
}

public static class RecB
{
#if LEFT
    private const int BaseB = 5;
#else
    private const int BaseB = 9;
#endif
    public static readonly int Value;

    static RecB()
    {
        // Observes RecA in Phase::Running: First is initialized, Second is still 0.
        Value = RecA.Read(BaseB);
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    public static int Read(int x) => unchecked(Value + x);
}

public static class BadRef
{
    public static object? Obj;
}

public static class BadTls
{
    [ThreadStatic]
    public static int Tls;
}

public static class BadGeneric<T>
{
    public static int Val;
}
