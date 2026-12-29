using System;
using System.Buffers.Text;

public static class Utf8IntegralCases
{
    public static int DecimalUInt32(int x)
    {
        ReadOnlySpan<byte> input = x == 0 ? " 0"u8 : x == 1 ? "0017!"u8 :
            x == -1 ? "-1"u8 : x < 0 ? "2147483648!"u8 : "4294967295."u8;
        uint value = 817;
        int consumed = 449;
        bool ok = Utf8Parser.TryParse(input, out value, out consumed);
        return unchecked((ok ? 421 : 913) + (int)value + consumed * 17);
    }

    public static int FormatsUInt32(int x)
    {
        ReadOnlySpan<byte> input = x == 0 ? default : x == 1 ? "1.2"u8 :
            x == -1 ? "4294967296"u8 : x < 0 ? "00004294967295"u8 : "00004294967296"u8;
        uint value = 817;
        int consumed = 449;
        bool ok = Utf8Parser.TryParse(input, out value, out consumed,
            x == 0 ? 'G' : x == 1 ? 'd' : x == -1 ? 'R' : x < 0 ? 'g' : 'D');
        return unchecked((ok ? 421 : 913) + (int)value + consumed * 17);
    }

    public static int NumberUInt32(int x)
    {
        ReadOnlySpan<byte> input = x == 0 ? "23.11"u8 : x == 1 ? "1,245.00?"u8 :
            x == -1 ? "-.0"u8 : x < 0 ? "2,147,483,648"u8 : "4,294,967,296"u8;
        uint value = 817;
        int consumed = 449;
        bool ok = Utf8Parser.TryParse(input, out value, out consumed, x < 0 ? 'n' : 'N');
        return unchecked((ok ? 421 : 913) + (int)value + consumed * 17);
    }

    public static int HexUInt32(int x)
    {
        ReadOnlySpan<byte> input = x == 0 ? default : x == 1 ? "A7?"u8 :
            x == -1 ? "FFFFFFFF"u8 : x < 0 ? "000080000000"u8 : "100000000"u8;
        uint value = 817;
        int consumed = 449;
        bool ok = Utf8Parser.TryParse(input, out value, out consumed, x < 0 ? 'x' : 'X');
        return unchecked((ok ? 421 : 913) + (int)value + consumed * 17);
    }

    public static int BadUInt32(int x)
    {
        uint value = 817;
        int consumed = 449;
        try
        {
            return Utf8Parser.TryParse("71"u8, out value, out consumed, x < 0 ? 'F' : 'Z') ? -1 : -2;
        }
        catch (FormatException e)
        {
            return unchecked((int)value * 997 + consumed * 31 + e.Message.Length);
        }
    }

    public static int DecimalInt64(int x)
    {
        ReadOnlySpan<byte> input = x == 0 ? " 0"u8 : x == 1 ? "0017!"u8 :
            x == -1 ? "-9223372036854775809"u8 : x < 0 ? "-9223372036854775808!"u8 : "9223372036854775807."u8;
        long value = 817;
        int consumed = 449;
        bool ok = Utf8Parser.TryParse(input, out value, out consumed);
        return unchecked((ok ? 421 : 913) + (int)value * 137 + (int)(value >> 32) + consumed * 17);
    }

    public static int FormatsInt64(int x)
    {
        ReadOnlySpan<byte> input = x == 0 ? default : x == 1 ? "1.2"u8 :
            x == -1 ? "9223372036854775808"u8 : x < 0 ? "00009223372036854775807"u8 : "00009223372036854775808"u8;
        long value = 817;
        int consumed = 449;
        bool ok = Utf8Parser.TryParse(input, out value, out consumed,
            x == 0 ? 'G' : x == 1 ? 'd' : x == -1 ? 'R' : x < 0 ? 'g' : 'D');
        return unchecked((ok ? 421 : 913) + (int)value * 137 + (int)(value >> 32) + consumed * 17);
    }

    public static int NumberInt64(int x)
    {
        ReadOnlySpan<byte> input = x == 0 ? "23.11"u8 : x == 1 ? "1,245.00?"u8 :
            x == -1 ? "-.0"u8 : x < 0 ? "-9,223,372,036,854,775,808"u8 : "9,223,372,036,854,775,808"u8;
        long value = 817;
        int consumed = 449;
        bool ok = Utf8Parser.TryParse(input, out value, out consumed, x < 0 ? 'n' : 'N');
        return unchecked((ok ? 421 : 913) + (int)value * 137 + (int)(value >> 32) + consumed * 17);
    }

    public static int HexInt64(int x)
    {
        ReadOnlySpan<byte> input = x == 0 ? default : x == 1 ? "A7?"u8 :
            x == -1 ? "FFFFFFFFFFFFFFFF"u8 : x < 0 ? "00008000000000000000"u8 : "10000000000000000"u8;
        long value = 817;
        int consumed = 449;
        bool ok = Utf8Parser.TryParse(input, out value, out consumed, x < 0 ? 'x' : 'X');
        return unchecked((ok ? 421 : 913) + (int)value * 137 + (int)(value >> 32) + consumed * 17);
    }

    public static int BadInt64(int x)
    {
        long value = 817;
        int consumed = 449;
        try
        {
            return Utf8Parser.TryParse("71"u8, out value, out consumed, x < 0 ? 'F' : 'Z') ? -1 : -2;
        }
        catch (FormatException e)
        {
            return unchecked((int)value * 997 + consumed * 31 + e.Message.Length);
        }
    }

    public static int DecimalUInt64(int x)
    {
        ReadOnlySpan<byte> input = x == 0 ? " 0"u8 : x == 1 ? "0017!"u8 :
            x == -1 ? "-1"u8 : x < 0 ? "9223372036854775808!"u8 : "18446744073709551615."u8;
        ulong value = 817;
        int consumed = 449;
        bool ok = Utf8Parser.TryParse(input, out value, out consumed);
        return unchecked((ok ? 421 : 913) + (int)value * 137 + (int)(value >> 32) + consumed * 17);
    }

    public static int FormatsUInt64(int x)
    {
        ReadOnlySpan<byte> input = x == 0 ? default : x == 1 ? "1.2"u8 :
            x == -1 ? "18446744073709551616"u8 : x < 0 ? "000018446744073709551615"u8 : "000018446744073709551616"u8;
        ulong value = 817;
        int consumed = 449;
        bool ok = Utf8Parser.TryParse(input, out value, out consumed,
            x == 0 ? 'G' : x == 1 ? 'd' : x == -1 ? 'R' : x < 0 ? 'g' : 'D');
        return unchecked((ok ? 421 : 913) + (int)value * 137 + (int)(value >> 32) + consumed * 17);
    }

    public static int NumberUInt64(int x)
    {
        ReadOnlySpan<byte> input = x == 0 ? "23.11"u8 : x == 1 ? "1,245.00?"u8 :
            x == -1 ? "-.0"u8 : x < 0 ? "9,223,372,036,854,775,808"u8 : "18,446,744,073,709,551,616"u8;
        ulong value = 817;
        int consumed = 449;
        bool ok = Utf8Parser.TryParse(input, out value, out consumed, x < 0 ? 'n' : 'N');
        return unchecked((ok ? 421 : 913) + (int)value * 137 + (int)(value >> 32) + consumed * 17);
    }

    public static int HexUInt64(int x)
    {
        ReadOnlySpan<byte> input = x == 0 ? default : x == 1 ? "A7?"u8 :
            x == -1 ? "FFFFFFFFFFFFFFFF"u8 : x < 0 ? "00008000000000000000"u8 : "10000000000000000"u8;
        ulong value = 817;
        int consumed = 449;
        bool ok = Utf8Parser.TryParse(input, out value, out consumed, x < 0 ? 'x' : 'X');
        return unchecked((ok ? 421 : 913) + (int)value * 137 + (int)(value >> 32) + consumed * 17);
    }

    public static int BadUInt64(int x)
    {
        ulong value = 817;
        int consumed = 449;
        try
        {
            return Utf8Parser.TryParse("71"u8, out value, out consumed, x < 0 ? 'F' : 'Z') ? -1 : -2;
        }
        catch (FormatException e)
        {
            return unchecked((int)value * 997 + consumed * 31 + e.Message.Length);
        }
    }
}
