using System;
using System.Security.Cryptography;

public static class CryptoCases
{
    public static int FixedTimeBasic(int x)
    {
        byte[] a = new byte[65];
        byte[] b = new byte[65];
        for (int i = 0; i < a.Length; ++i) a[i] = b[i] = unchecked((byte)(x + i * 7 + 3));
        if (!CryptographicOperations.FixedTimeEquals(a, b)) return -1;
        int acc = 17;
        for (int i = 0; i < a.Length; i += 16)
        {
            b[i] ^= 1;
            if (CryptographicOperations.FixedTimeEquals(a, b)) return -2;
            acc = unchecked(acc * 31 + b[i]);
            b[i] ^= 1;
        }
        b[64] ^= 0x80;
        if (CryptographicOperations.FixedTimeEquals(a, b)) return -3;
        b[64] ^= 0x80;
        if (!CryptographicOperations.FixedTimeEquals(a.AsSpan(5, 19), b.AsSpan(5, 19))) return -4;
        if (CryptographicOperations.FixedTimeEquals(a.AsSpan(0, 10), b.AsSpan(0, 9))) return -5;
        return acc;
    }

    public static int FixedTimeEmptyAndOverlap(int x)
    {
        byte[] data = new byte[15];
        ReadOnlySpan<byte> view = data;
        if (!CryptographicOperations.FixedTimeEquals(default, ReadOnlySpan<byte>.Empty)) return -1;
        if (!CryptographicOperations.FixedTimeEquals(default, view.Slice(15))) return -2;
        if (CryptographicOperations.FixedTimeEquals(view.Slice(0, 1), default)) return -3;
        if (!CryptographicOperations.FixedTimeEquals(view.Slice(0, 9), view.Slice(6, 9))) return -4;
        data[7] = unchecked((byte)(x | 1));
        if (CryptographicOperations.FixedTimeEquals(view.Slice(0, 9), view.Slice(6, 9))) return -5;
        if (!CryptographicOperations.FixedTimeEquals(view, view)) return -6;
        Span<byte> s1 = stackalloc byte[12];
        Span<byte> s2 = stackalloc byte[12];
        for (int i = 0; i < 12; ++i) s1[i] = s2[i] = unchecked((byte)(x + i));
        if (!CryptographicOperations.FixedTimeEquals(s1, s2)) return -7;
        s2[11] ^= 0x40;
        if (CryptographicOperations.FixedTimeEquals(s1, s2)) return -8;
        return data[7] * 13 + s2[11];
    }

    public static int ZeroSlices(int x)
    {
        // Cover all SpanHelpers.ClearWithoutReferences size buckets (0..1024) plus >1024 Buffer.ZeroMemoryInternal QCall.
        int[] lengths = { 0, 1, 7, 16, 33, 64, 100, 600, 1200 };
        int hash = 23;
        for (int k = 0; k < lengths.Length; ++k)
        {
            int n = lengths[k];
            byte[] buf = new byte[n + 4];
            for (int i = 0; i < buf.Length; ++i) buf[i] = unchecked((byte)(0x55 ^ (x + i + k)));
            byte b0 = buf[0], b1 = buf[1], e0 = buf[n + 2], e1 = buf[n + 3];
            CryptographicOperations.ZeroMemory(buf.AsSpan(2, n));
            if (buf[0] != b0 || buf[1] != b1 || buf[n + 2] != e0 || buf[n + 3] != e1) return -100 - k;
            for (int i = 0; i < n; ++i)
                if (buf[2 + i] != 0) return -200 - k;
            hash = unchecked(hash * 31 + b0 + b1 + e0 + e1 + n);
        }
        CryptographicOperations.ZeroMemory(Span<byte>.Empty);
        Span<byte> stackBuf = stackalloc byte[20];
        for (int i = 0; i < 20; ++i) stackBuf[i] = unchecked((byte)(0xA0 + i));
        CryptographicOperations.ZeroMemory(stackBuf.Slice(2, 16));
        if (stackBuf[0] != 0xA0 || stackBuf[1] != 0xA1 || stackBuf[18] != 0xB2 || stackBuf[19] != 0xB3) return -300;
        for (int i = 2; i < 18; ++i)
            if (stackBuf[i] != 0) return -301;
        return hash;
    }

    public static int FillBytes(int x)
    {
        byte[] a = new byte[40];
        byte[] b = new byte[40];
        for (int i = 0; i < 40; ++i) a[i] = b[i] = 0xA5;
        // Empty fill must be a no-op and preserve all bytes.
        RandomNumberGenerator.Fill(a.AsSpan(10, 0));
        RandomNumberGenerator.Fill(Span<byte>.Empty);
        for (int i = 0; i < 40; ++i)
            if (a[i] != 0xA5) return -1;

        RandomNumberGenerator.Fill(a.AsSpan(4, 32));
        RandomNumberGenerator.Fill(b.AsSpan(4, 32));
        // Sentinels untouched.
        for (int i = 0; i < 4; ++i)
            if (a[i] != 0xA5 || a[36 + i] != 0xA5 || b[i] != 0xA5 || b[36 + i] != 0xA5) return -2;

        // Filled 32-byte regions must contain real entropy (not all 0xA5, not all 0x00, and distinct).
        bool aChanged = false, aNonZero = false, differ = false;
        for (int i = 4; i < 36; ++i)
        {
            if (a[i] != 0xA5) aChanged = true;
            if (a[i] != 0) aNonZero = true;
            if (a[i] != b[i]) differ = true;
        }
        if (!aChanged || !aNonZero || !differ) return -3;
        if (CryptographicOperations.FixedTimeEquals(a.AsSpan(4, 32), b.AsSpan(4, 32))) return -4;

        // Stack-backed span fill with sentinels.
        Span<byte> stk = stackalloc byte[24];
        for (int i = 0; i < 24; ++i) stk[i] = 0x5A;
        RandomNumberGenerator.Fill(stk.Slice(2, 20));
        if (stk[0] != 0x5A || stk[1] != 0x5A || stk[22] != 0x5A || stk[23] != 0x5A) return -5;
        bool sChanged = false;
        for (int i = 2; i < 22; ++i)
            if (stk[i] != 0x5A) sChanged = true;
        return sChanged ? (x & 7) + 100 : -6;
    }

    public static int GetInt32Deterministic(int x)
    {
        if (RandomNumberGenerator.GetInt32(1) != 0) return -1;
        if (RandomNumberGenerator.GetInt32(7, 8) != 7) return -2;
        if (RandomNumberGenerator.GetInt32(-100, -99) != -100) return -3;
        if (RandomNumberGenerator.GetInt32(int.MinValue, int.MinValue + 1) != int.MinValue) return -4;
        if (RandomNumberGenerator.GetInt32(int.MaxValue - 1, int.MaxValue) != int.MaxValue - 1) return -5;
        int lo = x == int.MaxValue ? int.MaxValue - 1 : x;
        return RandomNumberGenerator.GetInt32(lo, lo + 1);
    }

    public static int GetInt32Ranges(int x)
    {
        // Positive sub-range [10, 20)
        int first = RandomNumberGenerator.GetInt32(10, 20);
        if (first < 10 || first >= 20) return -1;
        bool sawDifferent = false;
        for (int i = 0; i < 32; ++i)
        {
            int v = RandomNumberGenerator.GetInt32(10, 20);
            if (v < 10 || v >= 20) return -2;
            if (v != first) sawDifferent = true;
        }
        if (!sawDifferent) return -3;

        // Non-power-of-two range [0, 3) exercises rejection sampling
        int f3 = RandomNumberGenerator.GetInt32(3);
        if (f3 < 0 || f3 >= 3) return -4;
        bool diff3 = false;
        for (int i = 0; i < 64; ++i)
        {
            int v = RandomNumberGenerator.GetInt32(3);
            if (v < 0 || v >= 3) return -5;
            if (v != f3) diff3 = true;
        }
        if (!diff3) return -6;

        // Negative-to-positive range [-50, 50)
        for (int i = 0; i < 32; ++i)
        {
            int v = RandomNumberGenerator.GetInt32(-50, 50);
            if (v < -50 || v >= 50) return -7;
        }

        // Full-width range [int.MinValue, int.MaxValue)
        for (int i = 0; i < 16; ++i)
        {
            int v = RandomNumberGenerator.GetInt32(int.MinValue, int.MaxValue);
            if (v == int.MaxValue) return -8;
        }
        return (x & 15) + 200;
    }

    public static int GetInt32ExceptionsAndRecovery(int x)
    {
        int hash = 19;
        // 1. Single-arg GetInt32(<=0) -> ArgumentOutOfRangeException(toExclusive, actualValue, message)
        int bad = x <= 0 ? x : -x;
        try
        {
            return RandomNumberGenerator.GetInt32(bad);
        }
        catch (ArgumentOutOfRangeException e)
        {
            if (e.ParamName != "toExclusive") return -1;
            if ((int)e.ActualValue != bad) return -2;
            string msg = e.Message;
            for (int i = 0; i < msg.Length; ++i) hash = unchecked(hash * 31 + msg[i]);
        }

        // 2. Two-arg GetInt32(from >= to) -> ArgumentException(message, ParamName == null)
        int from = x == int.MinValue ? 5 : x;
        int to = x < 0 ? from - 1 : from;
        try
        {
            return RandomNumberGenerator.GetInt32(from, to);
        }
        catch (ArgumentException e)
        {
            if (e.ParamName != null) return -3;
            string msg = e.Message;
            for (int i = 0; i < msg.Length; ++i) hash = unchecked(hash * 31 + msg[i]);
        }

        // 3. Recovery after exceptions in the same invocation
        if (RandomNumberGenerator.GetInt32(42, 43) != 42) return -4;
        int drawn = RandomNumberGenerator.GetInt32(100, 200);
        if (drawn < 100 || drawn >= 200) return -5;
        byte[] tmp = new byte[16];
        RandomNumberGenerator.Fill(tmp);
        CryptographicOperations.ZeroMemory(tmp);
        byte[] zeros = new byte[16];
        if (!CryptographicOperations.FixedTimeEquals(tmp, zeros)) return -6;
        return hash;
    }
}
