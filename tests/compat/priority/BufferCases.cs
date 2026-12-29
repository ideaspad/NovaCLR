#nullable disable
using System;

public static class BufferCases
{
    public static int ByteAccess(int x)
    {
        int[] a = new int[2];
        a[0] = x;
        a[1] = ~x;
        Buffer.SetByte(a, 2, (byte)(x ^ 59));
        Buffer.SetByte(a, 4, Buffer.GetByte(a, 1));
        return unchecked(a[0] + 7 * a[1] + Buffer.ByteLength(a));
    }

    public static int CrossType(int x)
    {
        int[] a = new int[2];
        a[0] = x;
        a[1] = ~x;
        byte[] bytes = new byte[10];
        char[] units = new char[5];
        long[] wide = new long[2];
        Buffer.BlockCopy(a, 0, bytes, 1, 8);
        Buffer.BlockCopy(bytes, 0, units, 0, 10);
        Buffer.BlockCopy(units, 1, wide, 5, 8);
        Buffer.SetByte(wide, 7, (byte)(x ^ 91));
        return unchecked((int)(wide[0] >> 32) + 5 * (int)wide[1] + 7 * units[2] +
                         11 * bytes[1] + 13 * Buffer.ByteLength(wide) + Buffer.GetByte(wide, 8));
    }

    public static int Overlap(int x)
    {
        int[] a = new int[3];
        a[0] = x;
        a[1] = ~x;
        a[2] = 0x12345678;
        Buffer.BlockCopy(a, 0, a, 3, 9);
        Buffer.BlockCopy(a, 2, a, 0, 7);
        Buffer.BlockCopy(a, 12, a, 12, 0);
        return unchecked(a[0] + 3 * a[1] + 5 * a[2]);
    }

    public static int InvalidBuffer(int x)
    {
        int[] a = new int[1];
        a[0] = x;
        int value = 0;
        try { Buffer.ByteLength(null); } catch (ArgumentNullException) { value |= 1; }
        try { Buffer.GetByte(a, -1); } catch (ArgumentOutOfRangeException) { value |= 2; }
        try { Buffer.SetByte(a, 4, 37); } catch (ArgumentOutOfRangeException) { value |= 4; }
        try { Buffer.BlockCopy(a, -1, a, 0, 1); } catch (ArgumentOutOfRangeException) { value |= 8; }
        try { Buffer.BlockCopy(a, 1, a, 0, int.MaxValue); } catch (ArgumentException) { value |= 16; }
        try { Buffer.BlockCopy(a, 1, null, -1, 4); } catch (ArgumentNullException) { value |= 32; }
        return value ^ a[0];
    }

    public static unsafe int StackCopy(int x)
    {
        int* a = stackalloc int[4];
        int* b = stackalloc int[2];
        a[0] = x;
        a[1] = ~x;
        a[2] = 0x12345678;
        a[3] = 0;
        Buffer.MemoryCopy(a, a + 1, 12L, 12L);
        Buffer.MemoryCopy(a + 2, b, 8UL, 8UL);
        return unchecked(a[1] + 3 * b[0] + 5 * b[1]);
    }

    public static int LongIndices(int x)
    {
        long[] size = new long[1];
        size[0] = 2;
        int[] a = (int[])Array.CreateInstance(TypedReference.GetTargetType(__makeref(x)), size);
        size[0] = 1;
        a.SetValue(x, size);
        int value = (int)a.GetValue(size);
        size[0] = 0;
        a.SetValue(~x, size);
        return unchecked(value + 3 * a[0] + a.Length + size.Length);
    }

    public static int LongBounds(int x)
    {
        int[] a = new int[1];
        long[] index = new long[1];
        index[0] = (1L << 32) + 2;
        int value = x;
        try { a.GetValue(index); } catch (ArgumentOutOfRangeException) { value ^= 1; }
        try { a.SetValue(x, new long[0]); } catch (ArgumentException) { value ^= 2; }
        try { a.GetValue((long[])null); } catch (ArgumentNullException) { value ^= 4; }
        try { Array.CreateInstance(TypedReference.GetTargetType(__makeref(x)), index); }
        catch (ArgumentOutOfRangeException) { value ^= 8; }
        try { _ = index[1]; } catch (IndexOutOfRangeException) { value ^= 16; }
        return value;
    }

    public static int Matrix(int x)
    {
        Array a = Array.CreateInstance(TypedReference.GetTargetType(__makeref(x)), 3, 4);
        Array b = Array.CreateInstance(TypedReference.GetTargetType(__makeref(x)), 2, 3, 4);
        a.SetValue(x, 2, 1);
        b.SetValue(~x, 1, 2, 1);
        int[] at = new int[2];
        at[0] = 2;
        at[1] = 1;
        long[] other = new long[3];
        other[0] = 1;
        other[1] = 2;
        other[2] = 1;
        return unchecked((int)a.GetValue(at) + 3 * (int)b.GetValue(other) +
                         (int)b.GetValue(0, 2, 1) + 5 * a.Length + 7 * (int)b.LongLength +
                         a.Rank + b.Rank + a.GetLength(0) + b.GetUpperBound(2));
    }

    public static int MatrixBounds(int x)
    {
        Array a = Array.CreateInstance(TypedReference.GetTargetType(__makeref(x)), 2, 0);
        int result = x ^ a.GetUpperBound(1);
        try { a.GetValue(0, 0); } catch (IndexOutOfRangeException) { result ^= 1; }
        try { a.SetValue(x, 1); } catch (ArgumentException) { result ^= 2; }
        try { a.GetLength(2); } catch (IndexOutOfRangeException) { result ^= 4; }
        try { Array.CreateInstance(TypedReference.GetTargetType(__makeref(x)), 2, -1); }
        catch (ArgumentOutOfRangeException) { result ^= 8; }
        return result;
    }

    public static int ReadOnly(int x)
    {
        int[] a = new int[3];
        var view = Array.AsReadOnly(a);
        a[1] = x;
        int[] copy = new int[4];
        view.CopyTo(copy, 1);
        a[1] = ~x;
        return unchecked(copy[2] + 3 * view[1] + 5 * view.Count + 7 * view.IndexOf(~x) +
                         (view.Contains(~x) ? 11 : 0));
    }

    public static int Enumerate(int x)
    {
        int[] a = new int[3];
        var iter = a.GetEnumerator();
        int value = 0;
        try { _ = iter.Current; } catch (InvalidOperationException) { value |= 1; }
        a[1] = x;
        a[2] = ~x;
        while (iter.MoveNext()) value = unchecked(31 * value + (int)iter.Current);
        try { _ = iter.Current; } catch (InvalidOperationException) { value ^= 2; }
        iter.Reset();
        a[0] = x;
        return iter.MoveNext() ? value ^ (int)iter.Current : 0;
    }
}
