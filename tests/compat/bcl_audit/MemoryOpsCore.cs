using System;

public static class MemoryOpsCore
{
    public static int IntCoreOps(int x)
    {
        var src = new int[] { x, x + 1, x + 2, x + 3, x + 4, x + 5 };
        var mem = new Memory<int>(src, 1, 4);
        if (mem.Length != 4 || mem.IsEmpty) return -1;
        mem.Span[2] = x ^ 0x55;
        if (src[3] != (x ^ 0x55)) return -2;
        ReadOnlyMemory<int> rom = mem;
        if (rom.Length != 4 || rom.Span[2] != (x ^ 0x55)) return -3;

        // Disjoint CopyTo + TryCopyTo
        var dst = new int[6];
        var dstMem = new Memory<int>(dst, 1, 4);
        if (mem.TryCopyTo(dstMem.Slice(0, 3))) return -16;
        if (!mem.TryCopyTo(dstMem)) return -17;
        mem.CopyTo(dstMem);
        if (dst[1] != x + 1 || dst[3] != (x ^ 0x55) || dst[4] != x + 4) return -4;
        if (rom.TryCopyTo(dstMem.Slice(0, 3))) return -5;
        int caught = 0;
        try { rom.CopyTo(dstMem.Slice(0, 3)); }
        catch (ArgumentException e) { if (e.ParamName == "destination") caught += 1; }
        if (caught != 1) return -6;
        if (!rom.Slice(1, 2).TryCopyTo(dstMem.Slice(2, 2))) return -7;
        if (dst[3] != x + 2 || dst[4] != (x ^ 0x55)) return -8;

        // Forward and backward overlapping CopyTo on same backing array
        var ov = new int[] { 10, 20, 30, 40, 50, 60 };
        var ovAll = new Memory<int>(ov);
        ovAll.Slice(2, 4).CopyTo(ovAll.Slice(0, 4)); // forward overlap: [30, 40, 50, 60, 50, 60]
        if (ov[0] != 30 || ov[1] != 40 || ov[2] != 50 || ov[3] != 60) return -9;
        ovAll.Slice(0, 4).CopyTo(ovAll.Slice(2, 4)); // backward overlap: [30, 40, 30, 40, 50, 60]
        if (ov[2] != 30 || ov[3] != 40 || ov[4] != 50 || ov[5] != 60) return -10;

        // Empty CopyTo and MemoryExtensions.AsMemory / CopyTo
        Memory<int>.Empty.CopyTo(Memory<int>.Empty);
        if (!ReadOnlyMemory<int>.Empty.TryCopyTo(dstMem)) return -11;
        var m0 = src.AsMemory();
        var m1 = src.AsMemory(2);
        var m2 = src.AsMemory(^2);
        var m3 = src.AsMemory(1, 3);
        var m4 = src.AsMemory(1..^2);
        if (m0.Length != 6 || m1.Length != 4 || m2.Length != 2 || m3.Length != 3 || m4.Length != 3) return -12;
        if (!m3.Equals(m4)) return -13;
        var extDst = new int[6];
        src.CopyTo(new Memory<int>(extDst));
        if (extDst[0] != x || extDst[5] != x + 5) return -14;
        var snap = m3.ToArray();
        snap[0] = -999;
        if (src[1] != x + 1) return -15;
        return (dst[1] ^ dst[4] ^ ov[5] ^ extDst[5]) ^ 101;
    }

    public static int ByteCoreOps(int x)
    {
        var src = new byte[] { (byte)x, (byte)(x + 1), (byte)(x + 2), (byte)(x + 3), (byte)(x + 4), (byte)(x + 5) };
        var mem = src.AsMemory(1, 4);
        mem.Span[1] = (byte)(x ^ 0x3C);
        if (src[2] != (byte)(x ^ 0x3C)) return -1;
        ReadOnlyMemory<byte> rom = mem;
        var dst = new byte[5];
        if (rom.TryCopyTo(dst.AsMemory(0, 3))) return -2;
        int caught = 0;
        try { mem.CopyTo(dst.AsMemory(0, 2)); }
        catch (ArgumentException e) { if (e.ParamName == "destination") caught = 1; }
        if (caught != 1) return -3;
        rom.CopyTo(dst.AsMemory(1, 4));
        if (dst[1] != (byte)(x + 1) || dst[2] != (byte)(x ^ 0x3C) || dst[4] != (byte)(x + 4)) return -4;

        // Overlap forward & backward
        var ov = new byte[] { 1, 2, 3, 4, 5, 6 };
        ov.AsMemory(2, 4).CopyTo(ov.AsMemory(0, 4));
        if (ov[0] != 3 || ov[3] != 6) return -5;
        ov.AsMemory(0, 4).CopyTo(ov.AsMemory(2, 4));
        if (ov[2] != 3 || ov[5] != 6) return -6;

        // AsMemory Index/Range + CopyTo<byte> + Empty ToArray identity
        var r1 = src.AsMemory(^3);
        var r2 = src.AsMemory(3..6);
        if (!r1.Equals(r2) || r1.GetHashCode() != ((ReadOnlyMemory<byte>)r2).GetHashCode()) return -7;
        var outArr = new byte[6];
        src.CopyTo(outArr.AsMemory());
        if (outArr[2] != (byte)(x ^ 0x3C)) return -8;
        if (Memory<byte>.Empty.ToArray() != Array.Empty<byte>()) return -9;
        return (dst[2] + (ov[4] << 8) + (outArr[5] << 16)) ^ x;
    }

    public static int CharArrayOps(int x)
    {
        var data = new char[] { 'A', '\0', '\uD83D', '\uDE00', (char)(x & 0x7fff), 'Z' };
        var mem = data.AsMemory(1, 4);
        mem.Span[0] = 'M';
        if (data[1] != 'M') return -1;
        ReadOnlyMemory<char> rom = mem;
        var dst = new char[6];
        if (rom.TryCopyTo(dst.AsMemory(0, 3))) return -2;
        int caught = 0;
        try { rom.CopyTo(dst.AsMemory(0, 2)); }
        catch (ArgumentException e) { if (e.ParamName == "destination") caught = 1; }
        if (caught != 1) return -3;
        rom.CopyTo(dst.AsMemory(1, 4));
        if (dst[1] != 'M' || dst[2] != '\uD83D' || dst[3] != '\uDE00' || dst[4] != (char)(x & 0x7fff)) return -4;

        // Overlap forward & backward on char[]
        var ov = new char[] { 'a', 'b', 'c', 'd', 'e', 'f' };
        ov.AsMemory(2, 4).CopyTo(ov.AsMemory(0, 4));
        if (ov[0] != 'c' || ov[3] != 'f') return -5;
        ov.AsMemory(0, 4).CopyTo(ov.AsMemory(2, 4));
        if (ov[2] != 'c' || ov[5] != 'f') return -6;

        // AsMemory overloads & CopyTo<char>
        var a1 = data.AsMemory(2);
        var a2 = data.AsMemory(^4);
        var a3 = data.AsMemory(2..^0);
        if (!a1.Equals(a2) || !a2.Equals(a3)) return -7;
        var full = new char[6];
        data.CopyTo(full.AsMemory());
        if (full[2] != '\uD83D' || full[3] != '\uDE00') return -8;
        return (dst[2] ^ dst[3] ^ ov[5] ^ full[4]) ^ x;
    }

    public static int StringAsMemoryOps(int x)
    {
        string text = "ab\0\uD83D\uDE00cd";
        var all = text.AsMemory();
        var tail = text.AsMemory(2);
        var fromEnd = text.AsMemory(^5);
        var mid = text.AsMemory(2, 3);
        var rng = text.AsMemory(2..^2);
        if (all.Length != 7 || tail.Length != 5 || !tail.Equals(fromEnd) || !mid.Equals(rng)) return -1;
        if (mid.Span[0] != '\0' || mid.Span[1] != '\uD83D' || mid.Span[2] != '\uDE00') return -2;

        var sl = all.Slice(1).Slice(1, 3);
        if (!sl.Equals(mid) || sl.GetHashCode() != mid.GetHashCode()) return -3;

        var buf = new char[5];
        if (mid.TryCopyTo(buf.AsMemory(0, 2))) return -4;
        int caught = 0;
        try { mid.CopyTo(buf.AsMemory(0, 2)); }
        catch (ArgumentException e) { if (e.ParamName == "destination") caught += 1; }
        mid.CopyTo(buf.AsMemory(1, 3));
        if (buf[1] != '\0' || buf[2] != '\uD83D' || buf[3] != '\uDE00') return -5;
        var snap = rng.ToArray();
        if (snap.Length != 3 || snap[1] != '\uD83D' || snap[2] != '\uDE00') return -6;

        // Null string AsMemory edges
        string missing = null;
        if (!missing.AsMemory().IsEmpty || !missing.AsMemory(0).IsEmpty ||
            !missing.AsMemory(0, 0).IsEmpty || !missing.AsMemory(Index.Start).IsEmpty ||
            !missing.AsMemory(0..0).IsEmpty) return -7;
        try { _ = missing.AsMemory(1); }
        catch (ArgumentOutOfRangeException e) { if (e.ParamName == "start") caught += 2; }
        try { _ = missing.AsMemory(^1); }
        catch (ArgumentNullException e) { if (e.ParamName == "text") caught += 4; }
        try { _ = missing.AsMemory(0..^1); }
        catch (ArgumentNullException e) { if (e.ParamName == "text") caught += 8; }
        if (caught != 15) return -8;
        return (buf[2] ^ buf[3] ^ caught) ^ x;
    }

    public static int ObjectMemoryOps(int x)
    {
        var arr = new object[] { "s0", "s1", "s2", "s3", "s4", "s5" };
        var mem = new Memory<object>(arr, 1, 4);
        if (mem.Length != 4 || mem.IsEmpty || !Memory<object>.Empty.IsEmpty || !ReadOnlyMemory<object>.Empty.IsEmpty)
            return -1;

        // Mutation via Memory<object>.Span reflected in source object[] & ReadOnlyMemory<object>
        var sp = mem.Span;
        if (sp.Length != 4 || sp.IsEmpty) return -2;
        sp[1] = "mutated";
        if ((string)arr[2] != "mutated") return -3;
        ReadOnlyMemory<object> rom = mem;
        if (rom.Length != 4 || (string)rom.Span[1] != "mutated") return -4;

        // Span<object>.Slice + implicit ReadOnlySpan<object> + bounds check
        var subSp = sp.Slice(1, 2);
        ReadOnlySpan<object> roSp = subSp;
        if (roSp.Length != 2 || (string)roSp[0] != "mutated" || (string)roSp[1] != "s3") return -5;
        int caught = 0;
        try { _ = sp[4]; }
        catch (IndexOutOfRangeException) { caught += 1; }

        // Disjoint CopyTo / TryCopyTo
        var dst = new object[5];
        var dstMem = new Memory<object>(dst, 1, 4);
        if (mem.TryCopyTo(dstMem.Slice(0, 3))) return -16;
        if (!mem.TryCopyTo(dstMem)) return -17;
        if (rom.TryCopyTo(dstMem.Slice(0, 3))) return -6;
        try { mem.CopyTo(dstMem.Slice(0, 2)); }
        catch (ArgumentException e) { if (e.ParamName == "destination") caught += 2; }
        mem.CopyTo(dstMem);
        if ((string)dst[1] != "s1" || (string)dst[2] != "mutated" || (string)dst[4] != "s4") return -7;

        // Overlapping forward and backward CopyTo on object[]
        var ov = new object[] { "o0", "o1", "o2", "o3", "o4", "o5" };
        var ovMem = ov.AsMemory();
        ovMem.Slice(2, 4).CopyTo(ovMem.Slice(0, 4)); // [o2, o3, o4, o5, o4, o5]
        if ((string)ov[0] != "o2" || (string)ov[3] != "o5") return -8;
        ovMem.Slice(0, 4).CopyTo(ovMem.Slice(2, 4)); // [o2, o3, o2, o3, o4, o5]
        if ((string)ov[2] != "o2" || (string)ov[5] != "o5") return -9;

        // ToArray snapshot & empty identity
        var snap = rom.Slice(1, 2).ToArray();
        if (snap.Length != 2 || (string)snap[0] != "mutated" || (string)snap[1] != "s3") return -10;
        snap[0] = "changed";
        if ((string)arr[2] != "mutated") return -11;
        if (Memory<object>.Empty.ToArray() != Array.Empty<object>() ||
            ReadOnlyMemory<object>.Empty.ToArray() != Array.Empty<object>()) return -12;

        // MemoryExtensions.AsMemory<object> (all 5 overloads) + CopyTo<object>
        var a0 = arr.AsMemory();
        var a1 = arr.AsMemory(2);
        var a2 = arr.AsMemory(^4);
        var a3 = arr.AsMemory(2, 3);
        var a4 = arr.AsMemory(2..^1);
        if (a0.Length != 6 || !a1.Equals(a2) || !a3.Equals(a4)) return -13;
        var extDst = new object[6];
        arr.CopyTo(extDst.AsMemory());
        if ((string)extDst[2] != "mutated" || (string)extDst[5] != "s5") return -14;
        if (caught != 3) return -15;
        return (((string)dst[2]).Length + ((string)ov[5]).Length * 16 + caught * 256) ^ x;
    }

    public static int CovariantArrayOps(int x)
    {
        object[] cov = new string[] { "alpha", "beta", "gamma", "delta" };
        int mismatches = 0;
        try { _ = new Memory<object>(cov); }
        catch (ArrayTypeMismatchException) { mismatches += 1; }
        try { _ = new Memory<object>(cov, 1, 2); }
        catch (ArrayTypeMismatchException) { mismatches += 2; }
        try { Memory<object> m = cov; _ = m.Length; }
        catch (ArrayTypeMismatchException) { mismatches += 4; }
        try { _ = cov.AsMemory(); }
        catch (ArrayTypeMismatchException) { mismatches += 8; }
        try { _ = cov.AsMemory(1, 2); }
        catch (ArrayTypeMismatchException) { mismatches += 16; }
        try { _ = new Span<object>(cov); }
        catch (ArrayTypeMismatchException) { mismatches += 32; }
        if (mismatches != 63) return -1;

        // ReadOnlyMemory<object> allows covariant string[]
        var rom1 = new ReadOnlyMemory<object>(cov);
        var rom2 = new ReadOnlyMemory<object>(cov, 1, 2);
        ReadOnlyMemory<object> rom3 = cov;
        if (rom1.Length != 4 || rom2.Length != 2 || !rom1.Equals(rom3)) return -2;
        if (!rom1.Slice(1, 2).Equals(rom2)) return -3;
        if ((string)rom2.Span[0] != "beta" || (string)rom2.Span[1] != "gamma") return -4;

        // CopyTo / TryCopyTo / ToArray from covariant ReadOnlyMemory<object>
        var dst = new object[3];
        if (rom2.TryCopyTo(dst.AsMemory(0, 1))) return -5;
        rom2.CopyTo(dst.AsMemory(1, 2));
        if ((string)dst[1] != "beta" || (string)dst[2] != "gamma") return -6;
        var snap = rom2.ToArray();
        if (snap.Length != 2 || (string)snap[0] != "beta" || (string)snap[1] != "gamma") return -7;
        snap[0] = new object(); // snap is a genuine object[], not string[]!
        if (snap[0] == null) return -8;

        // Distinct backing identity: string[] vs object[] at (0, 0) must NOT compare equal
        var otherObj = new object[0];
        var roStrEmpty = new ReadOnlyMemory<object>(cov, 0, 0);
        var roObjEmpty = new ReadOnlyMemory<object>(otherObj, 0, 0);
        if (roStrEmpty.Equals(roObjEmpty)) return -9;
        if (rom2.GetHashCode() != rom1.Slice(1, 2).GetHashCode()) return -10;
        return (mismatches + ((string)dst[1]).Length * 100 + ((string)dst[2]).Length * 1000) ^ x;
    }

    public static int EqualsAndHashOps(int x)
    {
        // Default / Empty hash is always 0
        if (Memory<int>.Empty.GetHashCode() != 0 || ReadOnlyMemory<int>.Empty.GetHashCode() != 0 ||
            Memory<byte>.Empty.GetHashCode() != 0 || ReadOnlyMemory<byte>.Empty.GetHashCode() != 0 ||
            Memory<char>.Empty.GetHashCode() != 0 || ReadOnlyMemory<char>.Empty.GetHashCode() != 0 ||
            Memory<object>.Empty.GetHashCode() != 0 || ReadOnlyMemory<object>.Empty.GetHashCode() != 0)
            return -1;

        var ints = new int[] { x, x + 1, x + 2, x + 3 };
        var im1 = new Memory<int>(ints, 1, 2);
        var im2 = ints.AsMemory().Slice(1, 2);
        ReadOnlyMemory<int> ir1 = im1;
        ReadOnlyMemory<int> ir2 = new ReadOnlyMemory<int>(ints, 1, 2);

        object boxIm = im2;
        object boxIr = ir2;
        object boxByte = new Memory<byte>(new byte[4], 1, 2);
        object boxStr = "not-a-memory";

        if (!im1.Equals(im2) || !ir1.Equals(ir2)) return -2;
        if (!im1.Equals(boxIm) || !im1.Equals(boxIr)) return -3;
        if (!ir1.Equals(boxIm) || !ir1.Equals(boxIr)) return -4;
        if (im1.Equals(boxByte) || ir1.Equals(boxByte)) return -5;
        if (im1.Equals(boxStr) || ir1.Equals(boxStr) || im1.Equals((object)null) || ir1.Equals((object)null))
            return -6;
        if (im1.Equals(ints.AsMemory(0, 2)) || im1.Equals(ints.AsMemory(1, 3))) return -7;

        // Hash stability across element mutation and mutability conversion
        int h1 = im1.GetHashCode();
        int h2 = ir1.GetHashCode();
        ints[1] = x ^ 0x12345;
        int h3 = im2.GetHashCode();
        int h4 = ir2.GetHashCode();
        if (h1 != h2 || h2 != h3 || h3 != h4) return -8;

        // Boxed Equals on object[] and string-backed ReadOnlyMemory<char>
        var objs = new object[] { "u", "v", "w" };
        var om = new Memory<object>(objs, 1, 2);
        ReadOnlyMemory<object> orom = om;
        object boxOm = om;
        object boxOrom = orom;
        if (!om.Equals(boxOrom) || !orom.Equals(boxOm) || om.GetHashCode() != orom.GetHashCode()) return -9;

        var s = new string(new char[] { 'k', 'l', 'm', 'n' });
        var sm1 = s.AsMemory(1, 2);
        var sm2 = s.AsMemory().Slice(1, 2);
        object boxSm = sm2;
        if (!sm1.Equals(boxSm) || sm1.GetHashCode() != sm2.GetHashCode()) return -10;

        // Unbox check
        var unboxed = (Memory<int>)boxIm;
        if (!unboxed.Equals(im1)) return -11;
        return x ^ 0x5A3;
    }

    public static int BoundsExceptionsOps(int x)
    {
        int mask = 0;
        var objs = new object[] { "a", "b", "c" };
        try { _ = new Memory<object>(objs, -1, 1); }
        catch (ArgumentOutOfRangeException e) { if (e.ParamName == null) mask |= 1; }
        try { _ = new Memory<object>(objs, 2, 2); }
        catch (ArgumentOutOfRangeException e) { if (e.ParamName == null) mask |= 2; }
        try { _ = new Memory<object>(null, 1, 0); }
        catch (ArgumentOutOfRangeException e) { if (e.ParamName == null) mask |= 4; }
        try { _ = new ReadOnlyMemory<object>(objs, int.MaxValue, 1); }
        catch (ArgumentOutOfRangeException e) { if (e.ParamName == null) mask |= 8; }
        try { _ = new Memory<object>(objs).Slice(4); }
        catch (ArgumentOutOfRangeException e) { if (e.ParamName == "start") mask |= 16; }
        try { _ = new Memory<object>(objs).Slice(1, 3); }
        catch (ArgumentOutOfRangeException e) { if (e.ParamName == null) mask |= 32; }
        try { _ = new ReadOnlyMemory<object>(objs).Slice(1, 3); }
        catch (ArgumentOutOfRangeException e) { if (e.ParamName == "start") mask |= 64; }
        try { _ = objs.AsMemory(4); }
        catch (ArgumentOutOfRangeException e) { if (e.ParamName == null) mask |= 128; }
        try { _ = objs.AsMemory(1..5); }
        catch (ArgumentOutOfRangeException e) { if (e.ParamName == "length") mask |= 256; }
        try { _ = ((int[])null).AsMemory(^1); }
        catch (ArgumentNullException e) { if (e.ParamName == "array") mask |= 512; }
        try { _ = "abc".AsMemory(1, 5); }
        catch (ArgumentOutOfRangeException e) { if (e.ParamName == "start") mask |= 1024; }
        try { _ = "abc".AsMemory(2..1); }
        catch (ArgumentOutOfRangeException e) { if (e.ParamName == "length") mask |= 2048; }
        return mask ^ x;
    }

    public static int GcRootingOps(int x)
    {
        Memory<int> mInt;
        ReadOnlyMemory<char> mStr;
        Memory<object> mObj;
        ReadOnlyMemory<object> mCov;
        object[] boxHolder = new object[2];
        {
            var a = new int[] { x, x ^ 7, x ^ 13, x ^ 19 };
            mInt = a.AsMemory(1, 2);
            boxHolder[0] = mInt;

            var s = new string(new char[] { 'p', 'q', 'r', 's', 't' });
            mStr = s.AsMemory(1, 3);

            var o = new object[] { new object(), "live-one", "live-two", new object() };
            mObj = new Memory<object>(o, 1, 2);
            boxHolder[1] = (ReadOnlyMemory<object>)mObj;

            object[] cov = new string[] { "cov0", "cov1", "cov2" };
            mCov = new ReadOnlyMemory<object>(cov, 1, 2);
        }

        // Churn garbage and collect repeatedly while only the Memory views & boxes root backing storage
        for (int i = 0; i < 8; i++)
        {
            _ = new int[32];
            _ = new object[16];
            GC.Collect();
        }

        if (mInt.Span[0] != (x ^ 7) || mInt.Span[1] != (x ^ 13)) return -1;
        if (mStr.Span[0] != 'q' || mStr.Span[2] != 's') return -2;
        if ((string)mObj.Span[0] != "live-one" || (string)mObj.Span[1] != "live-two") return -3;
        if ((string)mCov.Span[0] != "cov1" || (string)mCov.Span[1] != "cov2") return -4;
        if (!mInt.Equals(boxHolder[0]) || !mObj.Equals(boxHolder[1])) return -5;
        return (mInt.Span[0] ^ mStr.Span[1] ^ ((string)mObj.Span[0]).Length ^ ((string)mCov.Span[1]).Length) ^ 77;
    }

    private static int RunGeneric<T>(T[] src, T[] dst)
    {
        var m = src.AsMemory(1, 2);
        ReadOnlyMemory<T> r = m;
        var target = dst.AsMemory(0, 2);
        if (r.TryCopyTo(dst.AsMemory(0, 1))) return -1;
        r.CopyTo(target);
        var snap = m.ToArray();
        if (snap.Length != 2) return -2;
        if (!m.Equals(src.AsMemory().Slice(1, 2))) return -3;
        if (m.GetHashCode() != r.GetHashCode()) return -4;
        return m.Length + r.Slice(1).Length + snap.Length;
    }

    public static int GenericClosedOps(int x)
    {
        var iSrc = new int[] { x, x + 1, x + 2, x + 3 };
        var iDst = new int[3];
        int a = RunGeneric(iSrc, iDst);

        var bSrc = new byte[] { 1, 2, 3, 4 };
        var bDst = new byte[3];
        int b = RunGeneric(bSrc, bDst);

        var cSrc = new char[] { 'a', 'b', 'c', 'd' };
        var cDst = new char[3];
        int c = RunGeneric(cSrc, cDst);

        var oSrc = new object[] { "k0", "k1", "k2", "k3" };
        var oDst = new object[3];
        int d = RunGeneric(oSrc, oDst);

        if (iDst[0] != x + 1 || bDst[1] != 3 || cDst[0] != 'b' || (string)oDst[1] != "k2") return -9;
        return (a + b * 10 + c * 100 + d * 1000) ^ x;
    }
}

public static class Program
{
    public static void Main()
    {
        if (IntPtr.Size != 8 || Environment.Version.ToString() != "10.0.14")
            throw new Exception("unexpected runtime");
        int[] inputs = [0, 1, -1, int.MinValue, int.MaxValue];
        foreach (var m in typeof(MemoryOpsCore).GetMethods(
            System.Reflection.BindingFlags.Public | System.Reflection.BindingFlags.Static))
        {
            var f = m.CreateDelegate<Converter<int, int>>();
            Console.WriteLine($"MemoryOpsCore\t{m.Name}\t" + string.Join("\t", Array.ConvertAll(inputs, f)));
        }
    }
}
