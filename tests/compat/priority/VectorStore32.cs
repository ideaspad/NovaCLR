using System;
using System.Numerics;
using System.Runtime.Intrinsics;

public static class VectorStore32Cases
{
    public static int RepeatQuarter(int x)
    {
        var source = Vector64.Create(x, x ^ 0x7a123456);
        var result = Vector256.Create(source);
        int value = 0;
        for (int i = 0; i < Vector256<int>.Count; ++i)
            value = unchecked(value * 31 + result.GetElement(i));
        return value;
    }

    public static int RepeatEighth(int x)
    {
        var source = Vector64.Create(BitConverter.Int32BitsToSingle(x), -0.0f);
        var result = Vector512.Create(source);
        int value = 0;
        for (int i = 0; i < Vector512<float>.Count; ++i)
            value = unchecked(value * 31 + BitConverter.SingleToInt32Bits(result.GetElement(i)));
        return value;
    }

    public static int RepeatBytes(int x)
    {
        var source = Vector128.CreateSequence((byte)x, (byte)13);
        var result = Vector512.Create(source);
        int value = 0;
        for (int i = 0; i < Vector512<byte>.Count; ++i)
            value = unchecked(value * 33 + result.GetElement(i));
        return value;
    }

    public static int RepeatHalf(int x)
    {
        var low = Vector64.Create(x, -1);
        var right = Vector128.Create(low);
        var left = Vector128.Create(x, 2, 3, 4);
        var block = Vector256.Create(left, right);
        var result = Vector512.Create(block);
        int hash = 0;
        for (int i = 0; i < Vector512<int>.Count; ++i) hash = unchecked(hash * 13 + result.GetElement(i));
        return hash;
    }

    public static int MutableSpan(int x)
    {
        var source = new int[Vector<int>.Count + 1];
        Span<int> data = source;
        data[1] = x;
        data[2] = x ^ 12;
        var value = new Vector<int>(data.Slice(1));
        data[1] = 42;
        var single = new float[Vector<float>.Count + 1];
        Span<float> floats = single;
        floats[1] = -0.0f;
        floats[2] = BitConverter.Int32BitsToSingle(x);
        var payload = new Vector<float>(floats.Slice(1));
        floats.Clear();
        int bits = BitConverter.SingleToInt32Bits(payload[0]);
        bits = unchecked(bits * 31 + BitConverter.SingleToInt32Bits(payload[1]));
        return unchecked(bits * 31 + value[0] * 13 + value[1]);
    }

    public static int MutableSpanBounds(int x)
    {
        var source = new int[Vector<int>.Count];
        Span<int> data = source;
        try { return new Vector<int>(data.Slice((x & 1) + 1))[0]; }
        catch (ArgumentOutOfRangeException e) { return e.ParamName == "values" ? x + 1 : x - 3; }
    }
}
