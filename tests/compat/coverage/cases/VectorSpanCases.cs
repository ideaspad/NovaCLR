using System;
using System.Numerics;

public static class VectorSpanCases
{
    public static int CopyInt32(int x)
    {
        int count = Vector<int>.Count;
        int[] cells = new int[20];
        cells[0] = 67;
        cells[count + 1] = 71;
        Vector<int> v = new Vector<int>(x);
        v.CopyTo(new Span<int>(cells, 1, count));
        return unchecked(count + cells[0] + 3 * cells[1] + 5 * cells[count] + 7 * cells[count + 1]);
    }

    public static int CopyInt64(int x)
    {
        int count = Vector<long>.Count;
        long[] cells = new long[12];
        cells[0] = 67;
        cells[count + 1] = 71;
        var value = unchecked(((long)x << 32) | 0x71234567L);
        Vector<long> v = new Vector<long>(value);
        v.CopyTo(new Span<long>(cells, 1, count));
        return unchecked(count + (int)cells[0] + 3 * (int)cells[1] + 5 * (int)(cells[count] >> 32)
                       + 7 * (int)cells[count + 1]);
    }

    public static int TryCopyInt64(int x)
    {
        int count = Vector<long>.Count;
        long[] cells = new long[12];
        cells[1] = 83;
        Vector<long> v = new Vector<long>(x);
        if (v.TryCopyTo(new Span<long>(cells, 1, count - 1))) return 61;
        if (cells[1] != 83) return 67;
        if (!v.TryCopyTo(new Span<long>(cells, 1, count))) return 73;
        return unchecked(count + (int)cells[1] + 3 * (int)cells[count]);
    }

    public static int TryCopyUInt32(int x)
    {
        int count = Vector<uint>.Count;
        uint[] cells = new uint[20];
        cells[0] = 53;
        cells[count + 1] = 59;
        Vector<uint> v = new Vector<uint>(unchecked((uint)x));
        if (!v.TryCopyTo(new Span<uint>(cells, 1, count))) return -1;
        return unchecked(count + (int)cells[0] + 3 * (int)cells[1] + 5 * (int)cells[count]
                       + 7 * (int)cells[count + 1]);
    }

    public static int ShortInt64(int x)
    {
        var cells = new long[12];
        cells[1] = x;
        var v = new Vector<long>(53L);
        try
        {
            v.CopyTo(new Span<long>(cells, 1, Vector<long>.Count - 1));
            return 0;
        }
        catch (ArgumentException)
        {
            return unchecked((int)cells[1] + 97);
        }
    }

    public static int CopyDoubleBits(int x)
    {
        int count = Vector<double>.Count;
        var cells = new double[12];
        long bits = x == 0 ? long.MinValue : 0x7ff8000000000000L | (uint)x;
        var v = new Vector<double>(BitConverter.Int64BitsToDouble(bits));
        v.CopyTo(new Span<double>(cells, 1, count));
        return unchecked((int)BitConverter.DoubleToInt64Bits(cells[1]) +
                         (int)(BitConverter.DoubleToInt64Bits(cells[count]) >> 32) + count);
    }

    public static int CopyUInt64(int x)
    {
        int count = Vector<ulong>.Count;
        var cells = new ulong[12];
        var v = new Vector<ulong>(0x8142434400000000UL | (uint)x);
        if (!v.TryCopyTo(new Span<ulong>(cells, 1, count))) return -1;
        return unchecked((int)cells[1] + (int)(cells[count] >> 32) + count);
    }

    public static int CopyInt16(int x)
    {
        int count = Vector<short>.Count;
        var cells = new short[20];
        new Vector<short>(unchecked((short)x)).CopyTo(new Span<short>(cells, 1, count));
        return cells[1] + 3 * cells[count] + count;
    }

    public static int CopyUInt16(int x)
    {
        int count = Vector<ushort>.Count;
        var cells = new ushort[20];
        if (!new Vector<ushort>(unchecked((ushort)x)).TryCopyTo(new Span<ushort>(cells, 1, count))) return -1;
        return cells[1] + 3 * cells[count] + count;
    }

    public static int CopySByte(int x)
    {
        int count = Vector<sbyte>.Count;
        var cells = new sbyte[36];
        new Vector<sbyte>(unchecked((sbyte)x)).CopyTo(new Span<sbyte>(cells, 1, count));
        return cells[1] + 3 * cells[count] + count;
    }
}
