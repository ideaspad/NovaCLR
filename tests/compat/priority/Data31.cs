using System;
using System.Data.SqlTypes;

public static class Data31Cases
{
    private static int Bits(float a) => BitConverter.SingleToInt32Bits(a);

    private static int Bits(double a)
    {
        long bits = BitConverter.DoubleToInt64Bits(a);
        return (int)bits ^ (int)(bits >> 32);
    }

    private static int Flag(bool b) => b ? 1 : 0;

    public static int SqlSingleCompare(int v)
    {
        float a = v / 7f, b = 3.125f;
        int n = 0;
        n = n * 31 + Flag((bool)((SqlSingle)a == (SqlSingle)b));
        n = n * 31 + Flag((bool)((SqlSingle)a != (SqlSingle)b));
        n = n * 31 + Flag((bool)((SqlSingle)a < (SqlSingle)b));
        n = n * 31 + Flag((bool)((SqlSingle)a > (SqlSingle)b));
        n = n * 31 + Flag((bool)((SqlSingle)a <= (SqlSingle)b));
        n = n * 31 + Flag((bool)((SqlSingle)a >= (SqlSingle)b));
        n = n * 31 + Flag((bool)(SqlSingle.Equals((SqlSingle)a, (SqlSingle)b)));
        n = n * 31 + Flag((bool)(SqlSingle.NotEquals((SqlSingle)a, (SqlSingle)b)));
        n = n * 31 + Flag((bool)(SqlSingle.LessThan((SqlSingle)a, (SqlSingle)b)));
        n = n * 31 + Flag((bool)(SqlSingle.GreaterThan((SqlSingle)a, (SqlSingle)b)));
        n = n * 31 + Flag((bool)(SqlSingle.LessThanOrEqual((SqlSingle)a, (SqlSingle)b)));
        n = n * 31 + Flag((bool)(SqlSingle.GreaterThanOrEqual((SqlSingle)a, (SqlSingle)b)));
        return n;
    }

    public static int SqlSingleArithmetic(int v)
    {
        float a = v / 7f, b = 3.125f;
        int n = 0;
        n = n * 31 + Bits((float)((SqlSingle)a + (SqlSingle)b));
        n = n * 31 + Bits((float)((SqlSingle)a - (SqlSingle)b));
        n = n * 31 + Bits((float)((SqlSingle)a * (SqlSingle)b));
        n = n * 31 + Bits((float)((SqlSingle)a / (SqlSingle)b));
        n = n * 31 + Bits((float)(SqlSingle.Add((SqlSingle)a, (SqlSingle)b)));
        n = n * 31 + Bits((float)(SqlSingle.Subtract((SqlSingle)a, (SqlSingle)b)));
        n = n * 31 + Bits((float)(SqlSingle.Multiply((SqlSingle)a, (SqlSingle)b)));
        n = n * 31 + Bits((float)(SqlSingle.Divide((SqlSingle)a, (SqlSingle)b)));
        n = n * 31 + Bits((float)(-(SqlSingle)a));
        return n;
    }

    public static int SqlSingleConvert(int v)
    {
        float a = (v & 63) / 7f;
        int n = Flag((bool)(SqlBoolean)(SqlSingle)a);
        n = n * 31 + (byte)(SqlByte)(SqlSingle)a;
        n = n * 31 + (short)(SqlInt16)(SqlSingle)a;
        n = n * 31 + (int)(SqlInt32)(SqlSingle)a;
        n = n * 31 + (int)(long)(SqlInt64)(SqlSingle)a;
        n = n * 31 + Bits((float)(SqlSingle)(SqlBoolean)(v < 0));
        n = n * 31 + Bits((float)(SqlSingle)(SqlByte)(byte)v);
        n = n * 31 + Bits((float)(SqlSingle)(SqlInt16)(short)v);
        n = n * 31 + Bits((float)(SqlSingle)(SqlInt32)v);
        n = n * 31 + Bits((float)(SqlSingle)(SqlInt64)((long)v * 17));
        return n;
    }

    public static int SqlDoubleCompare(int v)
    {
        double a = v / 7d, b = 3.125d;
        int n = 0;
        n = n * 31 + Flag((bool)((SqlDouble)a == (SqlDouble)b));
        n = n * 31 + Flag((bool)((SqlDouble)a != (SqlDouble)b));
        n = n * 31 + Flag((bool)((SqlDouble)a < (SqlDouble)b));
        n = n * 31 + Flag((bool)((SqlDouble)a > (SqlDouble)b));
        n = n * 31 + Flag((bool)((SqlDouble)a <= (SqlDouble)b));
        n = n * 31 + Flag((bool)((SqlDouble)a >= (SqlDouble)b));
        n = n * 31 + Flag((bool)(SqlDouble.Equals((SqlDouble)a, (SqlDouble)b)));
        n = n * 31 + Flag((bool)(SqlDouble.NotEquals((SqlDouble)a, (SqlDouble)b)));
        n = n * 31 + Flag((bool)(SqlDouble.LessThan((SqlDouble)a, (SqlDouble)b)));
        n = n * 31 + Flag((bool)(SqlDouble.GreaterThan((SqlDouble)a, (SqlDouble)b)));
        n = n * 31 + Flag((bool)(SqlDouble.LessThanOrEqual((SqlDouble)a, (SqlDouble)b)));
        n = n * 31 + Flag((bool)(SqlDouble.GreaterThanOrEqual((SqlDouble)a, (SqlDouble)b)));
        return n;
    }

    public static int SqlDoubleArithmetic(int v)
    {
        double a = v / 7d, b = 3.125d;
        int n = 0;
        n = n * 31 + Bits((double)((SqlDouble)a + (SqlDouble)b));
        n = n * 31 + Bits((double)((SqlDouble)a - (SqlDouble)b));
        n = n * 31 + Bits((double)((SqlDouble)a * (SqlDouble)b));
        n = n * 31 + Bits((double)((SqlDouble)a / (SqlDouble)b));
        n = n * 31 + Bits((double)(SqlDouble.Add((SqlDouble)a, (SqlDouble)b)));
        n = n * 31 + Bits((double)(SqlDouble.Subtract((SqlDouble)a, (SqlDouble)b)));
        n = n * 31 + Bits((double)(SqlDouble.Multiply((SqlDouble)a, (SqlDouble)b)));
        n = n * 31 + Bits((double)(SqlDouble.Divide((SqlDouble)a, (SqlDouble)b)));
        n = n * 31 + Bits((double)(-(SqlDouble)a));
        return n;
    }

    public static int SqlDoubleConvert(int v)
    {
        double a = (v & 63) / 7d;
        int n = Flag((bool)(SqlBoolean)(SqlDouble)a);
        n = n * 31 + (byte)(SqlByte)(SqlDouble)a;
        n = n * 31 + (short)(SqlInt16)(SqlDouble)a;
        n = n * 31 + (int)(SqlInt32)(SqlDouble)a;
        n = n * 31 + (int)(long)(SqlInt64)(SqlDouble)a;
        n = n * 31 + Bits((double)(SqlDouble)(SqlBoolean)(v < 0));
        n = n * 31 + Bits((double)(SqlDouble)(SqlByte)(byte)v);
        n = n * 31 + Bits((double)(SqlDouble)(SqlInt16)(short)v);
        n = n * 31 + Bits((double)(SqlDouble)(SqlInt32)v);
        n = n * 31 + Bits((double)(SqlDouble)(SqlInt64)((long)v * 17));
        return n;
    }

    public static int Precision(int v)
    {
        int n = Bits((float)(SqlSingle)(SqlDouble)(v / 3d));
        n = n * 31 + Bits((double)(SqlDouble)(SqlSingle)(v / 3f));
        n = n * 31 + (int)(SqlInt32)(SqlSingle)2147483648f;
        n = n * 31 + (int)(long)(SqlInt64)(SqlDouble)9223372036854775808d;
        n = n * 31 + Bits((float)((SqlSingle)float.Epsilon / (SqlSingle)2f));
        n = n * 31 + Bits((double)(-(SqlDouble)0d));
        n = n * 31 + Flag((bool)((SqlSingle)0f == (SqlSingle)(-0f)));
        return n;
    }

    public static int Faults(int v)
    {
        int n = v;
        try { n += Bits((float)(SqlSingle)float.NaN); }
        catch (OverflowException) { n++; }
        try { n += Bits((double)(SqlDouble)double.NegativeInfinity); }
        catch (OverflowException) { n += 2; }
        try { n += Bits((double)((SqlDouble)1d / (SqlDouble)(-0d))); }
        catch (DivideByZeroException) { n += 4; }
        try { n += Bits((float)((SqlSingle)float.MaxValue * (SqlSingle)2f)); }
        catch (OverflowException) { n += 8; }
        try { n += Bits((float)(SqlSingle)(SqlDouble)double.MaxValue); }
        catch (OverflowException) { n += 16; }
        try { n += (byte)(SqlByte)(SqlDouble)(-0.125d); }
        catch (OverflowException) { n += 32; }
        try { n += (short)(SqlInt16)(SqlSingle)32767.5f; }
        catch (OverflowException) { n += 64; }
        try { n += (int)(SqlInt32)(SqlDouble)2147483647.125d; }
        catch (OverflowException) { n += 128; }
        return n;
    }
}
