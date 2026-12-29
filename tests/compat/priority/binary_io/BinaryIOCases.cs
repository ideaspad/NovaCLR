using System;
using System.Buffers.Binary;
using System.IO;
using System.Reflection;
using System.Text;

public static class BinaryIOCases
{
    public static int PrimitivesRoundTrip(int x)
    {
        using var ms = new MemoryStream();
        var w = new BinaryWriter(ms);
        if (w.BaseStream != ms) return -1;
        w.Write((x & 1) != 0);
        w.Write((byte)(x & 0xFF));
        w.Write((sbyte)x);
        w.Write((short)x);
        w.Write((ushort)x);
        w.Write(x);
        w.Write((uint)x);
        long lval = ((long)x << 17) ^ 0x0123456789ABCDEFL;
        ulong ulval = ((ulong)(uint)x << 23) ^ 0xFEDCBA9876543210UL;
        w.Write(lval);
        w.Write(ulval);
        float fval = (x == 0) ? -0.0f : (x == -1 ? float.NaN : x * 0.125f);
        double dval = (x == 0) ? -0.0 : (x == -1 ? double.NaN : x * 0.0625);
        Half hval = (Half)((x & 15) * 0.5f - 3.5f);
        w.Write(fval);
        w.Write(dval);
        w.Write(hval);
        w.Flush();
        long endPos = w.Seek(0, SeekOrigin.End);
        long curPos = w.Seek(-2, SeekOrigin.Current);
        long begPos = w.Seek(0, SeekOrigin.Begin);
        if (begPos != 0 || curPos != endPos - 2) return -2;

        // Verify exact little-endian wire encoding of int32 x at offset 7 (1+1+1+2+2).
        byte[] raw = ms.ToArray();
        if (raw[7] != (byte)(x & 0xFF) || raw[10] != (byte)((x >> 24) & 0xFF)) return -3;

        var r = new BinaryReader(ms);
        if (r.BaseStream != ms) return -4;
        int acc = r.ReadBoolean() ? 1 : 0;
        acc = (acc * 31) ^ r.ReadByte();
        acc = (acc * 31) ^ r.ReadSByte();
        acc = (acc * 31) ^ r.ReadInt16();
        acc = (acc * 31) ^ r.ReadUInt16();
        acc = (acc * 31) ^ r.ReadInt32();
        acc = (acc * 31) ^ (int)r.ReadUInt32();
        long rl = r.ReadInt64();
        ulong rul = r.ReadUInt64();
        int fbits = BitConverter.SingleToInt32Bits(r.ReadSingle());
        long dbits = BitConverter.DoubleToInt64Bits(r.ReadDouble());
        short hbits = BitConverter.HalfToInt16Bits(r.ReadHalf());
        if (rl != lval || rul != ulval) return -5;
        if (fbits != BitConverter.SingleToInt32Bits(fval)) return -6;
        if (dbits != BitConverter.DoubleToInt64Bits(dval)) return -7;
        if (hbits != BitConverter.HalfToInt16Bits(hval)) return -8;
        acc ^= (int)(rl ^ (long)rul) ^ fbits ^ (int)(dbits ^ (dbits >> 32)) ^ hbits;
        r.Close();
        w.Close();
        return acc;
    }

    public static int VarIntsAndBuffers(int x)
    {
        using var ms = new MemoryStream();
        using (var w = new BinaryWriter(ms, Encoding.UTF8))
        {
            int[] v32 = { 0, 127, 128, 16383, 16384, -1, int.MinValue, int.MaxValue, x };
            for (int i = 0; i < v32.Length; i++) w.Write7BitEncodedInt(v32[i]);
            long[] v64 = { 0L, 127L, 128L, -1L, long.MinValue, long.MaxValue, ((long)x << 29) ^ 0x55AA55AA55L };
            for (int i = 0; i < v64.Length; i++) w.Write7BitEncodedInt64(v64[i]);

            byte[] full = { 1, 2, 3, (byte)(x & 0xFF), 5 };
            w.Write(full);
            byte[] big = new byte[20];
            for (int i = 0; i < big.Length; i++) big[i] = (byte)((i * 7 + x) & 0xFF);
            w.Write(big, 3, 12); // >8B path (Buffer.BlockCopy)
            w.Write(big, 0, 4);  // <=8B fast loop
            ReadOnlySpan<byte> arrSpan = new ReadOnlySpan<byte>(big, 5, 6);
            w.Write(arrSpan);
            Span<byte> stk = stackalloc byte[5];
            for (int i = 0; i < 5; i++) stk[i] = (byte)((x + i * 13) & 0xFF);
            w.Write((ReadOnlySpan<byte>)stk);

            ms.Position = 0;
            using var r = new BinaryReader(ms, Encoding.UTF8);
            int acc = 0;
            for (int i = 0; i < v32.Length; i++)
            {
                int got = r.Read7BitEncodedInt();
                if (got != v32[i]) return -10 - i;
                acc = (acc * 17) ^ got;
            }
            for (int i = 0; i < v64.Length; i++)
            {
                long got = r.Read7BitEncodedInt64();
                if (got != v64[i]) return -30 - i;
                acc ^= (int)(got ^ (got >> 32));
            }
            byte[] empty = r.ReadBytes(0);
            if (empty.Length != 0) return -50;
            byte[] b5 = r.ReadBytes(5);
            if (b5.Length != 5 || b5[3] != (byte)(x & 0xFF)) return -51;

            byte[] dst = new byte[16];
            int n12 = r.Read(dst, 2, 12); // >8B BlockCopy
            if (n12 != 12 || dst[2] != big[3] || dst[13] != big[14]) return -52;
            int n4 = r.Read(dst, 0, 4); // <=8B loop
            if (n4 != 4 || dst[0] != big[0] || dst[3] != big[3]) return -53;

            Span<byte> rsp = stackalloc byte[6];
            r.ReadExactly(rsp);
            for (int i = 0; i < 6; i++) if (rsp[i] != big[5 + i]) return -54;

            Span<byte> rsp2 = stackalloc byte[5];
            int n5 = r.Read(rsp2);
            if (n5 != 5 || rsp2[4] != (byte)((x + 52) & 0xFF)) return -55;

            // Partial ReadBytes near EOF triggers RuntimeHelpers.GetSubArray<byte>
            ms.Position = ms.Length - 3;
            byte[] tail = r.ReadBytes(10);
            if (tail.Length != 3) return -56;
            acc ^= tail[0] + (tail[1] << 8) + (tail[2] << 16);
            return acc;
        }
    }

    public static int StringsAndEncodings(int x)
    {
        int acc = 0;
        // 1. UTF-8: empty, short (<=42), embedded NUL, and multi-chunk (>128B) with 3B/4B UTF-8 straddling byte 128!
        string sShort = "hi\0" + (x & 31);
        string sMulti = new string('A', 126) + "\u20AC" + "\U0001F600" + new string('z', 40) + (x & 15);
        using (var ms = new MemoryStream())
        {
            using (var w = new BinaryWriter(ms, Encoding.UTF8, true))
            {
                w.Write(string.Empty);
                w.Write(sShort);
                w.Write(sMulti);
            }
            ms.Position = 0;
            using (var r = new BinaryReader(ms, Encoding.UTF8, true))
            {
                string r0 = r.ReadString();
                string r1 = r.ReadString();
                string r2 = r.ReadString();
                if (r0.Length != 0 || r1 != sShort || r2 != sMulti) return -1;
                acc ^= r1.Length * 7 + r2.Length * 13 + r2[126];
            }
        }

        // 2. ASCII, Unicode (UTF-16LE), BigEndianUnicode (UTF-16BE) including >128B multi-chunk!
        string sWide = new string('B', 70) + "\u03A9\u4E2D" + (x & 7);
        int c0 = CheckEncoding(Encoding.ASCII, new string('k', 140));
        if (c0 < 0) return -10;
        int c1 = CheckEncoding(Encoding.Unicode, sWide);
        if (c1 < 0) return -11;
        int c2 = CheckEncoding(Encoding.BigEndianUnicode, sWide);
        if (c2 < 0) return -12;
        acc = (acc * 31) ^ c0;
        acc = (acc * 31) ^ c1;
        acc = (acc * 31) ^ c2;
        return acc;
    }

    private static int CheckEncoding(Encoding enc, string payload)
    {
        using var ms = new MemoryStream();
        using (var w = new BinaryWriter(ms, enc, true)) w.Write(payload);
        ms.Position = 0;
        using var r = new BinaryReader(ms, enc, false);
        string got = r.ReadString();
        if (got != payload) return -1;
        return got.Length ^ got[got.Length - 1];
    }

    public static int LifecycleAndNullStream(int x)
    {
        int score = 0;
        // leaveOpen = true keeps MemoryStream open across Dispose / using
        var ms1 = new MemoryStream();
        using (var w1 = new BinaryWriter(ms1, Encoding.UTF8, true)) w1.Write(x);
        if (ms1.CanRead && ms1.CanWrite) score |= 1;
        ms1.Position = 0;
        using (var r1 = new BinaryReader(ms1, Encoding.UTF8, true))
        {
            if (r1.ReadInt32() == x) score |= 2;
        }
        if (ms1.CanRead) score |= 4;
        ms1.Dispose();

        // leaveOpen = false closes MemoryStream
        var ms2 = new MemoryStream();
        using (var w2 = new BinaryWriter(ms2, Encoding.UTF8, false)) w2.Write(x ^ 99);
        if (!ms2.CanRead && !ms2.CanWrite) score |= 8;

        var ms3 = new MemoryStream(new byte[] { 1, 2, 3, 4 });
        using (var r3 = new BinaryReader(ms3, Encoding.UTF8, false))
        {
            if (r3.ReadByte() == 1) score |= 16;
        }
        if (!ms3.CanRead) score |= 32;

        // Stream.Null and BinaryWriter.Null interop
        BinaryWriter nw = BinaryWriter.Null;
        nw.Write(x);
        nw.Write("discarded");
        nw.Flush();
        if (nw.Seek(5, SeekOrigin.Begin) == 0 && nw.BaseStream == Stream.Null) score |= 64;
        using (var wNull = new BinaryWriter(Stream.Null))
        {
            wNull.Write((long)x);
            wNull.Write(new byte[] { 1, 2, 3 });
        }
        using (var rNull = new BinaryReader(Stream.Null))
        {
            if (rNull.ReadBytes(8).Length == 0) score |= 128;
            Span<byte> buf = stackalloc byte[4];
            if (rNull.Read(buf) == 0) score |= 256;
        }
        return (x & 0xFFFF) ^ score;
    }

    public static int ErrorSemanticsAndRecovery(int x)
    {
        int mask = 0;
        try { _ = new BinaryReader(null!); }
        catch (ArgumentNullException e) { if (e.ParamName == "input") mask |= 1 << 0; }

        try { _ = new BinaryReader(new MemoryStream(), null!); }
        catch (ArgumentNullException e) { if (e.ParamName == "encoding") mask |= 1 << 1; }

        try { _ = new BinaryWriter(null!); }
        catch (ArgumentNullException e) { if (e.ParamName == "output") mask |= 1 << 2; }

        try { _ = new BinaryWriter(new MemoryStream(), null!); }
        catch (ArgumentNullException e) { if (e.ParamName == "encoding") mask |= 1 << 3; }

        try { _ = new BinaryWriter(new MemoryStream(new byte[2], false)); }
        catch (ArgumentException e) { if (e.Message.Contains("not writable")) mask |= 1 << 4; }

        var closed = new MemoryStream();
        closed.Close();
        try { _ = new BinaryReader(closed); }
        catch (ArgumentException e) { if (e.Message.Contains("not readable")) mask |= 1 << 5; }

        try { new BinaryReader(new MemoryStream()).ReadInt32(); }
        catch (EndOfStreamException e) { if (e.Message.Contains("end of the stream")) mask |= 1 << 6; }

        try
        {
            Span<byte> s = stackalloc byte[4];
            new BinaryReader(new MemoryStream(new byte[2])).ReadExactly(s);
        }
        catch (EndOfStreamException e) { if (e.Message.Contains("end of the stream")) mask |= 1 << 7; }

        try { new BinaryReader(new MemoryStream(new byte[] { 0xFF, 0xFF, 0xFF, 0xFF, 0xFF })).Read7BitEncodedInt(); }
        catch (FormatException e) { if (e.Message.Contains("7-bit")) mask |= 1 << 8; }

        try
        {
            byte[] bad64 = { 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0x02 };
            new BinaryReader(new MemoryStream(bad64)).Read7BitEncodedInt64();
        }
        catch (FormatException e) { if (e.Message.Contains("7-bit")) mask |= 1 << 9; }

        try
        {
            // -1 encoded as 7-bit uint (0xFFFFFFFF -> 5 bytes: FF FF FF FF 0F) triggers negative string length IOException
            byte[] negLen = { 0xFF, 0xFF, 0xFF, 0xFF, 0x0F };
            new BinaryReader(new MemoryStream(negLen)).ReadString();
        }
        catch (IOException e) { if (e.Message.Contains("-1")) mask |= 1 << 10; }

        try { new BinaryReader(new MemoryStream()).ReadBytes(-1); }
        catch (ArgumentOutOfRangeException e) { if (e.ParamName == "count" && e.Message.Contains("-1")) mask |= 1 << 11; }

        try { new BinaryWriter(new MemoryStream()).Write((byte[])null!); }
        catch (ArgumentNullException e) { if (e.ParamName == "buffer") mask |= 1 << 12; }

        try { new BinaryWriter(new MemoryStream()).Write((string)null!); }
        catch (ArgumentNullException e) { if (e.ParamName == "value") mask |= 1 << 13; }

        try { new BinaryReader(new MemoryStream()).Read((byte[])null!, 0, 0); }
        catch (ArgumentNullException e) { if (e.ParamName == "buffer") mask |= 1 << 14; }

        try { new BinaryReader(new MemoryStream()).Read(new byte[4], 2, 5); }
        catch (ArgumentException) { mask |= 1 << 15; }

        try { new BinaryWriter(new MemoryStream()).Seek(-10, SeekOrigin.Begin); }
        catch (IOException e) { if (e.Message.Contains("beginning")) mask |= 1 << 16; }

        try
        {
            var r = new BinaryReader(new MemoryStream(new byte[4]));
            r.Dispose();
            r.ReadByte();
        }
        catch (ObjectDisposedException e) { if (e.Message.Contains("closed")) mask |= 1 << 17; }

        try
        {
            var fixedMs = new MemoryStream(new byte[2], true);
            new BinaryWriter(fixedMs).Write(0x11223344);
        }
        catch (NotSupportedException e) { if (e.Message.Contains("not expandable")) mask |= 1 << 18; }

        // Post-catch recovery on a clean stream
        using var ok = new MemoryStream();
        using (var w = new BinaryWriter(ok, Encoding.UTF8, true)) w.Write(x ^ 0x5A5A);
        ok.Position = 0;
        using var rd = new BinaryReader(ok);
        if (rd.ReadInt32() == (x ^ 0x5A5A)) mask |= 1 << 19;
        return (x & 7) ^ mask;
    }

    public static int GcRootsAndOverlap(int x)
    {
        byte[] backing = new byte[64];
        for (int i = 0; i < 32; i++) backing[i] = (byte)((i * 3 + x) & 0xFF);
        using var ms = new MemoryStream(backing, 0, 64, true, true);
        using var w = new BinaryWriter(ms, Encoding.UTF8, true);
        using var r = new BinaryReader(ms, Encoding.UTF8, true);

        // Overlapping self-copy from backing[0..20) into backing[4..24) through BinaryWriter.Write(byte[], int, int)
        ms.Position = 4;
        w.Write(backing, 0, 20);
        GC.Collect();
        ms.Position = 32;
        string tag = "gc-root-" + (x & 63);
        w.Write(tag);
        GC.Collect();

        ms.Position = 4;
        byte[] check = r.ReadBytes(20);
        GC.Collect();
        for (int i = 0; i < 20; i++)
        {
            byte expected = (byte)((i * 3 + x) & 0xFF);
            if (check[i] != expected) return -1 - i;
        }
        ms.Position = 32;
        string readTag = r.ReadString();
        if (readTag != tag) return -99;
        return check[0] + check[19] * 17 + readTag.Length * 131;
    }

    // Keep a multi-chunk round trip independent of the wide Encoding facade.
    public static int NarrowStringRoundTrip(int x)
    {
        string utf8 = new string('a', 126) + "\u20AC\U0001F600" + (x & 15);
        int first = CheckEncoding(Encoding.UTF8, utf8);
        int second = CheckEncoding(Encoding.ASCII, new string('k', 140) + (x & 7));
        if (first < 0 || second < 0) return -1;
        return first * 31 + second;
    }

    public static int Control(int x) => (x * 3) ^ 0x1234;

    public static int Main()
    {
        int[] inputs = { 0, 1, -1, int.MinValue, int.MaxValue };
        string[] names = {
            nameof(PrimitivesRoundTrip),
            nameof(VarIntsAndBuffers),
            nameof(StringsAndEncodings),
            nameof(LifecycleAndNullStream),
            nameof(ErrorSemanticsAndRecovery),
            nameof(GcRootsAndOverlap),
            nameof(NarrowStringRoundTrip),
            nameof(Control),
        };
        foreach (string name in names)
        {
            var m = typeof(BinaryIOCases).GetMethod(name, BindingFlags.Public | BindingFlags.Static)!;
            Console.Write("BinaryIOCases\t" + name);
            foreach (int x in inputs) Console.Write("\t" + (int)m.Invoke(null, new object[] { x })!);
            Console.WriteLine();
        }
        return 0;
    }
}
