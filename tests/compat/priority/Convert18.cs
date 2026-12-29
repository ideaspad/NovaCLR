#nullable disable
using System;
using System.Globalization;

public static class Convert18Cases
{
    private static int Hash(string text)
    {
        int h = text.Length;
        for (int i = 0; i < text.Length; ++i) h = unchecked(31 * h + text[i]);
        return h;
    }

    private static int Bits(string input)
    {
        long d = BitConverter.DoubleToInt64Bits(Convert.ToDouble(input));
        int s = BitConverter.SingleToInt32Bits(Convert.ToSingle(input, CultureInfo.InvariantCulture));
        return unchecked((int)d ^ (int)(d >> 32) ^ 17 * s);
    }

    public static int Floating(int x)
    {
        string value = x < 0 ? " -1,,3.125e+02 " : x == 0 ? "-0" : "+.125e3";
        int h = Bits(value);
        h = unchecked(h * 31 + Bits("1e999") + Bits("-1e-999"));
        h = unchecked(h * 31 + Bits("-nan") + Bits("\u00a0Infinity\u00a0"));
        h = unchecked(h * 31 + Bits("1.401298464324817e-45") + Bits("5e-324"));
        h = unchecked(h * 31 + Bits("1,234,567.89\0") + Bits("3.40282347E+38"));
        return h + (int)Convert.ToSingle(value) + (int)Convert.ToDouble(value, CultureInfo.InvariantCulture);
    }

    public static int BadFloating(int x)
    {
        int h = x;
        try { h ^= Bits("0x10"); } catch (FormatException) { h ^= 1; }
        try { h ^= Bits("nan(payload)"); } catch (FormatException) { h ^= 2; }
        try { h ^= Bits("5.e-"); } catch (FormatException) { h ^= 4; }
        try { h ^= Bits("1e1,1"); } catch (FormatException) { h ^= 8; }
        try { h ^= Bits("-Inf"); } catch (FormatException) { h ^= 16; }
        try { h ^= Bits("\u00a0123"); } catch (FormatException) { h ^= 32; }
        try { h ^= Bits("NaN\0"); } catch (FormatException) { h ^= 64; }
        return h ^ Bits(null);
    }

    public static int Tokens(int x)
    {
        int h = (int)Convert.GetTypeCode(x);
        h = h * 31 + (int)Convert.GetTypeCode((byte)x);
        h = h * 31 + (int)Convert.GetTypeCode((uint)x);
        h = h * 31 + (int)Convert.GetTypeCode((char)x);
        h = h * 31 + (int)Convert.GetTypeCode(x == 0);
        h = h * 31 + (int)Convert.GetTypeCode("abc");
        h = h * 31 + (int)Convert.GetTypeCode(null);
        if (Convert.IsDBNull(null) || Convert.IsDBNull(x) || Convert.IsDBNull("abc")) return -1;
        return h;
    }

    public static int ChangeCode(int x)
    {
        int h = (int)Convert.ChangeType(x, TypeCode.Int32);
        h ^= (int)Convert.ChangeType(" 12 ", TypeCode.Int32, CultureInfo.InvariantCulture);
        h ^= Convert.ToInt32(Convert.ChangeType(x != 0, TypeCode.Byte));
        h ^= Convert.ToInt32(Convert.ChangeType((byte)x, TypeCode.Char));
        h ^= Hash(Convert.ToString(Convert.ChangeType(x, TypeCode.String)));
        if (Convert.ChangeType(null, TypeCode.String) != null) return -1;
        try { h ^= (int)Convert.ChangeType(null, TypeCode.Int32); }
        catch (InvalidCastException) { h ^= 64; }
        try { h ^= (int)Convert.ChangeType(x, (TypeCode)17); }
        catch (ArgumentException) { h ^= 128; }
        return h;
    }

    public static int ChangeTarget(int x)
    {
        int h = (int)Convert.ChangeType(x, typeof(int));
        h ^= (int)Convert.ChangeType(" 17", typeof(int), CultureInfo.InvariantCulture);
        try { h ^= (int)Convert.ChangeType(x, (Type)null); }
        catch (ArgumentNullException) { h ^= 1; }
        return h;
    }

    public static int DecimalInput(int x)
    {
        int h = Hash(Convert.ToString(Convert.ToDecimal((ushort)x)));
        h ^= Hash(Convert.ToString(Convert.ToDecimal((short)x), CultureInfo.InvariantCulture));
        h ^= Hash(Convert.ToString(Convert.ToDecimal((uint)x)));
        h ^= Hash(Convert.ToString(Convert.ToDecimal((int)x)));
        h ^= Hash(Convert.ToString(Convert.ToDecimal((ulong)x)));
        h ^= Hash(Convert.ToString(Convert.ToDecimal((long)x)));
        h ^= Hash(Convert.ToString(Convert.ToDecimal((byte)x)));
        h ^= Hash(Convert.ToString(Convert.ToDecimal((sbyte)x)));
        h ^= Hash(Convert.ToString(Convert.ToDecimal(x == 0)));
        h ^= Hash(Convert.ToString(Convert.ToDecimal((object)x)));
        h ^= Hash(Convert.ToString(Convert.ToDecimal((object)x, null)));
        h ^= Hash(Convert.ToString(Convert.ToDecimal(Convert.ToDecimal(x))));
        return h;
    }

    public static int DecimalOutput(int x)
    {
        decimal value = Convert.ToDecimal(x < 0 ? "2.500" : "3.5", CultureInfo.InvariantCulture);
        int h = Convert.ToBoolean(value) ? 7 : 11;
        h = unchecked(h * 31 + Convert.ToByte(value));
        h = unchecked(h * 31 + Convert.ToSByte(value));
        h = unchecked(h * 31 + Convert.ToInt16(value));
        h = unchecked(h * 31 + Convert.ToUInt16(value));
        h = unchecked(h * 31 + Convert.ToInt32(value));
        h = unchecked(h * 31 + (int)Convert.ToUInt32(value));
        h = unchecked(h * 31 + (int)Convert.ToInt64(value));
        h = unchecked(h * 31 + (int)Convert.ToUInt64(value));
        h ^= BitConverter.SingleToInt32Bits(Convert.ToSingle(value));
        h ^= (int)(BitConverter.DoubleToInt64Bits(Convert.ToDouble(value)) >> 32);
        try { h += Convert.ToChar(value); } catch (InvalidCastException) { h ^= 1; }
        try { h += Convert.ToInt32(Convert.ToDecimal('A')); } catch (InvalidCastException) { h ^= 2; }
        try { h += Convert.ToByte(Convert.ToDecimal("255.500")); } catch (OverflowException) { h ^= 4; }
        return h;
    }

    public static int DecimalFloating(int x)
    {
        int h = Hash(Convert.ToString(Convert.ToDecimal(x * 0.1f)));
        h ^= Hash(Convert.ToString(Convert.ToDecimal(x * 0.001)));
        h ^= Hash(Convert.ToString(Convert.ToDecimal(1.2345678901234567)));
        h ^= Hash(Convert.ToString(Convert.ToDecimal(-2.125e23)));
        h ^= Hash(Convert.ToString(Convert.ToDecimal(1e-29)));
        try { h ^= Convert.ToInt32(Convert.ToDecimal(double.PositiveInfinity)); }
        catch (OverflowException) { h ^= 128; }
        try { h ^= Convert.ToInt32(Convert.ToDecimal(float.NaN)); }
        catch (OverflowException) { h ^= 256; }
        return h;
    }

    public static int CharBoolean(int x)
    {
        int h = Convert.ToChar("\uD800") ^ Convert.ToChar((object)null);
        if (Convert.ToBoolean("\0\u2007TrUe\u00a0")) h ^= 1;
        if (!Convert.ToBoolean(" FALSE\0 ")) h ^= 2;
        try { h += Convert.ToChar(x); } catch (OverflowException) { h ^= 4; }
        try { h += Convert.ToChar("\ud83d\ude80"); } catch (FormatException) { h ^= 8; }
        try { h += Convert.ToBoolean("1") ? 1 : 0; } catch (FormatException) { h ^= 16; }
        try { h += Convert.ToChar((object)false); } catch (InvalidCastException) { h ^= 32; }
        try { h += Convert.ToInt32(new object()); } catch (InvalidCastException) { h ^= 64; }
        return h;
    }
}
