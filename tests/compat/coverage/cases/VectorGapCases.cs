using System;
using System.Numerics;

public static class VectorGapCases
{
    public static unsafe int LoadPair(int x)
    {
        int* data = stackalloc int[3];
        data[0] = 71;
        data[1] = x;
        data[2] = unchecked((int)0x80000000);
        Vector2 v = Vector2.Load((float*)(data + 1));
        return BitConverter.SingleToInt32Bits(v.X) ^ BitConverter.SingleToInt32Bits(v.Y);
    }

    public static unsafe int LoadTriple(int x)
    {
        int* data = stackalloc int[4];
        data[0] = 91;
        data[1] = unchecked((int)0xff800000);
        data[2] = x;
        data[3] = 0x7fc12345;
        Vector3 v = Vector3.Load((float*)(data + 1));
        return unchecked(BitConverter.SingleToInt32Bits(v.X) + 3 * BitConverter.SingleToInt32Bits(v.Y)
                         + 5 * BitConverter.SingleToInt32Bits(v.Z));
    }

    public static unsafe int StorePair(int x)
    {
        int* data = stackalloc int[4];
        data[0] = 37;
        data[3] = 83;
        Vector.Store(new Vector2(-0f, BitConverter.Int32BitsToSingle(x)), (float*)(data + 1));
        return unchecked(data[0] + data[1] + 3 * data[2] + 5 * data[3]);
    }

    public static unsafe int StoreTriple(int x)
    {
        int* data = stackalloc int[5];
        data[0] = 43;
        data[4] = 97;
        Vector.Store(new Vector3(BitConverter.Int32BitsToSingle(x), float.Epsilon, float.PositiveInfinity),
                     (float*)(data + 1));
        return unchecked(data[0] + data[1] + 3 * data[2] + 5 * data[3] + 7 * data[4]);
    }
}
