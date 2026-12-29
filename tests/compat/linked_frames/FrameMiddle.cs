namespace Linked;

public static class Middle
{
    public static void Check(int x) => Leaf.Guard(x);

    public static nint Signed(nint x) => Leaf.Native(x);
    public static nuint Unsigned(nuint x) => Leaf.Native(x);

    public static long Combine(long x, float y, double z) => Leaf.Mix(x, y, z);
    public static ulong Combine(ulong x, float y, double z) => Leaf.Mix(x, y, z);

    private static int Step<T, U>(int x) where T : unmanaged where U : unmanaged =>
        Sizes<U>.Stride<T>(x);

    public static int SizesFor(int x)
    {
        int first = Sizes<byte>.Combine<long>(x);
        first ^= Step<int, short>(x) + Step<short, int>(x + 5);
        first += Sizes<Narrow>.Combine<Wide>(x - 3);
        first ^= Sizes<Wide>.Combine<Narrow>(x + 1);
        first += Sizes<Wide>.Forward<Narrow>(x - 2);
        first ^= (int)GenericOwner<Narrow>.Echo((Narrow)x);
        first += (int)((ulong)GenericOwner<Wide>.Echo((Wide)((ulong)(uint)x << 32)) >> 32);
        int second = Sizes<long>.Combine<byte>(first);
        int third = Sizes<short>.Combine<float>(second);
        return Sizes<nuint>.Combine<char>(third) ^ Sizes<bool>.Combine<double>(x + 1);
    }

    public static long Both(int x)
    {
        long first = Leaf.Pick<long, int>(((long)x << 29) + 31, x, (long)x - 5, x);
        double second = Leaf.Pick<double, long>(88.75, first, -17.5, x);
        long third = Leaf.Pick<long, double>(first + 7, second, first - 13, x);
        return third + (long)(second * 4);
    }
}

public static class Pairs
{
    public static long Same(int x) =>
        Relation<Narrow>.Forward<Narrow>(x) + (long)Relation<Peer>.Forward<Peer>(x + 1);

    public static long Mixed(int x) =>
        Relation<Narrow>.Forward<Narrow>(x) + (long)Relation<Peer>.Forward<Peer>(x + 1)
        - Relation<Narrow>.Forward<Peer>(x - 2) + Relation<Peer>.Forward<Narrow>(x + 4)
        - Relation<Narrow>.Forward<Peer>(x + 5);
}
