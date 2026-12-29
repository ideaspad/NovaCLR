using System;
using System.Text;

public static class ScalarLeaf
{
    public static int AsciiByte(int x) =>
        Ascii.IsValid(unchecked((byte)(x == int.MinValue ? 0x100 : x + 127))) ? 1 : 0;

    public static int AsciiChar(int x) =>
        Ascii.IsValid(unchecked((char)(x == int.MinValue ? 0x100 : x + 127))) ? 1 : 0;

    public static int SignedAdd(int x)
    {
        long value = IntPtr.Add(unchecked((nint)(((long)x << 32) | 0xfffffff0L)), x);
        return unchecked((int)(value ^ (value >> 32)));
    }

    public static int SignedSubtract(int x)
    {
        long value = IntPtr.Subtract(unchecked((nint)(((long)x << 32) | 16L)), x);
        return unchecked((int)(value ^ (value >> 32)));
    }

    public static int UnsignedAdd(int x)
    {
        ulong value = UIntPtr.Add(unchecked((nuint)(((ulong)(uint)x << 32) | 0xfffffff0UL)), x);
        return unchecked((int)(value ^ (value >> 32)));
    }

    public static int UnsignedSubtract(int x)
    {
        ulong value = UIntPtr.Subtract(unchecked((nuint)(((ulong)(uint)x << 32) | 16UL)), x);
        return unchecked((int)(value ^ (value >> 32)));
    }

    public static int Even(int x) => int.IsEvenInteger(x) ? 1 : 0;
    public static int NaN(int x) => float.IsNaN(x == -1 ? float.NaN : x) ? 1 : 0;
    public static int Letter(int x) => char.IsAsciiLetter(unchecked((char)(x + 65))) ? 1 : 0;

    static void Write(string name, Func<int, int> method) =>
        Console.WriteLine($"ScalarLeaf\t{name}\t{method(0)}\t{method(1)}\t{method(-1)}\t{method(int.MinValue)}\t{method(int.MaxValue)}");

    public static void Main()
    {
        Write(nameof(AsciiByte), AsciiByte);
        Write(nameof(AsciiChar), AsciiChar);
        Write(nameof(SignedAdd), SignedAdd);
        Write(nameof(SignedSubtract), SignedSubtract);
        Write(nameof(UnsignedAdd), UnsignedAdd);
        Write(nameof(UnsignedSubtract), UnsignedSubtract);
        Write(nameof(Even), Even);
        Write(nameof(NaN), NaN);
        Write(nameof(Letter), Letter);
    }
}
