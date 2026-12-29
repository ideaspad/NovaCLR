using System;
using System.Runtime.InteropServices;

public static class Memory25Cases
{
    public static int ArrayReference(int x)
    {
        byte[] bytes = new byte[5];
        MemoryMarshal.GetArrayDataReference((Array)bytes) = (byte)(x + 17);
        bytes[1] = 79;
        return (bytes[0] << 8) | MemoryMarshal.GetArrayDataReference((Array)bytes);
    }

    public static int TryStringSlice(int x)
    {
        ReadOnlyMemory<char> memory = "ab\ud83d\ude03cdef".AsMemory(1, 6).Slice(1, 3);
        bool found = MemoryMarshal.TryGetString(memory, out string text, out int start, out int length);
        if (!found) return -1;
        return x ^ (text.Length + start * 17 + length * 257 + text[start + 2]);
    }

    public static int TryStringArray(int x)
    {
        char[] data = new char[6];
        data[1] = 'X';
        ReadOnlyMemory<char> view = data;
        string text = "retained";
        int start = 17, length = 31;
        bool found = MemoryMarshal.TryGetString(view.Slice(1, 3), out text, out start, out length);
        return x ^ (found ? 19 : 17) ^ (text == null ? 0 : 77) ^ start ^ (length << 8);
    }

    public static int TryIntegerArray(int x)
    {
        int[] data = new int[11];
        ReadOnlyMemory<int> view = data;
        bool found = MemoryMarshal.TryGetArray(view.Slice(2, 7).Slice(1, 4), out ArraySegment<int> segment);
        if (!found) return -1;
        segment.Array[segment.Offset + 1] = x + 17;
        return data[4] ^ segment.Count ^ (segment.Offset << 7) ^ segment.Array.Length;
    }

    public static int TryByteArray(int x)
    {
        byte[] data = new byte[11];
        ReadOnlyMemory<byte> view = data;
        bool found = MemoryMarshal.TryGetArray(view.Slice(3, 5), out ArraySegment<byte> segment);
        if (!found) return -1;
        segment.Array[segment.Offset] = (byte)(x + 31);
        return data[3] ^ segment.Count ^ (segment.Offset << 7) ^ segment.Array.Length;
    }

    public static int TryArrayEmpty(int x)
    {
        ReadOnlyMemory<byte> view = default;
        bool found = MemoryMarshal.TryGetArray(view, out ArraySegment<byte> segment);
        return x ^ (found ? 13 : 97) ^ segment.Count ^ segment.Array.Length;
    }

    public static int PinnedByteView(int x)
    {
        byte[] bytes = new byte[9];
        Memory<byte> view = MemoryMarshal.CreateFromPinnedArray(bytes, 2, 6);
        view.Span[1] = (byte)(x + 41);
        return bytes[3] ^ view.Length ^ view.Slice(1).Length;
    }

    public static int PinnedIntView(int x)
    {
        int[] data = new int[8];
        Memory<int> view = MemoryMarshal.CreateFromPinnedArray(data, 1, 6);
        view.Span[2] = x + 47;
        return data[3] ^ view.Length ^ view.Slice(2).Length;
    }

    public static int PinnedCharView(int x)
    {
        char[] data = new char[9];
        Memory<char> view = MemoryMarshal.CreateFromPinnedArray(data, 2, 5);
        view.Span[2] = (char)(x + 33);
        return data[4] ^ view.Length;
    }

    public static int PinnedBounds(int x)
    {
        byte[] bytes = new byte[7];
        try { return MemoryMarshal.CreateFromPinnedArray(bytes, x, 8).Length; }
        catch (ArgumentOutOfRangeException) { return x ^ 51; }
    }

    public static int PinnedNull(int x)
    {
        byte[] bytes = null;
        var memory = MemoryMarshal.CreateFromPinnedArray(bytes, 0, 0);
        return memory.IsEmpty ? x ^ 31 : -1;
    }
}
