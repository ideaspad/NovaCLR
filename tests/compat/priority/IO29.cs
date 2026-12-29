using System;
using System.IO;

public static class IO29Cases
{
    public static int Expand(int x)
    {
        var m = new MemoryStream();
        Stream s = m;
        if (!s.CanRead || !s.CanWrite || !s.CanSeek || s.CanTimeout || m.Capacity != 0) return -1;
        s.Position = 3;
        s.WriteByte((byte)x);
        s.Flush();
        var a = m.GetBuffer();
        if (m.Capacity != 256 || s.Length != 4 || a[3] != (byte)x) return -2;
        a[0] = 52;
        s.Position = 0;
        int v = s.ReadByte();
        s.SetLength(1);
        s.SetLength(5);
        m.Capacity = 10;
        var b = m.ToArray();
        if (a == m.GetBuffer() || b.Length != 5 || b[3] != 0 || b[0] != 52) return -3;
        s.Position = 5;
        return v * 10 + s.ReadByte() + (int)s.Position;
    }

    public static int Window(int x)
    {
        var a = new byte[10];
        var m = new MemoryStream(a, 2, 5, true, true);
        long p = m.Seek(-2, SeekOrigin.End);
        m.WriteByte((byte)x);
        m.WriteByte(99);
        int bits = 0;
        try { m.WriteByte(77); } catch (NotSupportedException) { bits++; }
        m.Seek(-1, SeekOrigin.Current);
        if (m.ReadByte() == 99 && m.GetBuffer() == a) bits += 2;
        if (m.Seek(0, SeekOrigin.Begin) == 0 && m.Position == 0) bits += 4;
        try { m.Seek(-1, SeekOrigin.Current); } catch (IOException) { bits += 8; }
        return a[5] + 256 * bits + (int)p * 4096 + (int)m.Length;
    }

    public static int Range(int x)
    {
        var a = new byte[7];
        a[2] = (byte)x;
        a[3] = 42;
        var m = new MemoryStream(3);
        m.Write(a, 2, 3);
        m.Position = 0;
        var b = new byte[5];
        int n = m.Read(b, 1, 5 - 1);
        m.Position = 0;
        try { m.ReadExactly(b, 0, 4); }
        catch (EndOfStreamException) { n += 8; }
        m.Position = 0;
        m.ReadExactly(b, 2, 2);
        return n * 256 + b[0] * 32 + b[2] + b[3];
    }

    public static int Fixed(int x)
    {
        var a = new byte[7];
        a[1] = (byte)x;
        var m = new MemoryStream(a);
        var r = new MemoryStream(a, false);
        var w = new MemoryStream(a, 1, 4, true);
        var v = new MemoryStream(a, 1, 3);
        int bits = 0;
        if (!r.CanWrite && m.CanWrite) bits++;
        try { r.SetLength(3); } catch (NotSupportedException) { bits += 2; }
        try { r.WriteByte(9); } catch (NotSupportedException) { bits += 4; }
        try { w.GetBuffer(); } catch (UnauthorizedAccessException) { bits += 8; }
        w.WriteByte((byte)(x ^ 71));
        return bits * 256 + v.ReadByte();
    }

    public static int Closed(int x)
    {
        var m = new MemoryStream(5);
        m.WriteByte((byte)x);
        int bits = 0;
        try { m.ReadTimeout = 5; } catch (InvalidOperationException) { bits++; }
        try { m.WriteTimeout = 9; } catch (InvalidOperationException) { bits += 2; }
        try { return m.ReadTimeout; } catch (InvalidOperationException) { bits += 4; }
        try { return m.WriteTimeout; } catch (InvalidOperationException) { bits += 8; }
        m.Close();
        m.Dispose();
        m.Flush();
        if (!m.CanRead && !m.CanSeek && !m.CanWrite) bits += 16;
        try { return (int)m.Length; } catch (ObjectDisposedException) { bits += 32; }
        return bits * 256 + m.ToArray()[0] + m.GetBuffer().Length;
    }

    public static int Errors(int x)
    {
        int bits = 0;
        var m = new MemoryStream();
        try { m.Position = -1; } catch (ArgumentOutOfRangeException e) { if (e.ParamName == "value") bits++; }
        try { m.SetLength(-1); } catch (ArgumentOutOfRangeException e) { if (e.ParamName == "value") bits += 2; }
        try { m.Read(null, 0, 1); } catch (ArgumentNullException e) { if (e.ParamName == "buffer") bits += 4; }
        try { m.Write(new byte[1], -1, 1); } catch (ArgumentOutOfRangeException e) { if (e.ParamName == "offset") bits += 8; }
        try { m.Write(new byte[1], 0, 2); } catch (ArgumentException) { bits += 16; }
        try { m.Capacity = -1; } catch (ArgumentOutOfRangeException e) { if (e.ParamName == "value") bits += 32; }
        return unchecked(bits + x);
    }

    public static int Copies(int x)
    {
        var a = new byte[6];
        a[1] = (byte)x;
        a[2] = 42;
        var m = new MemoryStream(a, 1, 2);
        var dest = new MemoryStream();
        m.Position = 1;
        m.WriteTo(dest);
        if (m.Position != 1 || dest.Length != 2) return -1;
        m.CopyTo(dest);
        if (m.Position != 2 || dest.Position != 3) return -2;
        var bytes = dest.ToArray();
        if (bytes[2] != 42 || bytes[1] != 42) return -3;
        return bytes[0];
    }

    public static int Overlap(int x)
    {
        var buffer = new byte[6];
        buffer[0] = (byte)x;
        buffer[1] = 123;
        var stream = new MemoryStream(buffer);
        stream.Position = 1;
        stream.Write(buffer, 0, 4);
        if (buffer[2] != 123 || buffer[1] != (byte)x) return -1;
        stream.SetLength(0);
        stream.Write(buffer, 1, 2);
        return buffer[0] + buffer[1] * 256;
    }
}
