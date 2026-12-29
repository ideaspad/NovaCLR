using System;
using System.Security.Cryptography;

namespace NovaClr.Tests.Compat.Cases;

public static class HmacHashCases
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

    private static byte[] RepeatByte(byte value, int count)
    {
        byte[] data = new byte[count];
        for (int i = 0; i < count; i++) data[i] = value;
        return data;
    }

    private static byte[] AsciiBytes(string s)
    {
        byte[] data = new byte[s.Length];
        for (int i = 0; i < s.Length; i++) data[i] = (byte)s[i];
        return data;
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

    private static bool TryHmac256Forward(ReadOnlySpan<byte> key, ReadOnlySpan<byte> src, Span<byte> dst, out int bytesWritten)
    {
        return HMACSHA256.TryHashData(key, src, dst, out bytesWritten);
    }

    private static bool TryHmac512Forward(ReadOnlySpan<byte> key, ReadOnlySpan<byte> src, Span<byte> dst, out int bytesWritten)
    {
        return HMACSHA512.TryHashData(key, src, dst, out bytesWritten);
    }

    // RFC 4231 Test Cases 1, 2, 3, 4 for HMAC-SHA-256
    public static int Rfc4231Cases1To4Sha256(int x)
    {
        // Case 1: key = 0x0b * 20, data = "Hi There"
        byte[] k1 = RepeatByte(0x0b, 20);
        byte[] d1 = AsciiBytes("Hi There");
        byte[] e1 = new byte[]
        {
            0xb0, 0x34, 0x4c, 0x61, 0xd8, 0xdb, 0x38, 0x53,
            0x5c, 0xa8, 0xaf, 0xce, 0xaf, 0x0b, 0xf1, 0x2b,
            0x88, 0x1d, 0xc2, 0x00, 0xc9, 0x83, 0x3d, 0xa7,
            0x26, 0xe9, 0x37, 0x6c, 0x2e, 0x32, 0xcf, 0xf7
        };
        byte[] r1 = HMACSHA256.HashData(k1, d1);
        if (r1.Length != 32 || !BytesEqual(r1, e1)) return -101;

        // Case 2: key = "Jefe", data = "what do ya want for nothing?"
        byte[] k2 = AsciiBytes("Jefe");
        byte[] d2 = AsciiBytes("what do ya want for nothing?");
        byte[] e2 = new byte[]
        {
            0x5b, 0xdc, 0xc1, 0x46, 0xbf, 0x60, 0x75, 0x4e,
            0x6a, 0x04, 0x24, 0x26, 0x08, 0x95, 0x75, 0xc7,
            0x5a, 0x00, 0x3f, 0x08, 0x9d, 0x27, 0x39, 0x83,
            0x9d, 0xec, 0x58, 0xb9, 0x64, 0xec, 0x38, 0x43
        };
        byte[] r2 = HMACSHA256.HashData(k2, d2);
        if (!BytesEqual(r2, e2)) return -102;

        // Case 3: key = 0xaa * 20, data = 0xdd * 50
        byte[] k3 = RepeatByte(0xaa, 20);
        byte[] d3 = RepeatByte(0xdd, 50);
        byte[] e3 = new byte[]
        {
            0x77, 0x3e, 0xa9, 0x1e, 0x36, 0x80, 0x0e, 0x46,
            0x85, 0x4d, 0xb8, 0xeb, 0xd0, 0x91, 0x81, 0xa7,
            0x29, 0x59, 0x09, 0x8b, 0x3e, 0xf8, 0xc1, 0x22,
            0xd9, 0x63, 0x55, 0x14, 0xce, 0xd5, 0x65, 0xfe
        };
        byte[] r3 = HMACSHA256.HashData(k3, d3);
        if (!BytesEqual(r3, e3)) return -103;

        // Case 4: key = 0x01..0x19 (25 bytes), data = 0xcd * 50
        byte[] k4 = new byte[25];
        for (int i = 0; i < 25; i++) k4[i] = (byte)(i + 1);
        byte[] d4 = RepeatByte(0xcd, 50);
        byte[] e4 = new byte[]
        {
            0x82, 0x55, 0x8a, 0x38, 0x9a, 0x44, 0x3c, 0x0e,
            0xa4, 0xcc, 0x81, 0x98, 0x99, 0xf2, 0x08, 0x3a,
            0x85, 0xf0, 0xfa, 0xa3, 0xe5, 0x78, 0xf8, 0x07,
            0x7a, 0x2e, 0x3f, 0xf4, 0x67, 0x29, 0x66, 0x5b
        };
        byte[] r4 = HMACSHA256.HashData(k4, d4);
        if (!BytesEqual(r4, e4)) return -104;

        byte[] xk = new byte[] { (byte)x, (byte)(x >> 8), (byte)(x >> 16), (byte)(x >> 24) };
        byte[] rx = HMACSHA256.HashData(xk, d1);
        GC.Collect();
        if (rx.Length != 32) return -105;
        return unchecked(MixBytes(r1) ^ MixBytes(r2) ^ MixBytes(r3) ^ MixBytes(r4) ^ MixBytes(rx));
    }

    // RFC 4231 Test Cases 5, 6, 7 (truncated check on 5; >131B keys on 6 & 7) for HMAC-SHA-256
    public static int Rfc4231Cases5To7Sha256(int x)
    {
        // Case 5: key = 0x0c * 20, data = "Test With Truncation" (first 16 bytes checked per RFC 4231)
        byte[] k5 = RepeatByte(0x0c, 20);
        byte[] d5 = AsciiBytes("Test With Truncation");
        byte[] e5Prefix = new byte[]
        {
            0xa3, 0xb6, 0x16, 0x74, 0x73, 0x10, 0x0e, 0xe0,
            0x6e, 0x0c, 0x79, 0x6c, 0x29, 0x55, 0x55, 0x2b
        };
        byte[] r5 = HMACSHA256.HashData(k5, d5);
        if (r5.Length != 32 || !BytesEqual(new ReadOnlySpan<byte>(r5, 0, 16), e5Prefix)) return -201;

        // Case 6: key = 0xaa * 131 (> 64B and > 128B block size!), data = "Test Using Larger Than Block-Size Key - Hash Key First"
        byte[] k6 = RepeatByte(0xaa, 131);
        byte[] d6 = AsciiBytes("Test Using Larger Than Block-Size Key - Hash Key First");
        byte[] e6 = new byte[]
        {
            0x60, 0xe4, 0x31, 0x59, 0x1e, 0xe0, 0xb6, 0x7f,
            0x0d, 0x8a, 0x26, 0xaa, 0xcb, 0xf5, 0xb7, 0x7f,
            0x8e, 0x0b, 0xc6, 0x21, 0x37, 0x28, 0xc5, 0x14,
            0x05, 0x46, 0x04, 0x0f, 0x0e, 0xe3, 0x7f, 0x54
        };
        byte[] r6 = HMACSHA256.HashData(k6, d6);
        if (!BytesEqual(r6, e6)) return -202;

        // Case 7: key = 0xaa * 131, data = "This is a test using a larger than block-size key and a larger than block-size data. The key needs to be hashed before being used by the HMAC algorithm."
        byte[] d7 = AsciiBytes("This is a test using a larger than block-size key and a larger than block-size data. The key needs to be hashed before being used by the HMAC algorithm.");
        byte[] e7 = new byte[]
        {
            0x9b, 0x09, 0xff, 0xa7, 0x1b, 0x94, 0x2f, 0xcb,
            0x27, 0x63, 0x5f, 0xbc, 0xd5, 0xb0, 0xe9, 0x44,
            0xbf, 0xdc, 0x63, 0x64, 0x4f, 0x07, 0x13, 0x93,
            0x8a, 0x7f, 0x51, 0x53, 0x5c, 0x3a, 0x35, 0xe2
        };
        byte[] r7 = HMACSHA256.HashData(k6, d7);
        if (!BytesEqual(r7, e7)) return -203;

        byte[] xd = MakePattern(77, x);
        byte[] rx = HMACSHA256.HashData(k6, xd);
        GC.Collect();
        return unchecked(MixBytes(r5) ^ MixBytes(r6) ^ MixBytes(r7) ^ MixBytes(rx));
    }

    // RFC 4231 Test Cases 1, 2, 3, 4 for HMAC-SHA-512
    public static int Rfc4231Cases1To4Sha512(int x)
    {
        // Case 1
        byte[] k1 = RepeatByte(0x0b, 20);
        byte[] d1 = AsciiBytes("Hi There");
        byte[] e1 = new byte[]
        {
            0x87, 0xaa, 0x7c, 0xde, 0xa5, 0xef, 0x61, 0x9d,
            0x4f, 0xf0, 0xb4, 0x24, 0x1a, 0x1d, 0x6c, 0xb0,
            0x23, 0x79, 0xf4, 0xe2, 0xce, 0x4e, 0xc2, 0x78,
            0x7a, 0xd0, 0xb3, 0x05, 0x45, 0xe1, 0x7c, 0xde,
            0xda, 0xa8, 0x33, 0xb7, 0xd6, 0xb8, 0xa7, 0x02,
            0x03, 0x8b, 0x27, 0x4e, 0xae, 0xa3, 0xf4, 0xe4,
            0xbe, 0x9d, 0x91, 0x4e, 0xeb, 0x61, 0xf1, 0x70,
            0x2e, 0x69, 0x6c, 0x20, 0x3a, 0x12, 0x68, 0x54
        };
        byte[] r1 = HMACSHA512.HashData(k1, d1);
        if (r1.Length != 64 || !BytesEqual(r1, e1)) return -301;

        // Case 2
        byte[] k2 = AsciiBytes("Jefe");
        byte[] d2 = AsciiBytes("what do ya want for nothing?");
        byte[] e2 = new byte[]
        {
            0x16, 0x4b, 0x7a, 0x7b, 0xfc, 0xf8, 0x19, 0xe2,
            0xe3, 0x95, 0xfb, 0xe7, 0x3b, 0x56, 0xe0, 0xa3,
            0x87, 0xbd, 0x64, 0x22, 0x2e, 0x83, 0x1f, 0xd6,
            0x10, 0x27, 0x0c, 0xd7, 0xea, 0x25, 0x05, 0x54,
            0x97, 0x58, 0xbf, 0x75, 0xc0, 0x5a, 0x99, 0x4a,
            0x6d, 0x03, 0x4f, 0x65, 0xf8, 0xf0, 0xe6, 0xfd,
            0xca, 0xea, 0xb1, 0xa3, 0x4d, 0x4a, 0x6b, 0x4b,
            0x63, 0x6e, 0x07, 0x0a, 0x38, 0xbc, 0xe7, 0x37
        };
        byte[] r2 = HMACSHA512.HashData(k2, d2);
        if (!BytesEqual(r2, e2)) return -302;

        // Case 3
        byte[] k3 = RepeatByte(0xaa, 20);
        byte[] d3 = RepeatByte(0xdd, 50);
        byte[] e3 = new byte[]
        {
            0xfa, 0x73, 0xb0, 0x08, 0x9d, 0x56, 0xa2, 0x84,
            0xef, 0xb0, 0xf0, 0x75, 0x6c, 0x89, 0x0b, 0xe9,
            0xb1, 0xb5, 0xdb, 0xdd, 0x8e, 0xe8, 0x1a, 0x36,
            0x55, 0xf8, 0x3e, 0x33, 0xb2, 0x27, 0x9d, 0x39,
            0xbf, 0x3e, 0x84, 0x82, 0x79, 0xa7, 0x22, 0xc8,
            0x06, 0xb4, 0x85, 0xa4, 0x7e, 0x67, 0xc8, 0x07,
            0xb9, 0x46, 0xa3, 0x37, 0xbe, 0xe8, 0x94, 0x26,
            0x74, 0x27, 0x88, 0x59, 0xe1, 0x32, 0x92, 0xfb
        };
        byte[] r3 = HMACSHA512.HashData(k3, d3);
        if (!BytesEqual(r3, e3)) return -303;

        // Case 4
        byte[] k4 = new byte[25];
        for (int i = 0; i < 25; i++) k4[i] = (byte)(i + 1);
        byte[] d4 = RepeatByte(0xcd, 50);
        byte[] e4 = new byte[]
        {
            0xb0, 0xba, 0x46, 0x56, 0x37, 0x45, 0x8c, 0x69,
            0x90, 0xe5, 0xa8, 0xc5, 0xf6, 0x1d, 0x4a, 0xf7,
            0xe5, 0x76, 0xd9, 0x7f, 0xf9, 0x4b, 0x87, 0x2d,
            0xe7, 0x6f, 0x80, 0x50, 0x36, 0x1e, 0xe3, 0xdb,
            0xa9, 0x1c, 0xa5, 0xc1, 0x1a, 0xa2, 0x5e, 0xb4,
            0xd6, 0x79, 0x27, 0x5c, 0xc5, 0x78, 0x80, 0x63,
            0xa5, 0xf1, 0x97, 0x41, 0x12, 0x0c, 0x4f, 0x2d,
            0xe2, 0xad, 0xeb, 0xeb, 0x10, 0xa2, 0x98, 0xdd
        };
        byte[] r4 = HMACSHA512.HashData(k4, d4);
        if (!BytesEqual(r4, e4)) return -304;

        byte[] xk = new byte[] { (byte)x, (byte)(x >> 8), (byte)(x >> 16), (byte)(x >> 24) };
        byte[] rx = HMACSHA512.HashData(xk, d1);
        GC.Collect();
        if (rx.Length != 64) return -305;
        return unchecked(MixBytes(r1) ^ MixBytes(r2) ^ MixBytes(r3) ^ MixBytes(r4) ^ MixBytes(rx));
    }

    // RFC 4231 Test Cases 5, 6, 7 for HMAC-SHA-512
    public static int Rfc4231Cases5To7Sha512(int x)
    {
        byte[] k5 = RepeatByte(0x0c, 20);
        byte[] d5 = AsciiBytes("Test With Truncation");
        byte[] e5Prefix = new byte[]
        {
            0x41, 0x5f, 0xad, 0x62, 0x71, 0x58, 0x0a, 0x53,
            0x1d, 0x41, 0x79, 0xbc, 0x89, 0x1d, 0x87, 0xa6
        };
        byte[] r5 = HMACSHA512.HashData(k5, d5);
        if (r5.Length != 64 || !BytesEqual(new ReadOnlySpan<byte>(r5, 0, 16), e5Prefix)) return -401;

        byte[] k6 = RepeatByte(0xaa, 131);
        byte[] d6 = AsciiBytes("Test Using Larger Than Block-Size Key - Hash Key First");
        byte[] e6 = new byte[]
        {
            0x80, 0xb2, 0x42, 0x63, 0xc7, 0xc1, 0xa3, 0xeb,
            0xb7, 0x14, 0x93, 0xc1, 0xdd, 0x7b, 0xe8, 0xb4,
            0x9b, 0x46, 0xd1, 0xf4, 0x1b, 0x4a, 0xee, 0xc1,
            0x12, 0x1b, 0x01, 0x37, 0x83, 0xf8, 0xf3, 0x52,
            0x6b, 0x56, 0xd0, 0x37, 0xe0, 0x5f, 0x25, 0x98,
            0xbd, 0x0f, 0xd2, 0x21, 0x5d, 0x6a, 0x1e, 0x52,
            0x95, 0xe6, 0x4f, 0x73, 0xf6, 0x3f, 0x0a, 0xec,
            0x8b, 0x91, 0x5a, 0x98, 0x5d, 0x78, 0x65, 0x98
        };
        byte[] r6 = HMACSHA512.HashData(k6, d6);
        if (!BytesEqual(r6, e6)) return -402;

        byte[] d7 = AsciiBytes("This is a test using a larger than block-size key and a larger than block-size data. The key needs to be hashed before being used by the HMAC algorithm.");
        byte[] e7 = new byte[]
        {
            0xe3, 0x7b, 0x6a, 0x77, 0x5d, 0xc8, 0x7d, 0xba,
            0xa4, 0xdf, 0xa9, 0xf9, 0x6e, 0x5e, 0x3f, 0xfd,
            0xde, 0xbd, 0x71, 0xf8, 0x86, 0x72, 0x89, 0x86,
            0x5d, 0xf5, 0xa3, 0x2d, 0x20, 0xcd, 0xc9, 0x44,
            0xb6, 0x02, 0x2c, 0xac, 0x3c, 0x49, 0x82, 0xb1,
            0x0d, 0x5e, 0xeb, 0x55, 0xc3, 0xe4, 0xde, 0x15,
            0x13, 0x46, 0x76, 0xfb, 0x6d, 0xe0, 0x44, 0x60,
            0x65, 0xc9, 0x74, 0x40, 0xfa, 0x8c, 0x6a, 0x58
        };
        byte[] r7 = HMACSHA512.HashData(k6, d7);
        if (!BytesEqual(r7, e7)) return -403;

        byte[] xd = MakePattern(135, x);
        byte[] rx = HMACSHA512.HashData(k6, xd);
        GC.Collect();
        return unchecked(MixBytes(r5) ^ MixBytes(r6) ^ MixBytes(r7) ^ MixBytes(rx));
    }

    // Empty key, empty data, short/block/long keys (>64B, >131B, 512B, 4096B) & multi-KB data
    public static int HmacKeyAndDataBoundaries(int x)
    {
        int[] keyLens = new int[] { 0, 1, 32, 64, 65, 128, 131, 512, 4096 };
        int[] dataLens = new int[] { 0, 1, 55, 56, 64, 128, 256, 4096 };
        int acc = 0;
        byte[] dst256 = new byte[40];
        byte[] dst512 = new byte[72];

        for (int i = 0; i < keyLens.Length; i++)
        {
            int kl = keyLens[i];
            int dl = dataLens[i % dataLens.Length];
            byte[] keyPad = MakePattern(kl + 9, x + i * 17);
            byte[] dataPad = MakePattern(dl + 11, x + i * 29 + 3);
            byte[] keyExact = new byte[kl];
            byte[] dataExact = new byte[dl];
            for (int j = 0; j < kl; j++) keyExact[j] = keyPad[4 + j];
            for (int j = 0; j < dl; j++) dataExact[j] = dataPad[5 + j];

            ReadOnlySpan<byte> ks = new ReadOnlySpan<byte>(keyPad, 4, kl);
            ReadOnlySpan<byte> ds = new ReadOnlySpan<byte>(dataPad, 5, dl);

            byte[] a256 = HMACSHA256.HashData(keyExact, dataExact);
            byte[] s256 = HMACSHA256.HashData(ks, ds);
            if (!BytesEqual(a256, s256)) return -(500 + i);
            for (int k = 0; k < dst256.Length; k++) dst256[k] = 0xAA;
            int w256 = HMACSHA256.HashData(ks, ds, new Span<byte>(dst256, 4, 32));
            if (w256 != 32 || !BytesEqual(a256, new ReadOnlySpan<byte>(dst256, 4, 32))) return -(520 + i);
            if (dst256[3] != 0xAA || dst256[36] != 0xAA) return -(530 + i);

            byte[] a512 = HMACSHA512.HashData(keyExact, dataExact);
            byte[] s512 = HMACSHA512.HashData(ks, ds);
            if (!BytesEqual(a512, s512)) return -(540 + i);
            for (int k = 0; k < dst512.Length; k++) dst512[k] = 0x55;
            int w512 = HMACSHA512.HashData(ks, ds, new Span<byte>(dst512, 4, 64));
            if (w512 != 64 || !BytesEqual(a512, new ReadOnlySpan<byte>(dst512, 4, 64))) return -(560 + i);
            if (dst512[3] != 0x55 || dst512[68] != 0x55) return -(570 + i);

            acc = unchecked((acc * 31) ^ MixBytes(a256) ^ MixBytes(a512));
        }

        // Empty key + empty data explicitly for both SHA256 and SHA512
        byte[] ee256 = HMACSHA256.HashData(Array.Empty<byte>(), Array.Empty<byte>());
        byte[] ee512 = HMACSHA512.HashData(Array.Empty<byte>(), Array.Empty<byte>());
        if (ee256.Length != 32 || ee512.Length != 64) return -599;
        return unchecked(acc ^ MixBytes(ee256) ^ MixBytes(ee512));
    }

    public static int Hmac256StackallocAndHeapSpans(int x)
    {
        Span<byte> stackKey = stackalloc byte[70];
        Span<byte> stackSrc = stackalloc byte[64];
        byte[] heapKey = MakePattern(70, x ^ 0x1111);
        byte[] heapSrc = MakePattern(64, x ^ 0x2222);
        for (int i = 0; i < 70; i++) stackKey[i] = heapKey[i];
        for (int i = 0; i < 64; i++) stackSrc[i] = heapSrc[i];

        byte[] expected = HMACSHA256.HashData(heapKey, heapSrc);
        byte[] fromStack = HMACSHA256.HashData((ReadOnlySpan<byte>)stackKey, (ReadOnlySpan<byte>)stackSrc);
        if (!BytesEqual(expected, fromStack)) return -601;

        Span<byte> stackDst = stackalloc byte[44];
        for (int i = 0; i < stackDst.Length; i++) stackDst[i] = 0xCC;
        int w1 = HMACSHA256.HashData((ReadOnlySpan<byte>)stackKey, (ReadOnlySpan<byte>)stackSrc, stackDst);
        if (w1 != 32 || !BytesEqual(expected, stackDst.Slice(0, 32))) return -602;
        for (int i = 32; i < 44; i++) if (stackDst[i] != 0xCC) return -603;

        Span<byte> stackDst2 = stackalloc byte[32];
        int written = -5;
        bool ok = TryHmac256Forward(stackKey.Slice(2, 65), stackSrc.Slice(3, 56), stackDst2, out written);
        if (!ok || written != 32) return -604;
        byte[] expSlice = HMACSHA256.HashData(new ReadOnlySpan<byte>(heapKey, 2, 65), new ReadOnlySpan<byte>(heapSrc, 3, 56));
        if (!BytesEqual(expSlice, stackDst2)) return -605;

        // Empty key + empty source via ReadOnlySpan<byte>.Empty into stackalloc dst
        Span<byte> emptyDst = stackalloc byte[32];
        int wEmpty = HMACSHA256.HashData(ReadOnlySpan<byte>.Empty, ReadOnlySpan<byte>.Empty, emptyDst);
        if (wEmpty != 32 || !BytesEqual(HMACSHA256.HashData(Array.Empty<byte>(), Array.Empty<byte>()), emptyDst)) return -606;

        // In-place overlapping key == source == destination
        Span<byte> inPlace = stackalloc byte[40];
        for (int i = 0; i < 40; i++) inPlace[i] = heapSrc[i];
        byte[] expOverlap = HMACSHA256.HashData(new ReadOnlySpan<byte>(heapSrc, 0, 40), new ReadOnlySpan<byte>(heapSrc, 0, 40));
        int wOv = HMACSHA256.HashData(inPlace, inPlace, inPlace);
        if (wOv != 32 || !BytesEqual(expOverlap, inPlace.Slice(0, 32))) return -607;

        GC.Collect();
        return unchecked(MixBytes(expected) ^ MixBytes(stackDst2) ^ MixBytes(emptyDst) ^ MixBytes(expOverlap));
    }

    public static int Hmac512StackallocAndHeapSpans(int x)
    {
        Span<byte> stackKey = stackalloc byte[140];
        Span<byte> stackSrc = stackalloc byte[128];
        byte[] heapKey = MakePattern(140, x ^ 0x3333);
        byte[] heapSrc = MakePattern(128, x ^ 0x4444);
        for (int i = 0; i < 140; i++) stackKey[i] = heapKey[i];
        for (int i = 0; i < 128; i++) stackSrc[i] = heapSrc[i];

        byte[] expected = HMACSHA512.HashData(heapKey, heapSrc);
        byte[] fromStack = HMACSHA512.HashData((ReadOnlySpan<byte>)stackKey, (ReadOnlySpan<byte>)stackSrc);
        if (!BytesEqual(expected, fromStack)) return -701;

        Span<byte> stackDst = stackalloc byte[80];
        for (int i = 0; i < stackDst.Length; i++) stackDst[i] = 0xDD;
        int w1 = HMACSHA512.HashData((ReadOnlySpan<byte>)stackKey, (ReadOnlySpan<byte>)stackSrc, stackDst);
        if (w1 != 64 || !BytesEqual(expected, stackDst.Slice(0, 64))) return -702;
        for (int i = 64; i < 80; i++) if (stackDst[i] != 0xDD) return -703;

        Span<byte> stackDst2 = stackalloc byte[64];
        int written = -9;
        bool ok = TryHmac512Forward(stackKey.Slice(3, 131), stackSrc.Slice(4, 112), stackDst2, out written);
        if (!ok || written != 64) return -704;
        byte[] expSlice = HMACSHA512.HashData(new ReadOnlySpan<byte>(heapKey, 3, 131), new ReadOnlySpan<byte>(heapSrc, 4, 112));
        if (!BytesEqual(expSlice, stackDst2)) return -705;

        Span<byte> emptyDst = stackalloc byte[64];
        int wEmpty = HMACSHA512.HashData(ReadOnlySpan<byte>.Empty, ReadOnlySpan<byte>.Empty, emptyDst);
        if (wEmpty != 64 || !BytesEqual(HMACSHA512.HashData(Array.Empty<byte>(), Array.Empty<byte>()), emptyDst)) return -706;

        Span<byte> inPlace = stackalloc byte[72];
        for (int i = 0; i < 72; i++) inPlace[i] = heapSrc[i];
        byte[] expOverlap = HMACSHA512.HashData(new ReadOnlySpan<byte>(heapSrc, 0, 72), new ReadOnlySpan<byte>(heapSrc, 0, 72));
        int wOv = HMACSHA512.HashData(inPlace, inPlace, inPlace);
        if (wOv != 64 || !BytesEqual(expOverlap, inPlace.Slice(0, 64))) return -707;

        GC.Collect();
        return unchecked(MixBytes(expected) ^ MixBytes(stackDst2) ^ MixBytes(emptyDst) ^ MixBytes(expOverlap));
    }

    public static int Hmac256TryHashAndDestinationTooShort(int x)
    {
        byte[] key = MakePattern(24, x ^ 1);
        byte[] src = MakePattern(36, x ^ 2);
        int code = 0;

        int written = 999;
        if (HMACSHA256.TryHashData(key, src, Span<byte>.Empty, out written) || written != 0) return -801;
        code += 1;

        Span<byte> shortBuf = stackalloc byte[31];
        for (int i = 0; i < shortBuf.Length; i++) shortBuf[i] = 0x77;
        written = 777;
        if (HMACSHA256.TryHashData(key, src, shortBuf, out written) || written != 0) return -802;
        for (int i = 0; i < shortBuf.Length; i++) if (shortBuf[i] != 0x77) return -803;
        code += 2;

        bool threw = false;
        try
        {
            HMACSHA256.HashData(key, src, shortBuf);
        }
        catch (ArgumentException ex)
        {
            threw = true;
            if (ex.ParamName != "destination") return -804;
            string msg = ex.Message;
            if (msg == null || !msg.StartsWith("Destination is too short.", StringComparison.Ordinal)) return -805;
            code += msg.Length * 16;
        }
        if (!threw) return -806;

        Span<byte> okBuf = stackalloc byte[32];
        if (!HMACSHA256.TryHashData(key, src, okBuf, out written) || written != 32) return -807;
        return unchecked(code ^ MixBytes(okBuf));
    }

    public static int Hmac512TryHashAndDestinationTooShort(int x)
    {
        byte[] key = MakePattern(24, x ^ 3);
        byte[] src = MakePattern(36, x ^ 4);
        int code = 0;

        int written = 999;
        if (HMACSHA512.TryHashData(key, src, Span<byte>.Empty, out written) || written != 0) return -901;
        code += 1;

        Span<byte> shortBuf = stackalloc byte[63];
        for (int i = 0; i < shortBuf.Length; i++) shortBuf[i] = 0x66;
        written = 888;
        if (HMACSHA512.TryHashData(key, src, shortBuf, out written) || written != 0) return -902;
        for (int i = 0; i < shortBuf.Length; i++) if (shortBuf[i] != 0x66) return -903;
        code += 2;

        bool threw = false;
        try
        {
            HMACSHA512.HashData(key, src, shortBuf);
        }
        catch (ArgumentException ex)
        {
            threw = true;
            if (ex.ParamName != "destination") return -904;
            string msg = ex.Message;
            if (msg == null || !msg.StartsWith("Destination is too short.", StringComparison.Ordinal)) return -905;
            code += msg.Length * 16;
        }
        if (!threw) return -906;

        Span<byte> okBuf = stackalloc byte[64];
        if (!HMACSHA512.TryHashData(key, src, okBuf, out written) || written != 64) return -907;
        return unchecked(code ^ MixBytes(okBuf));
    }

    public static int HmacNullArraysThrowArgumentNull(int x)
    {
        int mask = 0;
        byte[]? nil = null;
        byte[] valid = MakePattern(16, x);

        try { HMACSHA256.HashData(nil!, valid); return -1001; }
        catch (ArgumentNullException ex) { if (ex.ParamName != "key") return -1002; mask |= 1; }

        try { HMACSHA256.HashData(valid, nil!); return -1003; }
        catch (ArgumentNullException ex) { if (ex.ParamName != "source") return -1004; mask |= 2; }

        try { HMACSHA256.HashData(nil!, nil!); return -1005; }
        catch (ArgumentNullException ex) { if (ex.ParamName != "key") return -1006; mask |= 4; }

        try { HMACSHA512.HashData(nil!, valid); return -1007; }
        catch (ArgumentNullException ex) { if (ex.ParamName != "key") return -1008; mask |= 8; }

        try { HMACSHA512.HashData(valid, nil!); return -1009; }
        catch (ArgumentNullException ex) { if (ex.ParamName != "source") return -1010; mask |= 16; }

        try { HMACSHA512.HashData(nil!, nil!); return -1011; }
        catch (ArgumentNullException ex) { if (ex.ParamName != "key") return -1012; mask |= 32; }

        // Valid calls after caught exceptions in the same invocation + chained HMAC
        byte[] h1 = HMACSHA256.HashData(valid, valid);
        byte[] h2 = HMACSHA512.HashData(h1, valid);
        GC.Collect();
        if (h1.Length != 32 || h2.Length != 64) return -1013;
        return unchecked((mask << 20) ^ MixBytes(h1) ^ MixBytes(h2));
    }
}
