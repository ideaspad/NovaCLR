using System;
using System.IO;
using System.Text;

public static class Streams32Cases
{
    public static int Defaults(int x)
    {
        var m = new MemoryStream();
        using (var writer = new StreamWriter(m))
        {
            if (writer.BaseStream != m || writer.AutoFlush || writer.Encoding.GetPreamble().Length != 0) return -1;
            writer.NewLine = "\n";
            writer.WriteLine("Lα");
            writer.Write((char)('0' + (x & 7)));
            writer.Write("Ω");
            if (m.Length != 0) return -2;
        }
        if (m.CanRead) return -3;
        var source = new MemoryStream(m.ToArray());
        using var reader = new StreamReader(source);
        if (reader.BaseStream != source || reader.Peek() != 'L') return -4;
        if (reader.ReadLine() != "Lα") return -5;
        int value = reader.Read();
        if (reader.EndOfStream || reader.ReadToEnd() != "Ω" || !reader.EndOfStream) return -6;
        return x ^ value ^ reader.CurrentEncoding.CodePage;
    }

    public static int Detect(int x)
    {
        var m = new MemoryStream();
        var writer = new StreamWriter(m, Encoding.Unicode, 128, true);
        writer.AutoFlush = true;
        if (m.Position != 2) return -1;
        writer.Write("A\r\nB\rC\n");
        writer.Write((char)('x' + (x & 1)));
        writer.Close();
        m.Position = 0;
        var r = new StreamReader(m, Encoding.UTF8, true, 128, true);
        if (r.CurrentEncoding.CodePage != 65001 || r.ReadLine() != "A") return -2;
        if (r.CurrentEncoding.CodePage != 1200 || r.ReadLine() != "B" || r.ReadLine() != "C") return -3;
        int last = r.Read();
        if (r.ReadLine() != null) return -4;
        m.Position = 2;
        r.DiscardBufferedData();
        if (r.Peek() != 'A') return -5;
        r.Dispose();
        return m.CanRead ? x ^ last : -6;
    }

    public static int WriteArrays(int x)
    {
        var a = new char[5];
        a[0] = 'A';
        a[1] = (char)('0' + (x & 7));
        a[2] = '日';
        a[3] = 'X';
        a[4] = 'Y';
        var m = new MemoryStream();
        var w = new StreamWriter(m, Encoding.UTF8);
        w.Write(a);
        w.Write(a, 1, 2);
        ReadOnlySpan<char> tail = a.AsSpan(3);
        w.Write(tail);
        w.NewLine = "!";
        w.WriteLine(tail);
        w.Flush();
        var b = m.ToArray();
        if (b[0] != 239 || b[1] != 187 || b[2] != 191) return -1;
        using var r = new StreamReader(new MemoryStream(b), Encoding.UTF8, false);
        var c = new char[20];
        int n = r.Read(c, 0, 2);
        n += r.ReadBlock(c, 2, 3);
        n += r.Read(c.AsSpan(5, 2));
        n += r.ReadBlock(c.AsSpan(7, 10));
        int result = n;
        for (int i = 0; i < n; ++i) result = unchecked(31 * result + c[i]);
        return result ^ x;
    }

    public static int TextBase(int x)
    {
        var m = new MemoryStream();
        var writer = new StreamWriter(m, Encoding.Latin1, 128);
        TextWriter text = TextWriter.Synchronized(writer);
        text.NewLine = "\r\n";
        text.WriteLine(42);
        text.Write("ñ");
        text.Write(x & 127);
        text.Flush();
        if (text.Encoding.CodePage != 28591) return -1;
        m.Position = 0;
        using var raw = new StreamReader(m, Encoding.Latin1);
        TextReader r = TextReader.Synchronized(raw);
        if (r.ReadLine() != "42" || r.Read() != 'ñ') return -2;
        return x ^ r.ReadToEnd().Length;
    }

    public static int Refill(int x)
    {
        var m = new MemoryStream();
        var w = new StreamWriter(m, new UTF8Encoding(false, true), 128, true);
        for (int i = 0; i < 127; i++) w.Write('x');
        w.Write("𐍈\r\n");
        w.WriteLine("中");
        w.Flush();
        m.Position = 0;
        using var r = new StreamReader(m, Encoding.UTF8, true, 128);
        var line = r.ReadLine();
        if (line.Length != 129 || line[127] != '\ud800' || line[128] != '\udf48') return -1;
        if (r.ReadLine() != "中" || !r.EndOfStream) return -2;
        return x ^ line.Length;
    }

    public static int NullStreams(int x)
    {
        var w = StreamWriter.Null;
        var r = StreamReader.Null;
        w.Write("ignored");
        w.Flush();
        if (w.BaseStream != Stream.Null || r.BaseStream != Stream.Null || !r.EndOfStream) return -1;
        if (r.ReadLine() != null || r.Peek() != -1 || r.ReadToEnd() != "") return -2;
        return x ^ w.Encoding.CodePage ^ r.CurrentEncoding.CodePage;
    }

    public static int DisabledDetect(int x)
    {
        var m = new MemoryStream();
        var output = new StreamWriter(m, Encoding.Unicode);
        output.Write("ab");
        output.Close();
        var b = m.ToArray();
        using var reader = new StreamReader(new MemoryStream(b), false);
        int first = reader.Read();
        int second = reader.Read();
        return x + first * 256 + second;
    }

    public static int TextErrors(int x)
    {
        int flags = 0;
        try { new StreamReader((Stream)null); }
        catch (ArgumentNullException e) { if (e.ParamName == "stream") flags++; }
        try { new StreamWriter((Stream)null); }
        catch (ArgumentNullException e) { if (e.ParamName == "stream") flags += 2; }
        try { new StreamReader(new MemoryStream(), Encoding.ASCII, true, 0); }
        catch (ArgumentOutOfRangeException e) { if (e.ParamName == "bufferSize") flags += 4; }
        try { new StreamWriter(new MemoryStream(), Encoding.ASCII, 0); }
        catch (ArgumentOutOfRangeException e) { if (e.ParamName == "bufferSize") flags += 8; }
        try { new StreamWriter(new MemoryStream(new byte[0], false)); }
        catch (ArgumentException) { flags += 16; }
        var r = new StreamReader(new MemoryStream());
        r.Close();
        try { r.Peek(); } catch (ObjectDisposedException) { flags += 32; }
        var w = new StreamWriter(new MemoryStream());
        w.Close();
        try { w.Write('x'); } catch (ObjectDisposedException) { flags += 64; }
        return x ^ flags;
    }

    public static int BufferedRead(int x)
    {
        var data = new byte[14];
        for (int i = 0; i < data.Length; ++i) data[i] = (byte)(x + i);
        var m = new MemoryStream(data);
        var s = new BufferedStream(m, 4);
        if (s.BufferSize != 4 || m != s.UnderlyingStream || !s.CanRead || !s.CanWrite || !s.CanSeek) return -1;
        int h = s.ReadByte();
        h = h * 31 + (int)m.Position;
        s.Seek(1, SeekOrigin.Current);
        h = h * 31 + (int)m.Position;
        var b = new byte[6];
        int a = s.Read(b, 1, 3);
        h = h * 31 + (int)s.Position + (int)m.Position * 16;
        s.Flush();
        h = h * 31 + (int)m.Position;
        s.Position = 2;
        int n = s.Read(b.AsSpan(2));
        h = h * 31 + b[3] + b[5] + a + n;
        var rest = new MemoryStream();
        s.CopyTo(rest, 3);
        h = h * 31 + (int)rest.Length;
        s.Dispose();
        return m.CanRead || s.UnderlyingStream != null ? -2 : h;
    }

    public static int BufferedWrite(int x)
    {
        var m = new MemoryStream();
        var s = new BufferedStream(m, 4);
        s.WriteByte(10);
        s.WriteByte((byte)x);
        if (s.Position != 2 || m.Position != 0) return -1;
        var a = new byte[6];
        a[0] = 11;
        a[1] = 12;
        a[2] = 13;
        s.Write(a, 0, 3);
        int h = (int)m.Length;
        ReadOnlySpan<byte> span = a.AsSpan(1, 2);
        s.Write(span);
        s.Flush();
        s.Position = 0;
        h = h * 31 + s.ReadByte();
        s.WriteByte(42);
        h = h * 31 + (int)s.Length;
        s.SetLength(5);
        s.Close();
        var result = m.ToArray();
        for (int j = 0; j < result.Length; ++j) h = unchecked(h * 31 + result[j]);
        return h ^ x;
    }

    public static int BufferedCopy(int x)
    {
        var target = new MemoryStream();
        using var stream = new BufferedStream(target);
        var m = new MemoryStream();
        m.WriteByte((byte)x);
        m.WriteByte(47);
        m.Position = 0;
        m.CopyTo(stream);
        if (target.Position != 0 || stream.Position != 2) return -1;
        stream.Flush();
        stream.Seek(0, SeekOrigin.Begin);
        var pair = new byte[2];
        stream.ReadExactly(pair.AsSpan());
        return stream.BufferSize ^ pair[0] ^ (pair[1] * 257);
    }

    public static int BufferedErrors(int x)
    {
        int flags = 0;
        try { new BufferedStream(null); }
        catch (ArgumentNullException e) { if (e.ParamName == "stream") flags++; }
        try { new BufferedStream(new MemoryStream(), 0); }
        catch (ArgumentOutOfRangeException e) { if (e.ParamName == "bufferSize") flags += 2; }
        var closed = new MemoryStream();
        closed.Close();
        try { new BufferedStream(closed); } catch (ObjectDisposedException) { flags += 4; }
        var s = new BufferedStream(new MemoryStream(new byte[4], false), 8);
        try { s.WriteByte(12); } catch (NotSupportedException) { flags += 8; }
        s.Dispose();
        try { s.ReadByte(); } catch (ObjectDisposedException) { flags += 16; }
        return x ^ flags;
    }
}
