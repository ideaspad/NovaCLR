using System;
using System.Globalization;

public static class Wide
{
    public static int Signed(int x, int y)
    {
        long value = x;
        for (int i = 0; i <= (y & 3); ++i)
            value = unchecked(value * 4294967291L + Hop(x, i));
        return unchecked((int)(value ^ (value >> 32)));
    }

    public static int Hop(int x, int y) => unchecked(Leaf(x, y) - 13);

    public static int Leaf(int x, int y)
    {
        ulong value = unchecked((uint)x);
        for (int i = 0; i <= (y & 1); ++i)
            value = unchecked((value << 27) + 0x923456789ABCDEF0UL);
        return unchecked((int)(value >> 30));
    }

    public static int Unsigned(int x, int y)
    {
        ulong value = unchecked((uint)x);
        for (int i = 0; i <= (x & 3); ++i)
            value = unchecked(~value * 1099511628211UL + (uint)y);
        return unchecked((int)(value ^ (value >> 32)));
    }

    public static int CheckedSigned(int x, int y)
    {
        long value = x;
        for (int i = 0; i < 3; ++i)
            value = checked(value * y + 73);
        return checked((int)value);
    }

    public static int CheckedUnsigned(int x, int y)
    {
        ulong value = unchecked((uint)x);
        for (int i = 0; i < 3; ++i)
            value = checked(value * unchecked((uint)y) + 73UL);
        return unchecked((int)(value >> 20));
    }

    public static int Divide(int x, int y)
    {
        long value = (long)x << 32;
        for (int i = 0; i < 2; ++i)
            value /= y;
        return unchecked((int)(value ^ (value >> 32)));
    }

    public static int Remainder(int x, int y)
    {
        ulong value = unchecked((ulong)(uint)x << 32);
        for (int i = 0; i < 2; ++i)
            value %= unchecked((uint)y);
        return unchecked((int)value);
    }

    public static int Mixed(int x, int y)
    {
        long balance = x;
        ulong rolling = unchecked((uint)y);
        short narrow = unchecked((short)x);
        for (int i = 0; i <= (y & 3); ++i)
        {
            rolling = unchecked((rolling << 11) ^ (ulong)balance);
            narrow = unchecked((short)(narrow + i));
            balance = unchecked((balance >> 3) + (long)rolling + narrow);
        }
        return unchecked((int)((rolling >> 29) ^ (ulong)balance));
    }

    public static int Magnitude(int x, int y)
    {
        long value = ((long)x << 32) | (uint)y;
        if (value < 0) value = unchecked(-value);
        return unchecked((int)(value ^ (value >> 32)) + Hop(x, y));
    }

    public static int CheckedMagnitude(int x, int y)
    {
        long value = ((long)x << 32) | (uint)y;
        if (value < 0) value = checked(-value);
        return unchecked((int)(value ^ (value >> 32)));
    }

    public static int SelectSigned(int x, int y)
    {
        long value = x < 0 ? (long)(uint)y : y;
        for (int i = 0; i <= (x & 1); ++i)
            value = unchecked((value << 5) ^ (value >> 32));
        return unchecked((int)(value ^ (value >> 32)) + Hop(x, y));
    }

    public static int SelectUnsigned(int x, int y)
    {
        ulong value = y < 0 ? ((ulong)(uint)x << 32) | (uint)y : (uint)x;
        for (int i = 0; i < 2; ++i)
            value >>= x & 31;
        return checked((int)value);
    }

    public static int CompareSigned(int x, int y)
    {
        return unchecked(Hop(x, y) + ((long)x < (x < 0 ? (long)(uint)y : y) ? 7 : -3));
    }

    public static int CompareUnsigned(int x, int y)
    {
        return (ulong)(uint)y < (x < 0 ? ((ulong)(uint)x << 32) | (uint)y : (uint)x) ? 1 : 0;
    }

    public static int SumSigned(int x, int y)
    {
        long sum = (long)x << 34;
        for (int i = 0; i < 3; ++i)
        {
            sum = unchecked(sum + (i == 0 ? (long)(uint)y : i == 1 ? y : ((long)x << 32) | (uint)y));
            sum = unchecked((sum << 3) ^ (sum >> 32));
        }
        return unchecked((int)(sum ^ (sum >> 32)) + Hop(x, y));
    }

    public static int SumChecked(int x, int y)
    {
        ulong sum = (ulong)(uint)x << 32;
        for (int i = 0; i < 3; ++i)
            sum = checked(sum + unchecked(i == 1 ? ((ulong)(uint)x << 32) | (uint)y : (uint)y));
        return unchecked((int)(sum ^ (sum >> 32)));
    }

    public static int ShiftSigned(int x, int y)
    {
        long sum = (long)x << 32;
        for (int i = 0; i < 3; ++i)
            sum = unchecked(sum + ((i == 0 ? (long)(uint)y : i == 1 ? y : ((long)y << 32) | (uint)x) >> (x + i)));
        return unchecked((int)(sum ^ (sum >> 32)) + Hop(x, y));
    }

    public static int ShiftChecked(int x, int y)
    {
        ulong sum = (ulong)(uint)x << 32;
        for (int i = 0; i < 3; ++i)
            sum = checked(sum + unchecked((i == 0 ? (uint)y : ((ulong)(uint)y << 32) | (uint)x) >> 1));
        return checked((int)(sum >> 32));
    }

    public static int ShiftLeft(int x, int y)
    {
        long bits = 0;
        for (int i = 0; i < 3; ++i)
            bits ^= (i == 1 ? (long)y : (uint)y) << (x + i);
        return unchecked((int)(bits ^ (bits >> 32)));
    }

    public static int CallShift(int x, int y)
    {
        long sum = (long)y << 32;
        for (int i = 0; i < 3; ++i)
            sum = unchecked(sum + ((i == 0 ? (long)(uint)x : i == 1 ? x : ((long)y << 32) | (uint)x)
                                   >> Hop(y, i)));
        return unchecked((int)(sum ^ (sum >> 32)));
    }

    public static int CallChecked(int x, int y)
    {
        long value = checked(unchecked(x < 0 ? (long)(uint)y : y) * ((long)Hop(x, y) << 8));
        return unchecked((int)(value ^ (value >> 32)));
    }

    public static int CallCompare(int x, int y)
    {
        return (x < 0 ? (long)(uint)y : y) < Hop(x, y) ? 1 : 0;
    }

    public static int Float(int x, int y)
    {
        double value = x;
        for (int i = 0; i < (y & 3); ++i) value += y;
        return (int)value;
    }

    public static long Outside(int x, int y) => ((long)x << 32) + y;

    public static void Main()
    {
        CultureInfo.CurrentCulture = CultureInfo.InvariantCulture;
        Func<int, int, int>[] roots =
            { Signed, Leaf, Unsigned, CheckedSigned, CheckedUnsigned, Divide, Remainder, Mixed,
              Magnitude, CheckedMagnitude, SelectSigned, SelectUnsigned, CompareSigned, CompareUnsigned,
              SumSigned, SumChecked, ShiftSigned, ShiftChecked, ShiftLeft, CallShift, CallChecked, CallCompare };
        int[] values = { int.MinValue, -65537, -1, 0, 1, 2, 257, 65537, int.MaxValue };
        foreach (var call in roots)
        {
            Console.WriteLine($"token {call.Method.MetadataToken:X8} {call.Method.Name}");
            foreach (int x in values)
            foreach (int y in values)
            {
                string result;
                try { result = call(x, y).ToString(); }
                catch (OverflowException) { result = "System.OverflowException"; }
                catch (DivideByZeroException) { result = "System.DivideByZeroException"; }
                Console.WriteLine($"{call.Method.Name} {x} {y} {result}");
            }
        }
    }
}
