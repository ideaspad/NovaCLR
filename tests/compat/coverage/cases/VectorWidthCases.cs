using System;
using System.Numerics;

public static class VectorWidthCases
{
    public static unsafe int PointerTail(int x)
    {
        int* source = stackalloc int[20];
        int* target = stackalloc int[20];
        int count = Vector<int>.Count;
        source[1] = 53;
        source[count] = x;
        target[0] = 71;
        target[count + 1] = 79;
        Vector<int> input = Vector.Load(source + 1);
        Vector.Store(input, target + 1);
        return unchecked(count + 3 * target[0] + 5 * target[1] + 7 * target[count] + 11 * target[count + 1]);
    }

    public static unsafe int BorrowTail(int x)
    {
        float* source = stackalloc float[20];
        float* target = stackalloc float[20];
        int count = Vector<float>.Count;
        source[1] = -0f;
        source[count] = BitConverter.Int32BitsToSingle(x);
        target[0] = float.Epsilon;
        target[count + 2] = BitConverter.Int32BitsToSingle(0x7fc12345);
        var input = Vector.LoadUnsafe(ref source[0], (nuint)1);
        Vector.StoreUnsafe(input, ref target[0], (nuint)2);
        return unchecked(count + 3 * BitConverter.SingleToInt32Bits(target[2])
                       + 5 * BitConverter.SingleToInt32Bits(target[count + 1])
                       + 7 * BitConverter.SingleToInt32Bits(target[count + 2]));
    }

    public static int ArrayTail(int x)
    {
        int[] cells = new int[32];
        int count = Vector<int>.Count;
        cells[count] = x;
        cells[1] = -23;
        cells[count + 2] = 83;
        var input = Vector.LoadUnsafe(ref cells[0], (nuint)1);
        Vector.StoreUnsafe(input, ref cells[0], (nuint)2);
        return unchecked(count + cells[1] * 3 + cells[2] * 5 + cells[count + 1] * 7 + cells[count + 2] * 11);
    }

    public static unsafe int AlignedTail(int x)
    {
        byte* raw = stackalloc byte[160];
        byte* source = (byte*)(((nuint)raw + 31) & ~(nuint)31);
        byte* target = source + 64;
        int count = Vector<byte>.Count;
        source[0] = 43;
        source[count - 1] = (byte)x;
        target[count] = 59;
        Vector<byte> v = Vector.LoadAligned(source);
        Vector.StoreAligned(v, target);
        return unchecked(count + 3 * target[0] + 5 * target[count - 1] + 7 * target[count]);
    }

    public static unsafe int StreamingTail(int x)
    {
        int* raw = stackalloc int[40];
        int* source = (int*)(((nuint)raw + 31) & ~(nuint)31);
        int* target = source + 16;
        int count = Vector<int>.Count;
        source[0] = 0x7fc12345;
        source[count - 1] = x;
        target[count] = -37;
        Vector<int> v = Vector.LoadAlignedNonTemporal(source);
        Vector.StoreAlignedNonTemporal(v, target);
        return unchecked(count + 3 * target[0] + 5 * target[count - 1] + 7 * target[count]);
    }
}
