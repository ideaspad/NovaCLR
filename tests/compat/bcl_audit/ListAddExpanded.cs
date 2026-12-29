using System;
using System.Collections.Generic;

public static class ListAddExpanded
{
    public static int IntGcRegression(int x)
    {
        var a = new List<int>(4);
        a.Add(123);
        a.Add(~x);
        a.Add(x);
        a.RemoveAt(0);
        a.Capacity = 15;
        GC.Collect();
        if (a.Capacity != 15 || a.Count != 2) return -1;
        return unchecked(a[0] * 3 + a[1]);
    }

    public static int FloatCapacity(int x)
    {
        var list = new List<float>(1);
        float f0 = x == 0 ? -0.0f : (float)(x & 1023) * 0.5f;
        float f1 = float.NaN;
        float f2 = -3.25f;
        list.Add(f0);
        list.Add(f1);
        if (list.Capacity != 2 || list.Count != 2) return -1;
        int ensured = list.EnsureCapacity(10);
        if (ensured < 10 || list.Capacity != ensured) return -2;
        list.Add(f2);
        list.TrimExcess();
        if (list.Capacity != 3 || list.Count != 3) return -3;
        list.Capacity = 6;
        if (list.Capacity != 6) return -4;
        list[2] = 7.75f;
        int b0 = BitConverter.SingleToInt32Bits(list[0]);
        int b1 = BitConverter.SingleToInt32Bits(list[1]);
        int b2 = BitConverter.SingleToInt32Bits(list[2]);
        return unchecked(b0 ^ b1 ^ b2 ^ ensured);
    }

    public static int FloatFaults(int x)
    {
        var list = new List<float>();
        list.Add((float)(x & 255));
        list.Add(2.5f);
        int caught = 0;
        try { list.Capacity = 1; } catch (ArgumentOutOfRangeException) { caught |= 1; }
        try { list.EnsureCapacity(-1); } catch (ArgumentOutOfRangeException) { caught |= 2; }
        try { _ = list[2]; } catch (ArgumentOutOfRangeException) { caught |= 4; }
        try { list[-1] = 1.0f; } catch (ArgumentOutOfRangeException) { caught |= 8; }
        try { _ = new List<float>(-2); } catch (ArgumentOutOfRangeException) { caught |= 16; }
        list.Add(9.0f);
        return caught == 31 && list.Count == 3 ? BitConverter.SingleToInt32Bits(list[2]) : -caught;
    }

    public static int DoubleCapacity(int x)
    {
        var list = new List<double>();
        double d0 = x == 0 ? -0.0 : (double)x + 0.125;
        double d1 = double.NaN;
        double d2 = -1234567890.5;
        list.Add(d0);
        if (list.Capacity != 4 || list.Count != 1) return -1;
        list.Add(d1);
        list.Add(d2);
        int ensured = list.EnsureCapacity(9);
        if (ensured < 9 || list.Capacity != ensured) return -2;
        list.TrimExcess();
        if (list.Capacity != 3) return -3;
        list.Capacity = 5;
        list[2] = 42.75;
        long h = BitConverter.DoubleToInt64Bits(list[0]) ^
                 BitConverter.DoubleToInt64Bits(list[1]) ^
                 BitConverter.DoubleToInt64Bits(list[2]);
        return unchecked((int)(h ^ (h >> 32)) ^ ensured);
    }

    public static int UInt32Growth(int x)
    {
        var list = new List<uint>();
        uint u0 = unchecked((uint)x);
        uint u1 = uint.MaxValue;
        uint u2 = 0x80000001u;
        uint u3 = ~u0;
        uint u4 = 0xCAFEBABEu;
        list.Add(u0);
        list.Add(u1);
        list.Add(u2);
        list.Add(u3);
        if (list.Capacity != 4 || list.Count != 4) return -1;
        list.Add(u4);
        if (list.Capacity != 8 || list.Count != 5) return -2;
        int ensured = list.EnsureCapacity(17);
        if (ensured < 17 || list.Capacity != ensured) return -3;
        list.TrimExcess();
        if (list.Capacity != 5) return -4;
        list.Capacity = 7;
        list[1] = 0xDEADBEEFu;
        int caught = 0;
        try { list.Capacity = 4; } catch (ArgumentOutOfRangeException) { caught |= 1; }
        try { _ = list[5]; } catch (ArgumentOutOfRangeException) { caught |= 2; }
        if (caught != 3) return -5;
        uint acc = list[0] ^ list[1] ^ list[2] ^ list[3] ^ list[4];
        return unchecked((int)acc ^ list.Capacity);
    }

    public static int Int64Growth(int x)
    {
        var list = new List<long>(1);
        long v0 = ((long)x << 33) ^ 0x123456789ABCDEF0L;
        long v1 = long.MinValue;
        long v2 = long.MaxValue;
        long v3 = -1L;
        long v4 = 0x0F0E0D0C0B0A0908L;
        list.Add(v0);
        list.Add(v1);
        if (list.Capacity != 2) return -1;
        list.Add(v2);
        if (list.Capacity != 4) return -2;
        list.Add(v3);
        list.Add(v4);
        if (list.Capacity != 8 || list.Count != 5) return -3;
        int ensured = list.EnsureCapacity(13);
        if (ensured < 13) return -4;
        list.TrimExcess();
        if (list.Capacity != 5) return -5;
        list.Capacity = 6;
        list[3] = 0x55AA55AA11223344L;
        long acc = list[0] ^ list[1] ^ list[2] ^ list[3] ^ list[4];
        return unchecked((int)(acc ^ (acc >> 32)) ^ ensured);
    }

    public static int UInt64Growth(int x)
    {
        var list = new List<ulong>();
        ulong v0 = 0xFEDCBA9876543210UL ^ (ulong)(uint)x;
        ulong v1 = ulong.MaxValue;
        ulong v2 = 1UL << 63;
        ulong v3 = 0UL;
        ulong v4 = 0x0123456789ABCDEFUL;
        list.Add(v0);
        list.Add(v1);
        list.Add(v2);
        list.Add(v3);
        list.Add(v4);
        if (list.Capacity != 8 || list.Count != 5) return -1;
        int ensured = list.EnsureCapacity(11);
        if (ensured < 11) return -2;
        list.TrimExcess();
        if (list.Capacity != 5) return -3;
        int caught = 0;
        try { list.Capacity = 2; } catch (ArgumentOutOfRangeException) { caught |= 1; }
        try { _ = list[-1]; } catch (ArgumentOutOfRangeException) { caught |= 2; }
        if (caught != 3) return -4;
        list[0] = v0 ^ 0xFF00FF00FF00FF00UL;
        ulong acc = list[0] ^ list[1] ^ list[2] ^ list[3] ^ list[4];
        return unchecked((int)(acc ^ (acc >> 32)) ^ ensured);
    }

    public static int StringGrowthGC(int x)
    {
        var list = new List<string>(1);
        string makeA = "A:" + (x & 31).ToString();
        string makeB = "BB:" + ((~x) & 63).ToString();
        string makeC = "CCC:" + ((x ^ 19) & 127).ToString();
        var wrA = new WeakReference(makeA);
        var wrB = new WeakReference(makeB);
        list.Add(makeA);
        list.Add(null);
        list.Add(makeB);
        makeA = null;
        makeB = null;
        GC.Collect();
        if (!wrA.IsAlive || !wrB.IsAlive) return -10;
        list.Add(makeC);
        makeC = null;
        int ensured = list.EnsureCapacity(9);
        GC.Collect();
        if (!wrA.IsAlive || !wrB.IsAlive) return -11;
        list.TrimExcess();
        if (list.Capacity != 4 || list.Count != 4 || list[1] != null) return -1;
        list[0] = "OVER:" + (x & 7).ToString();
        list[1] = "REPL:" + (x & 7).ToString();
        GC.Collect();
        if (wrA.IsAlive || !wrB.IsAlive) return -12;
        int caught = 0;
        try { _ = list[4]; } catch (ArgumentOutOfRangeException) { caught |= 1; }
        try { list.Capacity = 1; } catch (ArgumentOutOfRangeException) { caught |= 2; }
        if (caught != 3) return -2;
        int score = list[0].Length * 1000 + list[1].Length * 100 + list[2].Length * 10 + list[3].Length;
        return unchecked(score ^ (list[0][0] + list[1][0] + list[2][0] + list[3][0]) ^ ensured);
    }

    public static int InterfaceAdd(int x)
    {
        var backing = new List<int>(1);
        IList<int> il = backing;
        il.Add(x);
        il.Add(~x);
        if (il.Count != 2 || backing.Capacity != 2) return -1;
        ICollection<int> col = backing;
        col.Add(x ^ 77);
        if (col.Count != 3 || backing.Capacity != 4) return -2;
        // Coexistence in the same assembly with HashSet<int> and Dictionary<int,int>.Keys.
        var set = new HashSet<int>();
        ICollection<int> setCol = set;
        setCol.Add(x);
        setCol.Add(x);
        if (setCol.Count != 1) return -3;
        var dict = new Dictionary<int, int> { [1] = 2 };
        ICollection<int> keys = dict.Keys;
        int unsupported = 0;
        try { keys.Add(x); } catch (NotSupportedException) { unsupported = 1; }
        if (unsupported != 1) return -4;
        return unchecked(il[0] * 3 + il[1] * 5 + il[2] * 7 + col.Count);
    }

    public static int NullReceivers(int x)
    {
        int caught = 0;
        List<long> nl = null;
        try { nl.Add(x); } catch (NullReferenceException) { caught |= 1; }
        try { nl.EnsureCapacity(4); } catch (NullReferenceException) { caught |= 2; }
        List<string> ns = null;
        try { ns.Add("a"); } catch (NullReferenceException) { caught |= 4; }
        try { ns.TrimExcess(); } catch (NullReferenceException) { caught |= 8; }
        List<double> nd = null;
        try { nd.Capacity = 4; } catch (NullReferenceException) { caught |= 16; }
        IList<int> nil = null;
        try { nil.Add(x); } catch (NullReferenceException) { caught |= 32; }
        List<int> nlist = null;
        ICollection<int> ncol = nlist;
        try { ncol.Add(x); } catch (NullReferenceException) { caught |= 64; }
        return caught == 127 ? (x ^ 127) : -caught;
    }

    public static int Recover(int x) => x ^ 0x5A5A;

    public static void Main()
    {
        if (IntPtr.Size != 8 || Environment.Version.ToString() != "10.0.14")
            throw new InvalidOperationException();
        Console.Error.WriteLine(typeof(object).Assembly.Location);
        int[] inputs = [0, 1, -1, int.MinValue, int.MaxValue];
        Converter<int, int>[] cases =
        [
            IntGcRegression,
            FloatCapacity,
            FloatFaults,
            DoubleCapacity,
            UInt32Growth,
            Int64Growth,
            UInt64Growth,
            StringGrowthGC,
            InterfaceAdd,
            NullReceivers,
            Recover,
        ];
        foreach (var fn in cases)
            Console.WriteLine($"ListAddExpanded\t{fn.Method.Name}\t" + string.Join("\t", Array.ConvertAll(inputs, fn)));
    }
}
