using System;
using System.Runtime.CompilerServices;

public static class TailState
{
    public static readonly int FixedBase;
    public static int Counter;
    public static long Total;
    public static double Accum;
    public static nint NativeSlot;
    public static int InitCount;

    static TailState()
    {
        InitCount = unchecked(InitCount + 1);
        FixedBase = 29;
        Counter = 5;
        Total = 1000L;
        Accum = 1.5;
        NativeSlot = 17;
    }
}

public static class TailOps
{
    [MethodImpl(MethodImplOptions.NoInlining)]
    public static void SwapInt(ref int a, ref int b)
    {
        int tmp = a;
        a = b;
        b = tmp;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    public static void AliasAdd(ref int a, ref int b, in int k)
    {
        // When a and b alias the same slot, b immediately observes the mutated a.
        a = checked(a + k);
        b = checked(b + a);
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    public static bool TryDivRem(int num, int den, out int quot, out int rem)
    {
        if (den == 0 || (num == int.MinValue && den == -1))
        {
            quot = 0;
            rem = 0;
            return false;
        }
        quot = num / den;
        rem = num % den;
        return true;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    public static void AccumWide(ref long acc, in long delta, out ulong xorOut)
    {
        acc = unchecked(acc + delta * 3L + TailState.Total);
        TailState.Total = unchecked(TailState.Total + delta);
        xorOut = (ulong)acc ^ 0x5A5A000012345678UL;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    public static void NarrowStep(ref sbyte sb, ref byte ub, ref short s16, ref ushort u16,
                                  ref char ch, ref bool fl, in int seed)
    {
        sb = unchecked((sbyte)(sb + seed));
        ub = unchecked((byte)(ub + seed * 3));
        s16 = unchecked((short)(s16 - seed * 17));
        u16 = unchecked((ushort)(u16 + seed * 29));
        ch = unchecked((char)(ch + (seed & 0x7F)));
        fl = !fl;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    public static double FloatRefStep(ref float f32, ref double f64, in double scale)
    {
        f32 = f32 + (float)(scale * 0.5);
        f64 = f64 * 1.25 + (double)f32 + TailState.Accum;
        TailState.Accum = TailState.Accum + 0.25;
        return f64 + (double)f32;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    public static void NativeAccum(ref nint acc, in nint x, in nint y, out nint prod)
    {
        prod = checked(x * y);
        acc = checked(acc + prod);
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    public static int ReadOnlyIn(in int ro) => unchecked(ro * 3 + 1);
}
