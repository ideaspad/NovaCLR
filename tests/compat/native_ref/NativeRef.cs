public static class NativeRef
{
    private struct Signed { public nint A, B; }
    private struct Unsigned { public nuint A, B; }

    private static int Mutate(ref nint p)
    {
        p ^= unchecked((nint)0x1234567800000023L);
        return (int)(p ^ (p >> 17));
    }

    private static int Mutate(ref nuint p)
    {
        p ^= unchecked((nuint)0xfedcba9880000031UL);
        return (int)(p ^ (p >> 17));
    }

    private static int Relay(ref nint p) => Mutate(ref p);
    private static int Relay(ref nuint p) => Mutate(ref p);

    public static int Local(int x)
    {
        nint a = x, b = ~(nint)x;
        int read = Relay(ref (x < 0 ? ref a : ref b));
        return read + 3 * (int)a + 7 * (int)b;
    }

    public static int LocalU(int x)
    {
        nuint a = (uint)x, b = ~(nuint)(uint)x;
        int read = Relay(ref (x < 0 ? ref a : ref b));
        return read + 3 * (int)a + 7 * (int)b;
    }

    public static int Argument(int x)
    {
        nint seed = unchecked((nint)0x0055aa3300000000L) ^ x;
        return Choose(seed, ~seed, x);
    }

    public static int ArgumentU(int x)
    {
        nuint seed = unchecked((nuint)0x00aa554400000000UL) ^ (uint)x;
        return Choose(seed, ~seed, x);
    }

    private static int Choose(nint a, nint b, int x)
    {
        int read = Relay(ref (x < 0 ? ref a : ref b));
        return read + 3 * (int)a + 7 * (int)b;
    }

    private static int Choose(nuint a, nuint b, int x)
    {
        int read = Relay(ref (x < 0 ? ref a : ref b));
        return read + 3 * (int)a + 7 * (int)b;
    }

    public static int Field(int x)
    {
        Signed pair;
        pair.A = x;
        pair.B = ~(nint)x;
        int read = Relay(ref (x < 0 ? ref pair.A : ref pair.B));
        return read + 3 * (int)pair.A + 7 * (int)pair.B;
    }

    public static int FieldU(int x)
    {
        Unsigned pair;
        pair.A = (uint)x;
        pair.B = ~(nuint)(uint)x;
        int read = Relay(ref (x < 0 ? ref pair.A : ref pair.B));
        return read + 3 * (int)pair.A + 7 * (int)pair.B;
    }

    private static int Share(ref nint dst, ref nint alias) => Relay(ref dst) + (int)alias;
    private static int Share(ref nuint dst, ref nuint alias) => Relay(ref dst) + (int)alias;

    public static int Alias(int x)
    {
        nint a = x;
        return Share(ref a, ref a) + (int)a;
    }

    public static int AliasU(int x)
    {
        nuint a = (uint)x;
        return Share(ref a, ref a) + (int)a;
    }

    private static int Mutate(ref int p) => p ^= 5;
    private static int Mutate(ref long p) => (int)(p ^= 0x1234567800000023L);
    private static int Mutate(ref ulong p) => (int)(p ^= 0xfedcba9880000031UL);

    public static int Int32(int x) => Mutate(ref x) + x;

    public static int Int64(int x)
    {
        long a = x;
        return Mutate(ref a) + (int)(a >> 17);
    }

    public static int UInt64(int x)
    {
        ulong a = (uint)x;
        return Mutate(ref a) + (int)(a >> 17);
    }

    // All five overloads are reachable in the same plan, with one address per call site.
    public static int Identity(int x)
    {
        nint a = x;
        nuint b = (uint)x;
        long c = x;
        ulong d = (uint)x;
        return Mutate(ref a) + Mutate(ref b) + Mutate(ref x) + Mutate(ref c) + Mutate(ref d);
    }

    private static ref nint Borrow(ref nint p) => ref p;
    private static ref nuint Borrow(ref nuint p) => ref p;

    public static int Return(int x)
    {
        nint a = x;
        return Relay(ref Borrow(ref a)) + (int)a;
    }

    public static int ReturnU(int x)
    {
        nuint a = (uint)x;
        return Relay(ref Borrow(ref a)) + (int)a;
    }
}
