public static class ArrayInitializer32Cases
{
    public static int ByteTable(int x)
    {
        byte[] data = { 239, 187, 191, 91, 49, 50, 51, 93 };
        int i = x & 7;
        int before = data[i];
        data[i] = unchecked((byte)x);
        return before + 257 * data[i] + data[i ^ 7];
    }

    public static int OddByteTable(int x)
    {
        byte[] data = { 0, 127, 128, 255, 1, 2, 222 };
        return data[(x & 3) + 3] * 257 + data[x & 3];
    }

    public static int LongTable(int x)
    {
        long[] data = { long.MinValue, 0x0102030405060708L, -353868127177L, long.MaxValue };
        long item = data[x & 3];
        return unchecked((int)(item ^ (item >> 32)));
    }

    public static int CharTable(int x)
    {
        char[] data = { '\0', '\uD800', '\uDC00', '\uFFFF', '\u0102' };
        int i = x & 3;
        return data[i] ^ data[i + 1] << 16;
    }

    public static int SharedRva(int x)
    {
        byte[] a = { 17, 0, 0, 0, 18, 0, 0, 0, 19, 0, 0, 0, 20, 0, 0, 0 };
        int[] b = { 17, 18, 19, 20 };
        int i = x & 3;
        a[4 * i] = unchecked((byte)x);
        return unchecked(b[i] + a[4 * i] + b[i ^ 3] * 257);
    }
}
