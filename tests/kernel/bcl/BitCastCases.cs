using System.Runtime.CompilerServices;

namespace Nova.Tests;

public static class BitCastCases
{
    private struct Pair
    {
        public short Low;
        public short High;
    }

    private struct Holder
    {
        public object Value;
    }

    private enum Flag : sbyte { MinusOne = -1 }

    public static int RoundTrip(int bits) =>
        Unsafe.BitCast<float, int>(Unsafe.BitCast<int, float>(bits));

    public static int High(int bits) =>
        Unsafe.BitCast<int, Pair>(bits).High;

    public static int Pack(int bits) =>
        Unsafe.BitCast<Pair, int>(new Pair { Low = (short)bits, High = -1 });

    public static int Signed(int bits) =>
        (int)Unsafe.BitCast<byte, Flag>((byte)bits);

    public static int Wide(int bits) =>
        (int)Unsafe.BitCast<double, long>(Unsafe.BitCast<long, double>((long)bits));

    public static int WrongSize(int bits) => (int)Unsafe.BitCast<int, long>(bits);

    public static int ContainsReference(int bits) =>
        (int)Unsafe.BitCast<Holder, long>(new Holder { Value = null }) + bits;

    public static int DirectAddress(int bits) => Unsafe.As<int, byte>(ref bits);

    public static int DirectRead(int bits)
    {
        byte value = (byte)bits;
        return Unsafe.ReadUnaligned<byte>(ref value);
    }
}
