using System;
using System.Runtime.CompilerServices;

public static class Runtime25Cases
{
    public static int BoxOffset(int x)
    {
        var bytes = new byte[6];
        bytes[0] = 7;
        bytes[1] = unchecked((byte)x);
        bytes[2] = 33;
        bytes[3] = 64;
        bytes[4] = unchecked((byte)(x >> 24));
        object copy = RuntimeHelpers.Box(ref bytes[1], typeof(int).TypeHandle);
        bytes[1] = 19;
        GC.Collect();
        return (int)copy;
    }

    public static int Allocate(int x)
    {
        var data = GC.AllocateArray<int>(2 + (x & 3));
        data[data.Length - 1] = x;
        GC.Collect(0);
        return data[0] ^ data[data.Length - 1] ^ data.Length;
    }

    public static int AllocateBytes(int x)
    {
        var data = GC.AllocateUninitializedArray<byte>(4 + (x & 1));
        for (int i = 0; i < data.Length; i++)
            data[i] = unchecked((byte)(x + i));
        GC.Collect();
        return (data[0] << 8) | data[data.Length - 1];
    }

    public static int AllocateReferences(int x)
    {
        var data = GC.AllocateUninitializedArray<object>(3);
        data[1] = x;
        GC.Collect();
        return data[0] == null && data[2] == null ? (int)data[1] : -7;
    }

    public static int AllocateText(int x)
    {
        var units = GC.AllocateArray<char>(2);
        var flags = GC.AllocateArray<bool>(2);
        var strings = GC.AllocateArray<string>(2);
        units[1] = unchecked((char)x);
        flags[1] = x < 0;
        strings[1] = flags[1] ? "north" : "east";
        GC.Collect();
        if (flags[0] || units[0] != 0 || strings[0] != null) return -1;
        return strings[1].Length + units[1];
    }

    public static int AllocateBounds(int x)
    {
        int result = GC.AllocateArray<byte>(0).Length;
        try { result += GC.AllocateArray<int>(-1).Length; }
        catch (OverflowException) { result += 13; }
        try { result += GC.AllocateUninitializedArray<int>(-2).Length; }
        catch (OverflowException) { result += 7; }
        return result ^ x;
    }
}
