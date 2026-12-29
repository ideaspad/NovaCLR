using System;
using System.Security.Cryptography;

public static class Security23Cases
{
    public static int ClearSlice(int x)
    {
        byte[] data = new byte[37];
        for (int i = 0; i < data.Length; ++i)
            data[i] = unchecked((byte)(i + x + 7));
        Span<byte> view = data;
        CryptographicOperations.ZeroMemory(view.Slice(2, 33));
        int hash = 17;
        for (int i = 0; i < data.Length; ++i) hash = unchecked(hash * 31 + data[i]);
        return hash;
    }

    public static int ClearAliased(int x)
    {
        Memory<byte> region = new byte[12];
        region.Span.Fill(175);
        ReadOnlyMemory<byte> other = region.Slice(2, 8);
        CryptographicOperations.ZeroMemory(region.Slice(3, 5).Span);
        int value = x;
        for (int i = 0; i < other.Length; ++i) value = unchecked(value * 17 + other.Span[i]);
        return value;
    }

    public static int Empty(int x)
    {
        byte[] data = new byte[1];
        data[0] = unchecked((byte)(x + 20));
        Span<byte> all = data;
        Span<byte> empty = default;
        CryptographicOperations.ZeroMemory(empty);
        CryptographicOperations.ZeroMemory(all.Slice(1));
        if (!CryptographicOperations.FixedTimeEquals(default, all.Slice(1))) return -1;
        if (CryptographicOperations.FixedTimeEquals(all, empty)) return -2;
        return data[0];
    }

    public static int Equality(int x)
    {
        byte[] a = new byte[65];
        byte[] b = new byte[65];
        for (int i = 0; i < a.Length; ++i) a[i] = b[i] = unchecked((byte)(x + i));
        if (!CryptographicOperations.FixedTimeEquals(a, b)) return -1;
        int result = x;
        for (int i = 0; i < a.Length; i += 16)
        {
            b[i] ^= 128;
            if (CryptographicOperations.FixedTimeEquals(a, b)) return -2;
            result = unchecked(result * 31 + b[i]);
            b[i] ^= 128;
        }
        CryptographicOperations.ZeroMemory(a);
        if (CryptographicOperations.FixedTimeEquals(a, b)) return -3;
        CryptographicOperations.ZeroMemory(b);
        return CryptographicOperations.FixedTimeEquals(a, b) ? result : -4;
    }

    public static int Overlap(int x)
    {
        byte[] data = new byte[15];
        ReadOnlySpan<byte> view = data;
        if (!CryptographicOperations.FixedTimeEquals(view.Slice(0, 9), view.Slice(6))) return -1;
        data[7] = unchecked((byte)(x | 1));
        if (CryptographicOperations.FixedTimeEquals(view.Slice(0, 9), view.Slice(6))) return -2;
        if (CryptographicOperations.FixedTimeEquals(view, view.Slice(1))) return -3;
        return CryptographicOperations.FixedTimeEquals(view, view) ? data[7] : -4;
    }

    public static int ByteAddressBounds(int x)
    {
        var data = new byte[3];
        int index = x & 3;
        try
        {
            data[index] ^= 204;
            data[index + 3] ^= 1;
            return -1;
        }
        catch (IndexOutOfRangeException)
        {
            return data[0] + data[1] * 3 + data[2] * 7 + x;
        }
    }

    public static int ByteAddressNull(int x)
    {
        byte[] data = null;
        try
        {
            data[0] ^= 73;
            return -1;
        }
        catch (NullReferenceException)
        {
            return x ^ 91;
        }
    }
}
