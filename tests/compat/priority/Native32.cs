using System;
using System.Runtime.CompilerServices;
using System.Runtime.InteropServices;
using U = System.Runtime.CompilerServices.Unsafe;

[StructLayout(LayoutKind.Sequential, Pack = 2)]
internal struct NativePacked32
{
    public byte Code;
    public int Value;
    public short Tag;
}

[StructLayout(LayoutKind.Explicit, Size = 16)]
internal struct NativeOverlap32
{
    [FieldOffset(0)] public int Word;
    [FieldOffset(0)] public short Half;
    [FieldOffset(12)] public float Scale;
}

public static class Native32Cases
{
    public static int MarshalByteCarrier(int x)
    {
        byte[] bytes = new byte[32];
        Marshal.WriteByte((object)bytes, 1, (byte)x);
        Marshal.WriteInt16((object)bytes, 3, (short)(x - 20));
        Marshal.WriteInt16((object)bytes, 5, (char)(x + 900));
        Marshal.WriteInt32((object)bytes, 7, ~x);
        Marshal.WriteInt64((object)bytes, 11, (long)x << 6);
        Marshal.WriteIntPtr((object)bytes, 20, (nint)x);
        return Marshal.ReadByte((object)bytes, 1) ^ Marshal.ReadInt16((object)bytes, 3) ^ Marshal.ReadInt16((object)bytes, 5)
            ^ Marshal.ReadInt32((object)bytes, 7) ^ (int)Marshal.ReadInt64((object)bytes, 11)
            ^ (int)Marshal.ReadIntPtr((object)bytes, 20) ^ bytes[5];
    }

    public static int MarshalIntCarrier(int x)
    {
        int[] items = new int[6];
        object carrier = items;
        Marshal.WriteInt32(carrier, 0, 17);
        Marshal.WriteInt64(carrier, 3, ((long)x << 32) | (uint)~x);
        Marshal.WriteInt16(carrier, 14, (short)x);
        Marshal.WriteByte(carrier, 17, (byte)(x + 9));
        GC.Collect();
        return items[1] ^ Marshal.ReadInt32(carrier, 4) ^ (int)Marshal.ReadInt64(carrier, 2)
            ^ Marshal.ReadInt16(carrier, 14) ^ Marshal.ReadByte(carrier, 17);
    }

    public static int DynamicStructure(int x)
    {
        nint address = Marshal.AllocHGlobal(8);
        try
        {
            Marshal.StructureToPtr((object)x, address, false);
            return (int)Marshal.PtrToStructure(address, typeof(int));
        }
        finally { Marshal.FreeHGlobal(address); }
    }

    public static int LongBuffer(int x)
    {
        long[] words = new long[3];
        Marshal.WriteInt64((object)words, 6, ((long)x << 32) | (uint)~x);
        return (int)Marshal.ReadInt64((object)words, 5) ^ (int)words[1];
    }

    public static int NarrowBox(int x)
    {
        nint address = Marshal.AllocHGlobal(16);
        try
        {
            Marshal.StructureToPtr((object)(short)x, address, false);
            Marshal.StructureToPtr((object)(byte)~x, address + 2, false);
            Marshal.StructureToPtr((object)(double)(x & 15), address + 4, false);
            return Marshal.ReadInt16(address) ^ Marshal.ReadByte(address, 2)
                ^ (int)U.BitCast<long, double>(Marshal.ReadInt64(address, 4));
        }
        finally { Marshal.FreeHGlobal(address); }
    }

    public static int NarrowSizes(int x) =>
        x + Marshal.SizeOf((object)(byte)x) + Marshal.SizeOf((object)(short)x) * 2
        + Marshal.SizeOf((object)(uint)x) * 4 + Marshal.SizeOf((object)(x == 0)) * 8
        + Marshal.SizeOf((object)(char)x) * 16 + Marshal.SizeOf((object)(double)x) * 32;
    public static int GenericSize(int x) =>
        x + U.SizeOf<NativePacked32>() * 3 + U.SizeOf<NativeOverlap32>() * 7
        + U.SizeOf<string>() * 11 + U.SizeOf<object>();

    public static int GenericOffsets(int x) =>
        x + (int)Marshal.OffsetOf<NativePacked32>("Value") * 100
        + (int)Marshal.OffsetOf<NativePacked32>("Tag") * 10
        + (int)Marshal.OffsetOf<NativeOverlap32>("Scale");

    public static int DynamicOffsets(int x) =>
        x + (int)Marshal.OffsetOf(typeof(NativePacked32), "Value") * 5
        + (int)Marshal.OffsetOf(typeof(NativePacked32), "Tag");

    public static int UnknownField(int x)
    {
        try { return (int)Marshal.OffsetOf<NativePacked32>("value"); }
        catch (ArgumentException) { return x; }
    }

    public static int MarshalSizes(int x)
    {
        var packet = new NativePacked32 { Value = x };
        return x ^ Marshal.SizeOf<NativePacked32>() ^ (Marshal.SizeOf(packet) << 8)
            ^ (Marshal.SizeOf<NativeOverlap32>() << 16);
    }

    public static int TypeSizes(int x) =>
        x + Marshal.SizeOf(typeof(int)) + Marshal.SizeOf(typeof(NativePacked32)) * 3;

    public static int ObjectSizes(int x)
    {
        object item = new NativePacked32 { Value = x };
        return x ^ Marshal.SizeOf(item) ^ (Marshal.SizeOf((object)x) << 8);
    }

    public static int AsText(int x)
    {
        object text = x == 0 ? null : "kit";
        string value = U.As<string>(text);
        return value == null ? 0 : value.Length + x;
    }

    public static int NullRead(int x)
    {
        try { return U.NullRef<int>(); }
        catch (NullReferenceException) { return x; }
    }

    public static int WidthMismatch(int x)
    {
        try { return (int)U.BitCast<int, long>(x); }
        catch (NotSupportedException) { return x; }
    }

    public static int FloatingBytes(int x)
    {
        var data = new byte[16];
        U.WriteUnaligned(ref data[1], U.BitCast<int, float>(x));
        U.WriteUnaligned(ref data[7], (double)(x & 255));
        return U.BitCast<float, int>(U.ReadUnaligned<float>(ref data[1]))
            + (int)U.ReadUnaligned<double>(ref data[7]);
    }
    public static int ElementOffsets(int x)
    {
        int[] items = new int[8];
        Unsafe.Add(ref items[0], 2) = x;
        Unsafe.Add(ref items[1], (nint)2) = x + 1;
        Unsafe.Add(ref items[2], (nuint)2) = x + 2;
        return Unsafe.Subtract(ref items[7], 5) ^ Unsafe.Subtract(ref items[6], (nint)3)
            ^ Unsafe.Subtract(ref items[5], (nuint)1);
    }

    public static int ByteOffsets(int x)
    {
        int[] items = new int[8];
        Unsafe.AddByteOffset(ref items[1], (nint)4) = x;
        Unsafe.AddByteOffset(ref items[2], (nuint)8) = ~x;
        return Unsafe.SubtractByteOffset(ref items[6], (nint)16)
            + Unsafe.SubtractByteOffset(ref items[7], (nuint)12) * 2;
    }

    public static int SignedOffsets(int x)
    {
        int[] data = new int[8];
        Unsafe.Add(ref data[4], -2) = x;
        Unsafe.Subtract(ref data[3], (nint)(-1)) = x + 1;
        return Unsafe.AddByteOffset(ref data[5], (nint)(-12)) ^ data[4];
    }

    public static int Ordering(int x)
    {
        int[] values = new int[16];
        int i = x & 15, j = (x >> 2) & 15;
        int r = (int)Unsafe.ByteOffset(ref values[i], ref values[j]);
        if (Unsafe.AreSame(ref values[i], ref values[j])) r ^= 64;
        if (Unsafe.IsAddressGreaterThan(ref values[i], ref values[j])) r ^= 128;
        if (Unsafe.IsAddressLessThan(ref values[i], ref values[j])) r ^= 256;
        if (Unsafe.IsAddressGreaterThanOrEqualTo(ref values[i], ref values[j])) r ^= 512;
        if (Unsafe.IsAddressLessThanOrEqualTo(ref values[i], ref values[j])) r ^= 1024;
        return r;
    }

    public static int Distinct(int x)
    {
        int a = x;
        int b = x;
        if (Unsafe.AreSame(ref a, ref b)) return ~x;
        return Unsafe.AreSame(ref a, ref Unsafe.AsRef(in a)) ? x : 0;
    }

    public static int Lengths(int x) =>
        x + Unsafe.SizeOf<int>() + Unsafe.SizeOf<short>() * 4 + Unsafe.SizeOf<char>() * 17
        + Unsafe.SizeOf<long>() + Unsafe.SizeOf<double>() + Unsafe.SizeOf<bool>() + Unsafe.SizeOf<nint>();

    public static int Casts(int x)
    {
        float f = Unsafe.BitCast<int, float>(x);
        long bits = ((long)x << 32) | (uint)~x;
        double d = Unsafe.BitCast<long, double>(bits);
        return Unsafe.BitCast<float, int>(f) ^ (int)Unsafe.BitCast<double, long>(d)
            ^ Unsafe.BitCast<ushort, short>((ushort)x);
    }

    public static int Alias(int x)
    {
        int y = x;
        Unsafe.As<int, uint>(ref y) = (uint)(x + 4);
        return y;
    }

    public static int NullReferences(int x)
    {
        if (!Unsafe.IsNullRef(ref Unsafe.NullRef<int>())) return -1;
        if (!Unsafe.IsNullRef(ref Unsafe.NullRef<byte>())) return -2;
        return Unsafe.IsNullRef(ref x) ? ~x : x;
    }

    public static int BoxedReference(int x)
    {
        object item = x;
        ref int value = ref Unsafe.Unbox<int>(item);
        value += 5;
        GC.Collect();
        return (int)item;
    }

    public static int RejectBox(int x)
    {
        object item = (long)x;
        try { return Unsafe.Unbox<int>(item); }
        catch (InvalidCastException) { return x; }
    }

    public static int Unaligned(int x)
    {
        byte[] bytes = new byte[16];
        Unsafe.WriteUnaligned(ref bytes[1], x);
        Unsafe.WriteUnaligned(ref bytes[5], (short)~x);
        Unsafe.WriteUnaligned(ref bytes[7], (long)x << 8);
        return Unsafe.ReadUnaligned<int>(ref bytes[1]) + Unsafe.ReadUnaligned<short>(ref bytes[5])
            + (int)Unsafe.ReadUnaligned<long>(ref bytes[7]);
    }

    public static int ByteReference(int x)
    {
        byte[] data = new byte[8];
        Unsafe.Add(ref data[0], 5) = (byte)x;
        return Unsafe.SubtractByteOffset(ref data[7], (nuint)2)
            + (int)Unsafe.ByteOffset(ref data[5], ref data[1]);
    }

    public static int CopyAndFill(int x)
    {
        byte[] source = new byte[12], copy = new byte[16];
        Unsafe.InitBlock(ref source[0], (byte)x, 8);
        Unsafe.InitBlockUnaligned(ref source[3], (byte)~x, 5);
        Unsafe.CopyBlock(ref copy[0], ref source[0], 4);
        Unsafe.CopyBlockUnaligned(ref copy[5], ref source[1], 7);
        return copy[1] + copy[3] * 3 + copy[6] * 7 + copy[11] * 17;
    }
}
