using System;

namespace Linked;

public static class Entry
{
    public static int Caught(int x)
    {
        try
        {
            Middle.Check(x);
            return x ^ 73;
        }
        catch (OverflowException)
        {
            return -911;
        }
    }

    public static int Uncaught(int x)
    {
        Middle.Check(x);
        return x + 2;
    }

    public static int Signed(int x) => (int)Middle.Signed((nint)(((long)x << 8) + 0x102030405L));
    public static int Unsigned(int x) => (int)Middle.Unsigned((nuint)(((ulong)(uint)x << 12) + 0x808070605UL));

    public static int Wide(int x) => (int)Middle.Combine(((long)x << 13) - 19, (x & 255) + 0.25f, 19.5);
    public static int WideUnsigned(int x) =>
        (int)Middle.Combine(((ulong)(uint)x << 15) + 47, (x & 255) + 0.5f, 11.25);

    public static int Direct(int x) => (int)Leaf.Pick<long, int>(x - 11L, x, x + 3L, x);
    public static int Nested(int x) => (int)Middle.Both(x);
    public static int Swapped(int x) => (int)Leaf.Swap<long, double>(x - 6L, 37.5, x + 27L, x);
    public static int Owner(int x) => (int)GenericOwner<long>.Pick<int>(x - 12L, x, x + 9L, x);
    public static int OwnerRelay(int x) => (int)GenericOwner<long>.Forward<int>(x + 13L, x, x - 23L, x);
    public static int OwnerEcho(int x) => (int)(GenericOwner<long>.Echo((long)x << 32) >> 32);

    // All three instantiations execute the same MethodSpec in this body.
    private static U Relay<T, U>(T other, U first, U second, int x) =>
        Leaf.Pick<U, T>(first, other, second, x);

    public static int Local(int x)
    {
        long first = Relay<double, long>(7.25, ((long)x << 17) - 79, x + 25L, x);
        double second = Relay<long, double>(first, 41.25, -11.75, x);
        long third = Relay<int, long>(x, first + 3, first - 5, x);
        return (int)((first >> 9) + (long)(second * 4) + third);
    }

    public static int LocalOwner(int x)
    {
        long first = Caller<long>.Forward<double>(x + 21L, 8.125, ((long)x << 23) - 47, x);
        double second = Caller<double>.Forward<long>(-37.25, first, 79.5, x);
        int third = Caller<int>.Forward<long>(x - 5, first, x + 7, x);
        return (int)((first >> 13) + (long)(second * 8) - third);
    }

    public static int Widths(int x) => Middle.SizesFor(x) ^ Sizes<char>.Combine<byte>(x);
}

public static class Caller<T>
{
    public static T Forward<U>(T first, U other, T second, int x) =>
        GenericOwner<U>.Take<T>(other, first, second, x);
}

public static class Twins
{
    public static int Same(int x) => (int)Pairs.Same(x);
    public static int Mixed(int x) => (int)Pairs.Mixed(x);
}
