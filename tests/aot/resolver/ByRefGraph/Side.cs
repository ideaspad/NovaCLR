using System;
using System.Runtime.CompilerServices;

#if LEFT
namespace Left;
#else
namespace Right;
#endif

public static class SideState
{
#if LEFT
    private const int InitialHits = 7;
    private const long InitialAccum = 300L;
#else
    private const int InitialHits = -11;
    private const long InitialAccum = -500L;
#endif

    public static readonly int Tag;
    public static int LocalHits;
    public static long LocalAccum;
    public static int InitCount;

    static SideState()
    {
        InitCount = unchecked(InitCount + 1);
        Tag = InitialHits;
        LocalHits = InitialHits;
        LocalAccum = InitialAccum;
    }
}

public static class Side
{
#if LEFT
    private const int Bias = 5;
#else
    private const int Bias = -9;
#endif

    [MethodImpl(MethodImplOptions.NoInlining)]
    public static int AliasPass(ref int a, ref int b, int k)
    {
        int adj = unchecked(k + Bias);
        int res = CommonOps.ForwardAlias(ref a, ref b, in adj);
        // Same-assembly ldsflda of SideState.LocalHits passed cross-assembly as ref int.
        int one = 1;
        int extra = CommonOps.ForwardAlias(ref SideState.LocalHits, ref a, in one);
        return unchecked(res + extra + SideState.Tag);
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    public static int DivRemPass(int a, int b, out int q, out int r)
    {
        int res = CommonOps.ForwardDivRem(unchecked(a + Bias), b, out q, out r);
        return unchecked(res + Bias);
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    public static long WideFloatPass(ref long acc, in long delta, ref float f32, ref double f64)
    {
        long r1 = CommonOps.ForwardWideFloat(ref acc, in delta, ref f32, ref f64);
        long localDelta = unchecked(delta + Bias);
        long r2 = CommonOps.ForwardWideFloat(ref SideState.LocalAccum, in localDelta, ref f32, ref f64);
        return unchecked(r1 ^ (r2 * 3L) ^ SideState.LocalAccum);
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    public static int NarrowPass(ref sbyte sb, ref byte ub, ref short s16, ref ushort u16,
                                 ref char ch, ref bool fl, int seed)
    {
        int s = unchecked(seed + Bias);
        return CommonOps.ForwardNarrow(ref sb, ref ub, ref s16, ref u16, ref ch, ref fl, in s);
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    public static nint NativePass(ref nint acc, nint x, nint y, out nint prod)
    {
        // Exercises ldarga on value parameters x and y passed as `in nint`.
        return CommonOps.ForwardNative(ref acc, in x, in y, out prod);
    }

    // Negative refusal targets (rejected by --byref-graph verifier).
    [MethodImpl(MethodImplOptions.NoInlining)]
    public static ref int EscapeRef(ref int x) => ref x;

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static unsafe int DerefPtr(int* p) => *p;

    [MethodImpl(MethodImplOptions.NoInlining)]
    public static unsafe int RawPointer(int x)
    {
        int* p = &x;
        return DerefPtr(p) + Bias;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    public static int BadRefObject(ref object? o) => o == null ? 0 : 1;
}
