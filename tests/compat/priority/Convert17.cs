#nullable disable
using System;
using System.Globalization;

public static class Convert17Cases
{
    private static int Hash(string s)
    {
        if (s == null) return -1;
        int h = s.Length;
        for (int i = 0; i < s.Length; ++i) h = unchecked(h * 31 + s[i]);
        return h;
    }

    private static int Bytes(byte[] bytes)
    {
        int h = bytes.Length;
        for (int i = 0; i < bytes.Length; ++i) h = unchecked(h * 37 + bytes[i]);
        return h;
    }

    // Exercise the complete supported scalar cross-product with the same
    // in-range magnitude. Exceptional conversions are tested separately.
    public static int ToBoolean(int x)
    {
        int v = x & 63;
        int h = 0;
        h = unchecked(h * 31 + (Convert.ToBoolean(v != 0) ? 1 : 0));
        h = unchecked(h * 31 + (Convert.ToBoolean((sbyte)v) ? 1 : 0));
        h = unchecked(h * 31 + (Convert.ToBoolean((byte)v) ? 1 : 0));
        h = unchecked(h * 31 + (Convert.ToBoolean((short)v) ? 1 : 0));
        h = unchecked(h * 31 + (Convert.ToBoolean((ushort)v) ? 1 : 0));
        h = unchecked(h * 31 + (Convert.ToBoolean(v) ? 1 : 0));
        h = unchecked(h * 31 + (Convert.ToBoolean((uint)v) ? 1 : 0));
        h = unchecked(h * 31 + (Convert.ToBoolean((long)v) ? 1 : 0));
        h = unchecked(h * 31 + (Convert.ToBoolean((ulong)v) ? 1 : 0));
        h = unchecked(h * 31 + (Convert.ToBoolean((float)v) ? 1 : 0));
        h = unchecked(h * 31 + (Convert.ToBoolean((double)v) ? 1 : 0));
        h = unchecked(h * 31 + (Convert.ToBoolean((object)v) ? 1 : 0));
        h = unchecked(h * 31 + (Convert.ToBoolean((object)v, CultureInfo.InvariantCulture) ? 1 : 0));
        h = unchecked(h * 31 + (Convert.ToBoolean(v == 0 ? " False " : "tRuE") ? 1 : 0));
        h = unchecked(h * 31 + (Convert.ToBoolean(v == 0 ? " False " : "tRuE", CultureInfo.InvariantCulture) ? 1 : 0));
        return h;
    }

    public static int ToChar(int x)
    {
        int v = x & 63;
        int h = 0;
        h = unchecked(h * 31 + (int)Convert.ToChar((char)v));
        h = unchecked(h * 31 + (int)Convert.ToChar((sbyte)v));
        h = unchecked(h * 31 + (int)Convert.ToChar((byte)v));
        h = unchecked(h * 31 + (int)Convert.ToChar((short)v));
        h = unchecked(h * 31 + (int)Convert.ToChar((ushort)v));
        h = unchecked(h * 31 + (int)Convert.ToChar(v));
        h = unchecked(h * 31 + (int)Convert.ToChar((uint)v));
        h = unchecked(h * 31 + (int)Convert.ToChar((long)v));
        h = unchecked(h * 31 + (int)Convert.ToChar((ulong)v));
        h = unchecked(h * 31 + (int)Convert.ToChar((object)v));
        h = unchecked(h * 31 + (int)Convert.ToChar((object)v, CultureInfo.InvariantCulture));
        h = unchecked(h * 31 + (int)Convert.ToChar("Q"));
        h = unchecked(h * 31 + (int)Convert.ToChar("Q", CultureInfo.InvariantCulture));
        return h;
    }

    public static int ToSByte(int x)
    {
        int v = x & 63;
        int h = 0;
        h = unchecked(h * 31 + (int)Convert.ToSByte(v != 0));
        h = unchecked(h * 31 + (int)Convert.ToSByte((char)v));
        h = unchecked(h * 31 + (int)Convert.ToSByte((sbyte)v));
        h = unchecked(h * 31 + (int)Convert.ToSByte((byte)v));
        h = unchecked(h * 31 + (int)Convert.ToSByte((short)v));
        h = unchecked(h * 31 + (int)Convert.ToSByte((ushort)v));
        h = unchecked(h * 31 + (int)Convert.ToSByte(v));
        h = unchecked(h * 31 + (int)Convert.ToSByte((uint)v));
        h = unchecked(h * 31 + (int)Convert.ToSByte((long)v));
        h = unchecked(h * 31 + (int)Convert.ToSByte((ulong)v));
        h = unchecked(h * 31 + (int)Convert.ToSByte((float)v));
        h = unchecked(h * 31 + (int)Convert.ToSByte((double)v));
        h = unchecked(h * 31 + (int)Convert.ToSByte((object)v));
        h = unchecked(h * 31 + (int)Convert.ToSByte((object)v, CultureInfo.InvariantCulture));
        h = unchecked(h * 31 + (int)Convert.ToSByte(" 17 "));
        h = unchecked(h * 31 + (int)Convert.ToSByte(" 17 ", CultureInfo.InvariantCulture));
        return h;
    }

    public static int ToByte(int x)
    {
        int v = x & 63;
        int h = 0;
        h = unchecked(h * 31 + (int)Convert.ToByte(v != 0));
        h = unchecked(h * 31 + (int)Convert.ToByte((char)v));
        h = unchecked(h * 31 + (int)Convert.ToByte((sbyte)v));
        h = unchecked(h * 31 + (int)Convert.ToByte((byte)v));
        h = unchecked(h * 31 + (int)Convert.ToByte((short)v));
        h = unchecked(h * 31 + (int)Convert.ToByte((ushort)v));
        h = unchecked(h * 31 + (int)Convert.ToByte(v));
        h = unchecked(h * 31 + (int)Convert.ToByte((uint)v));
        h = unchecked(h * 31 + (int)Convert.ToByte((long)v));
        h = unchecked(h * 31 + (int)Convert.ToByte((ulong)v));
        h = unchecked(h * 31 + (int)Convert.ToByte((float)v));
        h = unchecked(h * 31 + (int)Convert.ToByte((double)v));
        h = unchecked(h * 31 + (int)Convert.ToByte((object)v));
        h = unchecked(h * 31 + (int)Convert.ToByte((object)v, CultureInfo.InvariantCulture));
        h = unchecked(h * 31 + (int)Convert.ToByte(" 17 "));
        h = unchecked(h * 31 + (int)Convert.ToByte(" 17 ", CultureInfo.InvariantCulture));
        return h;
    }

    public static int ToInt16(int x)
    {
        int v = x & 63;
        int h = 0;
        h = unchecked(h * 31 + (int)Convert.ToInt16(v != 0));
        h = unchecked(h * 31 + (int)Convert.ToInt16((char)v));
        h = unchecked(h * 31 + (int)Convert.ToInt16((sbyte)v));
        h = unchecked(h * 31 + (int)Convert.ToInt16((byte)v));
        h = unchecked(h * 31 + (int)Convert.ToInt16((short)v));
        h = unchecked(h * 31 + (int)Convert.ToInt16((ushort)v));
        h = unchecked(h * 31 + (int)Convert.ToInt16(v));
        h = unchecked(h * 31 + (int)Convert.ToInt16((uint)v));
        h = unchecked(h * 31 + (int)Convert.ToInt16((long)v));
        h = unchecked(h * 31 + (int)Convert.ToInt16((ulong)v));
        h = unchecked(h * 31 + (int)Convert.ToInt16((float)v));
        h = unchecked(h * 31 + (int)Convert.ToInt16((double)v));
        h = unchecked(h * 31 + (int)Convert.ToInt16((object)v));
        h = unchecked(h * 31 + (int)Convert.ToInt16((object)v, CultureInfo.InvariantCulture));
        h = unchecked(h * 31 + (int)Convert.ToInt16(" 17 "));
        h = unchecked(h * 31 + (int)Convert.ToInt16(" 17 ", CultureInfo.InvariantCulture));
        return h;
    }

    public static int ToUInt16(int x)
    {
        int v = x & 63;
        int h = 0;
        h = unchecked(h * 31 + (int)Convert.ToUInt16(v != 0));
        h = unchecked(h * 31 + (int)Convert.ToUInt16((char)v));
        h = unchecked(h * 31 + (int)Convert.ToUInt16((sbyte)v));
        h = unchecked(h * 31 + (int)Convert.ToUInt16((byte)v));
        h = unchecked(h * 31 + (int)Convert.ToUInt16((short)v));
        h = unchecked(h * 31 + (int)Convert.ToUInt16((ushort)v));
        h = unchecked(h * 31 + (int)Convert.ToUInt16(v));
        h = unchecked(h * 31 + (int)Convert.ToUInt16((uint)v));
        h = unchecked(h * 31 + (int)Convert.ToUInt16((long)v));
        h = unchecked(h * 31 + (int)Convert.ToUInt16((ulong)v));
        h = unchecked(h * 31 + (int)Convert.ToUInt16((float)v));
        h = unchecked(h * 31 + (int)Convert.ToUInt16((double)v));
        h = unchecked(h * 31 + (int)Convert.ToUInt16((object)v));
        h = unchecked(h * 31 + (int)Convert.ToUInt16((object)v, CultureInfo.InvariantCulture));
        h = unchecked(h * 31 + (int)Convert.ToUInt16(" 17 "));
        h = unchecked(h * 31 + (int)Convert.ToUInt16(" 17 ", CultureInfo.InvariantCulture));
        return h;
    }

    public static int ToInt32(int x)
    {
        int v = x & 63;
        int h = 0;
        h = unchecked(h * 31 + (int)Convert.ToInt32(v != 0));
        h = unchecked(h * 31 + (int)Convert.ToInt32((char)v));
        h = unchecked(h * 31 + (int)Convert.ToInt32((sbyte)v));
        h = unchecked(h * 31 + (int)Convert.ToInt32((byte)v));
        h = unchecked(h * 31 + (int)Convert.ToInt32((short)v));
        h = unchecked(h * 31 + (int)Convert.ToInt32((ushort)v));
        h = unchecked(h * 31 + (int)Convert.ToInt32(v));
        h = unchecked(h * 31 + (int)Convert.ToInt32((uint)v));
        h = unchecked(h * 31 + (int)Convert.ToInt32((long)v));
        h = unchecked(h * 31 + (int)Convert.ToInt32((ulong)v));
        h = unchecked(h * 31 + (int)Convert.ToInt32((float)v));
        h = unchecked(h * 31 + (int)Convert.ToInt32((double)v));
        h = unchecked(h * 31 + (int)Convert.ToInt32((object)v));
        h = unchecked(h * 31 + (int)Convert.ToInt32((object)v, CultureInfo.InvariantCulture));
        h = unchecked(h * 31 + (int)Convert.ToInt32(" 17 "));
        h = unchecked(h * 31 + (int)Convert.ToInt32(" 17 ", CultureInfo.InvariantCulture));
        return h;
    }

    public static int ToUInt32(int x)
    {
        int v = x & 63;
        int h = 0;
        h = unchecked(h * 31 + (int)Convert.ToUInt32(v != 0));
        h = unchecked(h * 31 + (int)Convert.ToUInt32((char)v));
        h = unchecked(h * 31 + (int)Convert.ToUInt32((sbyte)v));
        h = unchecked(h * 31 + (int)Convert.ToUInt32((byte)v));
        h = unchecked(h * 31 + (int)Convert.ToUInt32((short)v));
        h = unchecked(h * 31 + (int)Convert.ToUInt32((ushort)v));
        h = unchecked(h * 31 + (int)Convert.ToUInt32(v));
        h = unchecked(h * 31 + (int)Convert.ToUInt32((uint)v));
        h = unchecked(h * 31 + (int)Convert.ToUInt32((long)v));
        h = unchecked(h * 31 + (int)Convert.ToUInt32((ulong)v));
        h = unchecked(h * 31 + (int)Convert.ToUInt32((float)v));
        h = unchecked(h * 31 + (int)Convert.ToUInt32((double)v));
        h = unchecked(h * 31 + (int)Convert.ToUInt32((object)v));
        h = unchecked(h * 31 + (int)Convert.ToUInt32((object)v, CultureInfo.InvariantCulture));
        h = unchecked(h * 31 + (int)Convert.ToUInt32(" 17 "));
        h = unchecked(h * 31 + (int)Convert.ToUInt32(" 17 ", CultureInfo.InvariantCulture));
        return h;
    }

    public static int ToInt64(int x)
    {
        int v = x & 63;
        int h = 0;
        h = unchecked(h * 31 + (int)Convert.ToInt64(v != 0));
        h = unchecked(h * 31 + (int)Convert.ToInt64((char)v));
        h = unchecked(h * 31 + (int)Convert.ToInt64((sbyte)v));
        h = unchecked(h * 31 + (int)Convert.ToInt64((byte)v));
        h = unchecked(h * 31 + (int)Convert.ToInt64((short)v));
        h = unchecked(h * 31 + (int)Convert.ToInt64((ushort)v));
        h = unchecked(h * 31 + (int)Convert.ToInt64(v));
        h = unchecked(h * 31 + (int)Convert.ToInt64((uint)v));
        h = unchecked(h * 31 + (int)Convert.ToInt64((long)v));
        h = unchecked(h * 31 + (int)Convert.ToInt64((ulong)v));
        h = unchecked(h * 31 + (int)Convert.ToInt64((float)v));
        h = unchecked(h * 31 + (int)Convert.ToInt64((double)v));
        h = unchecked(h * 31 + (int)Convert.ToInt64((object)v));
        h = unchecked(h * 31 + (int)Convert.ToInt64((object)v, CultureInfo.InvariantCulture));
        h = unchecked(h * 31 + (int)Convert.ToInt64(" 17 "));
        h = unchecked(h * 31 + (int)Convert.ToInt64(" 17 ", CultureInfo.InvariantCulture));
        return h;
    }

    public static int ToUInt64(int x)
    {
        int v = x & 63;
        int h = 0;
        h = unchecked(h * 31 + (int)Convert.ToUInt64(v != 0));
        h = unchecked(h * 31 + (int)Convert.ToUInt64((char)v));
        h = unchecked(h * 31 + (int)Convert.ToUInt64((sbyte)v));
        h = unchecked(h * 31 + (int)Convert.ToUInt64((byte)v));
        h = unchecked(h * 31 + (int)Convert.ToUInt64((short)v));
        h = unchecked(h * 31 + (int)Convert.ToUInt64((ushort)v));
        h = unchecked(h * 31 + (int)Convert.ToUInt64(v));
        h = unchecked(h * 31 + (int)Convert.ToUInt64((uint)v));
        h = unchecked(h * 31 + (int)Convert.ToUInt64((long)v));
        h = unchecked(h * 31 + (int)Convert.ToUInt64((ulong)v));
        h = unchecked(h * 31 + (int)Convert.ToUInt64((float)v));
        h = unchecked(h * 31 + (int)Convert.ToUInt64((double)v));
        h = unchecked(h * 31 + (int)Convert.ToUInt64((object)v));
        h = unchecked(h * 31 + (int)Convert.ToUInt64((object)v, CultureInfo.InvariantCulture));
        h = unchecked(h * 31 + (int)Convert.ToUInt64(" 17 "));
        h = unchecked(h * 31 + (int)Convert.ToUInt64(" 17 ", CultureInfo.InvariantCulture));
        return h;
    }

    public static int ToSingle(int x)
    {
        int v = x & 63;
        int h = 0;
        h = unchecked(h * 31 + (int)Convert.ToSingle(v != 0));
        h = unchecked(h * 31 + (int)Convert.ToSingle((sbyte)v));
        h = unchecked(h * 31 + (int)Convert.ToSingle((byte)v));
        h = unchecked(h * 31 + (int)Convert.ToSingle((short)v));
        h = unchecked(h * 31 + (int)Convert.ToSingle((ushort)v));
        h = unchecked(h * 31 + (int)Convert.ToSingle(v));
        h = unchecked(h * 31 + (int)Convert.ToSingle((uint)v));
        h = unchecked(h * 31 + (int)Convert.ToSingle((long)v));
        h = unchecked(h * 31 + (int)Convert.ToSingle((ulong)v));
        h = unchecked(h * 31 + (int)Convert.ToSingle((float)v));
        h = unchecked(h * 31 + (int)Convert.ToSingle((double)v));
        h = unchecked(h * 31 + (int)Convert.ToSingle((object)v));
        h = unchecked(h * 31 + (int)Convert.ToSingle((object)v, CultureInfo.InvariantCulture));
        return h;
    }

    public static int ToDouble(int x)
    {
        int v = x & 63;
        int h = 0;
        h = unchecked(h * 31 + (int)Convert.ToDouble(v != 0));
        h = unchecked(h * 31 + (int)Convert.ToDouble((sbyte)v));
        h = unchecked(h * 31 + (int)Convert.ToDouble((byte)v));
        h = unchecked(h * 31 + (int)Convert.ToDouble((short)v));
        h = unchecked(h * 31 + (int)Convert.ToDouble((ushort)v));
        h = unchecked(h * 31 + (int)Convert.ToDouble(v));
        h = unchecked(h * 31 + (int)Convert.ToDouble((uint)v));
        h = unchecked(h * 31 + (int)Convert.ToDouble((long)v));
        h = unchecked(h * 31 + (int)Convert.ToDouble((ulong)v));
        h = unchecked(h * 31 + (int)Convert.ToDouble((float)v));
        h = unchecked(h * 31 + (int)Convert.ToDouble((double)v));
        h = unchecked(h * 31 + (int)Convert.ToDouble((object)v));
        h = unchecked(h * 31 + (int)Convert.ToDouble((object)v, CultureInfo.InvariantCulture));
        return h;
    }

    public static int ToString(int x)
    {
        int v = x & 63;
        int h = 0;
        h = unchecked(h * 31 + Hash(Convert.ToString(v != 0)));
        h = unchecked(h * 31 + Hash(Convert.ToString(v != 0, CultureInfo.InvariantCulture)));
        h = unchecked(h * 31 + Hash(Convert.ToString((char)v)));
        h = unchecked(h * 31 + Hash(Convert.ToString((char)v, CultureInfo.InvariantCulture)));
        h = unchecked(h * 31 + Hash(Convert.ToString((sbyte)v)));
        h = unchecked(h * 31 + Hash(Convert.ToString((sbyte)v, CultureInfo.InvariantCulture)));
        h = unchecked(h * 31 + Hash(Convert.ToString((byte)v)));
        h = unchecked(h * 31 + Hash(Convert.ToString((byte)v, CultureInfo.InvariantCulture)));
        h = unchecked(h * 31 + Hash(Convert.ToString((short)v)));
        h = unchecked(h * 31 + Hash(Convert.ToString((short)v, CultureInfo.InvariantCulture)));
        h = unchecked(h * 31 + Hash(Convert.ToString((ushort)v)));
        h = unchecked(h * 31 + Hash(Convert.ToString((ushort)v, CultureInfo.InvariantCulture)));
        h = unchecked(h * 31 + Hash(Convert.ToString(v)));
        h = unchecked(h * 31 + Hash(Convert.ToString(v, CultureInfo.InvariantCulture)));
        h = unchecked(h * 31 + Hash(Convert.ToString((uint)v)));
        h = unchecked(h * 31 + Hash(Convert.ToString((uint)v, CultureInfo.InvariantCulture)));
        h = unchecked(h * 31 + Hash(Convert.ToString((long)v)));
        h = unchecked(h * 31 + Hash(Convert.ToString((long)v, CultureInfo.InvariantCulture)));
        h = unchecked(h * 31 + Hash(Convert.ToString((ulong)v)));
        h = unchecked(h * 31 + Hash(Convert.ToString((ulong)v, CultureInfo.InvariantCulture)));
        h = unchecked(h * 31 + Hash(Convert.ToString((float)v)));
        h = unchecked(h * 31 + Hash(Convert.ToString((float)v, CultureInfo.InvariantCulture)));
        h = unchecked(h * 31 + Hash(Convert.ToString((double)v)));
        h = unchecked(h * 31 + Hash(Convert.ToString((double)v, CultureInfo.InvariantCulture)));
        h = unchecked(h * 31 + Hash(Convert.ToString((object)v)));
        h = unchecked(h * 31 + Hash(Convert.ToString((object)v, CultureInfo.InvariantCulture)));
        h = unchecked(h * 31 + Hash(Convert.ToString(" 17 ")));
        h = unchecked(h * 31 + Hash(Convert.ToString(" 17 ", CultureInfo.InvariantCulture)));
        return h;
    }

    public static int Radix(int x)
    {
        int v = Convert.ToInt32(Convert.ToString(x, 2), 2);
        v ^= Convert.ToSByte("ff", 16);
        v ^= Convert.ToByte("0XaF", 16);
        v ^= Convert.ToInt16(Convert.ToString((short)x, 8), 8);
        v ^= Convert.ToUInt16(Convert.ToString((byte)x, 16), 16);
        v ^= (int)Convert.ToUInt32("FFFFFFFF", 16);
        v ^= (int)Convert.ToInt64(Convert.ToString((long)x, 16), 16);
        v ^= (int)Convert.ToUInt64("FFFFFFFFFFFFFFFF", 16);
        return v;
    }

    public static int Invalid(int x)
    {
        int h = x;
        try { h += Convert.ToChar(true); } catch (InvalidCastException) { h ^= 1; }
        try { h += Convert.ToBoolean('a') ? 1 : 0; } catch (InvalidCastException) { h ^= 2; }
        try { h += Convert.ToChar(1.5f); } catch (InvalidCastException) { h ^= 4; }
        try { h += Convert.ToChar(1.5); } catch (InvalidCastException) { h ^= 8; }
        try { h += (int)Convert.ToSingle('Z'); } catch (InvalidCastException) { h ^= 16; }
        try { h += (int)Convert.ToDouble('Z'); } catch (InvalidCastException) { h ^= 32; }
        try { h += Convert.ToInt32("11", 3); } catch (ArgumentException) { h ^= 64; }
        try { h += Convert.ToSByte("", 16); } catch (ArgumentOutOfRangeException) { h ^= 128; }
        try { h += Convert.ToInt32("2147483648"); } catch (OverflowException) { h ^= 256; }
        try { h += Convert.ToInt32("2147483648a"); } catch (FormatException) { h ^= 512; }
        try { h += Convert.ToChar((string)null); } catch (ArgumentNullException) { h ^= 1024; }
        try { h += Convert.ToInt32(double.NaN); } catch (OverflowException) { h ^= 2048; }
        return h;
    }

    public static int Limits(int x)
    {
        int v = Convert.ToInt32(" -2147483648\0") ^ Convert.ToInt32((string)null);
        v ^= (int)Convert.ToUInt64("18446744073709551615");
        v ^= (int)(Convert.ToInt64("-9223372036854775808") >> 32);
        v ^= Convert.ToInt32((double)(x & 3) - 1.5);
        try { v += Convert.ToByte(x); } catch (OverflowException) { v ^= 17; }
        try { v += Convert.ToSByte(x); } catch (OverflowException) { v ^= 33; }
        return v + Hash(Convert.ToString((object)null)) + Hash(Convert.ToString((string)null));
    }

    private static byte[] Data(int x)
    {
        var bytes = new byte[60 + (x & 3)];
        for (int i = 0; i < bytes.Length; i++) bytes[i] = (byte)(x + i * 13);
        return bytes;
    }

    public static int Base64(int x)
    {
        var source = Data(x);
        ReadOnlySpan<byte> view = source;
        string a = Convert.ToBase64String(source);
        string b = Convert.ToBase64String(source, Base64FormattingOptions.InsertLineBreaks);
        string c = Convert.ToBase64String(source, 1, 40);
        string d = Convert.ToBase64String(source, 1, 58, Base64FormattingOptions.InsertLineBreaks);
        string e = Convert.ToBase64String(view);
        return unchecked(Hash(a) + Hash(b) * 3 + Hash(c) * 5 + Hash(d) * 7 + Hash(e) * 11 +
                         Bytes(Convert.FromBase64String(b)));
    }

    public static int Base64Chars(int x)
    {
        var data = Data(x);
        var chars = new char[100];
        int n = Convert.ToBase64CharArray(data, 0, 59, chars, 7);
        int h = Bytes(Convert.FromBase64CharArray(chars, 7, n));
        n = Convert.ToBase64CharArray(data, 2, 58, chars, 1, Base64FormattingOptions.InsertLineBreaks);
        h ^= Hash(new string(chars, 1, n));
        Span<char> dest = chars;
        if (!Convert.TryToBase64Chars(data, dest.Slice(3, 94), out n)) return -1;
        var bytes = new byte[88];
        ReadOnlySpan<char> input = dest.Slice(3, n);
        if (!Convert.TryFromBase64Chars(input, bytes, out n)) return -2;
        return unchecked(h + n * 17 + Bytes(bytes));
    }

    public static int Bad64(int x)
    {
        var data = Data(x);
        int h = 0;
        if (Convert.TryFromBase64String("ABCD!!!!", data, out int n)) return -1;
        h ^= n ^ Bytes(data);
        if (!Convert.TryFromBase64String("  A B\t=\r\n= ", data, out n)) return -2;
        h ^= n ^ Bytes(data);
        try { h += Convert.FromBase64String("A===" ).Length; } catch (FormatException) { h ^= 4; }
        try { h += Convert.ToBase64String(null).Length; } catch (ArgumentNullException) { h ^= 8; }
        try { h += Convert.ToBase64String(data, -1, 1).Length; } catch (ArgumentOutOfRangeException) { h ^= 16; }
        try { h += Convert.ToBase64String(data, (Base64FormattingOptions)2).Length; }
        catch (ArgumentException) { h ^= 32; }
        return h;
    }

    public static int Hex(int x)
    {
        var data = Data(x);
        ReadOnlySpan<byte> view = data;
        string a = Convert.ToHexString(data);
        string b = Convert.ToHexString(data, 2, 11);
        string c = Convert.ToHexString(view);
        string d = Convert.ToHexStringLower(data);
        string e = Convert.ToHexStringLower(data, 1, 3);
        string f = Convert.ToHexStringLower(view);
        ReadOnlySpan<char> chars = a;
        return unchecked(Hash(a) + 3 * Hash(b) + Hash(c) + Hash(d) + Hash(e) + Hash(f) +
                         Bytes(Convert.FromHexString(d)) + Bytes(Convert.FromHexString(chars)));
    }

    public static int HexSpan(int x)
    {
        var data = Data(x);
        var chars = new char[140];
        var ascii = new byte[140];
        var bytes = new byte[70];
        if (!Convert.TryToHexString(data, chars, out int n)) return -1;
        if (!Convert.TryToHexStringLower(data, ascii, out n)) return -2;
        ReadOnlySpan<byte> view = ascii;
        int h = Bytes(Convert.FromHexString(view.Slice(0, n)));
        h ^= (int)Convert.FromHexString(view.Slice(0, n), bytes, out int consumed, out int written);
        h ^= consumed + written + Bytes(bytes);
        if (!Convert.TryToHexString(data, ascii, out n)) return -3;
        if (!Convert.TryToHexStringLower(data, chars, out n)) return -4;
        ReadOnlySpan<char> text = chars;
        h ^= (int)Convert.FromHexString(text.Slice(0, n), bytes, out consumed, out written);
        h ^= consumed + written + Bytes(bytes);
        int status = (int)Convert.FromHexString("0123ZZ", bytes, out consumed, out written);
        return h ^ status ^ consumed ^ written ^ Bytes(bytes);
    }
}
