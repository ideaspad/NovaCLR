using System;
using C = System.BitConverter;

public static class BitConversionCases
{
    public static int ByteOrder(int x)
    {
        var bytes = C.GetBytes(x ^ 0x12345678);
        return C.IsLittleEndian ? bytes[0] : bytes[3] + 256;
    }

    public static int HalfPatterns(int x)
    {
        var left = C.Int16BitsToHalf((short)(x + 0x7E31));
        var right = C.UInt16BitsToHalf((ushort)(x ^ 0x8000));
        return C.HalfToInt16Bits(left) * 3 + C.HalfToUInt16Bits(right);
    }

    public static int SinglePatterns(int x)
    {
        var left = C.Int32BitsToSingle(x ^ 0x7FC12345);
        var right = C.UInt32BitsToSingle((uint)x ^ 0x80000000u);
        return C.SingleToInt32Bits(left) + (int)C.SingleToUInt32Bits(right) * 7;
    }

    public static int DoublePatterns(int x)
    {
        var left = C.Int64BitsToDouble(0x7FF8000000000123L ^ x);
        var right = C.UInt64BitsToDouble(0x8000000000000000UL ^ (uint)x);
        long a = C.DoubleToInt64Bits(left);
        ulong b = C.DoubleToUInt64Bits(right);
        return (int)a + (int)(a >> 32) * 7 + (int)b * 11 + (int)(b >> 32) * 17;
    }

    public static int HexFormatting(int x)
    {
        var bytes = new byte[4];
        bytes[0] = 0x0A;
        bytes[1] = 0x7B;
        bytes[2] = 0xF0;
        bytes[3] = (byte)x;
        if (C.ToString(bytes, 1, 2) != "7B-F0") return -1;
        if (C.ToString(bytes, 0, 0) != "" || C.ToString(new byte[0], 0) != "") return -2;
        var all = C.ToString(bytes);
        var tail = C.ToString(bytes, 2);
        if (tail != all.Substring(6)) return -3;
        int hash = 0;
        for (int i = 0; i < all.Length; i++) hash = unchecked(hash * 31 + all[i]);
        return hash;
    }

    public static int ReadErrors(int x)
    {
        byte[] bytes = x < 0 ? null! : new byte[3];
        try { return C.ToInt32(bytes, x == 0 ? 0 : 3); }
        catch (ArgumentNullException) { return 1; }
        catch (ArgumentOutOfRangeException) { return 2; }
        catch (ArgumentException) { return 3; }
    }

    public static int SpanErrors(int x)
    {
        byte[] bytes = x < 0 ? null! : new byte[15];
        try { return C.GetBytes(C.ToInt128(bytes)).Length; }
        catch (ArgumentOutOfRangeException) { return 5; }
    }

    public static int HexErrors(int x)
    {
        byte[] bytes = x < 0 ? null! : new byte[3];
        try { return C.ToString(bytes, x == 0 ? 1 : 3, 3).Length; }
        catch (ArgumentNullException) { return 1; }
        catch (ArgumentOutOfRangeException) { return 2; }
        catch (ArgumentException) { return 3; }
    }

    public static int BooleanBytes(int x)
    {
        var input = new byte[17];
        for (int i = 0; i < input.Length; i++) input[i] = (byte)(x + 53 * i);
        var copy = C.GetBytes(C.ToBoolean(input, 1));
        var output = new byte[18];
        output[1] = 91;
        Span<byte> view = output;
        bool wrote = C.TryWriteBytes(view.Slice(1, x < 0 ? 0 : 16), C.ToBoolean(input));
        int hash = wrote ? 1 : 0;
        for (int i = 0; i < copy.Length; i++) hash = unchecked(hash * 31 + copy[i]);
        for (int i = 0; i < output.Length; i++) hash = unchecked(hash * 31 + output[i]);
        return hash;
    }

    public static int CharBytes(int x)
    {
        var input = new byte[17];
        for (int i = 0; i < input.Length; i++) input[i] = (byte)(x + 53 * i);
        var copy = C.GetBytes(C.ToChar(input, 1));
        var output = new byte[18];
        output[1] = 91;
        Span<byte> view = output;
        bool wrote = C.TryWriteBytes(view.Slice(1, x < 0 ? 0 : 16), C.ToChar(input));
        int hash = wrote ? 1 : 0;
        for (int i = 0; i < copy.Length; i++) hash = unchecked(hash * 31 + copy[i]);
        for (int i = 0; i < output.Length; i++) hash = unchecked(hash * 31 + output[i]);
        return hash;
    }

    public static int Int16Bytes(int x)
    {
        var input = new byte[17];
        for (int i = 0; i < input.Length; i++) input[i] = (byte)(x + 53 * i);
        var copy = C.GetBytes(C.ToInt16(input, 1));
        var output = new byte[18];
        output[1] = 91;
        Span<byte> view = output;
        bool wrote = C.TryWriteBytes(view.Slice(1, x < 0 ? 0 : 16), C.ToInt16(input));
        int hash = wrote ? 1 : 0;
        for (int i = 0; i < copy.Length; i++) hash = unchecked(hash * 31 + copy[i]);
        for (int i = 0; i < output.Length; i++) hash = unchecked(hash * 31 + output[i]);
        return hash;
    }

    public static int UInt16Bytes(int x)
    {
        var input = new byte[17];
        for (int i = 0; i < input.Length; i++) input[i] = (byte)(x + 53 * i);
        var copy = C.GetBytes(C.ToUInt16(input, 1));
        var output = new byte[18];
        output[1] = 91;
        Span<byte> view = output;
        bool wrote = C.TryWriteBytes(view.Slice(1, x < 0 ? 0 : 16), C.ToUInt16(input));
        int hash = wrote ? 1 : 0;
        for (int i = 0; i < copy.Length; i++) hash = unchecked(hash * 31 + copy[i]);
        for (int i = 0; i < output.Length; i++) hash = unchecked(hash * 31 + output[i]);
        return hash;
    }

    public static int Int32Bytes(int x)
    {
        var input = new byte[17];
        for (int i = 0; i < input.Length; i++) input[i] = (byte)(x + 53 * i);
        var copy = C.GetBytes(C.ToInt32(input, 1));
        var output = new byte[18];
        output[1] = 91;
        Span<byte> view = output;
        bool wrote = C.TryWriteBytes(view.Slice(1, x < 0 ? 0 : 16), C.ToInt32(input));
        int hash = wrote ? 1 : 0;
        for (int i = 0; i < copy.Length; i++) hash = unchecked(hash * 31 + copy[i]);
        for (int i = 0; i < output.Length; i++) hash = unchecked(hash * 31 + output[i]);
        return hash;
    }

    public static int UInt32Bytes(int x)
    {
        var input = new byte[17];
        for (int i = 0; i < input.Length; i++) input[i] = (byte)(x + 53 * i);
        var copy = C.GetBytes(C.ToUInt32(input, 1));
        var output = new byte[18];
        output[1] = 91;
        Span<byte> view = output;
        bool wrote = C.TryWriteBytes(view.Slice(1, x < 0 ? 0 : 16), C.ToUInt32(input));
        int hash = wrote ? 1 : 0;
        for (int i = 0; i < copy.Length; i++) hash = unchecked(hash * 31 + copy[i]);
        for (int i = 0; i < output.Length; i++) hash = unchecked(hash * 31 + output[i]);
        return hash;
    }

    public static int Int64Bytes(int x)
    {
        var input = new byte[17];
        for (int i = 0; i < input.Length; i++) input[i] = (byte)(x + 53 * i);
        var copy = C.GetBytes(C.ToInt64(input, 1));
        var output = new byte[18];
        output[1] = 91;
        Span<byte> view = output;
        bool wrote = C.TryWriteBytes(view.Slice(1, x < 0 ? 0 : 16), C.ToInt64(input));
        int hash = wrote ? 1 : 0;
        for (int i = 0; i < copy.Length; i++) hash = unchecked(hash * 31 + copy[i]);
        for (int i = 0; i < output.Length; i++) hash = unchecked(hash * 31 + output[i]);
        return hash;
    }

    public static int UInt64Bytes(int x)
    {
        var input = new byte[17];
        for (int i = 0; i < input.Length; i++) input[i] = (byte)(x + 53 * i);
        var copy = C.GetBytes(C.ToUInt64(input, 1));
        var output = new byte[18];
        output[1] = 91;
        Span<byte> view = output;
        bool wrote = C.TryWriteBytes(view.Slice(1, x < 0 ? 0 : 16), C.ToUInt64(input));
        int hash = wrote ? 1 : 0;
        for (int i = 0; i < copy.Length; i++) hash = unchecked(hash * 31 + copy[i]);
        for (int i = 0; i < output.Length; i++) hash = unchecked(hash * 31 + output[i]);
        return hash;
    }

    public static int SingleBytes(int x)
    {
        var input = new byte[17];
        for (int i = 0; i < input.Length; i++) input[i] = (byte)(x + 53 * i);
        var copy = C.GetBytes(C.ToSingle(input, 1));
        var output = new byte[18];
        output[1] = 91;
        Span<byte> view = output;
        bool wrote = C.TryWriteBytes(view.Slice(1, x < 0 ? 0 : 16), C.ToSingle(input));
        int hash = wrote ? 1 : 0;
        for (int i = 0; i < copy.Length; i++) hash = unchecked(hash * 31 + copy[i]);
        for (int i = 0; i < output.Length; i++) hash = unchecked(hash * 31 + output[i]);
        return hash;
    }

    public static int DoubleBytes(int x)
    {
        var input = new byte[17];
        for (int i = 0; i < input.Length; i++) input[i] = (byte)(x + 53 * i);
        var copy = C.GetBytes(C.ToDouble(input, 1));
        var output = new byte[18];
        output[1] = 91;
        Span<byte> view = output;
        bool wrote = C.TryWriteBytes(view.Slice(1, x < 0 ? 0 : 16), C.ToDouble(input));
        int hash = wrote ? 1 : 0;
        for (int i = 0; i < copy.Length; i++) hash = unchecked(hash * 31 + copy[i]);
        for (int i = 0; i < output.Length; i++) hash = unchecked(hash * 31 + output[i]);
        return hash;
    }

    public static int HalfBytes(int x)
    {
        var input = new byte[17];
        for (int i = 0; i < input.Length; i++) input[i] = (byte)(x + 53 * i);
        var copy = C.GetBytes(C.ToHalf(input, 1));
        var output = new byte[18];
        output[1] = 91;
        Span<byte> view = output;
        bool wrote = C.TryWriteBytes(view.Slice(1, x < 0 ? 0 : 16), C.ToHalf(input));
        int hash = wrote ? 1 : 0;
        for (int i = 0; i < copy.Length; i++) hash = unchecked(hash * 31 + copy[i]);
        for (int i = 0; i < output.Length; i++) hash = unchecked(hash * 31 + output[i]);
        return hash;
    }

    public static int Int128Bytes(int x)
    {
        var input = new byte[17];
        for (int i = 0; i < input.Length; i++) input[i] = (byte)(x + 53 * i);
        var copy = C.GetBytes(C.ToInt128(input, 1));
        var output = new byte[18];
        output[1] = 91;
        Span<byte> view = output;
        bool wrote = C.TryWriteBytes(view.Slice(1, x < 0 ? 0 : 16), C.ToInt128(input));
        int hash = wrote ? 1 : 0;
        for (int i = 0; i < copy.Length; i++) hash = unchecked(hash * 31 + copy[i]);
        for (int i = 0; i < output.Length; i++) hash = unchecked(hash * 31 + output[i]);
        return hash;
    }

    public static int UInt128Bytes(int x)
    {
        var input = new byte[17];
        for (int i = 0; i < input.Length; i++) input[i] = (byte)(x + 53 * i);
        var copy = C.GetBytes(C.ToUInt128(input, 1));
        var output = new byte[18];
        output[1] = 91;
        Span<byte> view = output;
        bool wrote = C.TryWriteBytes(view.Slice(1, x < 0 ? 0 : 16), C.ToUInt128(input));
        int hash = wrote ? 1 : 0;
        for (int i = 0; i < copy.Length; i++) hash = unchecked(hash * 31 + copy[i]);
        for (int i = 0; i < output.Length; i++) hash = unchecked(hash * 31 + output[i]);
        return hash;
    }
}
