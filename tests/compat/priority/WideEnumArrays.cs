using System;

internal enum VectorInt : int { Low = int.MinValue, High = int.MaxValue }
internal enum VectorUInt : uint { High = uint.MaxValue }
internal enum VectorLong : long { Low = long.MinValue, High = long.MaxValue }
internal enum VectorULong : ulong { High = ulong.MaxValue }
internal enum VectorOtherLong : long { Low = long.MinValue }

public static class WideEnumArrayCases
{
    private static VectorInt[] Set(VectorInt[] data, VectorInt value)
    {
        data[0] = value;
        return data;
    }

    private static VectorUInt[] Set(VectorUInt[] data, VectorUInt value)
    {
        data[0] = value;
        return data;
    }

    private static VectorLong[] Set(VectorLong[] data, VectorLong value)
    {
        data[0] = value;
        return data;
    }

    private static VectorULong[] Set(VectorULong[] data, VectorULong value)
    {
        data[0] = value;
        return data;
    }

    public static int IntControl(int x)
    {
        var data = new VectorInt[2];
        data[1] = (VectorInt)x;
        return (int)data[0] + (int)data[1];
    }

    public static int IntReturn(int x)
    {
        var data = new VectorInt[2];
        var alias = Set(data, (VectorInt)x);
        alias[1] = VectorInt.Low;
        return (int)data[0] ^ ((int)data[1] >> 19) ^ alias.Length;
    }

    public static int UIntReturn(int x)
    {
        var data = new VectorUInt[2];
        var alias = Set(data, (VectorUInt)(x ^ int.MinValue));
        alias[1] = VectorUInt.High;
        return (int)((uint)data[0] >> 19) ^ (int)((uint)data[1] >> 2) ^ alias.Length;
    }

    public static int LongReturn(int x)
    {
        long value = ((long)x << 32) | (uint)(x ^ 0x3ad98b2f);
        var data = new VectorLong[2];
        var alias = Set(data, (VectorLong)value);
        alias[1] = VectorLong.Low;
        return (int)((long)alias[0] >> 37) * 19 ^ (int)data[0] ^ (int)((long)data[1] >> 54);
    }

    public static int ULongReturn(int x)
    {
        ulong value = ((ulong)(uint)(~x) << 32) | (uint)(x ^ 0x74c91b57);
        var data = new VectorULong[2];
        var alias = Set(data, (VectorULong)value);
        alias[1] = VectorULong.High;
        return (int)((ulong)alias[0] >> 37) * 19 ^ (int)data[0] ^ (int)((ulong)data[1] >> 54);
    }

    private static int Pick(VectorLong[] data) => (int)((long)data[0] >> 33) + 7;
    private static int Pick(VectorOtherLong[] data) => (int)((long)data[0] >> 33) - 9;

    public static int DistinctLong(int x)
    {
        var first = new VectorLong[1];
        var second = new VectorOtherLong[1];
        first[0] = (VectorLong)((long)x << 32);
        second[0] = (VectorOtherLong)((long)~x << 32);
        return Pick(first) * 3 + Pick(second);
    }

    public static int LongBounds(int x)
    {
        var data = new VectorLong[2];
        data[0] = VectorLong.High;
        try
        {
            data[x] = VectorLong.Low;
            return (int)((long)data[0] >> 42) + (int)((long)data[1] >> 43);
        }
        catch (IndexOutOfRangeException)
        {
            return (int)((long)data[0] >> 41) + (int)data[1];
        }
    }

    private static VectorLong Fetch(VectorLong[] data) => data[0];
    private static VectorULong Fetch(VectorULong[] data) => data[0];

    public static int SignedAndUnsigned(int x)
    {
        var signed = Set(new VectorLong[1], (VectorLong)(((long)x << 32) | (uint)~x));
        var unsigned = Set(new VectorULong[1], (VectorULong)(((ulong)(uint)x << 32) | (uint)~x));
        return (int)((long)Fetch(signed) >> 35) ^ (int)((ulong)Fetch(unsigned) >> 35) ^
               (int)Fetch(signed) ^ (int)((ulong)Fetch(unsigned) >> 3);
    }

    public static int NullOrEmpty(int x)
    {
        VectorULong[] data = x < 0 ? null : new VectorULong[0];
        try
        {
            return (int)Fetch(data);
        }
        catch (NullReferenceException)
        {
            return 23;
        }
        catch (IndexOutOfRangeException)
        {
            return 41;
        }
    }

    public static int CopyBits(int x)
    {
        var data = new VectorULong[2];
        data[0] = (VectorULong)(((ulong)(uint)x << 32) | (uint)(x * 137 + 47));
        data[1] = data[0];
        data[0] = VectorULong.High;
        return (int)((ulong)data[1] >> 32) ^ (int)data[1] ^ (int)data[0];
    }
}
