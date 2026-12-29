using System;
using System.Data.SqlTypes;

public static class SqlExtra32Cases
{
    private static int Bit(bool b) => b ? 1 : 0;

    private static int Fold(string text)
    {
        int checksum = text.Length;
        for (int i = 0; i < text.Length; i++) checksum = unchecked(checksum * 31 + text[i]);
        return checksum;
    }

    public static int BinaryCopies(int x)
    {
        var raw = new byte[3];
        raw[0] = (byte)x;
        raw[2] = 225;
        var first = new SqlBinary(raw);
        SqlBinary second = raw;
        var third = SqlBinary.WrapBytes(raw);
        raw[0]++;
        raw[2] = 4;
        var copy = third.Value;
        copy[2] = 88;
        var bytes = (byte[])first;
        bytes[0]++;
        return first[0] + 100 * second[2] + 100000 * third[0] + third[2] * 10000000
            + first.Length + (int)bytes[0] + copy[2];
    }

    public static int BinaryJoin(int x)
    {
        var data = new byte[2];
        data[0] = (byte)x;
        data[1] = 14;
        var left = new SqlBinary(data);
        data[0] = 16;
        var right = SqlBinary.WrapBytes(data);
        var both = left + right;
        var tail = SqlBinary.Add(both, right);
        var all = SqlBinary.Concat(tail, left);
        data[0] = 32;
        return both[0] + 256 * both[2] + 65536 * tail[4] + 16777216 * all[6]
            + all.Length + Fold(all.ToString());
    }

    public static int BinaryOrder(int x)
    {
        var a = new byte[1];
        a[0] = 27;
        var b = new byte[4];
        b[0] = (byte)(x < 0 ? 26 : 27);
        b[2] = (byte)(x > 0 ? 1 : 0);
        SqlBinary left = a;
        SqlBinary right = b;
        return Bit((left == right).Value) + 2 * Bit((left != right).Value)
            + 4 * Bit((left < right).Value) + 8 * Bit((left > right).Value)
            + 16 * Bit((left <= right).Value) + 32 * Bit((left >= right).Value)
            + 64 * left.CompareTo(right) + 256 * Bit(left.Equals(right));
    }

    public static int BinaryNamed(int x)
    {
        var a = new byte[16];
        for (int i = 0; i < a.Length; ++i) a[i] = (byte)(x + i * 17);
        var l = new SqlBinary(a);
        a[15] = 0;
        var r = new SqlBinary(a);
        return Bit(SqlBinary.Equals(l, r).Value) + 2 * Bit(SqlBinary.NotEquals(l, r).Value)
            + 4 * Bit(SqlBinary.LessThan(l, r).Value) + 8 * Bit(SqlBinary.GreaterThan(l, r).Value)
            + 16 * Bit(SqlBinary.LessThanOrEqual(l, r).Value)
            + 32 * Bit(SqlBinary.GreaterThanOrEqual(l, r).Value) + l.GetHashCode() + r.GetHashCode();
    }

    public static int BinaryNulls(int x)
    {
        var n = SqlBinary.Null;
        var a = new SqlBinary(null);
        var b = new SqlBinary(new byte[0]);
        return Bit(n.IsNull) + Bit(a.Equals(n)) * 2 + 4 * Bit((a < b).IsNull)
            + 8 * Bit((b + a).IsNull) + 16 * Bit(SqlBinary.WrapBytes(null).IsNull)
            + 32 * Bit(n.ToSqlGuid().IsNull) + 64 * n.CompareTo(b) + 256 * b.Length
            + (x < 0 ? Fold(n.ToString()) : Fold(b.ToString()));
    }

    public static int BinaryErrors(int x)
    {
        int n = x;
        var a = new SqlBinary(new byte[3]);
        try { n ^= a[3]; }
        catch (IndexOutOfRangeException) { n ^= 1; }
        try { n ^= SqlBinary.Null.Length; }
        catch (SqlNullValueException) { n ^= 2; }
        try { n ^= SqlBinary.Null[0]; }
        catch (SqlNullValueException) { n ^= 4; }
        try { n ^= a.ToSqlGuid().GetHashCode(); }
        catch (ArgumentException) { n ^= 8; }
        return n;
    }

    public static int GuidConstructors(int x)
    {
        var a = new SqlGuid(x, (short)x, -1, 0, 1, 2, 3, 4, 5, 6, (byte)x);
        var guid = (Guid)a;
        var b = new SqlGuid(guid);
        SqlGuid c = guid;
        return Fold(a.ToString()) + 2 * Bit(b.Equals(c)) + b.GetHashCode()
            + 4 * Bit(c.Value.Equals(guid)) + 8 * Bit(c.IsNull);
    }

    public static int GuidBytes(int x)
    {
        var data = new byte[16];
        for (int i = 0; i < data.Length; ++i) data[i] = (byte)(x + i);
        var a = new SqlGuid(data);
        var b = (SqlGuid)new SqlBinary(data);
        var c = a.ToSqlBinary();
        var d = (SqlBinary)b;
        var copy = c.ToSqlGuid().ToByteArray();
        data[3]++;
        copy[4] = 1;
        return Fold(a.ToString()) + Bit(a.Equals(b)) + 2 * Bit(c.Equals(d))
            + c[3] + a.ToByteArray()[4] * 100 + copy[4] * 10000 + d[15] * 100000;
    }

    public static int GuidText(int x)
    {
        string text = x < 0 ? "00112233445566778899aabbccddeeff" : "{FEDCBA98-7654-3210-9999-aabcdeff0011}";
        var a = new SqlGuid(text);
        var b = SqlGuid.Parse(text);
        SqlString c = (SqlString)a;
        var d = (SqlGuid)c;
        var e = new SqlString(text).ToSqlGuid();
        return Fold(a.ToSqlString().Value) + Fold(c.Value) + Bit(a.Equals(b))
            + 2 * Bit(b.Equals(d)) + 4 * Bit(d.Equals(e));
    }

    public static int GuidOrder(int x)
    {
        var l = SqlGuid.Parse(x < 0 ? "ffffffff-0000-0000-0000-000000000000" :
                                      "00000000-0000-0000-0000-000000000002");
        var r = SqlGuid.Parse("00000000-0000-0000-0000-000000000001");
        return Bit((l == r).Value) + 2 * Bit((l != r).Value) + 4 * Bit((l < r).Value)
            + 8 * Bit((l > r).Value) + 16 * Bit((l <= r).Value) + 32 * Bit((l >= r).Value)
            + 64 * l.CompareTo(r) + 256 * Bit(l.Equals(r));
    }

    public static int GuidNamed(int x)
    {
        var l = SqlGuid.Parse(x < 0 ? "00000100-0000-0000-0000-000000000000" :
                                      "00000000-0000-0000-0000-000000000000");
        var r = SqlGuid.Parse("00000001-0000-0000-0000-000000000000");
        return Bit(SqlGuid.Equals(l, r).Value) + 2 * Bit(SqlGuid.NotEquals(l, r).Value)
            + 4 * Bit(SqlGuid.LessThan(l, r).Value) + 8 * Bit(SqlGuid.GreaterThan(l, r).Value)
            + 16 * Bit(SqlGuid.LessThanOrEqual(l, r).Value)
            + 32 * Bit(SqlGuid.GreaterThanOrEqual(l, r).Value);
    }

    public static int GuidNulls(int x)
    {
        var n = SqlGuid.Null;
        var z = new SqlGuid(Guid.Empty);
        return Bit(n.IsNull) + 2 * Bit(SqlGuid.Parse("Null").IsNull) + 4 * Bit(n.ToByteArray() == null)
            + 8 * Bit(n.ToSqlBinary().IsNull) + 16 * Bit(n.ToSqlString().IsNull)
            + 32 * Bit((z == n).IsNull) + 64 * z.CompareTo(n) + x;
    }

    public static int GuidErrors(int x)
    {
        int n = x;
        try { n ^= new SqlGuid(new byte[17]).GetHashCode(); }
        catch (ArgumentException) { n ^= 1; }
        try { n ^= SqlGuid.Null.Value.GetHashCode(); }
        catch (SqlNullValueException) { n ^= 2; }
        try { n ^= SqlGuid.Parse("bad").GetHashCode(); }
        catch (FormatException) { n ^= 4; }
        try { n ^= new SqlGuid((byte[])null!).GetHashCode(); }
        catch (ArgumentException) { n ^= 8; }
        return n;
    }

    public static int DateConstructors(int x)
    {
        var a = new SqlDateTime(2024, 2, 29);
        var b = new SqlDateTime(1899, 12, 30, 1, 2, 3);
        var c = new SqlDateTime(2001, 1, 1, 12, 33, 0, x < 0 ? 1666 : 1667);
        var d = new SqlDateTime(1999, 12, 31, 23, 59, 59, x < 0 ? 998.0 : 999.0);
        var e = new SqlDateTime(x < 0 ? -1 : 0, 1);
        return a.DayTicks + 31 * b.DayTicks + b.TimeTicks + c.TimeTicks + c.Value.Millisecond
            + Fold(d.ToString()) + d.Value.Millisecond + Fold(e.ToString());
    }

    public static int DateNative(int x)
    {
        var date = new DateTime(2004, 2, 29, 15, 8, 17, x < 0 ? 3 : 5, DateTimeKind.Utc);
        var a = new SqlDateTime(date);
        SqlDateTime b = date;
        var c = (DateTime)a;
        return a.TimeTicks + b.Value.Millisecond + (int)c.Kind * 100 + Bit(a.Equals(b))
            + 1000 * (int)a.Value.Kind + a.GetHashCode();
    }

    public static int DateFields(int x)
    {
        var date = x < 0 ? SqlDateTime.MinValue : SqlDateTime.MaxValue;
        return date.DayTicks + date.TimeTicks + SqlDateTime.SQLTicksPerHour
            + SqlDateTime.SQLTicksPerMinute + SqlDateTime.SQLTicksPerSecond
            + Fold(date.ToString()) + Bit(SqlDateTime.MaxValue.Equals(new SqlDateTime(DateTime.MaxValue)));
    }

    public static int DateParse(int x)
    {
        string text = x > 0 ? "2024-02-29T09:45:01.123" : "1899-12-31 23:59:59.999";
        var a = SqlDateTime.Parse(text);
        var b = (SqlDateTime)new SqlString(text);
        var c = new SqlString("2/29/2024").ToSqlDateTime();
        var d = (SqlString)b;
        return Fold(a.ToSqlString().Value) + Fold(d.Value) + c.DayTicks + a.TimeTicks
            + Bit(a.Equals(b)) + c.TimeTicks;
    }

    public static int DateSpan(int x)
    {
        var a = SqlDateTime.Parse("2000-02-29 22:59:59.997");
        var offset = TimeSpan.FromMilliseconds(x < 0 ? -86400012 : 3600010);
        var b = a + offset;
        var c = a - offset;
        return b.DayTicks + b.TimeTicks + 31 * c.DayTicks + c.TimeTicks
            + Bit(b.Equals(SqlDateTime.Add(a, offset))) + 2 * Bit(c.Equals(SqlDateTime.Subtract(a, offset)));
    }

    public static int DateOrder(int x)
    {
        var a = new SqlDateTime(x < 0 ? -1 : 0, x > 0 ? 1 : 0);
        var b = new SqlDateTime(1900, 1, 1);
        return Bit((a == b).Value) + 2 * Bit((a != b).Value) + 4 * Bit((a < b).Value)
            + 8 * Bit((a > b).Value) + 16 * Bit((a <= b).Value) + 32 * Bit((a >= b).Value)
            + 64 * a.CompareTo(b) + 256 * Bit(a.Equals(b));
    }

    public static int DateNamed(int x)
    {
        var l = new SqlDateTime(2000, 1, 1, 0, 0, 0, x > 0 ? 3.5 : 1.4);
        var r = new SqlDateTime(2000, 1, 1);
        return Bit(SqlDateTime.Equals(l, r).Value) + 2 * Bit(SqlDateTime.NotEquals(l, r).Value)
            + 4 * Bit(SqlDateTime.LessThan(l, r).Value) + 8 * Bit(SqlDateTime.GreaterThan(l, r).Value)
            + 16 * Bit(SqlDateTime.LessThanOrEqual(l, r).Value)
            + 32 * Bit(SqlDateTime.GreaterThanOrEqual(l, r).Value);
    }

    public static int DateNulls(int x)
    {
        var n = SqlDateTime.Null;
        var d = new SqlDateTime(0, 0);
        return x + Bit(n.IsNull) + 2 * Bit(SqlDateTime.Parse("Null").IsNull)
            + 4 * Bit(n.ToSqlString().IsNull) + 8 * Bit((n + TimeSpan.FromDays(3)).IsNull)
            + 16 * Bit((d == n).IsNull) + 32 * n.CompareTo(d) + n.GetHashCode();
    }

    public static int DateErrors(int x)
    {
        int n = x;
        try { n ^= new SqlDateTime(1752, 12, 31).DayTicks; }
        catch (SqlTypeException) { n ^= 1; }
        try { n ^= new SqlDateTime(2023, 2, 29).DayTicks; }
        catch (SqlTypeException) { n ^= 2; }
        try { n ^= new SqlDateTime(0, 25920000).TimeTicks; }
        catch (OverflowException) { n ^= 4; }
        try { n ^= SqlDateTime.Parse("1900-02-29").DayTicks; }
        catch (FormatException) { n ^= 8; }
        try { n ^= SqlDateTime.Null.DayTicks; }
        catch (SqlNullValueException) { n ^= 16; }
        try { n ^= (SqlDateTime.MaxValue + TimeSpan.FromMilliseconds(2)).TimeTicks; }
        catch (OverflowException) { n ^= 32; }
        try { n ^= (SqlDateTime.MaxValue + TimeSpan.FromMilliseconds(3)).TimeTicks; }
        catch (ArgumentOutOfRangeException) { n ^= 64; }
        return n;
    }

    public static int ByteBuffer(int x)
    {
        var data = new byte[5];
        data[0] = (byte)x;
        var buffer = new SqlBytes(data);
        var alias = buffer;
        alias[1] = 77;
        var snapshot = buffer.Value;
        var backing = buffer.Buffer!;
        backing[0]++;
        snapshot[1] = 213;
        buffer.SetLength(3);
        return data[0] + 100 * snapshot[0] + 10000 * data[1] + buffer[1]
            + (int)alias.Length + 31 * (int)alias.MaxLength + (int)alias.Storage;
    }

    public static int ByteBufferCopy(int x)
    {
        var a = new byte[5];
        for (int i = 0; i < 5; ++i) a[i] = (byte)(x + i);
        var b = new SqlBytes(a);
        b.Write(1, a, 0, 4);
        var outData = new byte[5];
        var count = b.Read(2, outData, 1, 4);
        b.Read(1, a, 0, 4);
        return (int)count + outData[1] * 100 + outData[3] * 10000 + a[0] * 1000000 + a[2];
    }

    public static int ByteBufferConvert(int x)
    {
        var a = new byte[2];
        a[1] = (byte)x;
        var s = SqlBinary.WrapBytes(a);
        var b = (SqlBytes)s;
        var c = new SqlBytes(s);
        a[1]++;
        var d = (SqlBinary)b;
        var e = c.ToSqlBinary();
        b[1] = 71;
        c[1] = 72;
        return d[1] + 100 * e[1] + 10000 * a[1] + 10000000 * b[1];
    }

    public static int ByteBufferNulls(int x)
    {
        var a = new SqlBytes();
        var n = SqlBytes.Null;
        var b = new SqlBytes(new byte[5]);
        b.SetNull();
        int result = Bit(n.IsNull) + 2 * Bit(a.IsNull) + 4 * Bit(b.IsNull)
            + 8 * Bit(n.Buffer == null) + 16 * Bit(a.ToSqlBinary().IsNull)
            + 32 * (int)b.MaxLength + 1024 * (int)a.MaxLength;
        b[0] = (byte)x;
        b[1] = 3;
        result += (int)b.Length;
        b.SetNull();
        b.SetLength(2);
        return result + b[0] + b[1] * 10000;
    }

    public static int ByteBufferErrors(int x)
    {
        int n = x;
        var b = new SqlBytes(new byte[3]);
        try { n ^= b[3]; }
        catch (ArgumentOutOfRangeException) { n ^= 1; }
        try { b[3] = 2; }
        catch (SqlTypeException) { n ^= 2; }
        try { b.SetLength(-1); }
        catch (ArgumentOutOfRangeException) { n ^= 4; }
        try { b.Write(2, new byte[2], 0, 2); }
        catch (SqlTypeException) { n ^= 8; }
        try { b.Read(0, new byte[2], 1, 2); }
        catch (ArgumentOutOfRangeException) { n ^= 16; }
        try { b.Write(0, null!, 0, 1); }
        catch (ArgumentNullException) { n ^= 32; }
        try { n ^= (int)SqlBytes.Null.Length; }
        catch (SqlNullValueException) { n ^= 64; }
        return n;
    }

    public static int CharBuffer(int x)
    {
        var raw = new char[4];
        raw[0] = (char)x;
        var b = new SqlChars(raw);
        var alias = b;
        alias[1] = '汉';
        b.Buffer![2] = '字';
        var copy = alias.Value;
        copy[1] = 'A';
        b.SetLength(3);
        return b[0] + b[1] + copy[1] + copy[2] + (int)b.Length + 10 * (int)b.MaxLength
            + (int)alias.Storage + Fold(b.ToSqlString().Value);
    }

    public static int CharBufferCopy(int x)
    {
        var b = new SqlChars(new SqlString(x < 0 ? "ABCDE" : "同步字符集"));
        var raw = b.Buffer!;
        b.Write(1, raw, 0, 4);
        var dest = new char[4];
        var count = b.Read(3, dest, 0, 4);
        b.Read(1, raw, 0, 4);
        return Fold(b.ToSqlString().Value) + 31 * dest[0] + 1009 * dest[1] + (int)count;
    }

    public static int CharBufferConvert(int x)
    {
        var source = new SqlString(x < 0 ? "abcdefg" : "保留尾部 ");
        var buffer = (SqlChars)source;
        var snapshot = (SqlString)buffer;
        buffer[0] = 'Z';
        return Fold(snapshot.Value) + Fold(buffer.ToSqlString().Value) + Fold(source.Value);
    }

    public static int CharBufferNulls(int x)
    {
        var n = new SqlChars();
        var b = new SqlChars(new char[4]);
        b.SetNull();
        int result = Bit(SqlChars.Null.IsNull) + 2 * Bit(n.IsNull) + 4 * Bit(b.IsNull)
            + 8 * Bit(b.ToSqlString().IsNull) + 16 * (int)b.MaxLength + 128 * (int)n.MaxLength;
        b[0] = (char)x;
        b[1] = 'Q';
        return result + b[0] + (int)b.Length * 100 + b.Value[1];
    }
}
