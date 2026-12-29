using System;
using System.Buffers.Text;

public static class Utf8IntegerCases
{
    public static int Prefix(int x)
    {
        ReadOnlySpan<byte> text = x == 0 ? " 0"u8 : x == 1 ? "0123.40"u8 :
            x == -1 ? "-74!"u8 : x < 0 ? "-2147483648x"u8 : "+2147483647 "u8;
        int value = 731, consumed = 997;
        bool ok = Utf8Parser.TryParse(text, out value, out consumed);
        return unchecked((ok ? 123 : 1) * 100 + value * 37 + consumed);
    }

    public static int DecimalFormats(int x)
    {
        char format = x == 0 ? 'g' : x == 1 ? 'd' : x == -1 ? 'R' : x < 0 ? 'G' : 'D';
        ReadOnlySpan<byte> text = x == 0 ? "0"u8 : x == 1 ? "0000000000004576"u8 :
            x == -1 ? "-00123"u8 : x < 0 ? "-2147483649"u8 : "2147483648"u8;
        int value = 913, consumed = 811;
        bool ok = Utf8Parser.TryParse(text, out value, out consumed, format);
        return unchecked((ok ? 3000 : -1) + value * 37 + consumed);
    }

    public static int Number(int x)
    {
        ReadOnlySpan<byte> text = x == 0 ? "0.01"u8 : x == 1 ? "1,234.00!"u8 :
            x == -1 ? "-.0"u8 : x < 0 ? "-2,147,483,648"u8 : "2,147,483,648"u8;
        bool ok = Utf8Parser.TryParse(text, out int value, out int consumed, x < 0 ? 'n' : 'N');
        return unchecked((ok ? 3000 : -1) + value * 37 + consumed);
    }

    public static int Hexadecimal(int x)
    {
        ReadOnlySpan<byte> text = x == 0 ? "0xF"u8 : x == 1 ? "Ab9!"u8 :
            x == -1 ? "FFFFFFFF"u8 : x < 0 ? "000080000000"u8 : "100000000"u8;
        bool ok = Utf8Parser.TryParse(text, out int value, out int consumed, x < 0 ? 'x' : 'X');
        return unchecked((ok ? 3000 : -1) + value * 37 + consumed);
    }

    public static int BadFormat(int x)
    {
        int value = 581, consumed = 814;
        try
        {
            return Utf8Parser.TryParse("72"u8, out value, out consumed, x < 0 ? 'q' : 'F') ? -2 : -3;
        }
        catch (FormatException e)
        {
            return value * 10000 + consumed * 10 + e.Message.Length;
        }
    }

    public static int Alias(int x)
    {
        int output = 415;
        ReadOnlySpan<byte> text = x == 0 ? "+"u8 : x == 1 ? "812!"u8 :
            x == -1 ? "-789"u8 : x < 0 ? "ff"u8 : "23"u8;
        bool ok = Utf8Parser.TryParse(text, out output, out output, x == int.MinValue ? 'X' : 'D');
        return unchecked((ok ? 1000 : -5000) + output);
    }

    public static int Empty(int x)
    {
        ReadOnlySpan<byte> source = default;
        int value = x, consumed = 91;
        return Utf8Parser.TryParse(source, out value, out consumed, x < 0 ? 'X' : 'D') ? 47 : value + consumed;
    }

    public static int StackSource(int x)
    {
        Span<byte> buffer = stackalloc byte[5];
        buffer[0] = 49;
        buffer[1] = (byte)(x < 0 ? 45 : 43);
        buffer[2] = 54;
        buffer[3] = 53;
        buffer[4] = 63;
        bool ok = Utf8Parser.TryParse(buffer.Slice(1), out int value, out int consumed);
        return (ok ? 1000 : 0) + value * 7 + consumed;
    }

    public static int Slice(int x)
    {
        ReadOnlySpan<byte> data = x < 0 ? "#-256!"u8 : "0+818"u8;
        return Utf8Parser.TryParse(data.Slice(1), out int value, out int used) ? value * 8 + used : -5;
    }
}
