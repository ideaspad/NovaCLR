using System;
using System.Buffers.Binary;
using System.Runtime.InteropServices;

public static class StackBytes32Cases
{
    public static int Endian(int x)
    {
        Span<byte> data = stackalloc byte[11];
        data[0] = 7;
        data[^1] = 3;
        BinaryPrimitives.WriteInt32BigEndian(data.Slice(1), x);
        BinaryPrimitives.WriteInt32LittleEndian(data.Slice(5, 4), ~x);
        ReadOnlySpan<byte> view = data;
        return BinaryPrimitives.ReadInt32BigEndian(view.Slice(1)) ^
               BinaryPrimitives.ReadInt32BigEndian(view.Slice(5, 4)) ^
               (view[0] + view[^1] + view.Length);
    }

    private static int Fold(ReadOnlySpan<byte> values)
    {
        int sum = 0;
        for (int i = 0; i < values.Length; ++i) sum += values[i];
        return sum;
    }

    private static void Store(Span<byte> values, int x)
    {
        BinaryPrimitives.WriteInt32LittleEndian(values, x);
        values[^1] = 11;
    }

    public static int Nested(int x)
    {
        Span<byte> data = stackalloc byte[8];
        data.Clear();
        Store(data, x);
        GC.Collect();
        return Fold(data);
    }

    public static int Bounds(int x)
    {
        int size = (x & 7) + 1;
        Span<byte> data = stackalloc byte[size];
        data[^1] = 5;
        try { data[size] = 13; }
        catch (IndexOutOfRangeException) { x ^= 1; }
        try { data.Slice(-1); }
        catch (ArgumentOutOfRangeException) { x ^= 2; }
        ReadOnlySpan<byte> tail = data.Slice(size);
        if (!tail.IsEmpty || tail.Length != 0) return -1;
        try { x += tail[0]; }
        catch (IndexOutOfRangeException) { x ^= 4; }
        return x ^ (data[^1] + data.Length);
    }

    public static int ShortWrite(int x)
    {
        Span<byte> data = stackalloc byte[3];
        data[1] = 19;
        if (BinaryPrimitives.TryWriteInt32BigEndian(data, x)) return -1;
        if (BinaryPrimitives.TryReadInt32LittleEndian(data, out int result)) return -2;
        try { BinaryPrimitives.WriteInt32LittleEndian(data, x); }
        catch (ArgumentOutOfRangeException) { x ^= 8; }
        return x ^ result ^ data[1];
    }

    public static int Unwind(int x)
    {
        Span<byte> data = stackalloc byte[8];
        data.Clear();
        try
        {
            BinaryPrimitives.WriteInt32LittleEndian(data, x);
            data[^1] = 3;
            if (x == 0) throw new ArgumentException();
        }
        catch (ArgumentException) when (x == 0) { data[4] = 9; }
        finally { ++data[^1]; }
        return Fold(data);
    }

    public static int AliasedSlices(int x)
    {
        var managed = new byte[8];
        Span<byte> local = stackalloc byte[8];
        local.Fill(3);
        managed[0] = 23;
        if (local[0] != 3) return -1;
        local[0] = (byte)x;
        local.Slice(0, 5).CopyTo(local.Slice(2));
        if (managed[0] != 23) return -2;
        local.CopyTo(managed);
        var snapshot = local.ToArray();
        local.Clear();
        return managed[2] ^ (snapshot[0] << 8) ^ Fold(local);
    }

    public static unsafe int ReadonlyPointer(int x)
    {
        byte* bytes = stackalloc byte[9];
        var writer = new Span<byte>(bytes + 1, 8);
        BinaryPrimitives.WriteInt32LittleEndian(writer, x);
        BinaryPrimitives.WriteInt32LittleEndian(writer.Slice(4), 145);
        var view = new ReadOnlySpan<byte>(bytes + 1, 8);
        bytes[5] = 8;
        return BinaryPrimitives.ReadInt32LittleEndian(view) ^ view[4];
    }

    public static int Empty(int x)
    {
        int n = x & 7;
        Span<byte> values = stackalloc byte[n];
        if (values.Length != n || values.IsEmpty != (n == 0)) return -1;
        if (n != 0) values[n - 1] = 42;
        if (!values.Slice(n).IsEmpty) return -2;
        return n == 0 ? x : x ^ values[n - 1];
    }

    public static int Reborrow(int x)
    {
        Span<byte> data = stackalloc byte[9];
        data.Fill(4);
        var writer = MemoryMarshal.CreateSpan(ref data[1], 4);
        if (!BinaryPrimitives.TryWriteInt32BigEndian(writer, x)) return -1;
        MemoryMarshal.GetReference(data.Slice(5)) = 31;
        var view = MemoryMarshal.CreateReadOnlySpan(ref data[1], 5);
        if (!BinaryPrimitives.TryReadInt32BigEndian(view, out int y)) return -2;
        return y ^ view[^1] ^ data[8];
    }

    private static int FailInChild(Span<byte> destination, int x)
    {
        Span<byte> scratch = stackalloc byte[4];
        BinaryPrimitives.WriteInt32BigEndian(scratch, x);
        try { throw new ArgumentException(); }
        finally { scratch.CopyTo(destination); }
    }

    public static int ChildUnwind(int x)
    {
        Span<byte> data = stackalloc byte[5];
        data[0] = 19;
        try { return FailInChild(data.Slice(1), x); }
        catch (ArgumentException)
        {
            GC.Collect();
            return data[0] ^ BinaryPrimitives.ReadInt32BigEndian(data.Slice(1));
        }
    }

    public static unsafe int NegativeCount(int x)
    {
        byte* data = stackalloc byte[1];
        try { return new Span<byte>(data, -1).Length; }
        catch (ArgumentOutOfRangeException e) { x ^= e.ParamName == null ? 17 : 19; }
        try { return new ReadOnlySpan<byte>(data, -1).Length; }
        catch (ArgumentOutOfRangeException e) { x ^= e.ParamName == null ? 31 : 33; }
        return x;
    }

    public static int UnalignedWide(int x)
    {
        Span<byte> data = stackalloc byte[11];
        data.Fill(3);
        long input = ((long)x << 32) ^ 0xA01B7E5;
        BinaryPrimitives.WriteInt64LittleEndian(data.Slice(1, 8), input);
        ReadOnlySpan<byte> view = data.Slice(1, 8);
        if (BinaryPrimitives.ReadInt64LittleEndian(view) != input) return -1;
        long swapped = BinaryPrimitives.ReadInt64BigEndian(view);
        if (data[0] != 3 || data[9] != 3) return -2;
        return (int)(swapped ^ (swapped >> 32));
    }

    public static int LocalByteReferences(int x)
    {
        Span<byte> data = stackalloc byte[6];
        data.Clear();
        ref byte writable = ref data[2];
        ReadOnlySpan<byte> view = data.Slice(2);
        ref readonly byte alias = ref view[0];
        writable = (byte)x;
        GC.Collect();
        try { throw new ArgumentException(); }
        catch (ArgumentException) { ++writable; }
        finally { writable ^= 0x43; }
        return writable + alias * 257;
    }

    public static int Converter(int x)
    {
        var managed = new byte[18];
        managed[1] = 0x55;
        Span<byte> data = stackalloc byte[18];
        data.Fill(4);
        long value = ((long)x << 22) + 123;
        if (!BitConverter.TryWriteBytes(data.Slice(1, 8), value)) return -1;
        if (!BitConverter.TryWriteBytes(data.Slice(9, 4), x)) return -2;
        if (BitConverter.TryWriteBytes(data.Slice(13, 3), x)) return -3;
        ReadOnlySpan<byte> view = data;
        if (BitConverter.ToInt64(view.Slice(1)) != value || view[14] != 4) return -4;
        try { return BitConverter.ToInt32(view.Slice(16)); }
        catch (ArgumentOutOfRangeException)
        {
            return managed[1] ^ BitConverter.ToInt32(view.Slice(9));
        }
    }
}
