using System;
using System.Security.Cryptography;

namespace NovaClr.Tests.Compat.Cases;

public static class ShaHashCases
{
    private static int MixBytes(ReadOnlySpan<byte> data)
    {
        unchecked
        {
            uint h = 2166136261u;
            for (int i = 0; i < data.Length; i++)
            {
                h ^= data[i];
                h *= 16777619u;
            }
            return (int)h;
        }
    }

    private static bool BytesEqual(ReadOnlySpan<byte> a, ReadOnlySpan<byte> b)
    {
        if (a.Length != b.Length) return false;
        for (int i = 0; i < a.Length; i++)
        {
            if (a[i] != b[i]) return false;
        }
        return true;
    }

    private static byte[] MakePattern(int length, int seed)
    {
        byte[] data = new byte[length];
        unchecked
        {
            uint state = (uint)seed ^ 0x9E3779B9u;
            for (int i = 0; i < length; i++)
            {
                state = state * 1664525u + 1013904223u + (uint)i;
                data[i] = (byte)(state >> 24);
            }
        }
        return data;
    }

    private static byte[] AsciiBytes(string s)
    {
        byte[] data = new byte[s.Length];
        for (int i = 0; i < s.Length; i++)
        {
            data[i] = (byte)s[i];
        }
        return data;
    }

    private static bool TryHash256Forward(ReadOnlySpan<byte> src, Span<byte> dst, out int bytesWritten)
    {
        return SHA256.TryHashData(src, dst, out bytesWritten);
    }

    private static bool TryHash512Forward(ReadOnlySpan<byte> src, Span<byte> dst, out int bytesWritten)
    {
        return SHA512.TryHashData(src, dst, out bytesWritten);
    }

    public static int Sha256EmptyAndAbcArray(int x)
    {
        byte[] emptyDigest = SHA256.HashData(Array.Empty<byte>());
        byte[] expectedEmpty = new byte[]
        {
            0xe3, 0xb0, 0xc4, 0x42, 0x98, 0xfc, 0x1c, 0x14,
            0x9a, 0xfb, 0xf4, 0xc8, 0x99, 0x6f, 0xb9, 0x24,
            0x27, 0xae, 0x41, 0xe4, 0x64, 0x9b, 0x93, 0x4c,
            0xa4, 0x95, 0x99, 0x1b, 0x78, 0x52, 0xb8, 0x55
        };
        if (emptyDigest.Length != 32 || !BytesEqual(emptyDigest, expectedEmpty)) return -101;

        byte[] abc = new byte[] { (byte)'a', (byte)'b', (byte)'c' };
        byte[] abcDigest = SHA256.HashData(abc);
        byte[] expectedAbc = new byte[]
        {
            0xba, 0x78, 0x16, 0xbf, 0x8f, 0x01, 0xcf, 0xea,
            0x41, 0x41, 0x40, 0xde, 0x5d, 0xae, 0x22, 0x23,
            0xb0, 0x03, 0x61, 0xa3, 0x96, 0x17, 0x7a, 0x9c,
            0xb4, 0x10, 0xff, 0x61, 0xf2, 0x00, 0x15, 0xad
        };
        if (abcDigest.Length != 32 || !BytesEqual(abcDigest, expectedAbc)) return -102;

        byte[] xBytes = new byte[] { (byte)x, (byte)(x >> 8), (byte)(x >> 16), (byte)(x >> 24) };
        byte[] xDigest = SHA256.HashData(xBytes);
        GC.Collect();
        if (xDigest.Length != 32) return -103;
        return unchecked(MixBytes(emptyDigest) ^ MixBytes(abcDigest) ^ MixBytes(xDigest));
    }

    public static int Sha512EmptyAndAbcArray(int x)
    {
        byte[] emptyDigest = SHA512.HashData(Array.Empty<byte>());
        byte[] expectedEmpty = new byte[]
        {
            0xcf, 0x83, 0xe1, 0x35, 0x7e, 0xef, 0xb8, 0xbd,
            0xf1, 0x54, 0x28, 0x50, 0xd6, 0x6d, 0x80, 0x07,
            0xd6, 0x20, 0xe4, 0x05, 0x0b, 0x57, 0x15, 0xdc,
            0x83, 0xf4, 0xa9, 0x21, 0xd3, 0x6c, 0xe9, 0xce,
            0x47, 0xd0, 0xd1, 0x3c, 0x5d, 0x85, 0xf2, 0xb0,
            0xff, 0x83, 0x18, 0xd2, 0x87, 0x7e, 0xec, 0x2f,
            0x63, 0xb9, 0x31, 0xbd, 0x47, 0x41, 0x7a, 0x81,
            0xa5, 0x38, 0x32, 0x7a, 0xf9, 0x27, 0xda, 0x3e
        };
        if (emptyDigest.Length != 64 || !BytesEqual(emptyDigest, expectedEmpty)) return -201;

        byte[] abc = new byte[] { (byte)'a', (byte)'b', (byte)'c' };
        byte[] abcDigest = SHA512.HashData(abc);
        byte[] expectedAbc = new byte[]
        {
            0xdd, 0xaf, 0x35, 0xa1, 0x93, 0x61, 0x7a, 0xba,
            0xcc, 0x41, 0x73, 0x49, 0xae, 0x20, 0x41, 0x31,
            0x12, 0xe6, 0xfa, 0x4e, 0x89, 0xa9, 0x7e, 0xa2,
            0x0a, 0x9e, 0xee, 0xe6, 0x4b, 0x55, 0xd3, 0x9a,
            0x21, 0x92, 0x99, 0x2a, 0x27, 0x4f, 0xc1, 0xa8,
            0x36, 0xba, 0x3c, 0x23, 0xa3, 0xfe, 0xeb, 0xbd,
            0x45, 0x4d, 0x44, 0x23, 0x64, 0x3c, 0xe8, 0x0e,
            0x2a, 0x9a, 0xc9, 0x4f, 0xa5, 0x4c, 0xa4, 0x9f
        };
        if (abcDigest.Length != 64 || !BytesEqual(abcDigest, expectedAbc)) return -202;

        byte[] xBytes = new byte[] { (byte)x, (byte)(x >> 8), (byte)(x >> 16), (byte)(x >> 24) };
        byte[] xDigest = SHA512.HashData(xBytes);
        GC.Collect();
        if (xDigest.Length != 64) return -203;
        return unchecked(MixBytes(emptyDigest) ^ MixBytes(abcDigest) ^ MixBytes(xDigest));
    }

    public static int Sha256BlockBoundariesAndMultiKb(int x)
    {
        int[] lengths = new int[] { 0, 1, 55, 56, 64, 111, 112, 128, 4096, 8192 };
        int acc = 0;
        byte[] dstBuf = new byte[40];
        for (int i = 0; i < lengths.Length; i++)
        {
            int len = lengths[i];
            byte[] padded = MakePattern(len + 13, x + i * 31);
            byte[] exact = new byte[len];
            for (int j = 0; j < len; j++) exact[j] = padded[7 + j];

            byte[] fromArr = SHA256.HashData(exact);
            ReadOnlySpan<byte> slice = new ReadOnlySpan<byte>(padded, 7, len);
            byte[] fromSpan = SHA256.HashData(slice);
            if (!BytesEqual(fromArr, fromSpan)) return -(300 + i);

            for (int k = 0; k < dstBuf.Length; k++) dstBuf[k] = 0xAA;
            Span<byte> dstSlice = new Span<byte>(dstBuf, 4, 32);
            int written = SHA256.HashData(slice, dstSlice);
            if (written != 32) return -(320 + i);
            if (!BytesEqual(fromArr, dstSlice)) return -(340 + i);
            if (dstBuf[0] != 0xAA || dstBuf[3] != 0xAA || dstBuf[36] != 0xAA || dstBuf[39] != 0xAA)
                return -(360 + i);

            acc = unchecked((acc * 33) ^ MixBytes(fromArr));
        }
        return acc;
    }

    public static int Sha512BlockBoundariesAndMultiKb(int x)
    {
        int[] lengths = new int[] { 0, 1, 55, 56, 64, 111, 112, 128, 256, 4096, 8192 };
        int acc = 0;
        byte[] dstBuf = new byte[76];
        for (int i = 0; i < lengths.Length; i++)
        {
            int len = lengths[i];
            byte[] padded = MakePattern(len + 15, x + i * 47);
            byte[] exact = new byte[len];
            for (int j = 0; j < len; j++) exact[j] = padded[5 + j];

            byte[] fromArr = SHA512.HashData(exact);
            ReadOnlySpan<byte> slice = new ReadOnlySpan<byte>(padded, 5, len);
            byte[] fromSpan = SHA512.HashData(slice);
            if (!BytesEqual(fromArr, fromSpan)) return -(400 + i);

            for (int k = 0; k < dstBuf.Length; k++) dstBuf[k] = 0x55;
            Span<byte> dstSlice = new Span<byte>(dstBuf, 6, 64);
            int written = SHA512.HashData(slice, dstSlice);
            if (written != 64) return -(420 + i);
            if (!BytesEqual(fromArr, dstSlice)) return -(440 + i);
            if (dstBuf[0] != 0x55 || dstBuf[5] != 0x55 || dstBuf[70] != 0x55 || dstBuf[75] != 0x55)
                return -(460 + i);

            acc = unchecked((acc * 33) ^ MixBytes(fromArr));
        }
        return acc;
    }

    public static int Sha256StackallocAndHeapSpans(int x)
    {
        Span<byte> stackSrc = stackalloc byte[64];
        byte[] heapSrc = MakePattern(64, x ^ 0x12345);
        for (int i = 0; i < 64; i++) stackSrc[i] = heapSrc[i];

        byte[] expected = SHA256.HashData(heapSrc);

        byte[] fromStack = SHA256.HashData((ReadOnlySpan<byte>)stackSrc);
        if (!BytesEqual(expected, fromStack)) return -501;

        Span<byte> stackDst = stackalloc byte[48];
        for (int i = 0; i < stackDst.Length; i++) stackDst[i] = 0xCC;
        int w1 = SHA256.HashData((ReadOnlySpan<byte>)stackSrc, stackDst);
        if (w1 != 32) return -502;
        if (!BytesEqual(expected, stackDst.Slice(0, 32))) return -503;
        for (int i = 32; i < 48; i++)
        {
            if (stackDst[i] != 0xCC) return -504;
        }

        Span<byte> stackDst2 = stackalloc byte[32];
        int outWritten = -7;
        bool ok = TryHash256Forward(stackSrc.Slice(0, 56), stackDst2, out outWritten);
        if (!ok || outWritten != 32) return -505;
        byte[] expected56 = SHA256.HashData(new ReadOnlySpan<byte>(heapSrc, 0, 56));
        if (!BytesEqual(expected56, stackDst2)) return -506;

        Span<byte> emptyDst = stackalloc byte[32];
        int wEmpty = SHA256.HashData(ReadOnlySpan<byte>.Empty, emptyDst);
        if (wEmpty != 32) return -507;
        if (!BytesEqual(SHA256.HashData(Array.Empty<byte>()), emptyDst)) return -508;

        // Heap source into stack destination and stack source into heap destination.
        Span<byte> stackDst3 = stackalloc byte[32];
        int w3 = SHA256.HashData(new ReadOnlySpan<byte>(heapSrc, 4, 55), stackDst3);
        byte[] heapDst = new byte[36];
        int w4 = SHA256.HashData(stackSrc.Slice(4, 55), new Span<byte>(heapDst, 2, 32));
        if (w3 != 32 || w4 != 32 || !BytesEqual(stackDst3, new ReadOnlySpan<byte>(heapDst, 2, 32)))
            return -509;

        // In-place overlapping span (source and destination share the same buffer).
        Span<byte> inPlace = stackalloc byte[40];
        for (int i = 0; i < 40; i++) inPlace[i] = heapSrc[i];
        byte[] expected40 = SHA256.HashData(new ReadOnlySpan<byte>(heapSrc, 0, 40));
        int wInPlace = SHA256.HashData(inPlace, inPlace);
        if (wInPlace != 32 || !BytesEqual(expected40, inPlace.Slice(0, 32))) return -510;

        GC.Collect();
        return unchecked(MixBytes(expected) ^ MixBytes(stackDst2) ^ MixBytes(stackDst3) ^ MixBytes(expected40));
    }

    public static int Sha512StackallocAndHeapSpans(int x)
    {
        Span<byte> stackSrc = stackalloc byte[128];
        byte[] heapSrc = MakePattern(128, x ^ 0x54321);
        for (int i = 0; i < 128; i++) stackSrc[i] = heapSrc[i];

        byte[] expected = SHA512.HashData(heapSrc);

        byte[] fromStack = SHA512.HashData((ReadOnlySpan<byte>)stackSrc);
        if (!BytesEqual(expected, fromStack)) return -601;

        Span<byte> stackDst = stackalloc byte[80];
        for (int i = 0; i < stackDst.Length; i++) stackDst[i] = 0xDD;
        int w1 = SHA512.HashData((ReadOnlySpan<byte>)stackSrc, stackDst);
        if (w1 != 64) return -602;
        if (!BytesEqual(expected, stackDst.Slice(0, 64))) return -603;
        for (int i = 64; i < 80; i++)
        {
            if (stackDst[i] != 0xDD) return -604;
        }

        Span<byte> stackDst2 = stackalloc byte[64];
        int outWritten = -9;
        bool ok = TryHash512Forward(stackSrc.Slice(0, 112), stackDst2, out outWritten);
        if (!ok || outWritten != 64) return -605;
        byte[] expected112 = SHA512.HashData(new ReadOnlySpan<byte>(heapSrc, 0, 112));
        if (!BytesEqual(expected112, stackDst2)) return -606;

        Span<byte> emptyDst = stackalloc byte[64];
        int wEmpty = SHA512.HashData(ReadOnlySpan<byte>.Empty, emptyDst);
        if (wEmpty != 64) return -607;
        if (!BytesEqual(SHA512.HashData(Array.Empty<byte>()), emptyDst)) return -608;

        Span<byte> stackDst3 = stackalloc byte[64];
        int w3 = SHA512.HashData(new ReadOnlySpan<byte>(heapSrc, 5, 111), stackDst3);
        byte[] heapDst = new byte[70];
        int w4 = SHA512.HashData(stackSrc.Slice(5, 111), new Span<byte>(heapDst, 3, 64));
        if (w3 != 64 || w4 != 64 || !BytesEqual(stackDst3, new ReadOnlySpan<byte>(heapDst, 3, 64)))
            return -609;

        // In-place overlapping span.
        Span<byte> inPlace = stackalloc byte[80];
        for (int i = 0; i < 80; i++) inPlace[i] = heapSrc[i];
        byte[] expected80 = SHA512.HashData(new ReadOnlySpan<byte>(heapSrc, 0, 80));
        int wInPlace = SHA512.HashData(inPlace, inPlace);
        if (wInPlace != 64 || !BytesEqual(expected80, inPlace.Slice(0, 64))) return -610;

        GC.Collect();
        return unchecked(MixBytes(expected) ^ MixBytes(stackDst2) ^ MixBytes(stackDst3) ^ MixBytes(expected80));
    }

    public static int Sha256TryHashDataAndDestinationTooShort(int x)
    {
        byte[] src = MakePattern(20, x);
        int code = 0;

        int written = 999;
        if (SHA256.TryHashData(src, Span<byte>.Empty, out written) || written != 0) return -701;
        code += 1;

        Span<byte> shortBuf = stackalloc byte[31];
        for (int i = 0; i < shortBuf.Length; i++) shortBuf[i] = 0x77;
        written = 777;
        if (SHA256.TryHashData(src, shortBuf, out written) || written != 0) return -702;
        for (int i = 0; i < shortBuf.Length; i++)
        {
            if (shortBuf[i] != 0x77) return -703;
        }
        code += 2;

        bool threw = false;
        try
        {
            SHA256.HashData(src, shortBuf);
        }
        catch (ArgumentException ex)
        {
            threw = true;
            if (ex.ParamName != "destination") return -704;
            string msg = ex.Message;
            if (msg == null || !msg.StartsWith("Destination is too short.", StringComparison.Ordinal))
                return -705;
            code += msg.Length * 16;
        }
        if (!threw) return -706;

        bool threwEmpty = false;
        try
        {
            SHA256.HashData(src, Span<byte>.Empty);
        }
        catch (ArgumentException ex)
        {
            threwEmpty = true;
            if (ex.ParamName != "destination") return -707;
        }
        if (!threwEmpty) return -708;

        Span<byte> okBuf = stackalloc byte[32];
        if (!SHA256.TryHashData(src, okBuf, out written) || written != 32) return -709;
        return unchecked(code ^ MixBytes(okBuf));
    }

    public static int Sha512TryHashDataAndDestinationTooShort(int x)
    {
        byte[] src = MakePattern(20, x ^ 0x7777);
        int code = 0;

        int written = 999;
        if (SHA512.TryHashData(src, Span<byte>.Empty, out written) || written != 0) return -801;
        code += 1;

        Span<byte> shortBuf = stackalloc byte[63];
        for (int i = 0; i < shortBuf.Length; i++) shortBuf[i] = 0x66;
        written = 888;
        if (SHA512.TryHashData(src, shortBuf, out written) || written != 0) return -802;
        for (int i = 0; i < shortBuf.Length; i++)
        {
            if (shortBuf[i] != 0x66) return -803;
        }
        code += 2;

        bool threw = false;
        try
        {
            SHA512.HashData(src, shortBuf);
        }
        catch (ArgumentException ex)
        {
            threw = true;
            if (ex.ParamName != "destination") return -804;
            string msg = ex.Message;
            if (msg == null || !msg.StartsWith("Destination is too short.", StringComparison.Ordinal))
                return -805;
            code += msg.Length * 16;
        }
        if (!threw) return -806;

        Span<byte> okBuf = stackalloc byte[64];
        if (!SHA512.TryHashData(src, okBuf, out written) || written != 64) return -807;
        return unchecked(code ^ MixBytes(okBuf));
    }

    public static int ShaNullArrayThrowsArgumentNull(int x)
    {
        int mask = 0;
        byte[]? nullBytes = null;
        try
        {
            SHA256.HashData(nullBytes!);
            return -901;
        }
        catch (ArgumentNullException ex)
        {
            if (ex.ParamName != "source") return -902;
            mask |= 1;
        }

        try
        {
            SHA512.HashData(nullBytes!);
            return -903;
        }
        catch (ArgumentNullException ex)
        {
            if (ex.ParamName != "source") return -904;
            mask |= 2;
        }

        // Valid calls after caught exceptions in the same invocation.
        byte[] valid = MakePattern(16, x);
        byte[] d256 = SHA256.HashData(valid);
        byte[] d512 = SHA512.HashData(valid);
        if (d256.Length != 32 || d512.Length != 64) return -905;
        return unchecked((mask << 24) ^ MixBytes(d256) ^ MixBytes(d512));
    }

    public static int ShaFipsKnownLongVectorsAndCrossCheck(int x)
    {
        byte[] vec256 = AsciiBytes("abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq");
        byte[] exp256 = new byte[]
        {
            0x24, 0x8d, 0x6a, 0x61, 0xd2, 0x06, 0x38, 0xb8,
            0xe5, 0xc0, 0x26, 0x93, 0x0c, 0x3e, 0x60, 0x39,
            0xa3, 0x3c, 0xe4, 0x59, 0x64, 0xff, 0x21, 0x67,
            0xf6, 0xec, 0xed, 0xd4, 0x19, 0xdb, 0x06, 0xc1
        };
        byte[] got256 = SHA256.HashData(vec256);
        if (!BytesEqual(got256, exp256)) return -1001;

        byte[] vec512 = AsciiBytes("abcdefghbcdefghicdefghijdefghijkefghijklfghijklmghijklmnhijklmnoijklmnopjklmnopqklmnopqrlmnopqrsmnopqrstnopqrstu");
        byte[] exp512 = new byte[]
        {
            0x8e, 0x95, 0x9b, 0x75, 0xda, 0xe3, 0x13, 0xda,
            0x8c, 0xf4, 0xf7, 0x28, 0x14, 0xfc, 0x14, 0x3f,
            0x8f, 0x77, 0x79, 0xc6, 0xeb, 0x9f, 0x7f, 0xa1,
            0x72, 0x99, 0xae, 0xad, 0xb6, 0x88, 0x90, 0x18,
            0x50, 0x1d, 0x28, 0x9e, 0x49, 0x00, 0xf7, 0xe4,
            0x33, 0x1b, 0x99, 0xde, 0xc4, 0xb5, 0x43, 0x3a,
            0xc7, 0xd3, 0x29, 0xee, 0xb6, 0xdd, 0x26, 0x54,
            0x5e, 0x96, 0xe5, 0x5b, 0x87, 0x4b, 0xe9, 0x09
        };
        byte[] got512 = SHA512.HashData(vec512);
        if (!BytesEqual(got512, exp512)) return -1002;

        byte[] seed = MakePattern(73, x);
        byte[] c1 = SHA512.HashData(SHA256.HashData(seed));
        GC.Collect();
        byte[] c2 = SHA256.HashData(SHA512.HashData(seed));
        GC.Collect();
        return unchecked(MixBytes(got256) ^ MixBytes(got512) ^ MixBytes(c1) ^ MixBytes(c2));
    }
}
