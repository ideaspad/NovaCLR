using System;
using System.IO;
using System.Text;

public static class IO32Cases
{
    public static int Signed(int x)
    {
        var stream = new MemoryStream();
        var w = new BinaryWriter(stream);
        w.Write(x < 0);
        w.Write((sbyte)x);
        w.Write((short)(x ^ 0x8123));
        w.Write(x);
        long y = ((long)x << 29) ^ 0x123456789ABCDE;
        w.Write(y);
        w.Flush();
        if (w.BaseStream != stream || stream.Length != 16) return -1;
        if (w.Seek(0, SeekOrigin.Begin) != 0) return -2;
        var reader = new BinaryReader(stream);
        if (reader.BaseStream != stream || reader.ReadBoolean() != (x < 0)) return -3;
        if (reader.ReadSByte() != (sbyte)x || reader.ReadInt16() != (short)(x ^ 0x8123)) return -4;
        if (reader.ReadInt32() != x || reader.ReadInt64() != y) return -5;
        var b = stream.ToArray();
        return b[0] + b[1] * 3 + b[3] + b[7] * 5 + b[8] + b[15] * 7;
    }

    public static int Unsigned(int x)
    {
        var stream = new MemoryStream();
        var w = new BinaryWriter(stream, Encoding.UTF8);
        ulong n = ((ulong)(uint)x << 32) | 0xA134B78D;
        w.Write((byte)x);
        w.Write((ushort)(x ^ 0xFEAA));
        w.Write((uint)x);
        w.Write(n);
        stream.Position = 0;
        var r = new BinaryReader(stream, Encoding.UTF8);
        if (r.ReadByte() != (byte)x || r.ReadUInt16() != (ushort)(x ^ 0xFEAA)) return -1;
        if (r.ReadUInt32() != (uint)x || r.ReadUInt64() != n) return -2;
        var a = stream.ToArray();
        return a[7] + a[10] * 5 + a[11] * 7 + a[14] * 11;
    }

    public static int Floating(int x)
    {
        var m = new MemoryStream();
        var w = new BinaryWriter(m);
        float f = BitConverter.Int32BitsToSingle(x);
        long bits = 0x7ff8000000000000L | (uint)x;
        Half h = BitConverter.Int16BitsToHalf((short)x);
        w.Write(f);
        w.Write(BitConverter.Int64BitsToDouble(bits));
        w.Write(h);
        m.Position = 0;
        var r = new BinaryReader(m);
        if (BitConverter.SingleToInt32Bits(r.ReadSingle()) != x) return -1;
        if (BitConverter.DoubleToInt64Bits(r.ReadDouble()) != bits) return -2;
        if (BitConverter.HalfToInt16Bits(r.ReadHalf()) != (short)x) return -3;
        return m.ToArray()[12] + (int)m.Position;
    }

    public static int Money(int x)
    {
        var m = new MemoryStream();
        decimal value = new decimal(x, 12, 3, x < 0, 7);
        new BinaryWriter(m).Write(value);
        var b = m.ToArray();
        m.Position = 0;
        decimal result = new BinaryReader(m).ReadDecimal();
        if (result != value) return -1;
        b[12] = 1;
        var bad = new BinaryReader(new MemoryStream(b));
        try { bad.ReadDecimal(); }
        catch (IOException) { return b[0] + 3 * b[4] + b[8] + b[14] + b[15]; }
        return -2;
    }

    public static int Variable(int x)
    {
        var m = new MemoryStream();
        var w = new BinaryWriter(m);
        long y = ((long)x << 32) | 129;
        w.Write7BitEncodedInt(x);
        w.Write7BitEncodedInt64(y);
        var b = m.ToArray();
        m.Position = 0;
        var r = new BinaryReader(m);
        if (r.Read7BitEncodedInt() != x || r.Read7BitEncodedInt64() != y) return -1;
        return b[0] + b[b.Length - 1] + 1000 * b.Length;
    }

    public static int Malformed(int x)
    {
        var b = new byte[16];
        for (int i = 0; i < b.Length; i++) b[i] = 255;
        var m = new MemoryStream(b);
        var r = new BinaryReader(m);
        int flags = 0;
        try { r.Read7BitEncodedInt(); }
        catch (FormatException) { if (m.Position == 5) flags++; }
        try { r.Read7BitEncodedInt64(); }
        catch (FormatException) { if (m.Position == 15) flags += 2; }
        try { r.ReadInt32(); }
        catch (EndOfStreamException) { if (m.Position == 16) flags += 4; }
        try { r.ReadByte(); }
        catch (EndOfStreamException) { flags += 8; }
        b[4] = 15;
        m.Position = 0;
        try { r.ReadString(); }
        catch (IOException) { flags += 16; }
        return x ^ flags;
    }

    public static int Bytes(int x)
    {
        var src = new byte[5];
        src[1] = (byte)x;
        src[2] = 129;
        var m = new MemoryStream();
        var w = new BinaryWriter(m);
        w.Write(src);
        w.Write(src, 1, 2);
        ReadOnlySpan<byte> part = src.AsSpan(1, 3);
        w.Write(part);
        m.Position = 0;
        var r = new BinaryReader(m);
        var b = new byte[9];
        if (r.Read(b, 1, 3) != 3 || r.Read(b.AsSpan(5, 2)) != 2) return -1;
        r.ReadExactly(b.AsSpan(7, 2));
        var rest = r.ReadBytes(4);
        if (rest.Length != 3 || rest[1] != 129) return -2;
        try { r.ReadExactly(b.AsSpan()); }
        catch (EndOfStreamException) { return b[2] + b[3] + b[7] * 10 + b[8] + rest[0]; }
        return -3;
    }

    public static int Text(int x)
    {
        var m = new MemoryStream();
        var w = new BinaryWriter(m);
        string value = (x & 1) == 0 ? "a\0\u4e2d\ud83d\udc10" : "\u03c0";
        w.Write(value);
        w.Write("");
        w.Write((char)(65 + (x & 15)));
        w.Write('\u4e2d');
        m.Position = 0;
        var r = new BinaryReader(m);
        if (r.ReadString() != value || r.ReadString() != "") return -1;
        int pos = (int)m.Position;
        int next = r.PeekChar();
        if (m.Position != pos || r.Read() != next || r.ReadChar() != '\u4e2d') return -2;
        if (r.PeekChar() != -1 || r.Read() != -1) return -3;
        try { r.ReadChar(); }
        catch (EndOfStreamException) { return m.ToArray()[0] * 1000 + next; }
        return -4;
    }

    public static int Characters(int x)
    {
        var m = new MemoryStream();
        var w = new BinaryWriter(m, Encoding.Unicode, true);
        var a = "a\u4e2dxy".ToCharArray();
        a[2] = (char)(65 + (x & 15));
        w.Write(a);
        w.Write(a, 1, 2);
        w.Write("\u03c0yz".AsSpan());
        w.Close();
        if (m.Length != 18) return -1;
        m.Position = 0;
        var r = new BinaryReader(m, Encoding.Unicode, true);
        var b = new char[8];
        if (r.Read(b, 1, 4) != 4 || r.Read(b.AsSpan(6, 2)) != 2) return -2;
        char[] last = r.ReadChars(5);
        if (last.Length != 3 || last[0] != '\u03c0') return -3;
        r.Dispose();
        return b[2] + b[3] * 11 + b[7] + (int)m.Position;
    }

    public static int Lifetime(int x)
    {
        var m = new MemoryStream();
        using (var w = new BinaryWriter(m, Encoding.ASCII, true))
        {
            w.Write("\u4e2d");
            w.Write(x);
        }
        m.Position = 0;
        using (var r = new BinaryReader(m, Encoding.ASCII, true))
        {
            if (r.ReadString() != "?" || r.ReadInt32() != x) return -1;
        }
        m.Position = 0;
        var rd = new BinaryReader(m);
        rd.Close();
        if (m.CanRead) return -2;
        try { rd.ReadBytes(1); }
        catch (ObjectDisposedException) { return (int)m.ToArray()[2]; }
        return -3;
    }

    public static int WriteErrors(int x)
    {
        int mask = 0;
        try { new BinaryWriter(null); }
        catch (ArgumentNullException e) { if (e.ParamName == "output") mask++; }
        try { new BinaryWriter(new MemoryStream(new byte[1], false)); }
        catch (ArgumentException) { mask += 2; }
        var stream = new MemoryStream(new byte[2]);
        var w = new BinaryWriter(stream);
        try { w.Write(1234); }
        catch (NotSupportedException) { if (stream.Position == 0) mask += 4; }
        try { w.Write((string)null); }
        catch (ArgumentNullException e) { if (e.ParamName == "value") mask += 8; }
        try { w.Write('\ud800'); }
        catch (ArgumentException) { mask += 16; }
        w.Dispose();
        try { w.Write((byte)x); }
        catch (ObjectDisposedException) { mask += 32; }
        return mask ^ x;
    }

    public static int ReadErrors(int x)
    {
        int mask = 0;
        try { new BinaryReader(null); }
        catch (ArgumentNullException e) { if (e.ParamName == "input") mask++; }
        var r = new BinaryReader(new MemoryStream());
        try { r.ReadBytes(-1); }
        catch (ArgumentOutOfRangeException e) { if (e.ParamName == "count") mask += 2; }
        try { r.Read(new byte[2], -1, 1); }
        catch (ArgumentOutOfRangeException e) { if (e.ParamName == "index") mask += 4; }
        try { r.Read(new char[2], 1, 2); }
        catch (ArgumentException) { mask += 8; }
        try { new BinaryReader(new MemoryStream(), null); }
        catch (ArgumentNullException e) { if (e.ParamName == "encoding") mask += 16; }
        return mask ^ x;
    }

    public static int NullStream(int x)
    {
        Stream ns = Stream.Null;
        if (!ns.CanSeek || !ns.CanWrite || !ns.CanRead || ns.CanTimeout) return -1;
        ns.SetLength(-1);
        ns.Position = -9;
        if (ns.Seek(-8, (SeekOrigin)5) != 0) return -2;
        ns.WriteByte((byte)x);
        ns.Write(null, -1, 4);
        if (ns.Read(null, -1, -1) != 0 || ns.ReadByte() != -1) return -3;
        var m = new MemoryStream(new byte[6]);
        m.CopyTo(ns);
        ns.Dispose();
        if (ns != Stream.Null || m.Position != 6 || ns.Position != 0 || ns.Length != 0) return -4;
        try { ns.ReadExactly(new byte[1], 0, 1); }
        catch (EndOfStreamException) { return x ^ 33; }
        return -5;
    }

    public static int Sink(int x)
    {
        var w = BinaryWriter.Null;
        using (var writer = new BinaryWriter(Stream.Null))
        {
            writer.Write("testing");
            writer.Write(2.5m);
            writer.Write((byte)x);
        }
        w.Write(x);
        w.Close();
        w.Write7BitEncodedInt(x);
        w.Write("ignored");
        if (w != BinaryWriter.Null || w.BaseStream != Stream.Null || w.BaseStream.Length != 0) return -1;
        var r = new BinaryReader(Stream.Null);
        try { r.ReadInt64(); }
        catch (EndOfStreamException) { return x ^ 75; }
        return -2;
    }

    public static int WriterLifetime(int x)
    {
        var writer = new StringWriter();
        TextWriter sync = TextWriter.Synchronized(writer);
        int score = writer.Encoding.CodePage + sync.Encoding.GetPreamble().Length;
        score += int.Parse("11", sync.FormatProvider);
        using (sync) { sync.Write(x); }
        if (writer.ToString().Length == 0) return -1;
        try { writer.Write("x"); }
        catch (ObjectDisposedException) { return score + writer.ToString().Length; }
        return -2;
    }

    public static int ByteOrder(int x)
    {
        var m = new MemoryStream();
        using (var w = new BinaryWriter(m, Encoding.BigEndianUnicode, true))
        {
            w.Write("\u4e2d\u03bc");
            w.Write('\u0410');
            w.Write(0x01020304);
            w.Seek(-1, SeekOrigin.Current);
            w.Write((byte)x);
        }
        var bytes = m.ToArray();
        if (bytes[0] != 4 || bytes[1] != 0x4e || bytes[2] != 0x2d || bytes[7] != 4) return -1;
        m.Position = 0;
        using var r = new BinaryReader(m, Encoding.BigEndianUnicode);
        return r.ReadString().Length + r.ReadChar() + r.ReadInt32();
    }

    public static int StringLength(int x)
    {
        var m = new MemoryStream();
        var w = new BinaryWriter(m);
        string value = new string('\u03c0', 64 + (x & 7));
        w.Write(value);
        var b = m.ToArray();
        m.Position = 0;
        var r = new BinaryReader(m);
        if (r.ReadString() != value || b[1] != 1 || b[0] < 128) return -1;
        m.SetLength(m.Length - 1);
        m.Position = 0;
        try { r.ReadString(); }
        catch (EndOfStreamException) { return b[0] * 11 + (int)m.Position; }
        return -2;
    }
}
