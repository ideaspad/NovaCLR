using System;

internal enum ClosedByte : byte { Max = 255 }
internal enum ClosedSByte : sbyte { Low = -128 }
internal enum ClosedShort : short { Low = -32768 }
internal enum ClosedUShort : ushort { Max = 65535 }
internal enum ClosedInt : int { Low = int.MinValue }
internal enum ClosedUInt : uint { Max = uint.MaxValue }
internal enum ClosedLong : long { Low = long.MinValue }
internal enum ClosedULong : ulong { Max = ulong.MaxValue }
internal enum ClosedBytePeer : byte { Max = 255 }

public static class ClosedEnumVectorCases
{
    private static T Get<T>(T[] data, int index) => data[index];
    private static void Set<T>(T[] data, int index, T value) => data[index] = value;
    private static void Clear<T>(T[] data, int index) => data[index] = default;
    private static T[] Fresh<T>(int count) => new T[count];
    private static T[] Echo<T>(T[] data) => data;
    private static T[] Copy<T>(T[] data)
    {
        var result = new T[data.Length];
        for (int i = 0; i < result.Length; ++i) result[i] = data[i];
        return result;
    }
    private static void Relay<T>(T[] data, T value)
    {
        Set(data, 0, value);
        Set(data, 1, Get(data, 0));
    }

    public static int ReadSigned(int x)
    {
        var data = new ClosedSByte[1];
        data[0] = unchecked((ClosedSByte)(x + 128));
        return (int)Get(data, 0);
    }

    public static int UnsignedWrite(int x)
    {
        var data = new ClosedUShort[1];
        Set(data, 0, unchecked((ClosedUShort)(x + 32768)));
        return (int)data[0];
    }

    public static int Alloc(int x)
    {
        var data = Fresh<ClosedLong>(2);
        data[0] = (ClosedLong)((long)x << 32);
        return (int)((long)data[0] >> 34) + (int)data[1] + data.Length;
    }

    public static int ClearWide(int x)
    {
        var data = new ClosedULong[2];
        data[0] = ClosedULong.Max;
        data[1] = ClosedULong.Max;
        Clear(data, x & 1);
        return (int)((ulong)data[0] >> 48) + (int)data[1];
    }

    public static int CopyWide(int x)
    {
        var data = new ClosedULong[2];
        data[0] = (ClosedULong)(((ulong)(uint)x << 32) | (uint)~x);
        data[1] = ClosedULong.Max;
        var result = Copy(data);
        data[0] = 0;
        return (int)((ulong)result[0] >> 36) ^ (int)result[0] ^ (int)result[1];
    }

    public static int EchoTwice(int x)
    {
        var first = Echo(new ClosedByte[2]);
        var other = Echo(new ClosedBytePeer[2]);
        first[0] = unchecked((ClosedByte)x);
        other[0] = unchecked((ClosedBytePeer)~x);
        return (int)first[0] * 257 + (int)other[0];
    }

    public static int RelayShort(int x)
    {
        var data = new ClosedShort[2];
        Relay(data, unchecked((ClosedShort)(x + 32768)));
        return (int)data[0] * 11 + (int)data[1];
    }

    private static T Exchange<T>(T[] data, int index, T value)
    {
        ref T cell = ref data[index];
        T old = cell;
        cell = value;
        return old;
    }

    public static int SignedAndUnsigned(int x)
    {
        var left = Fresh<ClosedInt>(2);
        var right = Fresh<ClosedUInt>(2);
        Relay(left, (ClosedInt)x);
        Relay(right, unchecked((ClosedUInt)~x));
        Clear(left, x & 1);
        Clear(right, 0);
        return (int)Get(left, 0) ^ (int)Get(left, 1) ^ (int)((uint)Get(right, 1) >> 4) ^ (int)Get(right, 0);
    }

    public static int ClearNarrow(int x)
    {
        var data = Fresh<ClosedByte>(2);
        Relay(data, unchecked((ClosedByte)(x + 129)));
        Clear(data, x & 1);
        return (int)Get(data, 0) * 31 + (int)Get(data, 1);
    }

    public static int ExchangeByte(int x)
    {
        var data = new ClosedSByte[1];
        data[0] = ClosedSByte.Low;
        int old = (int)Exchange(data, 0, unchecked((ClosedSByte)x));
        return (int)data[0] ^ old;
    }

    public static int ExchangeLong(int x)
    {
        var data = new ClosedULong[1];
        data[0] = ClosedULong.Max;
        int old = (int)Exchange(data, 0, (ClosedULong)((ulong)(uint)x << 32));
        return (int)((ulong)data[0] >> 40) ^ old;
    }

    private static T Identity<T>(T value) => value;
    private static T Forward<T>(T value) => Identity(value);

    public static int VectorArgument(int x)
    {
        var data = new ClosedLong[2];
        var alias = Forward(data);
        alias[x & 1] = (ClosedLong)((long)x << 32);
        return (int)((long)data[x & 1] >> 33) ^ alias.Length;
    }

    public static int ExchangeShort(int x)
    {
        var data = Fresh<ClosedShort>(1);
        Set(data, 0, ClosedShort.Low);
        int old = (int)Exchange(data, 0, unchecked((ClosedShort)(x + 32769)));
        return old * 2 + (int)Get(data, 0);
    }

    public static int ExchangeUInt(int x)
    {
        var data = Fresh<ClosedUInt>(1);
        Set(data, 0, ClosedUInt.Max);
        int old = (int)Exchange(data, 0, unchecked((ClosedUInt)x));
        return old ^ (int)((uint)Get(data, 0) >> 6);
    }

    public static int AddressBounds(int x)
    {
        var data = new ClosedByte[1];
        data[0] = ClosedByte.Max;
        try
        {
            int old = (int)Exchange(data, x, (ClosedByte)123);
            return old + (int)data[0];
        }
        catch (IndexOutOfRangeException)
        {
            return (int)data[0] - 37;
        }
    }

    public static int NullOrEmpty(int x)
    {
        ClosedULong[] data = x < 0 ? null : Fresh<ClosedULong>(0);
        try
        {
            return (int)Exchange(data, 0, ClosedULong.Max);
        }
        catch (NullReferenceException)
        {
            return 19;
        }
        catch (IndexOutOfRangeException)
        {
            return 31;
        }
    }

    private static T[] Constrained<T>(T[] source) where T : struct, Enum => Copy(source);

    public static int ConstrainedCopy(int x)
    {
        var data = new ClosedUShort[1];
        data[0] = unchecked((ClosedUShort)x);
        var copy = Constrained(data);
        data[0] = 0;
        return (int)copy[0];
    }

    private static T AfterCollect<T>(T value)
    {
        var data = new T[1];
        data[0] = value;
        ref T cell = ref data[0];
        GC.Collect();
        return cell;
    }

    public static int AddressOwner(int x) => (int)AfterCollect((ClosedInt)x);

    private static T Mixed<T, U>(T[] left, U[] right, T value, U peer)
    {
        ref T cell = ref left[0];
        right[0] = peer;
        T old = cell;
        cell = value;
        return old;
    }

    public static int DistinctByteAddresses(int x)
    {
        var left = new ClosedByte[1];
        var right = new ClosedBytePeer[1];
        left[0] = ClosedByte.Max;
        var old = Mixed(left, right, unchecked((ClosedByte)x), unchecked((ClosedBytePeer)~x));
        return (int)old + (int)left[0] * 257 + (int)right[0];
    }
}
