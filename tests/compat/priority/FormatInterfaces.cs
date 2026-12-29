#nullable disable
using System;
using System.Globalization;
using System.Text;

public static class FormatInterfaceCases
{
    private static int Hash(string text)
    {
        int value = text.Length;
        for (int i = 0; i < text.Length; ++i) value = unchecked(value * 31 + text[i]);
        return value;
    }

    public static int Boxed(int x)
    {
        var a = ((IFormattable)x).ToString("X8", CultureInfo.InvariantCulture);
        var b = ((IFormattable)x).ToString("D10", null);
        var c = ((IFormattable)x).ToString(null, null);
        return unchecked(Hash(a) + 31 * Hash(b) + 37 * Hash(c));
    }

    public static int Narrow(int x)
    {
        var a = ((IFormattable)(sbyte)x).ToString("X2", null);
        var b = ((IFormattable)(ushort)x).ToString("D5", null);
        var c = ((IFormattable)(uint)x).ToString("B16", null);
        return unchecked(Hash(a) + 31 * Hash(b) + 37 * Hash(c));
    }

    public static int BoxedBuilder(int x)
    {
        var builder = new StringBuilder("abc");
        object value = x;
        builder.Append(value).Insert(2, value);
        builder.Insert(1, (object)(byte)x).Append((object)(x < 0));
        builder.Append((object)(char)x).Insert(1, (object)(uint)x);
        builder.Insert(-1, (object)null);
        return Hash(builder.ToString());
    }

    public static int Captured(int x)
    {
        FormattableString value = $"[{x:D5}]";
        return Hash(((IFormattable)value).ToString("ignored", CultureInfo.InvariantCulture));
    }

    public static int Provider(int x)
    {
        if (((IFormatProvider)CultureInfo.InvariantCulture).GetFormat(typeof(int)) != null) return -1;
        if (((IFormatProvider)CultureInfo.InvariantCulture).GetFormat(null) != null) return -2;
        return ~x;
    }

    public static int Chars(int x)
    {
        var data = new char[14];
        Span<char> dest = data;
        int count = 17;
        bool success = ((ISpanFormattable)x).TryFormat(dest.Slice(1, 12), out count, "D8", null);
        if (!success || data[0] != 0 || data[13] != 0) return -1;
        int result = Hash(new string(data, 1, count));
        success = ((ISpanFormattable)x).TryFormat(dest.Slice(1, 2), out count, "X8", null);
        if (success || count != 0) return -2;
        return unchecked(result + 37 * Hash(new string(data)));
    }

    public static int Bytes(int x)
    {
        var data = new byte[10];
        Span<byte> dest = data;
        int count = 17;
        bool success = ((IUtf8SpanFormattable)x).TryFormat(dest.Slice(1, 8), out count, "X8",
                                                          CultureInfo.InvariantCulture);
        if (!success || count != 8) return -1;
        success = ((IUtf8SpanFormattable)x).TryFormat(dest.Slice(1, 7), out count, "X8", null);
        if (success || count != 0) return -2;
        int result = 0;
        for (int i = 0; i < data.Length; ++i) result = unchecked(result * 31 + data[i]);
        return result;
    }

    public static unsafe int Pointer(int x)
    {
        int* words = stackalloc int[3];
        words[0] = 0x00420041;
        words[1] = x;
        words[2] = 0x00430000;
        var builder = new StringBuilder("abc");
        builder.Append((char*)words, 0).Append((char*)(words + 1), 4);
        words[1] = ~x;
        int result = Hash(builder.ToString());
        try { builder.Append((char*)words, -1); }
        catch (ArgumentOutOfRangeException) { result ^= 1; }
        return unchecked(result * 31 + builder.Length);
    }
}
