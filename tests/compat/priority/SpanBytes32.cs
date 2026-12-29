using System;
using System.Buffers.Binary;
using System.Runtime.InteropServices;

public static class SpanBytes32Cases
{
    private static Span<byte> WholeWords(Span<byte> bytes)
    {
        return MemoryMarshal.AsBytes(MemoryMarshal.Cast<byte, uint>(bytes));
    }

    private static ReadOnlySpan<byte> WholeLongs(ReadOnlySpan<byte> bytes)
    {
        return MemoryMarshal.Cast<long, byte>(MemoryMarshal.Cast<byte, long>(bytes));
    }

    public static int RoundTrip(int x)
    {
        Span<byte> local = stackalloc byte[24];
        local.Fill(19);
        Span<byte> view = WholeWords(local.Slice(1, 19));
        ReadOnlySpan<byte> read = WholeLongs(local.Slice(1, 20));
        if (view.Length != 16 || read.Length != 16) return -1;
        var copy = MemoryMarshal.Cast<byte, byte>(view);
        BinaryPrimitives.WriteInt32BigEndian(copy.Slice(12), x);
        GC.Collect();
        if (local[17] != 19 || local[0] != 19) return -2;
        return BinaryPrimitives.ReadInt32BigEndian(read.Slice(12)) ^ view[0];
    }

    public static int RoundTripReadonly(int x)
    {
        var managed = new byte[18];
        var body = new Span<byte>(managed, 1, 17);
        body.Fill(13);
        var returned = MemoryMarshal.Cast<ushort, byte>(MemoryMarshal.Cast<byte, ushort>(body));
        ReadOnlySpan<byte> input = body;
        var read = MemoryMarshal.AsBytes(MemoryMarshal.Cast<byte, double>(input));
        if (returned.Length != 16 || read.Length != 16) return -1;
        returned[^1] = (byte)x;
        managed[2] = 27;
        var local = MemoryMarshal.AsBytes(MemoryMarshal.Cast<byte, float>(returned.Slice(1)));
        local[^1] = 99;
        return Fold(read) ^ Fold(returned.Slice(3)) ^ managed[17];
    }

    private static int Change(Span<byte> data, int x)
    {
        ref byte location = ref data[2];
        var view = new Span<byte>(ref location);
        var read = new ReadOnlySpan<byte>(in location);
        GC.Collect();
        view[0] = (byte)x;
        if (view.Length != 1 || read.Length != 1 || read[0] != location) return -1;
        try { view[1] = 9; }
        catch (IndexOutOfRangeException) { return read[0] ^ 0x61; }
        return -2;
    }

    public static int LocalElement(int x)
    {
        Span<byte> local = stackalloc byte[4];
        local.Fill(17);
        int first = Change(local, x);
        ReadOnlySpan<byte> read = local;
        var tail = new ReadOnlySpan<byte>(in read[3]);
        return first + local[2] * 257 + tail[0];
    }

    public static int ManagedElement(int x)
    {
        var data = new byte[7];
        var single = new Span<byte>(ref data[3]);
        single[0] = 5;
        var read = new ReadOnlySpan<byte>(in data[3]);
        var window = new Span<byte>(data, 1, 4);
        int first = Change(window, x);
        return first + single[0] * 33 + read[0];
    }

    public static int Construct(int x)
    {
        byte[] array = new byte[13];
        Span<byte> first = new Span<byte>(array);
        Span<byte> body = new Span<byte>(array, 2, 8);
        ReadOnlySpan<byte> view = new ReadOnlySpan<byte>(array, 2, 8);
        first.Fill(42);
        BinaryPrimitives.WriteInt32BigEndian(body, x);
        body[^1] = 9;
        GC.Collect();
        var all = new ReadOnlySpan<byte>(array);
        return BinaryPrimitives.ReadInt32BigEndian(view) ^ (all[0] + all[9] + all[10] + all.Length);
    }

    public static int ArrayBounds(int x)
    {
        var bytes = new byte[6];
        if (!new ReadOnlySpan<byte>(bytes, 6, 0).IsEmpty) return -1;
        if (!new Span<byte>((byte[])null, 0, 0).IsEmpty) return -2;
        if (!new Span<byte>((byte[])null).IsEmpty || !new ReadOnlySpan<byte>((byte[])null).IsEmpty) return -3;
        try { return new Span<byte>(bytes, 1, int.MaxValue).Length; }
        catch (ArgumentOutOfRangeException) { x ^= 1; }
        try { return new ReadOnlySpan<byte>(bytes, -1, 0).Length; }
        catch (ArgumentOutOfRangeException) { x ^= 2; }
        try { return new Span<byte>((byte[])null, 0, 1).Length; }
        catch (ArgumentOutOfRangeException) { x ^= 4; }
        try { return new Span<byte>(bytes, 2, -1).Length; }
        catch (ArgumentOutOfRangeException) { x ^= 8; }
        return x;
    }

    private static void Flip32(ReadOnlySpan<byte> source, Span<byte> dest)
    {
        GC.Collect();
        BinaryPrimitives.ReverseEndianness(MemoryMarshal.Cast<byte, uint>(source),
                                           MemoryMarshal.Cast<byte, uint>(dest));
    }

    private static int Fold(ReadOnlySpan<byte> bytes)
    {
        int result = bytes.Length;
        for (int i = 0; i < bytes.Length; ++i) result = unchecked(result * 31 + bytes[i]);
        return result;
    }

    public static int Mixed(int x)
    {
        var managed = new byte[22];
        Span<byte> local = stackalloc byte[22];
        local.Fill(55);
        for (int i = 0; i < managed.Length; ++i) managed[i] = (byte)(x + i * 3);
        ReadOnlySpan<byte> source = managed;
        // Matching storage IDs across domains must never imply overlap.
        Flip32(source.Slice(1, 17), local.Slice(2, 17));
        if (local[1] != 55 || local[18] != 55) return -1;
        int saved = Fold(local);
        Flip32(local.Slice(2, 16), managed.AsSpan(3));
        return Fold(managed) ^ saved;
    }

    public static int Aliases(int x)
    {
        Span<byte> block = stackalloc byte[26];
        for (int i = 0; i < block.Length; ++i) block[i] = (byte)(x + i);
        Flip32(block.Slice(1, 16), block.Slice(5, 20));
        int result = Fold(block);
        Flip32(block.Slice(5, 16), block.Slice(1, 16));
        Flip32(block.Slice(1, 20), block.Slice(1, 20));
        return result ^ Fold(block);
    }

    public static int Rollback(int x)
    {
        Span<byte> block = stackalloc byte[20];
        for (int i = 0; i < block.Length; ++i) block[i] = (byte)(x + i * 11);
        int before = Fold(block);
        try { Flip32(block.Slice(0, 16), block.Slice(1, 16)); }
        catch (ArgumentException) { x ^= 1; }
        if (Fold(block) != before) return -1;
        try { Flip32(block.Slice(0, 16), block.Slice(8)); }
        catch (ArgumentException) { x ^= 2; }
        if (Fold(block) != before) return -2;
        var target = new byte[11];
        try { Flip32(block, target); }
        catch (ArgumentException) { x ^= 4; }
        return x ^ Fold(target);
    }

    public static int Wide(int x)
    {
        Span<byte> local = stackalloc byte[36];
        var target = new byte[38];
        for (int i = 0; i < local.Length; ++i) local[i] = (byte)(x + 7 * i);
        ReadOnlySpan<byte> read = local.Slice(1, 33);
        BinaryPrimitives.ReverseEndianness(MemoryMarshal.Cast<byte, UInt128>(read),
                                           MemoryMarshal.Cast<byte, UInt128>(target.AsSpan(2)));
        BinaryPrimitives.ReverseEndianness(MemoryMarshal.Cast<byte, long>((ReadOnlySpan<byte>)target.AsSpan(2, 32)),
                                           MemoryMarshal.Cast<byte, long>(local.Slice(3)));
        BinaryPrimitives.ReverseEndianness(MemoryMarshal.Cast<byte, short>(read),
                                           MemoryMarshal.Cast<byte, short>(target.AsSpan(3)));
        return Fold(local) ^ Fold(target);
    }
}
