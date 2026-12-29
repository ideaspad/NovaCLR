#nullable disable
using System;
using System.Runtime.CompilerServices;

public static class Entry
{
    private static Guid Make(int x) =>
        new Guid(x, unchecked((short)(0x4455 + x)), unchecked((short)(0x6677 ^ (x << 8))),
                 (byte)(0x88 + x), (byte)(0x99 ^ x), 0xAA, 0xBB, 0xCC, 0xDD, 0xEE, (byte)(0xFF ^ x));

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static object BoxGuid(Guid g) => g;

    public static int Constructors(int x)
    {
        var a = new Guid(x, unchecked((short)0x8455), unchecked((short)0xF677),
                         0x88, 0x99, 0xAA, 0xBB, 0xCC, 0xDD, 0xEE, 0xFF);
        var b = new Guid((uint)x, 0x8455, 0xF677,
                         0x88, 0x99, 0xAA, 0xBB, 0xCC, 0xDD, 0xEE, 0xFF);
        var tail = new byte[8] { 0x88, 0x99, 0xAA, 0xBB, 0xCC, 0xDD, 0xEE, 0xFF };
        var c = new Guid(x, unchecked((short)0x8455), unchecked((short)0xF677), tail);
        Guid d;
        d = new Guid((uint)x, 0x8001, 0xF123, 0x80, 0x91, 0xA2, 0xB3, 0xC4, 0xD5, 0xE6, 0xF7);
        if (a != b || !b.Equals(c) || c == d) return 1;
        return a.GetHashCode() ^ d.GetHashCode();
    }

    public static int ByteSpanCtors(int x)
    {
        var g = Make(x);
        byte[] le = g.ToByteArray();
        byte[] be = g.ToByteArray(true);
        byte[] le2 = g.ToByteArray(false);
        if (le.Length != 16 || be.Length != 16 || le2.Length != 16) return 1;
        if (new Guid(le) != g || new Guid(le2) != g) return 2;
        var padded = new byte[22];
        for (int i = 0; i < 16; i++) padded[i + 3] = be[i];
        ReadOnlySpan<byte> sliceBe = padded.AsSpan(3, 16);
        if (new Guid(sliceBe, true) != g) return 3;
        for (int i = 0; i < 16; i++) padded[i + 4] = le[i];
        ReadOnlySpan<byte> sliceLe = padded.AsSpan(4, 16);
        if (new Guid(sliceLe) != g || new Guid(sliceLe, false) != g) return 4;
        Span<byte> stackBuf = stackalloc byte[16];
        for (int i = 0; i < 16; i++) stackBuf[i] = be[i];
        var fromStack = new Guid((ReadOnlySpan<byte>)stackBuf, true);
        if (fromStack != g) return 5;
        // Verify exact little-endian vs big-endian byte layout for _a, _b, _c, _d.._k.
        if (le[0] != be[3] || le[1] != be[2] || le[2] != be[1] || le[3] != be[0]) return 6;
        if (le[4] != be[5] || le[5] != be[4] || le[6] != be[7] || le[7] != be[6]) return 7;
        for (int i = 8; i < 16; i++) if (le[i] != be[i]) return 8;
        // Fresh array check: mutating le must not affect a subsequent call.
        le[0] ^= 0xFF;
        if (g.ToByteArray()[0] == le[0]) return 9;
        return be[0] ^ (be[4] << 8) ^ (be[6] << 16) ^ (be[15] << 24);
    }

    public static int WriteBytes(int x)
    {
        var g = Make(x);
        var buf = new byte[24];
        for (int i = 0; i < buf.Length; i++) buf[i] = 0x5A;
        Span<byte> view = buf;
        int written = 99;
        if (g.TryWriteBytes(view.Slice(3, 15)) || buf[3] != 0x5A || buf[17] != 0x5A) return 1;
        if (g.TryWriteBytes(view.Slice(3, 0), true, out written) || written != 0 || buf[3] != 0x5A) return 2;
        written = 77;
        if (g.TryWriteBytes(view.Slice(3, 15), false, out written) || written != 0 || buf[3] != 0x5A) return 3;
        if (!g.TryWriteBytes(view.Slice(3, 16), true, out written) || written != 16) return 4;
        if (buf[2] != 0x5A || buf[19] != 0x5A) return 5;
        if (new Guid((ReadOnlySpan<byte>)view.Slice(3, 16), true) != g) return 6;
        if (!g.TryWriteBytes(view.Slice(4, 18), false, out written) || written != 16) return 7;
        if (buf[20] != 0x5A || buf[21] != 0x5A) return 8;
        if (new Guid((ReadOnlySpan<byte>)view.Slice(4, 16)) != g) return 9;
        Span<byte> stackDst = stackalloc byte[20];
        stackDst[0] = 0x33;
        stackDst[17] = 0x44;
        if (!g.TryWriteBytes(stackDst.Slice(1, 16)) || stackDst[0] != 0x33 || stackDst[17] != 0x44) return 10;
        if (new Guid((ReadOnlySpan<byte>)stackDst.Slice(1, 16)) != g) return 11;
        if (!g.TryWriteBytes(stackDst.Slice(1, 16), true, out written) || written != 16) return 12;
        if (new Guid((ReadOnlySpan<byte>)stackDst.Slice(1, 16), true) != g) return 13;
        return written ^ buf[4] ^ (buf[19] << 8) ^ (stackDst[1] << 16);
    }

    public static int ConstantsAndMeta(int x)
    {
        var all = Guid.AllBitsSet;
        Guid zero = default;
        if (zero != Guid.Empty || !Guid.Empty.Equals(zero)) return 1;
        if (Guid.Empty.Version != 0 || Guid.Empty.Variant != 0 || Guid.Empty.GetHashCode() != 0) return 2;
        if (all.Version != 15 || all.Variant != 15 || all.GetHashCode() != 0) return 3;
        if (!(Guid.Empty < all) || !(all > Guid.Empty) || Guid.Empty.CompareTo(all) >= 0) return 4;
        byte[] allBytes = all.ToByteArray();
        for (int i = 0; i < 16; i++) if (allBytes[i] != 0xFF) return 5;
        byte[] emptyBytes = Guid.Empty.ToByteArray(true);
        for (int i = 0; i < 16; i++) if (emptyBytes[i] != 0) return 6;
        // High-bit _c (negative short) and high-bit _d for Version/Variant nibbles 0..15.
        int acc = 0;
        for (int n = 0; n < 16; n++)
        {
            short cVal = unchecked((short)((n << 12) | 0x0ABC));
            byte dVal = (byte)((n << 4) | 0x05);
            var g = new Guid(x, unchecked((short)0x8000), cVal, dVal, 1, 2, 3, 4, 5, 6, 7);
            if (g.Version != n || g.Variant != n) return 10 + n;
            acc = unchecked(acc * 31 + g.Version * 17 + g.Variant);
        }
        return acc ^ all.GetHashCode();
    }

    public static int EqualityAndHash(int x)
    {
        var baseGuid = Make(x);
        var sameGuid = baseGuid;
        byte[] raw = baseGuid.ToByteArray();
        int mask = 0;
        if (baseGuid.Equals(sameGuid) && baseGuid == sameGuid && !(baseGuid != sameGuid)) mask |= 1;
        // Flip one bit in each of the four 32-bit words of EqualsCore.
        for (int w = 0; w < 4; w++)
        {
            var copy = new byte[16];
            for (int i = 0; i < 16; i++) copy[i] = raw[i];
            copy[w * 4 + (w & 1)] ^= 0x80;
            var diff = new Guid(copy);
            if (!baseGuid.Equals(diff) && baseGuid != diff && !(baseGuid == diff)) mask |= (1 << (w + 1));
        }
        // Constrained Object.GetHashCode and Object.Equals on value receiver.
        int h1 = baseGuid.GetHashCode();
        object boxedSame = BoxGuid(baseGuid);
        object boxedDiff = BoxGuid(Guid.AllBitsSet);
        object boxedInt = x;
        GC.Collect();
        if (baseGuid.Equals(boxedSame)) mask |= 32;
        if (!baseGuid.Equals(boxedDiff) || baseGuid == Guid.AllBitsSet) mask |= 64;
        if (!baseGuid.Equals(null) && !baseGuid.Equals(boxedInt) && !baseGuid.Equals("guid") &&
            !baseGuid.Equals((object)(long)x))
            mask |= 128;
        if (Guid.Empty.Equals(BoxGuid(default))) mask |= 256;
        return h1 ^ mask;
    }

    public static int CompareAllFields(int x)
    {
        // Exercise CompareTo(Guid) and all 4 relational operators on every single field _a.._k,
        // including unsigned boundary crossings for _a (0x7FFFFFFF < 0x80000000) and _b/_c (0x7FFF < 0x8000).
        var baseBytes = new byte[16]
        {
            0xFF, 0xFF, 0xFF, 0x7F, // _a = 0x7FFFFFFF (LE)
            0xFF, 0x7F,             // _b = 0x7FFF (LE)
            0xFF, 0x7F,             // _c = 0x7FFF (LE)
            0x7F, 0x7F, 0x7F, 0x7F, 0x7F, 0x7F, 0x7F, 0x7F
        };
        var low = new Guid(baseBytes);
        var low2 = low;
        int acc = 0;
        if (low.CompareTo(low2) != 0 || low < low2 || low > low2 || !(low <= low2) || !(low >= low2)) return 1;
        // Field byte indices in LE representation:
        // _a MSB=3 (0x7F->0x80), _b MSB=5 (0x7F->0x80), _c MSB=7 (0x7F->0x80), _d.._k=8..15 (0x7F->0x80)
        int[] highOffsets = { 3, 5, 7, 8, 9, 10, 11, 12, 13, 14, 15 };
        for (int f = 0; f < highOffsets.Length; f++)
        {
            var next = new byte[16];
            for (int i = 0; i < 16; i++) next[i] = baseBytes[i];
            next[highOffsets[f]] = 0x80;
            var high = new Guid(next);
            int cmpLo = low.CompareTo(high);
            int cmpHi = high.CompareTo(low);
            if (cmpLo >= 0 || cmpHi <= 0) return 10 + f;
            if (!(low < high) || !(low <= high) || (low > high) || (low >= high)) return 30 + f;
            if ((high < low) || (high <= low) || !(high > low) || !(high >= low)) return 50 + f;
            acc = unchecked(acc * 3 + (cmpLo & 3) + (cmpHi & 3));
        }
        var mx = Make(x);
        var m1 = Make(1);
        int rel = mx.CompareTo(m1);
        if (mx < m1) rel += 16;
        if (mx <= m1) rel += 32;
        if (mx > m1) rel += 64;
        if (mx >= m1) rel += 128;
        return acc ^ rel;
    }

    public static int CompareObject(int x)
    {
        var a = Make(x);
        var b = Make(x == 0 ? 1 : 0);
        object boxA = BoxGuid(a);
        object boxB = BoxGuid(b);
        GC.Collect();
        if (a.CompareTo(null) != 1) return 1;
        if (a.CompareTo(boxA) != 0) return 2;
        if (a.CompareTo(boxB) != a.CompareTo(b)) return 3;
        int code = 0;
        try
        {
            _ = a.CompareTo("not-a-guid");
            return 4;
        }
        catch (ArgumentException e)
        {
            if (e.ParamName != "value") return 5;
            if (string.IsNullOrEmpty(e.Message)) return 6;
            code ^= e.HResult ^ (e.Message.Length << 4);
        }
        try
        {
            _ = a.CompareTo((object)x);
            return 7;
        }
        catch (ArgumentException e)
        {
            if (e.ParamName != "value") return 8;
            code ^= e.ParamName.Length;
        }
        // Recovery after caught exceptions.
        if (a.CompareTo(boxA) != 0 || !a.Equals(boxA)) return 9;
        return code ^ a.CompareTo(b);
    }

    public static int ExceptionsAndRecovery(int x)
    {
        int acc = 0;
        try { _ = new Guid((byte[])null); return 1; }
        catch (ArgumentNullException e)
        {
            if (e.ParamName != "b") return 2;
            acc ^= e.HResult;
        }
        try { _ = new Guid(new byte[15]); return 3; }
        catch (ArgumentException e)
        {
            if (e.ParamName != "b" || !e.Message.Contains("16")) return 4;
            acc ^= e.Message.Length << 2;
        }
        try { _ = new Guid(new byte[17].AsSpan()); return 5; }
        catch (ArgumentException e)
        {
            if (e.ParamName != "b" || !e.Message.Contains("16")) return 6;
            acc ^= e.Message.Length << 4;
        }
        try { _ = new Guid(ReadOnlySpan<byte>.Empty, true); return 7; }
        catch (ArgumentException e)
        {
            if (e.ParamName != "b" || !e.Message.Contains("16")) return 8;
            acc ^= e.HResult >> 2;
        }
        try { _ = new Guid(x, 1, 2, (byte[])null); return 9; }
        catch (ArgumentNullException e)
        {
            if (e.ParamName != "d") return 10;
            acc ^= e.HResult >> 4;
        }
        try { _ = new Guid(x, 1, 2, new byte[7]); return 11; }
        catch (ArgumentException e)
        {
            if (e.ParamName != "d" || !e.Message.Contains("8")) return 12;
            acc ^= e.Message.Length << 6;
        }
        try { _ = new Guid(x, 1, 2, new byte[9]); return 13; }
        catch (ArgumentException e)
        {
            if (e.ParamName != "d" || !e.Message.Contains("8")) return 14;
            acc ^= e.Message.Length << 8;
        }
        // Post-exception recovery with valid Guid operations + GC.
        var ok = Make(x);
        object boxed = BoxGuid(ok);
        GC.Collect();
        byte[] bytes = ok.ToByteArray(true);
        var round = new Guid((ReadOnlySpan<byte>)bytes, true);
        if (round != ok || !ok.Equals(boxed)) return 15;
        return acc ^ ok.GetHashCode();
    }

    public static int InteropUnmigrated(int x)
    {
        var g = Make(x);
        string text = g.ToString("D");
        var parsed = Guid.Parse(text);
        var constructed = new Guid(text);
        if (parsed != g || constructed != g || !g.Equals(parsed)) return 1;
        return g.GetHashCode() ^ text.Length;
    }

    public static void Main()
    {
        if (Environment.Version.ToString() != "10.0.14" || IntPtr.Size != 8) throw new Exception();
        Console.Error.WriteLine(typeof(object).Assembly.Location);
        int[] inputs = [0, 1, -1, int.MinValue, int.MaxValue];
        Converter<int, int>[] methods = [Constructors, ByteSpanCtors, WriteBytes, ConstantsAndMeta,
            EqualityAndHash, CompareAllFields, CompareObject, ExceptionsAndRecovery, InteropUnmigrated];
        foreach (var run in methods)
            Console.WriteLine($"Entry\t{run.Method.Name}\t" + string.Join("\t", Array.ConvertAll(inputs, run)));
    }
}
