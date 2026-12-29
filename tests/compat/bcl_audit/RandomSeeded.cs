using System;
using System.Runtime.CompilerServices;
using System.Runtime.InteropServices;

public static class RandomSeeded
{
    [MethodImpl(MethodImplOptions.NoInlining)]
    private static Random CreateSeeded(int seed) => new Random(seed);

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static int PullThree(Random r)
    {
        int a = r.Next();
        int b = r.Next(1000);
        int c = r.Next(-500, 500);
        return unchecked(a * 3 ^ b * 7 ^ c * 11);
    }

    public static int EdgeSeeds(int x)
    {
        int[] seeds = [0, 1, -1, int.MinValue, int.MaxValue, x, ~x];
        int acc = 0;
        for (int i = 0; i < seeds.Length; i++)
        {
            var r = new Random(seeds[i]);
            int v1 = r.Next();
            int v2 = r.Next();
            int v3 = r.Next(100);
            acc = unchecked((acc * 31) ^ v1 ^ (v2 << 1) ^ v3);
        }
        return acc;
    }

    public static int IntRanges(int x)
    {
        var r = new Random(x ^ 0x13579BDF);
        int a = r.Next(0);
        int b = r.Next(1);
        int c = r.Next(int.MaxValue);
        int d = r.Next(42, 42);
        int e = r.Next(-100, -100);
        int f = r.Next(-50, 50);
        // Large range (> Int32.MaxValue) exercises CompatPrng.GetSampleForLargeRange.
        int g = r.Next(int.MinValue, int.MaxValue);
        int h = r.Next(-2000000000, 2000000000);
        if (a != 0 || b != 0 || d != 42 || e != -100) return -1;
        return unchecked(c ^ g ^ (h * 3) ^ (f * 17));
    }

    public static int Int64Ranges(int x)
    {
        var r = new Random(x ^ 0x2468ACE0);
        long a = r.NextInt64();
        long b = r.NextInt64(0);
        long c = r.NextInt64(1);
        long d = r.NextInt64(1L << 40);          // exact power of 2 (PopCount == 1)
        long e = r.NextInt64((1L << 40) + 123);  // non-power of 2 (PopCount > 1, Log2Ceiling + 1)
        long f = r.NextInt64(long.MaxValue);
        long g = r.NextInt64(-999L, -999L);
        long h = r.NextInt64(-10L, -9L);
        long k = r.NextInt64(long.MinValue, long.MaxValue);
        long m = r.NextInt64(-1_000_000_000_000L, 1_000_000_000_000L);
        if (a < 0 || b != 0 || c != 0 || g != -999L || h != -10L) return -1;
        long acc = a ^ d ^ e ^ f ^ k ^ m;
        return unchecked((int)(acc ^ (acc >> 32)));
    }

    public static int FloatingBits(int x)
    {
        var r = new Random(unchecked(x * 1103515245 + 12345));
        long dAcc = 0;
        int fAcc = 0;
        for (int i = 0; i < 6; i++)
        {
            double d = r.NextDouble();
            float f = r.NextSingle();
            if (d < 0.0 || d >= 1.0 || f < 0.0f || f >= 1.0f) return -1;
            dAcc ^= BitConverter.DoubleToInt64Bits(d) * (i + 1);
            fAcc = unchecked(fAcc * 31 ^ BitConverter.SingleToInt32Bits(f));
        }
        return unchecked((int)(dAcc ^ (dAcc >> 32)) ^ fAcc);
    }

    public static int BytesArrayAndSpan(int x)
    {
        var r1 = new Random(x ^ 0x55AA33CC);
        var r2 = new Random(x ^ 0x55AA33CC);

        byte[] empty = new byte[0];
        r1.NextBytes(empty);
        r2.NextBytes(Span<byte>.Empty);

        byte[] buf1 = new byte[37];
        r1.NextBytes(buf1);

        byte[] backing = new byte[45];
        backing[0] = 0xAA;
        backing[44] = 0xBB;
        r2.NextBytes(backing.AsSpan(4, 37));
        if (backing[0] != 0xAA || backing[44] != 0xBB) return -1;

        uint h = 2166136261u;
        for (int i = 0; i < 37; i++)
        {
            if (buf1[i] != backing[4 + i]) return -2;
            h = unchecked((h ^ buf1[i]) * 16777619u);
        }

        // Stackalloc Span<byte> parity against byte[] on a fresh matching seed.
        var r3 = new Random(~x);
        var r4 = new Random(~x);
        Span<byte> stackBuf = stackalloc byte[29];
        byte[] heapBuf = new byte[29];
        r3.NextBytes(stackBuf);
        r4.NextBytes(heapBuf);
        for (int i = 0; i < 29; i++)
        {
            if (stackBuf[i] != heapBuf[i]) return -3;
            h = unchecked((h ^ stackBuf[i]) * 16777619u);
        }
        return unchecked((int)h);
    }

    public static int DeterminismInterleaved(int x)
    {
        var a1 = CreateSeeded(x);
        var b = CreateSeeded(x ^ 0x7F7F7F7F);
        var a2 = CreateSeeded(x);
        if (ReferenceEquals(a1, a2) || !ReferenceEquals(a1, a1)) return -1;

        int sum = 0;
        for (int i = 0; i < 5; i++)
        {
            int p1 = PullThree(a1);
            int noise = b.Next() ^ (int)b.NextInt64(10000);
            int p2 = PullThree(a2);
            if (p1 != p2) return -2;
            sum = unchecked(sum * 17 ^ p1 ^ noise);
        }
        return sum;
    }

    public static int ValidationFaults(int x)
    {
        var r = new Random(x);
        var shadow = new Random(x);
        int caught = 0;

        try { _ = r.Next(-1); }
        catch (ArgumentOutOfRangeException ex)
        {
            if (ex.ParamName == "maxValue" &&
                ex.Message.Contains("must be a non-negative value") &&
                ex.Message.Contains("Actual value was -1."))
                caught |= 1;
        }

        try { _ = r.Next(int.MinValue); }
        catch (ArgumentOutOfRangeException ex)
        {
            if (ex.ParamName == "maxValue" && ex.Message.Contains("-2147483648")) caught |= 2;
        }

        try { _ = r.Next(10, 5); }
        catch (ArgumentOutOfRangeException ex)
        {
            if (ex.ParamName == "minValue" &&
                ex.Message.Contains("'minValue' cannot be greater than maxValue."))
                caught |= 4;
        }

        try { _ = r.Next(0, -1); }
        catch (ArgumentOutOfRangeException ex) { if (ex.ParamName == "minValue") caught |= 8; }

        try { _ = r.NextInt64(-1L); }
        catch (ArgumentOutOfRangeException ex)
        {
            if (ex.ParamName == "maxValue" &&
                ex.Message.Contains("must be a non-negative value") &&
                ex.Message.Contains("Actual value was -1."))
                caught |= 16;
        }

        try { _ = r.NextInt64(long.MinValue); }
        catch (ArgumentOutOfRangeException ex)
        {
            if (ex.ParamName == "maxValue" && ex.Message.Contains("-9223372036854775808")) caught |= 32;
        }

        try { _ = r.NextInt64(100L, 99L); }
        catch (ArgumentOutOfRangeException ex)
        {
            if (ex.ParamName == "minValue" &&
                ex.Message.Contains("'minValue' cannot be greater than maxValue."))
                caught |= 64;
        }

        try { r.NextBytes((byte[])null); }
        catch (ArgumentNullException ex)
        {
            if (ex.ParamName == "buffer" && ex.Message.Contains("Value cannot be null.")) caught |= 128;
        }

        Random missing = null;
        try { _ = missing.Next(); } catch (NullReferenceException) { caught |= 256; }
        try { missing.NextBytes(new byte[4]); } catch (NullReferenceException) { caught |= 512; }

        if (caught != 1023) return -caught;

        // State must be completely untouched by all failed validation calls.
        int v1 = r.Next();
        int s1 = shadow.Next();
        long v2 = r.NextInt64(1000000L);
        long s2 = shadow.NextInt64(1000000L);
        if (v1 != s1 || v2 != s2) return -9999;
        return unchecked(v1 ^ (int)v2 ^ caught);
    }

    public static int GcLifetime(int x)
    {
        var live = CreateSeeded(x ^ 999);
        var dead = CreateSeeded(x ^ 111);
        var shadow = new Random(x ^ 999);

        int before = live.Next();
        if (before != shadow.Next()) return -1;

        var wrLive = new WeakReference(live);
        var wrDead = new WeakReference(dead);
        dead = null;
        GC.Collect();

        if (!wrLive.IsAlive || wrDead.IsAlive) return -2;
        if (!ReferenceEquals(wrLive.Target, live) || wrDead.Target != null) return -4;
        if (GC.GetGeneration(live) < 0) return -5;
        var handle = GCHandle.Alloc(live);
        bool sameHandle = ReferenceEquals(handle.Target, live);
        handle.Free();
        if (!sameHandle) return -6;
        int after = live.Next();
        int expected = shadow.Next();
        if (after != expected) return -3;
        GC.KeepAlive(live);
        return unchecked(before ^ (after * 5));
    }

    public static int Recover(int x) => x ^ 0x3C3C;

    public static void Main()
    {
        if (IntPtr.Size != 8 || Environment.Version.ToString() != "10.0.14")
            throw new InvalidOperationException();
        Console.Error.WriteLine(typeof(object).Assembly.Location);
        int[] inputs = [0, 1, -1, int.MinValue, int.MaxValue];
        Converter<int, int>[] cases =
        [
            EdgeSeeds,
            IntRanges,
            Int64Ranges,
            FloatingBits,
            BytesArrayAndSpan,
            DeterminismInterleaved,
            ValidationFaults,
            GcLifetime,
            Recover,
        ];
        foreach (var fn in cases)
            Console.WriteLine($"RandomSeeded\t{fn.Method.Name}\t" + string.Join("\t", Array.ConvertAll(inputs, fn)));
    }
}
