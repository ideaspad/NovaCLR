using System;
using System.Runtime.CompilerServices;

public static class SliceArrays
{
    public static int Copy(int x)
    {
        var a = new int[8];
        int start = 1 + (x & 3);
        a[start] = x;
        a[6] = ~x;
        var part = a[start..^1];
        a[6] = 11;
        int first = part[0];
        part[0] = 31;
        GC.Collect();
        return unchecked(first * 19 + a[start] + 7 * part[^1] + 17 * part.Length + a[6]);
    }

    public static int Backwards(int x)
    {
        var data = new int[9];
        data[3] = x;
        data[7] = 77;
        Range slice = ^6..^1;
        var a = RuntimeHelpers.GetSubArray(data, slice);
        var b = data[slice];
        a[0] = ~x;
        b[^1] = 4;
        return unchecked(a[0] + b[0] * 3 + a[^1] * 29 + data[3] + data[7]);
    }

    public static int Whole(int x)
    {
        var data = new int[32];
        data[0] = x;
        data[31] = x ^ 5;
        var copy = data[..];
        copy[31] = 8;
        data[0] = 6;
        return copy == data ? -1 : unchecked(copy[0] * 5 ^ data[^1] ^ copy[^1]);
    }

    public static int Empty(int x)
    {
        var values = new byte[8];
        int n = x & 7;
        var a = values[n..n];
        var b = values[^0..];
        var c = Array.Empty<byte>();
        GC.Collect();
        return (a == b ? 1 : 0) | (b == c ? 2 : 0) | (a.Length << 4);
    }

    public static int EmptyInput(int x)
    {
        var empty = new int[0];
        var a = empty[..];
        var b = empty[^0..^0];
        var c = Array.Empty<int>()[..];
        GC.Collect();
        return (a == b ? 1 : 0) | (a == empty ? 2 : 0) | (b == Array.Empty<int>() ? 4 : 0) |
               (c == Array.Empty<int>() ? 8 : 0);
    }

    public static int Roots(int x)
    {
        var ints = new int[6];
        var uints = new uint[6];
        ints[2] = x;
        ints[4] = x ^ 0x5a5a;
        uints[1] = unchecked((uint)~x);
        uints[3] = 0x80000013u;
        var si = ints[2..^1];
        var su = uints[1..4];
        var ei = ints[3..3];
        var eu = uints[3..3];
        ints = null;
        uints = null;
        for (int i = 0; i < 8; i++)
        {
            var garbage = new int[16];
            garbage[0] = i ^ x;
        }
        GC.Collect();
        int flags = (ei == Array.Empty<int>() ? 1 : 0) | (eu == Array.Empty<uint>() ? 2 : 0);
        return unchecked(si[0] * 3 + si[2] * 5 + (int)su[0] * 7 + (int)su[2] + flags * 101);
    }

    public static int Invalid(int x)
    {
        var data = new int[5];
        data[2] = x;
        try { return data[4..2].Length; }
        catch (ArgumentOutOfRangeException ex)
        {
            return ex.ParamName == "length" ? data[2..^1][0] ^ 41 : 10;
        }
    }

    public static int PastEnd(int x)
    {
        var source = new byte[3];
        try { return source[^4..^0].Length; }
        catch (ArgumentOutOfRangeException ex) { return ex.ParamName == "length" ? x ^ 47 : 12; }
    }

    public static int OverflowEnd(int x)
    {
        var data = new int[5];
        data[1] = x;
        try { return data[0..6].Length; }
        catch (ArgumentOutOfRangeException ex)
        {
            return ex.ParamName == "length" ? data[1..2][0] ^ 59 : 14;
        }
    }

    public static int NullFirst(int x)
    {
        int[] data = null;
        try { return data[6..2].Length; }
        catch (ArgumentNullException ex) { return ex.ParamName == "array" ? x ^ 53 : 13; }
        catch (ArgumentOutOfRangeException) { return 17; }
    }

    public static int Char(int x)
    {
        var data = new char[24];
        data[5] = unchecked((char)x);
        data[6] = '\0';
        data[7] = '\ud800';
        data[20] = unchecked((char)~x);
        var a = data[5..^3];
        var empty = data[5..5];
        data[5] = 'Z';
        a[^1] = '\u000b';
        return unchecked((int)a[0] * 29 + (int)a[1] * 13 + (int)a[2] * 7 +
                         (int)data[20] * 3 + (int)a[^1] + a.Length * 23 +
                         (empty == Array.Empty<char>() ? 97 : 0));
    }

    public static int Byte(int x)
    {
        var data = new byte[24];
        data[5] = unchecked((byte)x);
        data[20] = unchecked((byte)~x);
        var a = data[5..^3];
        data[5] = 42;
        a[^1] = 11;
        return unchecked((int)a[0] * 29 + (int)data[20] * 3 + (int)a[^1] + a.Length * 23);
    }

    public static int SignedByte(int x)
    {
        var data = new sbyte[24];
        data[5] = unchecked((sbyte)x);
        data[20] = unchecked((sbyte)~x);
        var a = data[5..^3];
        data[5] = 42;
        a[^1] = 11;
        return unchecked((int)a[0] * 29 + (int)data[20] * 3 + (int)a[^1] + a.Length * 23);
    }

    public static int Short(int x)
    {
        var data = new short[24];
        data[5] = unchecked((short)x);
        data[20] = unchecked((short)~x);
        var a = data[5..^3];
        data[5] = 42;
        a[^1] = 11;
        return unchecked((int)a[0] * 29 + (int)data[20] * 3 + (int)a[^1] + a.Length * 23);
    }

    public static int UnsignedShort(int x)
    {
        var data = new ushort[24];
        data[5] = unchecked((ushort)x);
        data[20] = unchecked((ushort)~x);
        var a = data[5..^3];
        data[5] = 42;
        a[^1] = 11;
        return unchecked((int)a[0] * 29 + (int)data[20] * 3 + (int)a[^1] + a.Length * 23);
    }

    public static int Unsigned(int x)
    {
        var data = new uint[24];
        data[5] = unchecked((uint)x);
        data[20] = unchecked((uint)~x);
        var a = data[5..^3];
        data[5] = 42;
        a[^1] = 11;
        GC.Collect();
        return unchecked((int)a[0] * 29 + (int)data[20] * 3 + (int)a[^1] + a.Length * 23);
    }

    public static int Long(int x)
    {
        var data = new long[24];
        data[5] = (((long)x) << 33) ^ ~x;
        data[20] = unchecked((long)~x);
        var a = data[5..^3];
        data[5] = 42;
        a[^1] = 11;
        long v = a[0];
        return unchecked((int)(v ^ (v >> 32)) * 29 + (int)data[20] * 3 + (int)a[^1] + a.Length * 23);
    }

    public static int UnsignedLong(int x)
    {
        var data = new ulong[24];
        data[5] = (unchecked((ulong)(uint)x) << 33) | unchecked((uint)~x);
        data[20] = unchecked((ulong)~x);
        var a = data[5..^3];
        data[5] = 42;
        a[^1] = 11;
        ulong v = a[0];
        return unchecked((int)(v ^ (v >> 32)) * 29 + (int)data[20] * 3 + (int)a[^1] + a.Length * 23);
    }

    public static int Double(int x)
    {
        var data = new double[24];
        data[5] = x == 0 ? -0.0 : x == -1 ? double.NaN : x == 1 ? double.Epsilon : (double)x;
        data[20] = unchecked((double)~x);
        var a = data[5..^3];
        data[5] = 42.0;
        a[^1] = 11.0;
        long bits = BitConverter.DoubleToInt64Bits(a[0]);
        return unchecked((int)(bits ^ (bits >> 32)) * 29 + (int)data[20] * 3 + (int)a[^1] + a.Length * 23);
    }

    private static T[] Sub<T>(T[] source) => source[^3..^1];

    private static class Box<T>
    {
        public static T[] Slice(T[] source) => source[1..^1];
    }

    public static int Closed(int x)
    {
        int[] a = new int[4];
        byte[] b = new byte[5];
        char[] c = new char[5];
        a[1] = x;
        b[2] = unchecked((byte)~x);
        c[2] = unchecked((char)(x ^ 0xd801));
        int[] p = Sub(a);
        byte[] q = Sub(b);
        char[] r = Sub(c);
        return unchecked(p[0] * 7 + q[0] * 17 + r[0] * 13 + Sub(a)[0]);
    }

    public static int ClosedOwner(int x)
    {
        short[] s = new short[5];
        double[] d = new double[5];
        s[1] = unchecked((short)x);
        d[1] = x == 0 ? -0.0 : (double)x;
        short[] ps = Box<short>.Slice(s);
        double[] pd = Box<double>.Slice(d);
        long db = BitConverter.DoubleToInt64Bits(pd[0]);
        return unchecked(ps[0] * 11 + (int)(db ^ (db >> 32)) + ps.Length * 31 + pd.Length * 37);
    }

    public static int IndexOnly(int x)
    {
        var data = new int[4];
        data[1] = x;
        return unchecked(data[^3] ^ 71);
    }

    public static void Main()
    {
        foreach (string name in new[] { nameof(Copy), nameof(Backwards), nameof(Whole), nameof(Empty),
                                        nameof(EmptyInput), nameof(Roots), nameof(Invalid), nameof(PastEnd),
                                        nameof(OverflowEnd), nameof(NullFirst), nameof(Char), nameof(Byte),
                                        nameof(SignedByte), nameof(Short), nameof(UnsignedShort), nameof(Unsigned),
                                        nameof(Long), nameof(UnsignedLong), nameof(Double), nameof(Closed),
                                        nameof(ClosedOwner), nameof(IndexOnly) })
        {
            var method = typeof(SliceArrays).GetMethod(name)!.CreateDelegate<Func<int, int>>();
            Console.Write("SliceArrays\t" + name);
            foreach (int x in new[] { 0, 1, -1, int.MinValue, int.MaxValue })
                Console.Write("\t" + method(x));
            Console.WriteLine();
        }
    }
}
