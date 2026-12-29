using System;
using System.Runtime.CompilerServices;

public static class CommonState
{
    public static readonly long FixedWide;
    public static int Shared;
    public static long WideShared;
    public static int InitCount;

    static CommonState()
    {
        InitCount = unchecked(InitCount + 1);
        FixedWide = 4096L;
        Shared = 13;
        WideShared = 250L;
    }
}

public static class CommonOps
{
    [MethodImpl(MethodImplOptions.NoInlining)]
    public static int ForwardAlias(ref int a, ref int b, in int k)
    {
        TailOps.AliasAdd(ref a, ref b, in k);
        TailOps.SwapInt(ref a, ref b);
        // Cross-assembly ldsflda on mutable TailState.Counter and read-only TailState.FixedBase.
        TailOps.AliasAdd(ref TailState.Counter, ref CommonState.Shared, in k);
        int ro = TailOps.ReadOnlyIn(in TailState.FixedBase);
        return unchecked(a + b * 3 + TailState.Counter + CommonState.Shared + ro);
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    public static int ForwardDivRem(int a, int b, out int q, out int r)
    {
        bool ok = TailOps.TryDivRem(a, b, out q, out r);
        if (!ok)
        {
            return -777;
        }
        // Conditional ref local spilled across a call (exercises both ternary join and 0x10 0x08 local).
        ref int picked = ref (q >= r ? ref q : ref r);
        picked = unchecked(picked + 1);
        int bonus = TailOps.ReadOnlyIn(in picked);
        return unchecked(q * 11 + r + bonus + picked);
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    public static long ForwardWideFloat(ref long acc, in long delta, ref float f32, ref double f64)
    {
        TailOps.AccumWide(ref acc, in delta, out ulong x1);
        TailOps.AccumWide(ref CommonState.WideShared, in CommonState.FixedWide, out ulong x2);
        double scale = 1.5;
        double fr = TailOps.FloatRefStep(ref f32, ref f64, in scale);
        return unchecked(acc ^ (long)(x1 >> 13) ^ (long)(x2 >> 7) ^ (long)(fr * 8.0));
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    public static int ForwardNarrow(ref sbyte sb, ref byte ub, ref short s16, ref ushort u16,
                                    ref char ch, ref bool fl, in int seed)
    {
        TailOps.NarrowStep(ref sb, ref ub, ref s16, ref u16, ref ch, ref fl, in seed);
        return unchecked(sb + ub * 2 + s16 * 3 + u16 * 5 + (int)ch * 7 + (fl ? 101 : -101));
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    public static nint ForwardNative(ref nint acc, in nint x, in nint y, out nint prod)
    {
        TailOps.NativeAccum(ref acc, in x, in y, out prod);
        TailOps.NativeAccum(ref TailState.NativeSlot, in x, in y, out nint staticProd);
        return unchecked(acc ^ prod ^ staticProd ^ TailState.NativeSlot);
    }
}
