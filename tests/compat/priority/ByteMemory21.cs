using System;

public static class ByteMemory21Cases
{
    public static int Slice(int x)
    {
        byte[] data = new byte[13];
        var view = new Memory<byte>(data, 2, 9);
        view.Span.Fill(254);
        ReadOnlyMemory<byte> read = view.Slice(2);
        view.Slice(3, 2).Span.Fill(unchecked((byte)x));
        var copy = read.Slice(1, 3).ToArray();
        data[5] = 129;
        return copy[0] ^ (read.Span[1] << 8) ^ (copy[2] << 16) ^ (read.Length << 24);
    }

    public static int Retained(int x)
    {
        Memory<byte> view = new byte[15].AsMemory(2..^3);
        view.Span.Fill(201);
        view.Span[3] = unchecked((byte)x);
        ReadOnlyMemory<byte> kept = view.Slice(2, 6);
        view = default;
        GC.Collect();
        return kept.Span[1] ^ (kept.Span[2] << 8) ^ (kept.Length << 16) ^ view.Length;
    }

    public static int Segment(int x)
    {
        var part = new ArraySegment<byte>(new byte[17], 2, 10);
        var window = part.Slice(2, 6);
        window[0] = 133;
        Memory<byte> middle = window.AsMemory(1, 4);
        middle.Span.Fill(unchecked((byte)x));
        GC.Collect();
        part[4] = 254;
        ReadOnlyMemory<byte> tail = window.Slice(1);
        return part[2] ^ (tail.Span[0] << 8) ^ (middle.Span[1] << 16) ^ (window.Offset << 24);
    }

    public static int SegmentSpan(int x)
    {
        byte[] data = new byte[14];
        ArraySegment<byte> segment = data;
        segment = segment.Slice(1, 12);
        segment.AsSpan(2, 4).Fill(129);
        Span<byte> target = segment;
        target[3] = unchecked((byte)x);
        ReadOnlySpan<byte> read = segment;
        var copy = segment.ToArray();
        segment[3] = 222;
        return copy[3] ^ (read[3] << 8) ^ (copy[2] << 16) ^ segment.Count ^ data[4];
    }

    public static int SegmentCopy(int x)
    {
        var data = new byte[11];
        var part = new ArraySegment<byte>(data);
        for (int i = 0; i < part.Count; ++i) part[i] = unchecked((byte)(x + i));
        part.Slice(0, 6).CopyTo(part.Slice(3));
        var copy = new byte[9];
        part.Slice(1, 7).CopyTo(copy, 2);
        part.Slice(3, 5).CopyTo(data);
        return copy[2] ^ (copy[6] << 8) ^ (part[4] << 16) ^ (copy[8] << 24);
    }

    public static int Overlap(int x)
    {
        byte[] data = new byte[14];
        for (int i = 0; i < data.Length; ++i) data[i] = unchecked((byte)(x + i));
        Memory<byte> view = data.AsMemory(2);
        ReadOnlyMemory<byte> source = data.AsMemory(1, 8);
        if (source.TryCopyTo(view.Slice(5))) return -1;
        if (!source.TryCopyTo(view.Slice(1))) return -2;
        view.Slice(2, 7).CopyTo(view);
        byte[] copy = source.ToArray();
        copy.CopyTo(view.Slice(4));
        int result = 7;
        for (int i = 0; i < data.Length; ++i) result = unchecked(result * 31 + data[i]);
        return result;
    }

    public static int Trim(int x)
    {
        Memory<byte> value = new byte[15];
        value.Span.Fill(255);
        value.Span[1] = 128;
        value.Span[7] = unchecked((byte)x);
        ReadOnlyMemory<byte> read = value;
        var trim = value.Trim((byte)255);
        ReadOnlySpan<byte> set = value.Span.Slice(0, 2);
        int result = read.TrimStart(set).Length * 31 + read.TrimEnd(set).Length;
        trim.Span[0] = 130;
        return result ^ (trim.Length << 8) ^ (read.Span[1] << 16);
    }

    public static int Identity(int x)
    {
        byte[] data = new byte[11];
        Memory<byte> a = data.AsMemory(^7);
        var b = new Memory<byte>(data, 4, 7);
        ReadOnlyMemory<byte> c = new ReadOnlyMemory<byte>(data).Slice(4);
        int flags = 0;
        if (a.Equals(b)) flags |= 1;
        if (a.GetHashCode() == b.GetHashCode()) flags |= 2;
        if (c.Equals((ReadOnlyMemory<byte>)b)) flags |= 4;
        if (a.ToString() == "System.Memory<Byte>[7]") flags |= 8;
        if (c.ToString() == "System.ReadOnlyMemory<Byte>[7]") flags |= 16;
        if (Memory<byte>.Empty.IsEmpty && ReadOnlyMemory<byte>.Empty.IsEmpty) flags |= 32;
        return x ^ flags;
    }

    public static int Errors(int x)
    {
        byte[] a = new byte[8];
        Memory<byte> view = a.AsMemory(3, 4);
        int flags = 0;
        try { view.Slice(2, 3); }
        catch (ArgumentOutOfRangeException) { flags |= 1; }
        try { view.CopyTo(view.Slice(1)); }
        catch (ArgumentException) { flags |= 2; }
        try { _ = new Memory<byte>(a, -1, 0); }
        catch (ArgumentOutOfRangeException) { flags |= 4; }
        try { _ = new ArraySegment<byte>(a, 7, 2); }
        catch (ArgumentException) { flags |= 8; }
        ArraySegment<byte> empty = default;
        try { empty.Slice(0); }
        catch (InvalidOperationException) { flags |= 16; }
        try { _ = empty[0]; }
        catch (ArgumentOutOfRangeException) { flags |= 32; }
        return flags ^ x;
    }

    public static unsafe int Pin(int x)
    {
        Memory<byte> view = new byte[8];
        ReadOnlyMemory<byte> read = view.Slice(3);
        var first = view.Slice(3, 2).Pin();
        var second = read.Pin();
        var other = view.Slice(4).Pin();
        GC.Collect();
        int flags = 0;
        if (first.Pointer != null && first.Pointer == second.Pointer) flags |= 1;
        if (other.Pointer != first.Pointer) flags |= 2;
        first.Dispose();
        if (first.Pointer == null && second.Pointer != null) flags |= 4;
        other.Dispose();
        second.Dispose();
        return flags ^ x;
    }

    public static int SegmentIdentity(int x)
    {
        var source = new ArraySegment<byte>(new byte[20], 3, 10);
        var moved = source.Slice(2, 4);
        var other = new ArraySegment<byte>(source.Array, 5, 4);
        var empty = ArraySegment<byte>.Empty;
        int flags = 0;
        if (moved == other && other.Equals(moved)) flags |= 1;
        if (moved != source) flags |= 2;
        if (empty.Count == 0 && empty.Array != null) flags |= 4;
        if (empty.Array == empty.ToArray()) flags |= 8;
        Memory<byte> shared = moved;
        shared.Span[1] = unchecked((byte)x);
        GC.Collect();
        return flags ^ (other[1] << 8) ^ (source[3] << 16);
    }

    public static int NullArray(int x)
    {
        byte[] missing = null;
        Memory<byte> memory = missing;
        ReadOnlyMemory<byte> read = missing;
        int flags = 0;
        if (memory.IsEmpty && read.IsEmpty) flags |= 1;
        if (memory.Equals(Memory<byte>.Empty)) flags |= 2;
        if (read.Equals(ReadOnlyMemory<byte>.Empty)) flags |= 4;
        if (read.TryCopyTo(memory)) flags |= 8;
        try { missing.AsMemory(1); }
        catch (ArgumentOutOfRangeException) { flags |= 16; }
        try { _ = new ArraySegment<byte>(missing); }
        catch (ArgumentNullException) { flags |= 32; }
        return flags ^ x;
    }
}
