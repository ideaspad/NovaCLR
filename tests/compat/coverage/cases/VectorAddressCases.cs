using System;
using System.Numerics;

public static class VectorAddressCases
{
    public static unsafe int PointerRoundTrip(int x)
    {
        byte* source = stackalloc byte[68];
        byte* target = stackalloc byte[68];
        source[1] = (byte)x;
        source[2] = 0x91;
        source[8] = 0xC6;
        source[16] = 0xFE;
        target[0] = 37;
        Vector<byte> v = Vector.Load(source + 1);
        Vector.Store(v, target + 1);
        return target[0] + target[1] * 3 + target[2] * 5 + target[8] * 7 + target[16] * 11;
    }

    public static unsafe int AlignedRoundTrip(int x)
    {
        int* source = stackalloc int[16];
        int* target = stackalloc int[16];
        source[0] = x;
        source[1] = -7;
        source[2] = 0x7fc12345;
        source[3] = 231;
        Vector<int> v = Vector.LoadAligned(source);
        Vector.StoreAligned(v, target);
        return unchecked(target[0] + 3 * target[1] + 5 * target[2] + 7 * target[3]);
    }

    public static unsafe int NonTemporal(int x)
    {
        float* source = stackalloc float[16];
        float* target = stackalloc float[16];
        source[0] = -0f;
        source[1] = BitConverter.Int32BitsToSingle(x);
        source[2] = float.NegativeInfinity;
        source[3] = BitConverter.Int32BitsToSingle(0x7fc12345);
        Vector<float> v = Vector.LoadAlignedNonTemporal(source);
        Vector.StoreAlignedNonTemporal(v, target);
        return unchecked(BitConverter.SingleToInt32Bits(target[0]) + 3 * BitConverter.SingleToInt32Bits(target[1])
                       + 5 * BitConverter.SingleToInt32Bits(target[2]) + 7 * BitConverter.SingleToInt32Bits(target[3]));
    }

    public static unsafe int BorrowWithOffset(int x)
    {
        int* source = stackalloc int[18];
        int* target = stackalloc int[18];
        source[1] = x;
        source[2] = 0x3f000000;
        source[3] = 11;
        source[4] = -19;
        target[0] = 29;
        Vector<int> v = Vector.LoadUnsafe(ref source[0], (nuint)1);
        Vector.StoreUnsafe(v, ref target[0], (nuint)2);
        return unchecked(target[0] + 3 * target[2] + 5 * target[3] + 7 * target[4] + 11 * target[5]);
    }

    public static unsafe int BorrowSingle(int x)
    {
        float* area = stackalloc float[32];
        area[0] = float.PositiveInfinity;
        area[1] = -0f;
        area[2] = BitConverter.Int32BitsToSingle(x);
        area[3] = float.Epsilon;
        Vector<float> v = Vector.LoadUnsafe(ref area[0]);
        Vector.StoreUnsafe(v, ref area[1]);
        return unchecked(BitConverter.SingleToInt32Bits(area[1]) + 3 * BitConverter.SingleToInt32Bits(area[2])
                       + 5 * BitConverter.SingleToInt32Bits(area[3]) + 7 * BitConverter.SingleToInt32Bits(area[4]));
    }

    public static int ArrayBorrow(int x)
    {
        int[] data = new int[20];
        data[1] = x;
        data[2] = 53;
        data[3] = 23;
        data[4] = 99;
        Vector<int> v = Vector.LoadUnsafe(ref data[0], (nuint)1);
        Vector.StoreUnsafe(v, ref data[1], (nuint)1);
        return unchecked(data[1] + 3 * data[2] + 5 * data[3] + 7 * data[4] + 11 * data[5]);
    }
}
