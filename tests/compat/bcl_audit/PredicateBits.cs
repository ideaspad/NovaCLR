using System;
using System.IO;
using System.Runtime.InteropServices;

public static class Entry
{
    public static int HalfFlags(int input)
    {
        Half value = BitConverter.UInt16BitsToHalf((ushort)input);
        return (Half.IsFinite(value) ? 1 : 0)
             | (Half.IsInfinity(value) ? 2 : 0)
             | (Half.IsNaN(value) ? 4 : 0)
             | (Half.IsNegative(value) ? 8 : 0)
             | (Half.IsNegativeInfinity(value) ? 16 : 0)
             | (Half.IsNormal(value) ? 32 : 0)
             | (Half.IsPositiveInfinity(value) ? 64 : 0)
             | (Half.IsSubnormal(value) ? 128 : 0)
             | (Half.IsPositive(value) ? 256 : 0)
             | (Half.IsRealNumber(value) ? 512 : 0)
             | (Half.IsPow2(value) ? 1024 : 0);
    }

    public static int NativeFlags(int input)
    {
        // Every sign/exponent/top-mantissa combination, three different tails,
        // then each individual bit of the lower 48 mantissa positions.
        long bits = (long)input << 48;
        if (input >= 196608)
            bits = 1L << (input - 196608);
        else if (input >= 131072)
            bits |= 0x0000FFFFFFFFFFFFL;
        else if (input >= 65536)
            bits |= 1;
        NFloat value = (NFloat)BitConverter.Int64BitsToDouble(bits);
        return (NFloat.IsFinite(value) ? 1 : 0)
             | (NFloat.IsInfinity(value) ? 2 : 0)
             | (NFloat.IsNaN(value) ? 4 : 0)
             | (NFloat.IsNegative(value) ? 8 : 0)
             | (NFloat.IsNegativeInfinity(value) ? 16 : 0)
             | (NFloat.IsNormal(value) ? 32 : 0)
             | (NFloat.IsPositiveInfinity(value) ? 64 : 0)
             | (NFloat.IsSubnormal(value) ? 128 : 0)
             | (NFloat.IsPositive(value) ? 256 : 0)
             | (NFloat.IsRealNumber(value) ? 512 : 0)
             | (NFloat.IsPow2(value) ? 1024 : 0);
    }

    public static void Main()
    {
        if (IntPtr.Size != 8 || !BitConverter.IsLittleEndian || Environment.Version.ToString() != "10.0.14")
            throw new PlatformNotSupportedException();
        using var output = new BinaryWriter(Console.OpenStandardOutput());
        for (int i = 0; i < 65536; i++) output.Write(HalfFlags(i));
        for (int i = 0; i < 196656; i++) output.Write(NativeFlags(i));
    }
}
