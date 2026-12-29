using System;
using System.Globalization;

public static class NativeIntegerCases
{
    public static int SignedBigMul(int x)
    {
        nint a = unchecked(IntPtr.MinValue + (x & 65535));
        nint b = x == 0 ? IntPtr.MinValue : x;
        nint high = IntPtr.BigMul(a, b, out nint low);
        int shift = IntPtr.Size == 8 ? 32 : 16;
        return unchecked((int)high + (int)(high >> shift) * 3 + (int)low * 5 + (int)(low >> shift) * 7);
    }

    public static int UnsignedBigMul(int x)
    {
        nuint a = UIntPtr.MaxValue - unchecked((uint)x);
        nuint b = UIntPtr.MaxValue - unchecked((uint)(x * 17));
        nuint high = UIntPtr.BigMul(a, b, out nuint low);
        int shift = UIntPtr.Size == 8 ? 32 : 16;
        return unchecked((int)high + (int)(high >> shift) * 3 + (int)low * 5 + (int)(low >> shift) * 7);
    }

    public static int Construct32(int x)
    {
        int signed = (int)new IntPtr(x);
        int unsigned = unchecked((int)new UIntPtr((uint)x));
        return unchecked(signed * 17 + unsigned);
    }

    public static int Construct64(int x)
    {
        var signed = new IntPtr((long)x);
        var unsigned = new UIntPtr(unchecked((ulong)(uint)x));
        return unchecked(signed.ToInt32() * 13 + (int)unsigned.ToUInt32());
    }

    public static int CompareNull(int x)
    {
        nint signed = x;
        nuint unsigned = unchecked((uint)x);
        return signed.CompareTo((object)null) + unsigned.CompareTo((object)null) * 3
             + (signed.Equals((object)null) ? 8 : 0) + (unsigned.Equals((object)null) ? 16 : 0);
    }

    public static int SignedCharSpan(int x)
    {
        ReadOnlySpan<char> input = x < 0 ? "-37" : "+19";
        ReadOnlySpan<char> hex = "AF".AsSpan();
        int value = (int)IntPtr.Parse(input, null) + (int)IntPtr.Parse(hex, NumberStyles.HexNumber, null);
        value += IntPtr.TryParse(input, out nint n) ? (int)n * 3 : 1;
        value += IntPtr.TryParse(hex, null, out n) ? 5 : (int)n;
        value += IntPtr.TryParse(hex, NumberStyles.HexNumber, null, out n) ? (int)n * 7 : 11;
        return value;
    }

    public static int UnsignedCharSpan(int x)
    {
        ReadOnlySpan<char> input = x < 0 ? " 7 " : "92";
        ReadOnlySpan<char> binary = "1011".AsSpan();
        int value = (int)UIntPtr.Parse(input, null) + (int)UIntPtr.Parse(binary, NumberStyles.BinaryNumber, null);
        value += UIntPtr.TryParse(input, out nuint n) ? (int)n * 3 : 1;
        value += UIntPtr.TryParse("-7".AsSpan(), null, out n) ? 5 : (int)n;
        value += UIntPtr.TryParse(binary, NumberStyles.BinaryNumber, null, out n) ? (int)n * 7 : 11;
        return value;
    }

    public static int EmptyCharSpan(int x)
    {
        ReadOnlySpan<char> input = ((string)null).AsSpan();
        try { return (int)IntPtr.Parse(input, null); }
        catch (FormatException) { return IntPtr.TryParse(input, out nint value) ? 11 : x + (int)value; }
    }

    public static int SignedByteSpan(int x)
    {
        byte[] data = new byte[5];
        data[0] = 255;
        data[1] = x < 0 ? (byte)45 : (byte)43;
        data[2] = 52;
        data[3] = 49;
        data[4] = 255;
        ReadOnlySpan<byte> bytes = data;
        ReadOnlySpan<byte> input = bytes.Slice(1, 3);
        ReadOnlySpan<byte> hex = input.Slice(1);
        int value = (int)IntPtr.Parse(input, null) + (int)IntPtr.Parse(hex, NumberStyles.HexNumber, null);
        value += IntPtr.TryParse(input, out nint n) ? (int)n * 3 : 1;
        value += IntPtr.TryParse(bytes, null, out n) ? 5 : (int)n;
        value += IntPtr.TryParse(hex, NumberStyles.HexNumber, null, out n) ? (int)n * 7 : 11;
        return value;
    }

    public static int UnsignedByteSpan(int x)
    {
        byte[] data = new byte[4];
        data[0] = 45;
        data[1] = 49;
        data[2] = x < 0 ? (byte)48 : (byte)49;
        data[3] = 49;
        ReadOnlySpan<byte> bytes = data;
        ReadOnlySpan<byte> input = bytes.Slice(1);
        int value = (int)UIntPtr.Parse(input, null) + (int)UIntPtr.Parse(input, NumberStyles.BinaryNumber, null);
        value += UIntPtr.TryParse(input, out nuint n) ? (int)n * 3 : 1;
        value += UIntPtr.TryParse(bytes, null, out n) ? 5 : (int)n;
        value += UIntPtr.TryParse(input, NumberStyles.BinaryNumber, null, out n) ? (int)n * 7 : 11;
        return value;
    }

    public static int FormatBytes(int x)
    {
        byte[] data = new byte[24];
        data[0] = 61;
        data[23] = 74;
        Span<byte> bytes = data;
        Span<byte> target = bytes.Slice(1, 22);
        nint signed = x;
        nuint unsigned = unchecked((uint)x);
        if (!signed.TryFormat(target, out int count, "D11", null)) return 1;
        int value = count * 3 + data[1] * 5 + data[count] * 7;
        if (signed.TryFormat(target.Slice(0, 3), out count, "D11", null)) return 2;
        value += data[1] * 11 + count * 13;
        if (!unsigned.TryFormat(target, out count, "X8", null)) return 3;
        value += data[1] * 17 + data[count] * 19 + count * 23;
        if (unsigned.TryFormat(target.Slice(0, 3), out count, "X8", null)) return 4;
        return value + count * 29 + data[0] + data[23];
    }

    public static int TrySigned(int x)
    {
        nint result = 31;
        string text = x == 0 ? null : x > 0 ? " +91 " : "9999999999999999999999";
        int value = IntPtr.TryParse(text, out result) ? 1 : 0;
        value += (int)result * 3;
        if (IntPtr.TryParse(x < 0 ? "-7" : "x", null, out result)) value += 11;
        value += (int)result * 13;
        if (IntPtr.TryParse(x == 0 ? "80" : "1Z", NumberStyles.HexNumber, null, out result)) value += 17;
        return value + (int)result * 19;
    }

    public static int TryUnsigned(int x)
    {
        nuint result = 31;
        string text = x == 0 ? null : x > 0 ? " 91 " : "-1";
        int value = UIntPtr.TryParse(text, out result) ? 1 : 0;
        value += (int)result * 3;
        if (UIntPtr.TryParse(x < 0 ? "7" : "x", null, out result)) value += 11;
        value += (int)result * 13;
        if (UIntPtr.TryParse(x == 0 ? "1010" : "12", NumberStyles.BinaryNumber, null, out result)) value += 17;
        return value + (int)result * 19;
    }

    public static int InvalidStyle(int x)
    {
        nint result = x;
        try
        {
            return IntPtr.TryParse(x == 0 ? null : "11", NumberStyles.HexNumber | NumberStyles.AllowLeadingSign,
                                   null, out result) ? 1 : 2;
        }
        catch (ArgumentException) { return (int)result; }
    }

    public static int Width(int x)
    {
        int width = IntPtr.Size;
        return width == UIntPtr.Size && (width == 4 || width == 8) ? x : ~x;
    }

    public static int SignedBounds(int x)
    {
        nint n = x;
        return (int)IntPtr.Clamp(IntPtr.Max(IntPtr.Min(n, IntPtr.MaxValue), IntPtr.MinValue), -73, 91);
    }

    public static int UnsignedBounds(int x)
    {
        nuint n = unchecked((uint)x);
        return (int)UIntPtr.Clamp(UIntPtr.Max(UIntPtr.Min(n, UIntPtr.MaxValue), UIntPtr.MinValue), 3, 79);
    }

    public static int SignedFlags(int x)
    {
        nint n = x;
        return IntPtr.Sign(n)
             + (IntPtr.IsNegative(n) ? 4 : 0) + (IntPtr.IsPositive(n) ? 8 : 0)
             + (IntPtr.IsEvenInteger(n) ? 16 : 0) + (IntPtr.IsOddInteger(n) ? 32 : 0)
             + (IntPtr.IsPow2(n) ? 64 : 0);
    }

    public static int UnsignedFlags(int x)
    {
        nuint n = unchecked((uint)x);
        return UIntPtr.Sign(n) + (UIntPtr.IsEvenInteger(n) ? 2 : 0)
             + (UIntPtr.IsOddInteger(n) ? 4 : 0) + (UIntPtr.IsPow2(n) ? 8 : 0);
    }

    public static int Magnitudes(int x)
    {
        nint n = x;
        return unchecked((int)IntPtr.MaxMagnitude(n, 1) ^ (int)IntPtr.MinMagnitude(n, -1));
    }

    public static int Absolute(int x)
    {
        nint half = x / 2;
        return unchecked((int)IntPtr.Abs(half) + (int)IntPtr.CopySign(37, x));
    }

    public static int SignedSteps(int x)
    {
        return unchecked((int)IntPtr.Subtract(IntPtr.Add(x, -19), 42));
    }

    public static int UnsignedSteps(int x)
    {
        nuint n = unchecked((uint)x);
        return unchecked((int)UIntPtr.Add(UIntPtr.Subtract(n, 17), -29));
    }

    public static int SignedCounts(int x)
    {
        nint n = x & int.MaxValue;
        int width = IntPtr.Size * 8;
        return ((int)IntPtr.LeadingZeroCount(n) - width) * 103
             + (int)IntPtr.TrailingZeroCount(n | 256) * 17
             + (int)IntPtr.PopCount(n) + (int)IntPtr.Log2(n);
    }

    public static int UnsignedCounts(int x)
    {
        nuint n = unchecked((uint)x);
        return ((int)UIntPtr.LeadingZeroCount(n) - UIntPtr.Size * 8) * 103
             + (int)UIntPtr.TrailingZeroCount(n | 256u) * 17
             + (int)UIntPtr.PopCount(n) + (int)UIntPtr.Log2(n);
    }

    public static int SignedRotate(int x)
    {
        nint rotated = IntPtr.RotateLeft(x, x);
        return (int)IntPtr.RotateRight(rotated, x) ^ (int)IntPtr.PopCount(rotated & 255);
    }

    public static int UnsignedRotate(int x)
    {
        nuint n = unchecked((uint)x);
        nuint rotated = UIntPtr.RotateRight(n, x);
        return unchecked((int)UIntPtr.RotateLeft(rotated, x)) ^ (int)UIntPtr.PopCount(rotated);
    }

    public static int SignedCompare(int x)
    {
        nint n = x;
        return n.CompareTo((nint)(-1)) + (n.Equals((nint)1) ? 8 : 0);
    }

    public static int UnsignedCompare(int x)
    {
        nuint n = unchecked((uint)x);
        return n.CompareTo((nuint)1) + (n.Equals((nuint)0) ? 8 : 0);
    }

    public static int Hash(int x)
    {
        nint n = x;
        nuint u = UIntPtr.MaxValue - unchecked((uint)x);
        int signedHigh = IntPtr.Size == 8 ? x >> 31 : 0;
        int unsignedHigh = UIntPtr.Size == 8 ? -1 : 0;
        return unchecked((n.GetHashCode() ^ signedHigh) * 37 + (u.GetHashCode() ^ unsignedHigh));
    }

    public static int SignedConvert(int x)
    {
        IntPtr n = x;
        return unchecked(n.ToInt32() + (int)(n.ToInt64() >> 17));
    }

    public static int UnsignedConvert(int x)
    {
        UIntPtr n = unchecked((uint)x);
        return unchecked((int)(n.ToUInt32() + (uint)(n.ToUInt64() >> 17)));
    }

    public static int SignedCreate(int x)
    {
        return unchecked((int)IntPtr.CreateChecked(x) * 3
                       + (int)IntPtr.CreateSaturating(x) * 5
                       + (int)IntPtr.CreateTruncating(x) * 7);
    }

    public static int UnsignedCreate(int x)
    {
        int result = unchecked((int)UIntPtr.CreateSaturating(x) * 5
                             + (int)UIntPtr.CreateTruncating(x) * 7);
        try
        {
            return unchecked(result + (int)UIntPtr.CreateChecked(x));
        }
        catch (OverflowException)
        {
            return ~result;
        }
    }

    public static int SignedText(int x)
    {
        nint value = x;
        string text = value.ToString((IFormatProvider)null);
        string hex = value.ToString("X8", null);
        int a = (int)IntPtr.Parse(text);
        int b = (int)IntPtr.Parse(hex, NumberStyles.HexNumber);
        int c = (int)IntPtr.Parse(value.ToString("D12"), NumberStyles.Integer, null);
        int d = (int)IntPtr.Parse(value.ToString(), null);
        return unchecked(a + 3 * b + 5 * c + 7 * d + hex[hex.Length - 1] + text.Length);
    }

    public static int UnsignedText(int x)
    {
        nuint value = unchecked((uint)x);
        string text = value.ToString((IFormatProvider)null);
        string hex = value.ToString("x8", null);
        int a = unchecked((int)UIntPtr.Parse(text));
        int b = unchecked((int)UIntPtr.Parse(hex, NumberStyles.HexNumber));
        int c = unchecked((int)UIntPtr.Parse(value.ToString("B8"), NumberStyles.BinaryNumber, null));
        int d = unchecked((int)UIntPtr.Parse(value.ToString(), null));
        return unchecked(a + 3 * b + 5 * c + 7 * d + hex[hex.Length - 1] + text.Length);
    }

    public static int TextBoundary(int x)
    {
        try
        {
            if (x == 0) return (int)IntPtr.Parse("184467440737095516165x");
            if (x == 1) return (int)UIntPtr.Parse("  -0 \0");
            if (x == -1) return (int)UIntPtr.Parse("-1");
            if (x < 0) return (int)IntPtr.Parse((string)null);
            return (int)IntPtr.Parse("0", NumberStyles.HexNumber | NumberStyles.AllowLeadingSign);
        }
        catch (FormatException) { return 13; }
        catch (OverflowException) { return 17; }
        catch (ArgumentNullException) { return 19; }
        catch (ArgumentException) { return 23; }
    }
}
