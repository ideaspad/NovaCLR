#nullable enable
using System;
using System.IO;
using System.Text;

public static class StreamTextCases
{
    public static int BasicReadWriteAndProperties(int x)
    {
        var ms = new MemoryStream();
        using (var sw = new StreamWriter(ms))
        {
            if (sw.BaseStream != ms || sw.AutoFlush || sw.Encoding.CodePage != 65001 || sw.Encoding.GetPreamble().Length != 0)
                return -1;
            sw.NewLine = "\n";
            if (sw.NewLine != "\n") return -2;
            sw.Write('H');
            sw.Write(new char[] { 'i', ' ' });
            sw.Write(new char[] { '_', 'A', 'B', '_' }, 1, 2);
            sw.Write(" αβ".AsSpan());
            sw.WriteLine("!");
            sw.WriteLine();
            sw.WriteLine('Z');
            sw.WriteLine(new char[] { 'p', 'q' });
            sw.WriteLine(new char[] { 'x', 'r', 's', 'y' }, 1, 2);
            sw.WriteLine("span".AsSpan());
            sw.Write(true);
            sw.Write(',');
            sw.Write(x);
            sw.Write(',');
            sw.Write((uint)(x & 0xff));
            sw.Write(',');
            sw.Write((long)x * 3L);
            sw.Write(',');
            sw.Write((ulong)(x & 0x7fff));
            sw.WriteLine();
            sw.WriteLine(false);
            sw.WriteLine(x & 15);
            sw.WriteLine((uint)(x & 31));
            sw.WriteLine((long)(x & 63) + 10000000000L);
            sw.WriteLine((ulong)(x & 127) + 20000000000UL);
            if (ms.Length != 0) return -3; // buffered until Flush/Dispose
            sw.Flush();
            if (ms.Length == 0) return -4;
        }
        if (ms.CanRead) return -5; // leaveOpen defaults to false

        var src = new MemoryStream(ms.ToArray());
        using var sr = new StreamReader(src);
        if (sr.BaseStream != src || sr.CurrentEncoding.CodePage != 65001) return -6;
        if (sr.Peek() != 'H') return -7;
        if (sr.Read() != 'H') return -8;
        if (sr.ReadLine() != "i AB αβ!") return -9;
        if (sr.ReadLine() != "") return -10;
        var buf = new char[12];
        int r1 = sr.Read(buf, 0, 2);
        int r2 = sr.ReadBlock(buf, 2, 3);
        int r3 = sr.Read(buf.AsSpan(5, 2));
        int r4 = sr.ReadBlock(buf.AsSpan(7, 3));
        string rest = sr.ReadToEnd();
        if (!sr.EndOfStream) return -11;

        src.Position = 0;
        sr.DiscardBufferedData();
        if (sr.Peek() != 'H') return -12;
        int h = r1 + r2 * 7 + r3 * 13 + r4 * 29 + rest.Length * 53;
        for (int i = 0; i < 10; ++i) h = unchecked(h * 31 + buf[i]);
        sr.Close();
        return h ^ x;
    }

    public static int BomDetectionAndSwitching(int x)
    {
        int acc = 0;
        // 1. UTF-8 with BOM -> detect=true strips BOM
        {
            var ms = new MemoryStream();
            using (var sw = new StreamWriter(ms, Encoding.UTF8, 128, true))
            {
                sw.Write("U8:" + (x & 7));
            }
            var raw = ms.ToArray();
            if (raw.Length < 3 || raw[0] != 0xEF || raw[1] != 0xBB || raw[2] != 0xBF) return -1;
            ms.Position = 0;
            using var sr = new StreamReader(ms, Encoding.ASCII, true, 128, true);
            string text = sr.ReadToEnd();
            if (sr.CurrentEncoding.CodePage != 65001 || text != "U8:" + (x & 7)) return -2;
            acc = unchecked(acc * 31 + sr.CurrentEncoding.CodePage + text.Length);
        }
        // 2. UTF-16LE BOM -> StreamReader(ms, Encoding.UTF8, true) switches to codepage 1200
        {
            var ms = new MemoryStream();
            using (var sw = new StreamWriter(ms, Encoding.Unicode, 128, true))
            {
                sw.Write("LEΩ");
            }
            var raw = ms.ToArray();
            if (raw.Length < 2 || raw[0] != 0xFF || raw[1] != 0xFE) return -3;
            ms.Position = 0;
            using var sr = new StreamReader(ms, Encoding.UTF8, true);
            string text = sr.ReadToEnd();
            if (sr.CurrentEncoding.CodePage != 1200 || text != "LEΩ") return -4;
            acc = unchecked(acc * 31 + sr.CurrentEncoding.CodePage + text[2]);
        }
        // 3. UTF-16BE BOM -> StreamReader(ms, Encoding.UTF8, true, 128) switches to codepage 1201
        {
            var ms = new MemoryStream();
            using (var sw = new StreamWriter(ms, Encoding.BigEndianUnicode, 128, true))
            {
                sw.Write("BE日");
            }
            var raw = ms.ToArray();
            if (raw.Length < 2 || raw[0] != 0xFE || raw[1] != 0xFF) return -5;
            ms.Position = 0;
            using var sr = new StreamReader(ms, Encoding.UTF8, true, 128);
            string text = sr.ReadToEnd();
            if (sr.CurrentEncoding.CodePage != 1201 || text != "BE日") return -6;
            acc = unchecked(acc * 31 + sr.CurrentEncoding.CodePage + text[2]);
        }
        // 4. detectEncodingFromByteOrderMarks=false keeps UTF-8 and reads raw UTF-16LE bytes without switching
        {
            var ms = new MemoryStream();
            using (var sw = new StreamWriter(ms, Encoding.Unicode))
            {
                sw.Write("ab");
            }
            using var sr = new StreamReader(new MemoryStream(ms.ToArray()), false);
            int c0 = sr.Read();
            int c1 = sr.Read();
            if (sr.CurrentEncoding.CodePage != 65001) return -7;
            acc = unchecked(acc * 31 + c0 * 17 + c1);
        }
        // 5. StreamReader(Stream, Encoding) overload with Latin1
        {
            var ms = new MemoryStream();
            using (var sw = new StreamWriter(ms, Encoding.Latin1))
            {
                sw.Write("café");
            }
            using var sr = new StreamReader(new MemoryStream(ms.ToArray()), Encoding.Latin1);
            string s = sr.ReadToEnd();
            if (s != "café" || sr.CurrentEncoding.CodePage != 28591) return -8;
            acc = unchecked(acc * 31 + s[3]);
        }
        return acc ^ x;
    }

    public static int MultiChunkRefillAndLineEndings(int x)
    {
        var ms = new MemoryStream();
        using (var sw = new StreamWriter(ms, new UTF8Encoding(false, true), 128, true))
        {
            // Line 1: 127 'a' + 4-byte UTF-8 "𐍈" split at byte 128 boundary + CRLF
            for (int i = 0; i < 127; ++i) sw.Write('a');
            sw.Write("𐍈\r\n");
            // Line 2: 126 'b' + 3-byte UTF-8 "中" split across buffer boundary + lone CR
            for (int i = 0; i < 126; ++i) sw.Write('b');
            sw.Write("中\r");
            // Line 3: 127 'c' + 2-byte UTF-8 "α" split across buffer boundary + LF
            for (int i = 0; i < 127; ++i) sw.Write('c');
            sw.Write("α\n");
            // Line 4: > 600 chars so StreamReader.ReadLine exercises ValueStringBuilder.Grow + ArrayPool<char>
            for (int i = 0; i < 620; ++i) sw.Write((char)('A' + ((i + (x & 7)) % 26)));
            sw.Write("\r\n");
            // Line 5: final line without trailing newline
            sw.Write("END");
        }
        ms.Position = 0;
        using var sr = new StreamReader(ms, Encoding.UTF8, true, 128, true);
        string? l1 = sr.ReadLine();
        string? l2 = sr.ReadLine();
        string? l3 = sr.ReadLine();
        string? l4 = sr.ReadLine();
        string? l5 = sr.ReadLine();
        string? l6 = sr.ReadLine();
        if (l1 == null || l1.Length != 129 || l1[127] != '\ud800' || l1[128] != '\udf48') return -1;
        if (l2 == null || l2.Length != 127 || l2[126] != '中') return -2;
        if (l3 == null || l3.Length != 128 || l3[127] != 'α') return -3;
        if (l4 == null || l4.Length != 620 || l4[0] != (char)('A' + (x & 7))) return -4;
        if (l5 != "END" || l6 != null || !sr.EndOfStream) return -5;
        return (l1.Length * 3 + l2.Length * 5 + l3.Length * 7 + l4.Length * 11 + l4[619]) ^ x;
    }

    public static int LeaveOpenAndNullStreams(int x)
    {
        // AutoFlush true vs false + leaveOpen true vs false
        var mOpen = new MemoryStream();
        var swOpen = new StreamWriter(mOpen, Encoding.UTF8, 128, true);
        swOpen.AutoFlush = true;
        if (!swOpen.AutoFlush || mOpen.Length != 3) return -1; // UTF-8 BOM flushed immediately
        swOpen.Write("ok");
        if (mOpen.Length != 5) return -2;
        swOpen.Close();
        if (!mOpen.CanRead) return -3; // leaveOpen=true keeps MemoryStream open

        var mClosed = new MemoryStream();
        using (var swClosed = new StreamWriter(mClosed, Encoding.UTF8, 128, false))
        {
            swClosed.Write("bye");
        }
        if (mClosed.CanRead) return -4; // leaveOpen=false closes MemoryStream

        mOpen.Position = 0;
        using (var srOpen = new StreamReader(mOpen, Encoding.UTF8, true, 128, true))
        {
            if (srOpen.ReadToEnd() != "ok") return -5;
        }
        if (!mOpen.CanRead) return -6;

        // Synchronized wrappers over StreamWriter / StreamReader
        var mSync = new MemoryStream();
        var swRaw = new StreamWriter(mSync, Encoding.Latin1, 128, true);
        TextWriter twSync = TextWriter.Synchronized(swRaw);
        twSync.NewLine = "\n";
        twSync.WriteLine(77 + (x & 7));
        twSync.Flush();
        mSync.Position = 0;
        using var srRaw = new StreamReader(mSync, Encoding.Latin1, false, 128, true);
        TextReader trSync = TextReader.Synchronized(srRaw);
        string? syncLine = trSync.ReadLine();
        if (syncLine != (77 + (x & 7)).ToString()) return -7;

        // StreamReader.Null & StreamWriter.Null
        var nr = StreamReader.Null;
        var nw = StreamWriter.Null;
        nw.Write('x');
        nw.Write("ignored");
        nw.WriteLine("ignored");
        nw.Flush();
        nw.Dispose();
        if (nw.BaseStream != Stream.Null || nr.BaseStream != Stream.Null) return -8;
        if (!nr.EndOfStream || nr.Peek() != -1 || nr.Read() != -1) return -9;
        if (nr.ReadLine() != null || nr.ReadToEnd() != "") return -10;
        var tmp = new char[4];
        if (nr.Read(tmp, 0, 4) != 0 || nr.Read(tmp.AsSpan()) != 0) return -11;
        if (nr.ReadBlock(tmp, 0, 4) != 0 || nr.ReadBlock(tmp.AsSpan()) != 0) return -12;
        nr.Dispose();
        return (nr.CurrentEncoding.CodePage ^ nw.Encoding.CodePage ^ (int)mOpen.Length) ^ x;
    }

    public static int ErrorSemanticsAndRecovery(int x)
    {
        int mask = 0;
        try { _ = new StreamReader((Stream)null!); }
        catch (ArgumentNullException e) { if (e.ParamName == "stream" && e.Message.Contains("Value cannot be null")) mask |= 1; }
        try { _ = new StreamWriter((Stream)null!); }
        catch (ArgumentNullException e) { if (e.ParamName == "stream" && e.Message.Contains("Value cannot be null")) mask |= 2; }
        try { _ = new StreamReader(new MemoryStream(), Encoding.UTF8, true, 0); }
        catch (ArgumentOutOfRangeException e) { if (e.ParamName == "bufferSize" && e.Message.Contains("non-negative and non-zero")) mask |= 4; }
        try { _ = new StreamWriter(new MemoryStream(), Encoding.UTF8, -4); }
        catch (ArgumentOutOfRangeException e) { if (e.ParamName == "bufferSize" && e.Message.Contains("non-negative and non-zero")) mask |= 8; }
        try { _ = new StreamWriter(new MemoryStream(new byte[4], false)); }
        catch (ArgumentException e) { if (e.Message.Contains("Stream was not writable")) mask |= 16; }
        var closedMs = new MemoryStream();
        closedMs.Close();
        try { _ = new StreamReader(closedMs); }
        catch (ArgumentException e) { if (e.Message.Contains("Stream was not readable")) mask |= 32; }

        var r = new StreamReader(new MemoryStream(new byte[] { 65, 66 }));
        try { _ = r.Read((char[])null!, 0, 1); }
        catch (ArgumentNullException e) { if (e.ParamName == "buffer") mask |= 64; }
        try { _ = r.Read(new char[2], -1, 1); }
        catch (ArgumentOutOfRangeException e) { if (e.ParamName == "index") mask |= 128; }
        try { _ = r.Read(new char[2], 1, 2); }
        catch (ArgumentException) { mask |= 256; }
        r.Dispose();
        try { _ = r.Peek(); }
        catch (ObjectDisposedException e) { if (e.Message.Contains("Cannot read from a closed TextReader")) mask |= 512; }

        var w = new StreamWriter(new MemoryStream());
        try { w.Write((char[])null!, 0, 1); }
        catch (ArgumentNullException e) { if (e.ParamName == "buffer") mask |= 1024; }
        try { w.Write(new char[2], 0, -1); }
        catch (ArgumentOutOfRangeException e) { if (e.ParamName == "count") mask |= 2048; }
        w.Dispose();
        try { w.Write("nope"); }
        catch (ObjectDisposedException e) { if (e.Message.Contains("Cannot write to a closed TextWriter")) mask |= 4096; }

        // Recovery after all exceptions in the same method
        var okMs = new MemoryStream();
        using (var okW = new StreamWriter(okMs, Encoding.UTF8, 128, true)) okW.Write("REC");
        okMs.Position = 0;
        using var okR = new StreamReader(okMs, Encoding.UTF8, true, 128, true);
        if (okR.ReadToEnd() != "REC") return -1;
        return mask ^ (x & 255);
    }

    public static int GcRootsAndSurvival(int x)
    {
        var ms = new MemoryStream();
        var sw = new StreamWriter(ms, Encoding.UTF8, 128, true);
        sw.NewLine = "|";
        sw.WriteLine("PART1");
        sw.Write("PART2");
        // Allocate garbage & collect while StreamWriter holds buffered chars + custom NewLine + Encoding
        for (int i = 0; i < 64; ++i)
        {
            _ = new byte[128];
            _ = new char[64];
        }
        GC.Collect(2, GCCollectionMode.Forced, true);
        sw.WriteLine("-TAIL");
        sw.Flush();
        sw.Dispose();

        ms.Position = 0;
        var sr = new StreamReader(ms, Encoding.UTF8, true, 128, true);
        int first = sr.Read(); // populates internal _byteBuffer & _charBuffer
        GC.Collect(2, GCCollectionMode.Forced, true);
        string rest = sr.ReadToEnd();
        int cp = sr.CurrentEncoding.CodePage;
        sr.Dispose();
        if (first != 'P' || rest != "ART1|PART2-TAIL|") return -1;
        return (cp + rest.Length * 19 + first) ^ x;
    }

    // This path needs neither a TextWriter virtual site nor a wide codec.
    public static int ReaderProperties(int x)
    {
        var ms = new MemoryStream(new byte[] { 65, 66, 67 });
        var sr = new StreamReader(ms, Encoding.UTF8, true, 128, true);
        if (sr.BaseStream != ms || sr.CurrentEncoding.CodePage != 65001 || sr.EndOfStream) return -1;
        sr.DiscardBufferedData();
        return (int)ms.Position ^ x;
    }

    public static int Control(int x)
    {
        return unchecked(x * 3 + 7);
    }
}
