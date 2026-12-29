using System;
using System.IO;

public static class IO31Cases
{
    public static int SpanRoundtrip(int x)
    {
        Stream s = new MemoryStream();
        var a = new byte[6];
        a[1] = (byte)x;
        a[2] = 75;
        ReadOnlySpan<byte> part = a.AsSpan(1, 2);
        s.Write(part);
        s.Position = 0;
        var b = new byte[5];
        b[0] = 33;
        int n = s.Read(b.AsSpan(1, 3));
        if (n != 2 || b[0] != 33 || b[3] != 0 || s.Position != 2) return -1;
        s.Position = 0;
        s.ReadExactly(b.AsSpan(3, 2));
        return b[1] + b[2] * 1000 + b[3] + b[4];
    }

    public static int ReadMinimum(int x)
    {
        var a = new byte[6];
        a[1] = (byte)x;
        a[2] = 75;
        Stream s = new MemoryStream(a, 1, 3);
        var b = new byte[5];
        int n = s.ReadAtLeast(b.AsSpan(), 1, true);
        if (n != 3 || s.Position != 3) return -1;
        s.Position = 1;
        int k = s.ReadAtLeast(b.AsSpan(2, 3), 3, false);
        if (k != 2 || b[2] != 75) return -2;
        s.Position = 0;
        try { s.ReadAtLeast(b.AsSpan(), 4, true); }
        catch (EndOfStreamException) { return b[0] + 1000 * (int)s.Position; }
        return -3;
    }

    public static int Bounds(int x)
    {
        var a = new byte[4];
        Stream s = new MemoryStream(a);
        int bits = 0;
        try { s.ReadAtLeast(a.AsSpan(), -1, true); }
        catch (ArgumentOutOfRangeException e) { if (e.ParamName == "minimumBytes") bits++; }
        try { s.ReadAtLeast(a.AsSpan(), 5, true); }
        catch (ArgumentOutOfRangeException e) { if (e.ParamName == "minimumBytes") bits += 2; }
        s.Position = 3;
        try { s.ReadExactly(a.AsSpan()); }
        catch (EndOfStreamException) { bits += 4; }
        s.Close();
        s.ReadExactly(default(Span<byte>));
        if (s.ReadAtLeast(a.AsSpan(), 0, true) == 0) bits += 8;
        try { s.Read(default(Span<byte>)); }
        catch (ObjectDisposedException) { bits += 16; }
        return unchecked(x + bits);
    }

    public static int Copy(int x)
    {
        var source = new MemoryStream();
        source.WriteByte((byte)x);
        source.WriteByte(121);
        source.Position = 0;
        var target = new MemoryStream();
        int bits = 0;
        try { source.CopyTo(target, 0); }
        catch (ArgumentOutOfRangeException e) { if (e.ParamName == "bufferSize") bits++; }
        try { source.CopyTo(null, -1); }
        catch (ArgumentNullException e) { if (e.ParamName == "destination") bits += 2; }
        source.CopyTo(target, 1);
        var bytes = target.ToArray();
        return bits * 10000 + bytes[0] + bytes[1] + (int)source.Position;
    }

    public static int Synchronized(int x)
    {
        Stream inner = new MemoryStream();
        var first = Stream.Synchronized(inner);
        var second = Stream.Synchronized(inner);
        if (first == second || first == inner || Stream.Synchronized(first) != first) return -1;
        first.WriteByte((byte)x);
        second.Position = 0;
        int value = first.ReadByte();
        first.Close();
        if (second.CanWrite || inner.CanRead) return -2;
        try { Stream.Synchronized(null); }
        catch (ArgumentNullException e) { if (e.ParamName == "stream") return value; }
        return -3;
    }
}
