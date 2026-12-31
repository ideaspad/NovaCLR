using System;

namespace Independent;

public static class Integers
{
    private static uint Bits(int x) => unchecked((uint)x);
    private static ulong Unsigned(int x) => unchecked((ulong)(long)x);
    private static long Wide(int x) => (long)x * 3;
    private static double Fraction(int x) =>
        x == 0 ? double.NaN : x == -1 ? double.NegativeInfinity :
        x == 1 ? double.PositiveInfinity : x == -2 ? -1e100 : x == 2 ? 1e100 :
        x == -3 ? -0.75 : x == 3 ? 0.75 : x + 0.75;
    private static float Single(int x) => (float)Fraction(x);

    // Record the distinction between a division fault and a range fault in
    // observable managed control flow. No helper receives the expected result.

    public static int SignedQuotient(int x)
    {
        try { return unchecked((int)(int.MinValue / x)); }
        catch (DivideByZeroException) { return -900001; }
        catch (OverflowException) { return -900002; }
    }

    public static int SignedRemainder(int x)
    {
        try { return unchecked((int)(int.MinValue % x)); }
        catch (DivideByZeroException) { return -900001; }
        catch (OverflowException) { return -900002; }
    }

    public static int UnsignedQuotient(int x)
    {
        try { return unchecked((int)(uint.MaxValue / (uint)x)); }
        catch (DivideByZeroException) { return -900001; }
        catch (OverflowException) { return -900002; }
    }

    public static int UnsignedRemainder(int x)
    {
        try { return unchecked((int)(uint.MaxValue % (uint)x)); }
        catch (DivideByZeroException) { return -900001; }
        catch (OverflowException) { return -900002; }
    }

    public static int LongQuotient(int x)
    {
        try { return unchecked((int)(long.MinValue / (long)x)); }
        catch (DivideByZeroException) { return -900001; }
        catch (OverflowException) { return -900002; }
    }

    public static int LongRemainder(int x)
    {
        try { return unchecked((int)(long.MinValue % (long)x)); }
        catch (DivideByZeroException) { return -900001; }
        catch (OverflowException) { return -900002; }
    }

    public static int ULongQuotient(int x)
    {
        try { return unchecked((int)(ulong.MaxValue / Unsigned(x))); }
        catch (DivideByZeroException) { return -900001; }
        catch (OverflowException) { return -900002; }
    }

    public static int ULongRemainder(int x)
    {
        try { return unchecked((int)(ulong.MaxValue % Unsigned(x))); }
        catch (DivideByZeroException) { return -900001; }
        catch (OverflowException) { return -900002; }
    }

    public static int Add(int x)
    {
        try { return unchecked((int)(checked(x + 41))); }
        catch (OverflowException) { return -900002; }
    }

    public static int Subtract(int x)
    {
        try { return unchecked((int)(checked(x - 41))); }
        catch (OverflowException) { return -900002; }
    }

    public static int Multiply(int x)
    {
        try { return unchecked((int)(checked(x * -131))); }
        catch (OverflowException) { return -900002; }
    }

    public static int UnsignedAdd(int x)
    {
        try { return unchecked((int)(checked(Bits(x) + 41u))); }
        catch (OverflowException) { return -900002; }
    }

    public static int UnsignedSubtract(int x)
    {
        try { return unchecked((int)(checked(Bits(x) - 41u))); }
        catch (OverflowException) { return -900002; }
    }

    public static int UnsignedMultiply(int x)
    {
        try { return unchecked((int)(checked(Bits(x) * 131u))); }
        catch (OverflowException) { return -900002; }
    }

    public static int LongAdd(int x)
    {
        try { return unchecked((int)(checked(long.MaxValue + (long)x))); }
        catch (OverflowException) { return -900002; }
    }

    public static int LongSubtract(int x)
    {
        try { return unchecked((int)(checked(long.MinValue - (long)x))); }
        catch (OverflowException) { return -900002; }
    }

    public static int LongMultiply(int x)
    {
        try { return unchecked((int)(checked(long.MaxValue * (long)x))); }
        catch (OverflowException) { return -900002; }
    }

    public static int ULongAdd(int x)
    {
        try { return unchecked((int)(checked(Unsigned(x) + 41ul))); }
        catch (OverflowException) { return -900002; }
    }

    public static int ULongSubtract(int x)
    {
        try { return unchecked((int)(checked(Unsigned(x) - 41ul))); }
        catch (OverflowException) { return -900002; }
    }

    public static int ULongMultiply(int x)
    {
        try { return unchecked((int)(checked(Unsigned(x) * 131ul))); }
        catch (OverflowException) { return -900002; }
    }

    public static int ToI1(int x)
    {
        try { return unchecked((int)(checked((sbyte)x))); }
        catch (OverflowException) { return -900002; }
    }

    public static int UnsignedToI1(int x)
    {
        try { return unchecked((int)(checked((sbyte)Unsigned(x)))); }
        catch (OverflowException) { return -900002; }
    }

    public static int FloatToI1(int x)
    {
        try { return unchecked((int)(checked((sbyte)Single(x)))); }
        catch (OverflowException) { return -900002; }
    }

    public static int DoubleToI1(int x)
    {
        try { return unchecked((int)(checked((sbyte)Fraction(x)))); }
        catch (OverflowException) { return -900002; }
    }

    public static int ToU1(int x)
    {
        try { return unchecked((int)(checked((byte)x))); }
        catch (OverflowException) { return -900002; }
    }

    public static int UnsignedToU1(int x)
    {
        try { return unchecked((int)(checked((byte)Unsigned(x)))); }
        catch (OverflowException) { return -900002; }
    }

    public static int FloatToU1(int x)
    {
        try { return unchecked((int)(checked((byte)Single(x)))); }
        catch (OverflowException) { return -900002; }
    }

    public static int DoubleToU1(int x)
    {
        try { return unchecked((int)(checked((byte)Fraction(x)))); }
        catch (OverflowException) { return -900002; }
    }

    public static int ToI2(int x)
    {
        try { return unchecked((int)(checked((short)x))); }
        catch (OverflowException) { return -900002; }
    }

    public static int UnsignedToI2(int x)
    {
        try { return unchecked((int)(checked((short)Unsigned(x)))); }
        catch (OverflowException) { return -900002; }
    }

    public static int FloatToI2(int x)
    {
        try { return unchecked((int)(checked((short)Single(x)))); }
        catch (OverflowException) { return -900002; }
    }

    public static int DoubleToI2(int x)
    {
        try { return unchecked((int)(checked((short)Fraction(x)))); }
        catch (OverflowException) { return -900002; }
    }

    public static int ToU2(int x)
    {
        try { return unchecked((int)(checked((ushort)x))); }
        catch (OverflowException) { return -900002; }
    }

    public static int UnsignedToU2(int x)
    {
        try { return unchecked((int)(checked((ushort)Unsigned(x)))); }
        catch (OverflowException) { return -900002; }
    }

    public static int FloatToU2(int x)
    {
        try { return unchecked((int)(checked((ushort)Single(x)))); }
        catch (OverflowException) { return -900002; }
    }

    public static int DoubleToU2(int x)
    {
        try { return unchecked((int)(checked((ushort)Fraction(x)))); }
        catch (OverflowException) { return -900002; }
    }

    public static int ToI4(int x)
    {
        try { return unchecked((int)(checked((int)Wide(x)))); }
        catch (OverflowException) { return -900002; }
    }

    public static int UnsignedToI4(int x)
    {
        try { return unchecked((int)(checked((int)Unsigned(x)))); }
        catch (OverflowException) { return -900002; }
    }

    public static int FloatToI4(int x)
    {
        try { return unchecked((int)(checked((int)Single(x)))); }
        catch (OverflowException) { return -900002; }
    }

    public static int DoubleToI4(int x)
    {
        try { return unchecked((int)(checked((int)Fraction(x)))); }
        catch (OverflowException) { return -900002; }
    }

    public static int ToU4(int x)
    {
        try { return unchecked((int)(checked((uint)Wide(x)))); }
        catch (OverflowException) { return -900002; }
    }

    public static int UnsignedToU4(int x)
    {
        try { return unchecked((int)(checked((uint)Unsigned(x)))); }
        catch (OverflowException) { return -900002; }
    }

    public static int FloatToU4(int x)
    {
        try { return unchecked((int)(checked((uint)Single(x)))); }
        catch (OverflowException) { return -900002; }
    }

    public static int DoubleToU4(int x)
    {
        try { return unchecked((int)(checked((uint)Fraction(x)))); }
        catch (OverflowException) { return -900002; }
    }

    public static int ToI8(int x)
    {
        try { return unchecked((int)(checked((long)Fraction(x)))); }
        catch (OverflowException) { return -900002; }
    }

    public static int UnsignedToI8(int x)
    {
        try { return unchecked((int)(checked((long)Unsigned(x)))); }
        catch (OverflowException) { return -900002; }
    }

    public static int FloatToI8(int x)
    {
        try { return unchecked((int)(checked((long)Single(x)))); }
        catch (OverflowException) { return -900002; }
    }

    public static int ToU8(int x)
    {
        try { return unchecked((int)(checked((ulong)Wide(x)))); }
        catch (OverflowException) { return -900002; }
    }

    public static int FloatToU8(int x)
    {
        try { return unchecked((int)(checked((ulong)Single(x)))); }
        catch (OverflowException) { return -900002; }
    }

    public static int DoubleToU8(int x)
    {
        try { return unchecked((int)(checked((ulong)Fraction(x)))); }
        catch (OverflowException) { return -900002; }
    }

    public static int ToI(int x)
    {
        try { return unchecked((int)(checked((nint)Wide(x)))); }
        catch (OverflowException) { return -900002; }
    }

    public static int UnsignedToI(int x)
    {
        try { return unchecked((int)(checked((nint)Unsigned(x)))); }
        catch (OverflowException) { return -900002; }
    }

    public static int FloatToI(int x)
    {
        try { return unchecked((int)(checked((nint)Single(x)))); }
        catch (OverflowException) { return -900002; }
    }

    public static int DoubleToI(int x)
    {
        try { return unchecked((int)(checked((nint)Fraction(x)))); }
        catch (OverflowException) { return -900002; }
    }

    public static int ToU(int x)
    {
        try { return unchecked((int)(checked((nuint)Wide(x)))); }
        catch (OverflowException) { return -900002; }
    }

    public static int UnsignedToU(int x)
    {
        try { return unchecked((int)(checked((nuint)Unsigned(x)))); }
        catch (OverflowException) { return -900002; }
    }

    public static int FloatToU(int x)
    {
        try { return unchecked((int)(checked((nuint)Single(x)))); }
        catch (OverflowException) { return -900002; }
    }

    public static int DoubleToU(int x)
    {
        try { return unchecked((int)(checked((nuint)Fraction(x)))); }
        catch (OverflowException) { return -900002; }
    }

    private static int marker;

    private static int AddThenPublish(int x)
    {
        marker = 41;
        int value = checked(x + 1);
        marker = 53;
        return value;
    }

    public static int CallOrder(int x)
    {
        marker = 0;
        try { return AddThenPublish(x) ^ marker; }
        catch (OverflowException) { return marker; }
    }

    public static int Bounds(int x)
    {
        var values = new byte[2];
        values[1] = 243;
        try { values[x] = 57; }
        catch (IndexOutOfRangeException) { return values[1] + 1000; }
        return values[1];
    }

    public static int ArrayI1(int x)
    {
        var values = new sbyte[2];
        values[1] = unchecked((sbyte)x);
        return unchecked((int)values[1]);
    }

    private static int Change(ref sbyte value, int x)
    {
        value = unchecked((sbyte)x);
        return unchecked((int)value);
    }

    public static int IndirectI1(int x)
    {
        sbyte value = 0;
        int result = Change(ref value, x);
        return unchecked(result * 3 + (int)value);
    }

    public static int ArrayU1(int x)
    {
        var values = new byte[2];
        values[1] = unchecked((byte)x);
        return unchecked((int)values[1]);
    }

    private static int Change(ref byte value, int x)
    {
        value = unchecked((byte)x);
        return unchecked((int)value);
    }

    public static int IndirectU1(int x)
    {
        byte value = 0;
        int result = Change(ref value, x);
        return unchecked(result * 3 + (int)value);
    }

    public static int ArrayI2(int x)
    {
        var values = new short[2];
        values[1] = unchecked((short)x);
        return unchecked((int)values[1]);
    }

    private static int Change(ref short value, int x)
    {
        value = unchecked((short)x);
        return unchecked((int)value);
    }

    public static int IndirectI2(int x)
    {
        short value = 0;
        int result = Change(ref value, x);
        return unchecked(result * 3 + (int)value);
    }

    public static int ArrayU2(int x)
    {
        var values = new ushort[2];
        values[1] = unchecked((ushort)x);
        return unchecked((int)values[1]);
    }

    private static int Change(ref ushort value, int x)
    {
        value = unchecked((ushort)x);
        return unchecked((int)value);
    }

    public static int IndirectU2(int x)
    {
        ushort value = 0;
        int result = Change(ref value, x);
        return unchecked(result * 3 + (int)value);
    }

    public static int ArrayI4(int x)
    {
        var values = new int[2];
        values[1] = unchecked((int)x);
        return unchecked((int)values[1]);
    }

    private static int Change(ref int value, int x)
    {
        value = unchecked((int)x);
        return unchecked((int)value);
    }

    public static int IndirectI4(int x)
    {
        int value = 0;
        int result = Change(ref value, x);
        return unchecked(result * 3 + (int)value);
    }

    public static int ArrayU4(int x)
    {
        var values = new uint[2];
        values[1] = unchecked((uint)x);
        return unchecked((int)values[1]);
    }

    private static int Change(ref uint value, int x)
    {
        value = unchecked((uint)x);
        return unchecked((int)value);
    }

    public static int IndirectU4(int x)
    {
        uint value = 0;
        int result = Change(ref value, x);
        return unchecked(result * 3 + (int)value);
    }

    // Keep the input in the high word across the store. A sign-extended
    // low-word reload cannot recover it. All i32 inputs fit after scaling.
    private const long Scale = 4294967296L;

    public static int ArrayI8(int x)
    {
        var values = new long[2];
        values[1] = x * Scale;
        return (int)(values[1] / Scale);
    }

    private static int Change(ref long value, int x)
    {
        value = x * Scale;
        return (int)(value / Scale);
    }

    public static int IndirectI8(int x)
    {
        long value = 0;
        int result = Change(ref value, x);
        return unchecked(result * 3 + (int)(value / Scale));
    }

    public static int ArrayI(int x)
    {
        var values = new nint[2];
        values[1] = unchecked((nint)(x * Scale));
        return (int)((long)values[1] / Scale);
    }

    private static int Change(ref nint value, int x)
    {
        value = unchecked((nint)(x * Scale));
        return (int)((long)value / Scale);
    }

    public static int IndirectI(int x)
    {
        nint value = 0;
        int result = Change(ref value, x);
        return unchecked(result * 3 + (int)((long)value / Scale));
    }
}
