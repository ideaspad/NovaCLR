using System;
using System.Runtime.CompilerServices;
using System.Runtime.InteropServices;

public static class Interop31Cases
{
    public static int Blittable(int x)
    {
        var p = RuntimeHelpers.AllocateTypeAssociatedMemory(typeof(Interop31Cases), 8);
        Marshal.StructureToPtr<int>(x, p, false);
        int first = Marshal.PtrToStructure<int>(p);
        Marshal.StructureToPtr<int>(~x, p, true);
        int second = Marshal.ReadInt32(p);
        Marshal.StructureToPtr<long>(((long)x << 32) | 23L, p, false);
        long wide = Marshal.PtrToStructure<long>(p);
        if (first != x || second != ~x || (int)(wide >> 32) != x) return 0;
        return x ^ (int)wide;
    }

    public static int Bytes(int x)
    {
        var p = RuntimeHelpers.AllocateTypeAssociatedMemory(typeof(Interop31Cases), 3);
        var input = new byte[] { 99, (byte)x, (byte)~x, 17 };
        var output = new byte[5];
        Marshal.Copy(input, 1, p, 3);
        input[1] = 9;
        GC.Collect();
        Marshal.Copy(p, output, 2, 3);
        return output[0] + output[1] + output[2] * 256 + output[3] + output[4];
    }

    public static int Chars(int x)
    {
        var p = RuntimeHelpers.AllocateTypeAssociatedMemory(typeof(Interop31Cases), 6);
        var input = new char[] { (char)x, '\0', '\udfff' };
        var output = new char[4];
        output[0] = '!';
        Marshal.Copy(input, 0, p, 3);
        Marshal.Copy(p, output, 1, 3);
        return output[0] ^ output[1] ^ output[2] ^ output[3];
    }

    public static int Words(int x)
    {
        var p = RuntimeHelpers.AllocateTypeAssociatedMemory(typeof(Interop31Cases), 8);
        var data = new int[] { 29, x, ~x, 31 };
        Marshal.Copy(data, 1, p, 2);
        Marshal.Copy(p, data, 2, 2);
        Marshal.Copy(data, 4, p, 0);
        Marshal.Copy(p, data, 4, 0);
        return data[0] ^ data[1] ^ data[2] ^ data[3];
    }

    public static int Wide(int x)
    {
        var p = RuntimeHelpers.AllocateTypeAssociatedMemory(typeof(Interop31Cases), 8);
        var data = new long[2];
        data[1] = ((long)x << 32) | 17L;
        Marshal.Copy(data, 1, p, 1);
        Marshal.Copy(p, data, 0, 1);
        return (int)(data[0] >> 32) ^ (int)data[0];
    }

    public static int Errors(int x)
    {
        var p = RuntimeHelpers.AllocateTypeAssociatedMemory(typeof(Interop31Cases), 8);
        int flags = 0;
        var data = new int[2];
        try { Marshal.Copy((int[])null, 0, p, 1); }
        catch (ArgumentNullException) { flags |= 1; }
        try { Marshal.Copy(p, data, -1, 1); }
        catch (ArgumentOutOfRangeException) { flags |= 2; }
        try { Marshal.Copy(data, 0, p, -1); }
        catch (ArgumentOutOfRangeException) { flags |= 4; }
        try { Marshal.Copy(p, data, 2, 1); }
        catch (ArgumentOutOfRangeException) { flags |= 8; }
        return x ^ flags;
    }
}
