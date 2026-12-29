public static class NativeIndirect
{
    private struct Signed { public nint A, B; }
    private struct Unsigned { public nuint A, B; }

    private static int Fold(nint a, nint b) => (int)(a ^ (a >> 17)) + 7 * (int)(b ^ (b >> 11));
    private static int FoldU(nuint a, nuint b) => (int)(a ^ (a >> 17)) + 7 * (int)(b ^ (b >> 11));

    public static int Direct(int x)
    {
        nint a = x;
        ref nint target = ref a;
        target ^= unchecked((nint)0x1234567800000023L);
        return (int)(a ^ (a >> 17));
    }

    public static int DirectU(int x)
    {
        nuint a = (uint)x;
        ref nuint target = ref a;
        target ^= unchecked((nuint)0xfedcba9880000031UL);
        return (int)(a ^ (a >> 17));
    }

    public static int Local(int x)
    {
        nint a = x, b = ~(nint)x;
        ref nint target = ref (x < 0 ? ref a : ref b);
        target ^= unchecked((nint)0x1234567800000023L);
        return Fold(a, b);
    }

    public static int LocalU(int x)
    {
        nuint a = (uint)x, b = ~(nuint)(uint)x;
        ref nuint target = ref (x < 0 ? ref a : ref b);
        target ^= unchecked((nuint)0xfedcba9880000031UL);
        return FoldU(a, b);
    }

    public static int Argument(int x)
    {
        nint seed = unchecked((nint)0x0055aa3300000000L) ^ x;
        return Update(seed, ~seed, x);
    }

    public static int ArgumentU(int x)
    {
        nuint seed = unchecked((nuint)0x00aa554400000000UL) ^ (uint)x;
        return UpdateU(seed, ~seed, x);
    }

    private static int Update(nint a, nint b, int x)
    {
        ref nint target = ref (x < 0 ? ref a : ref b);
        target ^= unchecked((nint)0x1234567800000023L);
        return Fold(a, b);
    }

    private static int UpdateU(nuint a, nuint b, int x)
    {
        ref nuint target = ref (x < 0 ? ref a : ref b);
        target ^= unchecked((nuint)0xfedcba9880000031UL);
        return FoldU(a, b);
    }

    public static int Field(int x)
    {
        Signed pair;
        pair.A = x;
        pair.B = ~(nint)x;
        ref nint target = ref (x < 0 ? ref pair.A : ref pair.B);
        target ^= unchecked((nint)0x1234567800000023L);
        return Fold(pair.A, pair.B);
    }

    public static int FieldU(int x)
    {
        Unsigned pair;
        pair.A = (uint)x;
        pair.B = ~(nuint)(uint)x;
        ref nuint target = ref (x < 0 ? ref pair.A : ref pair.B);
        target ^= unchecked((nuint)0xfedcba9880000031UL);
        return FoldU(pair.A, pair.B);
    }

    // Match the native physical width on each platform while retaining fixed-width metadata.
    public static int Fixed(int x)
    {
        int a = x;
        long b = x;
        ref int i = ref a;
        i ^= 1;
        ref long l = ref b;
        l ^= 2;
        return a + (int)b;
    }
}
