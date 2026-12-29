using System;
using System.Numerics;

public static class VectorFrameCases
{
    public static unsafe int ScalarBorrow(int x)
    {
        byte* area = stackalloc byte[10];
        area[0] = 29;
        area[9] = 47;
        float* p = (float*)(area + 1);
        p[0] = BitConverter.Int32BitsToSingle(x);
        p[1] = BitConverter.Int32BitsToSingle(unchecked((int)0xffc12345));
        if ((x & 1) != 0) ++p;
        return unchecked(3 * BitConverter.SingleToInt32Bits(*p) + area[0] + 7 * area[9]);
    }

    public static unsafe int BorrowTriple(int x)
    {
        float* p = stackalloc float[4];
        p[0] = -0f;
        p[1] = BitConverter.Int32BitsToSingle(x);
        p[2] = float.Epsilon;
        p[3] = float.NegativeInfinity;
        if (x < 0) ++p;
        Vector3 v = Vector3.Load(p);
        return unchecked(BitConverter.SingleToInt32Bits(v.X) + 3 * BitConverter.SingleToInt32Bits(v.Y)
                       + 5 * BitConverter.SingleToInt32Bits(v.Z));
    }

    public static unsafe int LoadQuad(int x)
    {
        int* data = stackalloc int[5];
        data[0] = 31;
        data[1] = unchecked((int)0x80000000);
        data[2] = x;
        data[3] = 0x7fc12345;
        data[4] = 1;
        Vector4 v = Vector4.Load((float*)(data + 1));
        return unchecked(BitConverter.SingleToInt32Bits(v.X) + 3 * BitConverter.SingleToInt32Bits(v.Y)
                       + 5 * BitConverter.SingleToInt32Bits(v.Z) + 7 * BitConverter.SingleToInt32Bits(v.W));
    }

    public static unsafe int StoreQuad(int x)
    {
        int* data = stackalloc int[6];
        data[0] = 19;
        data[5] = 53;
        Vector.Store(new Vector4(float.NegativeInfinity, -0f, BitConverter.Int32BitsToSingle(x),
                                 BitConverter.Int32BitsToSingle(0x7fc12345)), (float*)(data + 1));
        return unchecked(data[0] + 3 * data[1] + 5 * data[2] + 7 * data[3] + 11 * data[4] + 13 * data[5]);
    }
}
