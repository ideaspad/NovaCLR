using System;
using System.Buffers;
using System.Buffers.Text;

public static class SearchValues32Cases
{
    public static int Utf8Decimal(int x)
    {
        var bytes = new byte[64];
        Span<byte> output = bytes;
        ReadOnlySpan<byte> input = bytes;
        var source = (decimal)(x & 511) / 8m;
        char format = 'F';
        if (!Utf8Formatter.TryFormat(source, output.Slice(2), out int count, new StandardFormat('F', 3))) return -1;
        bytes[count + 2] = 33;
        if (!Utf8Parser.TryParse(input.Slice(2), out decimal value, out int consumed, format)) return -2;
        int hash = ((int)(value * 1000m)) ^ count ^ (consumed << 16);
        for (int i = 0; i < count; ++i) hash = unchecked(hash * 31 + bytes[i + 2]);
        return hash;
    }

    public static int Utf8Guid(int x)
    {
        var bytes = new byte[64];
        Span<byte> output = bytes;
        ReadOnlySpan<byte> input = bytes;
        var source = new Guid(x, 7, 9, 1, 2, 3, 4, 5, 6, 7, 8);
        char format = x < 0 ? 'N' : 'B';
        if (!Utf8Formatter.TryFormat(source, output.Slice(2), out int count, format)) return -1;
        bytes[count + 2] = 33;
        if (!Utf8Parser.TryParse(input.Slice(2), out Guid value, out int consumed, format)) return -2;
        int hash = (value == source ? 17 : -5) ^ count ^ (consumed << 16);
        for (int i = 0; i < count; ++i) hash = unchecked(hash * 31 + bytes[i + 2]);
        return hash;
    }

    public static int Utf8Interval(int x)
    {
        var bytes = new byte[64];
        Span<byte> output = bytes;
        ReadOnlySpan<byte> input = bytes;
        var source = new TimeSpan((long)x * 12345);
        char format = 'c';
        if (!Utf8Formatter.TryFormat(source, output.Slice(2), out int count, format)) return -1;
        bytes[count + 2] = 33;
        if (!Utf8Parser.TryParse(input.Slice(2), out TimeSpan value, out int consumed, format)) return -2;
        int hash = ((int)(value.Ticks >> 5)) ^ count ^ (consumed << 16);
        for (int i = 0; i < count; ++i) hash = unchecked(hash * 31 + bytes[i + 2]);
        return hash;
    }

    public static int Utf8ShortInterval(int x)
    {
        var bytes = new byte[64];
        Span<byte> output = bytes;
        ReadOnlySpan<byte> input = bytes;
        var source = new TimeSpan(2, 3, 4, 5, 123 + (x & 15));
        char format = (x & 1) == 0 ? 'g' : 'G';
        if (!Utf8Formatter.TryFormat(source, output.Slice(2), out int count, format)) return -1;
        bytes[count + 2] = 33;
        if (!Utf8Parser.TryParse(input.Slice(2), out TimeSpan value, out int consumed, format)) return -2;
        int hash = ((int)value.Ticks) ^ count ^ (consumed << 16);
        for (int i = 0; i < count; ++i) hash = unchecked(hash * 31 + bytes[i + 2]);
        return hash;
    }

    public static int Utf8Date(int x)
    {
        var bytes = new byte[64];
        Span<byte> output = bytes;
        ReadOnlySpan<byte> input = bytes;
        var source = new DateTime(2024, 7, 12, 13, 15, x & 31, DateTimeKind.Utc);
        char format = 'O';
        if (!Utf8Formatter.TryFormat(source, output.Slice(2), out int count, format)) return -1;
        bytes[count + 2] = 33;
        if (!Utf8Parser.TryParse(input.Slice(2), out DateTime value, out int consumed, format)) return -2;
        int hash = ((int)value.Ticks + (int)value.Kind) ^ count ^ (consumed << 16);
        for (int i = 0; i < count; ++i) hash = unchecked(hash * 31 + bytes[i + 2]);
        return hash;
    }

    public static int Utf8Calendar(int x)
    {
        var bytes = new byte[64];
        Span<byte> output = bytes;
        ReadOnlySpan<byte> input = bytes;
        var source = new DateTime(2024, 2, 29, 13, 15, x & 31);
        char format = 'G';
        if (!Utf8Formatter.TryFormat(source, output.Slice(2), out int count, format)) return -1;
        bytes[count + 2] = 33;
        if (!Utf8Parser.TryParse(input.Slice(2), out DateTime value, out int consumed, format)) return -2;
        int hash = ((int)value.Ticks + (int)value.Kind) ^ count ^ (consumed << 16);
        for (int i = 0; i < count; ++i) hash = unchecked(hash * 31 + bytes[i + 2]);
        return hash;
    }

    public static int Utf8Offset(int x)
    {
        var bytes = new byte[64];
        Span<byte> output = bytes;
        ReadOnlySpan<byte> input = bytes;
        var source = new DateTimeOffset(2024, 2, 29, 13, 15, x & 31, TimeSpan.FromMinutes(-210));
        char format = 'O';
        if (!Utf8Formatter.TryFormat(source, output.Slice(2), out int count, format)) return -1;
        bytes[count + 2] = 33;
        if (!Utf8Parser.TryParse(input.Slice(2), out DateTimeOffset value, out int consumed, format)) return -2;
        int hash = ((int)value.Ticks + (int)value.Offset.TotalMinutes) ^ count ^ (consumed << 16);
        for (int i = 0; i < count; ++i) hash = unchecked(hash * 31 + bytes[i + 2]);
        return hash;
    }

    public static int Utf8DefaultOffset(int x)
    {
        var bytes = new byte[64];
        Span<byte> output = bytes;
        ReadOnlySpan<byte> input = bytes;
        var source = new DateTimeOffset(2024, 7, 12, 13, 15, x & 31, TimeSpan.FromHours(2));
        char format = '\0';
        if (!Utf8Formatter.TryFormat(source, output.Slice(2), out int count, default)) return -1;
        bytes[count + 2] = 33;
        if (!Utf8Parser.TryParse(input.Slice(2), out DateTimeOffset value, out int consumed, format)) return -2;
        int hash = ((int)value.Ticks + (int)value.Offset.TotalMinutes) ^ count ^ (consumed << 16);
        for (int i = 0; i < count; ++i) hash = unchecked(hash * 31 + bytes[i + 2]);
        return hash;
    }

    public static int Utf8Rfc(int x)
    {
        var bytes = new byte[64];
        Span<byte> output = bytes;
        ReadOnlySpan<byte> input = bytes;
        var source = new DateTimeOffset(2024, 7, 12, 13, 15, x & 31, TimeSpan.FromHours(-3));
        char format = (x & 1) == 0 ? 'R' : 'l';
        if (!Utf8Formatter.TryFormat(source, output.Slice(2), out int count, format)) return -1;
        bytes[count + 2] = 33;
        if (!Utf8Parser.TryParse(input.Slice(2), out DateTimeOffset value, out int consumed, format)) return -2;
        int hash = ((int)value.Ticks + (int)value.Offset.TotalMinutes) ^ count ^ (consumed << 16);
        for (int i = 0; i < count; ++i) hash = unchecked(hash * 31 + bytes[i + 2]);
        return hash;
    }

    public static int RealRange(int x)
    {
        var bytes = new byte[7];
        bytes[0] = (byte)'-';
        bytes[1] = (byte)'1';
        bytes[2] = (byte)'e';
        bytes[3] = (byte)(x > 0 ? '+' : '-');
        bytes[4] = (byte)'5';
        bytes[5] = (byte)'0';
        bytes[6] = (byte)'0';
        ReadOnlySpan<byte> source = bytes;
        if (!Utf8Parser.TryParse(source, out double wide, out int n)) return -1;
        if (!Utf8Parser.TryParse(source, out float narrow, out int m)) return -2;
        int hash = (int)(BitConverter.DoubleToInt64Bits(wide) >> 32) + n * 3;
        hash = unchecked(hash * 37 + BitConverter.SingleToInt32Bits(narrow) + m);
        bytes[1] = (byte)'n';
        bytes[2] = (byte)'a';
        bytes[3] = (byte)'N';
        if (Utf8Parser.TryParse(source.Slice(x & 1), out narrow, out m))
            hash = unchecked(hash * 13 + BitConverter.SingleToInt32Bits(narrow) + m);
        return hash;
    }

    public static int CorruptDate(int x)
    {
        var bytes = new byte[40];
        Span<byte> output = bytes;
        ReadOnlySpan<byte> source = bytes;
        var date = new DateTimeOffset(2024, 2, 29, 13, 15, x & 31, TimeSpan.FromHours(-3));
        if (!Utf8Formatter.TryFormat(date, output, out int count, 'O')) return -1;
        bytes[31] = (byte)'6';
        int hash = !Utf8Parser.TryParse(source, out DateTimeOffset invalid, out int used, 'O')
            && used == 0 && invalid.Ticks == 0 ? 3 : 1;
        bytes[31] = (byte)'0';
        bytes[8] = (byte)'3';
        if (!Utf8Parser.TryParse(source, out invalid, out used, 'O')) hash += 5;
        if (!Utf8Formatter.TryFormat(date, output, out count, 'R')) return -2;
        if (!Utf8Parser.TryParse(source, out invalid, out used, 'l')) hash += 7;
        if (Utf8Parser.TryParse(source, out DateTime calendar, out used, 'R'))
            hash += calendar.Day + used;
        return hash;
    }

    public static int InvalidStructures(int x)
    {
        var bytes = new byte[48];
        Span<byte> output = bytes;
        ReadOnlySpan<byte> input = bytes;
        var id = new Guid(x, 7, 9, 1, 2, 3, 4, 5, 6, 7, 8);
        if (!Utf8Formatter.TryFormat(id, output, out int count, 'N')) return -1;
        bytes[count] = (byte)'a';
        int hash = !Utf8Parser.TryParse(input, out Guid invalid, out int used, 'N')
            && used == 0 && invalid == Guid.Empty ? 3 : 1;
        if (!Utf8Parser.TryParse(input.Slice(44), out TimeSpan span, out used) && span.Ticks == 0) hash += 5;
        bytes[0] = (byte)'2';
        bytes[1] = (byte)'E';
        bytes[2] = (byte)'-';
        if (!Utf8Parser.TryParse(input.Slice(0, 3), out decimal amount, out used) && amount == 0) hash += 7;
        if (!Utf8Formatter.TryFormat(id, output.Slice(44), out count) && count == 0) hash += 11;
        try { Utf8Parser.TryParse(input, out invalid, out used, 'd'); }
        catch (FormatException) { hash += 13; }
        return hash;
    }

    public static int FormatIdentity(int x)
    {
        var a = new StandardFormat('D', (byte)(x & 31));
        StandardFormat b = 'x';
        StandardFormat d = default;
        int hash = a.Symbol * 31 + a.Precision;
        if (a.HasPrecision && !a.IsDefault && !b.HasPrecision && d.HasPrecision) hash += 7;
        if (d.IsDefault && d.Precision == 0 && b.Precision == 255 && a != b) hash += 13;
        if (a.Equals(new StandardFormat('D', (byte)(x & 31))) && b == new StandardFormat('x')) hash += 29;
        return hash;
    }

    public static int FormatText(int x)
    {
        var format = StandardFormat.Parse(x < 0 ? "D0008" : "f99");
        var fromSpan = StandardFormat.Parse("x33".AsSpan());
        int hash = format.ToString() == "D8" ? 17 : 23;
        if (fromSpan.ToString() == "x33") hash += 11;
        if (StandardFormat.Parse((string)null!).IsDefault) hash += 19;
        if (StandardFormat.Parse("").ToString() == "") hash += 29;
        if (new StandardFormat('\0', 12).ToString() == "") hash += 37;
        return hash + format.GetHashCode();
    }

    public static int FormatBoxes(int x)
    {
        var format = new StandardFormat('X', (byte)(x & 15));
        object boxed = format;
        int hash = format.Equals(boxed) ? 1 : 0;
        if (!format.Equals((object)null!)) hash |= 2;
        if (((StandardFormat)boxed).Equals(format)) hash |= 4;
        if (!format.Equals((object)x)) hash |= 8;
        return hash;
    }

    public static int FormatExceptions(int x)
    {
        int hash = 0;
        try { hash += new StandardFormat('Z', (byte)(100 + (x & 15))).Precision; }
        catch (ArgumentOutOfRangeException e) { if (e.ParamName == "precision") hash += 1; }
        try { hash += new StandardFormat('\u0100').Symbol; }
        catch (ArgumentOutOfRangeException e) { if (e.ParamName == "symbol") hash += 2; }
        try { hash += StandardFormat.Parse("X100").Precision; }
        catch (FormatException) { hash += 4; }
        try { hash += StandardFormat.Parse("F+2").Precision; }
        catch (FormatException) { hash += 8; }
        return hash;
    }

    public static int FormatTryParse(int x)
    {
        int hash = 0;
        if (StandardFormat.TryParse((x < 0 ? "D0002" : "Y").AsSpan(), out var result))
            hash += result.Symbol * 31 + result.Precision;
        if (!StandardFormat.TryParse("D1F".AsSpan(), out result) && result.IsDefault) hash += 31;
        if (StandardFormat.TryParse("".AsSpan(), out result) && result.IsDefault) hash += 43;
        try { StandardFormat.TryParse("\u0100".AsSpan(), out result); }
        catch (ArgumentOutOfRangeException e) { if (e.ParamName == "symbol") hash += 19; }
        return hash;
    }

    public static int Utf8Boolean(int x)
    {
        var bytes = new byte[48];
        Span<byte> output = bytes;
        ReadOnlySpan<byte> input = bytes;
        bytes[0] = 42;
        bytes[47] = 91;
        bool source = (x & 1) != 0;
        var spec = new StandardFormat('l', 3);
        if (!Utf8Formatter.TryFormat(source, output.Slice(2, 44), out int count, spec)) return -1;
        if (!Utf8Parser.TryParse(input.Slice(2), out bool value, out int consumed, 'l')) return -2;
        int hash = (value ? 17 : 41) ^ count ^ (consumed << 16) ^ bytes[0] ^ bytes[47];
        for (int i = 0; i < count; ++i) hash = unchecked(hash * 31 + bytes[i + 2]);
        return hash;
    }

    public static int Utf8SByte(int x)
    {
        var bytes = new byte[48];
        Span<byte> output = bytes;
        ReadOnlySpan<byte> input = bytes;
        bytes[0] = 42;
        bytes[47] = 91;
        sbyte source = (sbyte)x;
        var spec = new StandardFormat('X', 3);
        if (!Utf8Formatter.TryFormat(source, output.Slice(2, 44), out int count, spec)) return -1;
        if (!Utf8Parser.TryParse(input.Slice(2), out sbyte value, out int consumed, 'X')) return -2;
        int hash = (value) ^ count ^ (consumed << 16) ^ bytes[0] ^ bytes[47];
        for (int i = 0; i < count; ++i) hash = unchecked(hash * 31 + bytes[i + 2]);
        return hash;
    }

    public static int Utf8Byte(int x)
    {
        var bytes = new byte[48];
        Span<byte> output = bytes;
        ReadOnlySpan<byte> input = bytes;
        bytes[0] = 42;
        bytes[47] = 91;
        byte source = (byte)x;
        var spec = new StandardFormat('D', 3);
        if (!Utf8Formatter.TryFormat(source, output.Slice(2, 44), out int count, spec)) return -1;
        if (!Utf8Parser.TryParse(input.Slice(2), out byte value, out int consumed, 'D')) return -2;
        int hash = (value) ^ count ^ (consumed << 16) ^ bytes[0] ^ bytes[47];
        for (int i = 0; i < count; ++i) hash = unchecked(hash * 31 + bytes[i + 2]);
        return hash;
    }

    public static int Utf8Int16(int x)
    {
        var bytes = new byte[48];
        Span<byte> output = bytes;
        ReadOnlySpan<byte> input = bytes;
        bytes[0] = 42;
        bytes[47] = 91;
        short source = (short)x;
        var spec = new StandardFormat('N', 3);
        if (!Utf8Formatter.TryFormat(source, output.Slice(2, 44), out int count, spec)) return -1;
        if (!Utf8Parser.TryParse(input.Slice(2), out short value, out int consumed, 'N')) return -2;
        int hash = (value) ^ count ^ (consumed << 16) ^ bytes[0] ^ bytes[47];
        for (int i = 0; i < count; ++i) hash = unchecked(hash * 31 + bytes[i + 2]);
        return hash;
    }

    public static int Utf8UInt16(int x)
    {
        var bytes = new byte[48];
        Span<byte> output = bytes;
        ReadOnlySpan<byte> input = bytes;
        bytes[0] = 42;
        bytes[47] = 91;
        ushort source = (ushort)x;
        var spec = new StandardFormat('x', 3);
        if (!Utf8Formatter.TryFormat(source, output.Slice(2, 44), out int count, spec)) return -1;
        if (!Utf8Parser.TryParse(input.Slice(2), out ushort value, out int consumed, 'X')) return -2;
        int hash = (value) ^ count ^ (consumed << 16) ^ bytes[0] ^ bytes[47];
        for (int i = 0; i < count; ++i) hash = unchecked(hash * 31 + bytes[i + 2]);
        return hash;
    }

    public static int Utf8Int32(int x)
    {
        var bytes = new byte[48];
        Span<byte> output = bytes;
        ReadOnlySpan<byte> input = bytes;
        bytes[0] = 42;
        bytes[47] = 91;
        int source = x;
        var spec = new StandardFormat('D', 3);
        if (!Utf8Formatter.TryFormat(source, output.Slice(2, 44), out int count, spec)) return -1;
        if (!Utf8Parser.TryParse(input.Slice(2), out int value, out int consumed, 'D')) return -2;
        int hash = (value) ^ count ^ (consumed << 16) ^ bytes[0] ^ bytes[47];
        for (int i = 0; i < count; ++i) hash = unchecked(hash * 31 + bytes[i + 2]);
        return hash;
    }

    public static int Utf8UInt32(int x)
    {
        var bytes = new byte[48];
        Span<byte> output = bytes;
        ReadOnlySpan<byte> input = bytes;
        bytes[0] = 42;
        bytes[47] = 91;
        uint source = (uint)x;
        var spec = new StandardFormat('N', 3);
        if (!Utf8Formatter.TryFormat(source, output.Slice(2, 44), out int count, spec)) return -1;
        if (!Utf8Parser.TryParse(input.Slice(2), out uint value, out int consumed, 'N')) return -2;
        int hash = ((int)value) ^ count ^ (consumed << 16) ^ bytes[0] ^ bytes[47];
        for (int i = 0; i < count; ++i) hash = unchecked(hash * 31 + bytes[i + 2]);
        return hash;
    }

    public static int Utf8Int64(int x)
    {
        var bytes = new byte[48];
        Span<byte> output = bytes;
        ReadOnlySpan<byte> input = bytes;
        bytes[0] = 42;
        bytes[47] = 91;
        long source = ((long)x << 32) | 1;
        var spec = new StandardFormat('G');
        if (!Utf8Formatter.TryFormat(source, output.Slice(2, 44), out int count, spec)) return -1;
        if (!Utf8Parser.TryParse(input.Slice(2), out long value, out int consumed, 'G')) return -2;
        int hash = ((int)(value >> 32)) ^ count ^ (consumed << 16) ^ bytes[0] ^ bytes[47];
        for (int i = 0; i < count; ++i) hash = unchecked(hash * 31 + bytes[i + 2]);
        return hash;
    }

    public static int Utf8UInt64(int x)
    {
        var bytes = new byte[48];
        Span<byte> output = bytes;
        ReadOnlySpan<byte> input = bytes;
        bytes[0] = 42;
        bytes[47] = 91;
        ulong source = ((ulong)(uint)x << 32) | 1;
        var spec = new StandardFormat('X', 3);
        if (!Utf8Formatter.TryFormat(source, output.Slice(2, 44), out int count, spec)) return -1;
        if (!Utf8Parser.TryParse(input.Slice(2), out ulong value, out int consumed, 'X')) return -2;
        int hash = ((int)(value >> 32)) ^ count ^ (consumed << 16) ^ bytes[0] ^ bytes[47];
        for (int i = 0; i < count; ++i) hash = unchecked(hash * 31 + bytes[i + 2]);
        return hash;
    }

    public static int Utf8Single(int x)
    {
        var bytes = new byte[48];
        Span<byte> output = bytes;
        ReadOnlySpan<byte> input = bytes;
        bytes[0] = 42;
        bytes[47] = 91;
        float source = ((x & 31) - 10) * 0.125f;
        var spec = new StandardFormat('F', 3);
        if (!Utf8Formatter.TryFormat(source, output.Slice(2, 44), out int count, spec)) return -1;
        if (!Utf8Parser.TryParse(input.Slice(2), out float value, out int consumed, 'F')) return -2;
        int hash = (BitConverter.SingleToInt32Bits(value)) ^ count ^ (consumed << 16) ^ bytes[0] ^ bytes[47];
        for (int i = 0; i < count; ++i) hash = unchecked(hash * 31 + bytes[i + 2]);
        return hash;
    }

    public static int Utf8Double(int x)
    {
        var bytes = new byte[48];
        Span<byte> output = bytes;
        ReadOnlySpan<byte> input = bytes;
        bytes[0] = 42;
        bytes[47] = 91;
        double source = x * 0.25;
        var spec = new StandardFormat('E', 12);
        if (!Utf8Formatter.TryFormat(source, output.Slice(2, 44), out int count, spec)) return -1;
        if (!Utf8Parser.TryParse(input.Slice(2), out double value, out int consumed, 'E')) return -2;
        int hash = ((int)(value * 4)) ^ count ^ (consumed << 16) ^ bytes[0] ^ bytes[47];
        for (int i = 0; i < count; ++i) hash = unchecked(hash * 31 + bytes[i + 2]);
        return hash;
    }

    public static int ShortOutput(int x)
    {
        var bytes = new byte[2];
        Span<byte> target = bytes;
        bytes[0] = 42;
        bytes[1] = 43;
        if (Utf8Formatter.TryFormat(x, target, out int count, new StandardFormat('D', 9))) return -1;
        int hash = count + bytes[0] * 19 + bytes[1];
        try { Utf8Formatter.TryFormat(x, target, out count, 'W'); }
        catch (FormatException) { hash += 7; }
        try { Utf8Formatter.TryFormat(x, target, out count, new StandardFormat('G', 1)); }
        catch (NotSupportedException) { hash += 13; }
        return hash;
    }

    public static int InvalidPrefix(int x)
    {
        var bytes = new byte[5];
        bytes[0] = (byte)'2';
        bytes[1] = (byte)'5';
        bytes[2] = (byte)'6';
        bytes[3] = (byte)'e';
        bytes[4] = (byte)'-';
        ReadOnlySpan<byte> input = bytes;
        int hash = 0;
        if (!Utf8Parser.TryParse(input, out byte small, out int count)) hash += 1 + small + count;
        if (!Utf8Parser.TryParse(input, out float real, out count)) hash += 2 + (int)real + count;
        if (Utf8Parser.TryParse(input, out int value, out count)) hash += value * 31 + count;
        if (!Utf8Parser.TryParse(input.Slice(3), out bool flag, out count) && !flag) hash += count + 4;
        try { Utf8Parser.TryParse(input, out value, out count, 'B'); }
        catch (FormatException) { hash += 8; }
        return hash + (x & 3);
    }
}
