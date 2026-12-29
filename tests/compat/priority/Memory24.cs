using System;
using System.Buffers.Binary;
using System.Runtime.InteropServices;

public static class Memory24Cases
{
    public static int FirstByte(int x)
    {
        byte[] bytes = new byte[5];
        MemoryMarshal.GetArrayDataReference(bytes) = (byte)(x + 51);
        bytes[1] = (byte)(x ^ 78);
        return (bytes[0] << 8) | MemoryMarshal.GetArrayDataReference(bytes);
    }

    public static int FirstOfSlice(int x)
    {
        byte[] bytes = new byte[7];
        Span<byte> mutable = bytes;
        ReadOnlySpan<byte> source = bytes;
        MemoryMarshal.GetReference(mutable.Slice(2, 3)) = (byte)(x - 17);
        bytes[1] = 37;
        return MemoryMarshal.GetReference(source.Slice(2)) + 257 * bytes[1];
    }

    public static int ReadWriteAlias(int x)
    {
        byte[] bytes = new byte[7];
        Span<byte> mutable = bytes;
        ReadOnlySpan<byte> source = bytes;
        BinaryPrimitives.WriteInt32BigEndian(mutable.Slice(1), x);
        MemoryMarshal.AsRef<byte>(mutable.Slice(3)) = (byte)(x + 31);
        return BinaryPrimitives.ReadInt32BigEndian(source.Slice(1)) ^ MemoryMarshal.AsRef<byte>(source.Slice(3));
    }

    public static int EmptyAsRef(int x)
    {
        byte[] bytes = new byte[7];
        ReadOnlySpan<byte> source = bytes;
        try { return MemoryMarshal.AsRef<byte>(source.Slice(1, 0)); }
        catch (ArgumentOutOfRangeException) { return x ^ 87; }
    }

    public static int ArraySpan(int x)
    {
        byte[] bytes = new byte[9];
        var mutable = MemoryMarshal.CreateSpan(ref bytes[1], 6);
        BinaryPrimitives.WriteInt32LittleEndian(mutable.Slice(1), x);
        var source = MemoryMarshal.CreateReadOnlySpan(in bytes[2], 4);
        return BinaryPrimitives.ReadInt32BigEndian(source) ^ bytes[3] ^ mutable.Length ^ source.Length;
    }

    public static int EmptySpan(int x)
    {
        byte[] bytes = new byte[0];
        var view = MemoryMarshal.CreateSpan(ref MemoryMarshal.GetArrayDataReference(bytes), 0);
        return view.IsEmpty ? x ^ 13 : 99;
    }

    public static int ByteMemory(int x)
    {
        byte[] bytes = new byte[9];
        ReadOnlyMemory<byte> source = bytes;
        var target = MemoryMarshal.AsMemory(source.Slice(3, 4));
        BinaryPrimitives.WriteInt32LittleEndian(target.Span, x);
        return BinaryPrimitives.ReadInt32BigEndian(source.Span.Slice(3)) ^ bytes[3] ^ target.Length;
    }

    public static int IntegerMemory(int x)
    {
        int[] values = new int[7];
        ReadOnlyMemory<int> source = values;
        var target = MemoryMarshal.AsMemory(source.Slice(2, 3));
        target.Span[1] = x * 37;
        return values[3] ^ source.Span[2] ^ target.Length;
    }
}
