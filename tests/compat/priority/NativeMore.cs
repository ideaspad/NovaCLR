using System;

public static class NativeMoreCases
{
    public static int ZeroFields(int x)
    {
        nint signed = IntPtr.Zero;
        nuint unsigned = UIntPtr.Zero;
        return unchecked((int)(signed + x) ^ ((int)unsigned * 11));
    }

    public static int SignedDivision(int x)
    {
        nint divisor = x < 0 ? -13 : 17;
        var pair = IntPtr.DivRem(x, divisor);
        var copy = pair;
        pair = IntPtr.DivRem(unchecked(IntPtr.MinValue + 1), 5);
        if (pair.Quotient * 5 + pair.Remainder != IntPtr.MinValue + 1) return 1;
        return unchecked((int)copy.Quotient * 23 + (int)copy.Remainder * 7);
    }

    public static int UnsignedDivision(int x)
    {
        nuint input = unchecked((uint)x);
        var pair = UIntPtr.DivRem(input, 17);
        var wide = UIntPtr.DivRem(UIntPtr.MaxValue, 11);
        if (wide.Quotient * 11 + wide.Remainder != UIntPtr.MaxValue) return 1;
        return unchecked((int)pair.Quotient * 13 + (int)pair.Remainder);
    }

    public static int DivisionFailures(int x)
    {
        try
        {
            if (x < 0) return (int)IntPtr.DivRem(IntPtr.MinValue, -1).Quotient;
            if (x == 0) return (int)IntPtr.DivRem(1, x).Remainder;
            return (int)UIntPtr.DivRem((uint)x, 0).Quotient;
        }
        catch (OverflowException) { return 23; }
        catch (DivideByZeroException) { return 29; }
    }

    public static int SignedFormat(int x)
    {
        nint number = x;
        char[] data = new char[18];
        data[0] = 'a';
        data[17] = 'z';
        Span<char> destination = data;
        destination = destination.Slice(1, 16);
        if (!number.TryFormat(destination, out int count, "D11", null)) return -1;
        int result = data[1] * 3 + data[count] * 7 + count * 11;
        if (number.TryFormat(destination.Slice(0, 2), out count, "D11", null)) return -2;
        return result + data[0] + data[1] + data[17] + count;
    }

    public static int UnsignedFormat(int x)
    {
        nuint number = unchecked((uint)x);
        char[] data = new char[8];
        Span<char> destination = data;
        if (!number.TryFormat(destination, out int count, "x8", null)) return -1;
        int result = data[0] * 3 + data[count - 1] * 7 + count * 11;
        if (number.TryFormat(destination.Slice(1), out count, "X8", null)) return -2;
        return result + data[0] + data[7] + count;
    }

    public static unsafe int NullPointers(int x)
    {
        var signed = new IntPtr((void*)null);
        var unsigned = new UIntPtr((void*)null);
        if (signed.ToPointer() != null || unsigned.ToPointer() != null) return -1;
        return unchecked(x + signed.ToInt32() + (int)unsigned.ToUInt32());
    }
}
