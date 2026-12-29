using System;
using System.Data.SqlTypes;

public static class Data29Cases
{
    private static int Bit(bool value) => value ? 1 : 0;

    public static int SqlBranch(int v)
    {
        return (SqlInt32)v >= (SqlInt32)0 ? 1 : 0;
    }

    public static int SqlBooleanCompare(int v)
    {
        bool a = (v != 0), b = (v > 0);
        int n = 0;
        n = n * 31 + Bit((bool)((SqlBoolean)a == (SqlBoolean)b));
        n = n * 31 + Bit((bool)((SqlBoolean)a != (SqlBoolean)b));
        n = n * 31 + Bit((bool)((SqlBoolean)a < (SqlBoolean)b));
        n = n * 31 + Bit((bool)((SqlBoolean)a > (SqlBoolean)b));
        n = n * 31 + Bit((bool)((SqlBoolean)a <= (SqlBoolean)b));
        n = n * 31 + Bit((bool)((SqlBoolean)a >= (SqlBoolean)b));
        n = n * 31 + Bit((bool)(SqlBoolean.Equals((SqlBoolean)a, (SqlBoolean)b)));
        n = n * 31 + Bit((bool)(SqlBoolean.NotEquals((SqlBoolean)a, (SqlBoolean)b)));
        n = n * 31 + Bit((bool)(SqlBoolean.LessThan((SqlBoolean)a, (SqlBoolean)b)));
        n = n * 31 + Bit((bool)(SqlBoolean.GreaterThan((SqlBoolean)a, (SqlBoolean)b)));
        n = n * 31 + Bit((bool)(SqlBoolean.LessThanOrEquals((SqlBoolean)a, (SqlBoolean)b)));
        n = n * 31 + Bit((bool)(SqlBoolean.GreaterThanOrEquals((SqlBoolean)a, (SqlBoolean)b)));
        return n;
    }

    public static int SqlBooleanLogical(int v)
    {
        bool a = (v != 0), b = (v > 0);
        int n = 0;
        n = n * 31 + Bit((bool)((SqlBoolean)a & (SqlBoolean)b));
        n = n * 31 + Bit((bool)((SqlBoolean)a | (SqlBoolean)b));
        n = n * 31 + Bit((bool)((SqlBoolean)a ^ (SqlBoolean)b));
        n = n * 31 + Bit((bool)(SqlBoolean.And((SqlBoolean)a, (SqlBoolean)b)));
        n = n * 31 + Bit((bool)(SqlBoolean.Or((SqlBoolean)a, (SqlBoolean)b)));
        n = n * 31 + Bit((bool)(SqlBoolean.Xor((SqlBoolean)a, (SqlBoolean)b)));
        n = n * 31 + Bit((bool)(~(SqlBoolean)a));
        n = n * 31 + Bit((bool)(SqlBoolean.OnesComplement((SqlBoolean)a)));
        n = n * 31 + Bit((bool)(!(SqlBoolean)a));
        return n;
    }

    public static int SqlByteCompare(int v)
    {
        byte a = (byte)((v & 15) + 2), b = (byte)2;
        int n = 0;
        n = n * 31 + Bit((bool)((SqlByte)a == (SqlByte)b));
        n = n * 31 + Bit((bool)((SqlByte)a != (SqlByte)b));
        n = n * 31 + Bit((bool)((SqlByte)a < (SqlByte)b));
        n = n * 31 + Bit((bool)((SqlByte)a > (SqlByte)b));
        n = n * 31 + Bit((bool)((SqlByte)a <= (SqlByte)b));
        n = n * 31 + Bit((bool)((SqlByte)a >= (SqlByte)b));
        n = n * 31 + Bit((bool)(SqlByte.Equals((SqlByte)a, (SqlByte)b)));
        n = n * 31 + Bit((bool)(SqlByte.NotEquals((SqlByte)a, (SqlByte)b)));
        n = n * 31 + Bit((bool)(SqlByte.LessThan((SqlByte)a, (SqlByte)b)));
        n = n * 31 + Bit((bool)(SqlByte.GreaterThan((SqlByte)a, (SqlByte)b)));
        n = n * 31 + Bit((bool)(SqlByte.LessThanOrEqual((SqlByte)a, (SqlByte)b)));
        n = n * 31 + Bit((bool)(SqlByte.GreaterThanOrEqual((SqlByte)a, (SqlByte)b)));
        return n;
    }

    public static int SqlByteLogical(int v)
    {
        byte a = (byte)((v & 15) + 2), b = (byte)2;
        int n = 0;
        n = n * 31 + (int)(byte)((SqlByte)a & (SqlByte)b);
        n = n * 31 + (int)(byte)((SqlByte)a | (SqlByte)b);
        n = n * 31 + (int)(byte)((SqlByte)a ^ (SqlByte)b);
        n = n * 31 + (int)(byte)(SqlByte.BitwiseAnd((SqlByte)a, (SqlByte)b));
        n = n * 31 + (int)(byte)(SqlByte.BitwiseOr((SqlByte)a, (SqlByte)b));
        n = n * 31 + (int)(byte)(SqlByte.Xor((SqlByte)a, (SqlByte)b));
        n = n * 31 + (int)(byte)(~(SqlByte)a);
        n = n * 31 + (int)(byte)(SqlByte.OnesComplement((SqlByte)a));
        return n;
    }

    public static int SqlByteArithmetic(int v)
    {
        byte a = (byte)((v & 15) + 2), b = (byte)2;
        int n = 0;
        n = n * 31 + (int)(byte)((SqlByte)a + (SqlByte)b);
        n = n * 31 + (int)(byte)((SqlByte)a - (SqlByte)b);
        n = n * 31 + (int)(byte)((SqlByte)a * (SqlByte)b);
        n = n * 31 + (int)(byte)((SqlByte)a / (SqlByte)b);
        n = n * 31 + (int)(byte)((SqlByte)a % (SqlByte)b);
        n = n * 31 + (int)(byte)(SqlByte.Add((SqlByte)a, (SqlByte)b));
        n = n * 31 + (int)(byte)(SqlByte.Subtract((SqlByte)a, (SqlByte)b));
        n = n * 31 + (int)(byte)(SqlByte.Multiply((SqlByte)a, (SqlByte)b));
        n = n * 31 + (int)(byte)(SqlByte.Divide((SqlByte)a, (SqlByte)b));
        n = n * 31 + (int)(byte)(SqlByte.Mod((SqlByte)a, (SqlByte)b));
        n = n * 31 + (int)(byte)(SqlByte.Modulus((SqlByte)a, (SqlByte)b));
        return n;
    }

    public static int SqlInt16Compare(int v)
    {
        short a = (short)(v % 101), b = (short)3;
        int n = 0;
        n = n * 31 + Bit((bool)((SqlInt16)a == (SqlInt16)b));
        n = n * 31 + Bit((bool)((SqlInt16)a != (SqlInt16)b));
        n = n * 31 + Bit((bool)((SqlInt16)a < (SqlInt16)b));
        n = n * 31 + Bit((bool)((SqlInt16)a > (SqlInt16)b));
        n = n * 31 + Bit((bool)((SqlInt16)a <= (SqlInt16)b));
        n = n * 31 + Bit((bool)((SqlInt16)a >= (SqlInt16)b));
        n = n * 31 + Bit((bool)(SqlInt16.Equals((SqlInt16)a, (SqlInt16)b)));
        n = n * 31 + Bit((bool)(SqlInt16.NotEquals((SqlInt16)a, (SqlInt16)b)));
        n = n * 31 + Bit((bool)(SqlInt16.LessThan((SqlInt16)a, (SqlInt16)b)));
        n = n * 31 + Bit((bool)(SqlInt16.GreaterThan((SqlInt16)a, (SqlInt16)b)));
        n = n * 31 + Bit((bool)(SqlInt16.LessThanOrEqual((SqlInt16)a, (SqlInt16)b)));
        n = n * 31 + Bit((bool)(SqlInt16.GreaterThanOrEqual((SqlInt16)a, (SqlInt16)b)));
        return n;
    }

    public static int SqlInt16Logical(int v)
    {
        short a = (short)(v % 101), b = (short)3;
        int n = 0;
        n = n * 31 + (int)(short)((SqlInt16)a & (SqlInt16)b);
        n = n * 31 + (int)(short)((SqlInt16)a | (SqlInt16)b);
        n = n * 31 + (int)(short)((SqlInt16)a ^ (SqlInt16)b);
        n = n * 31 + (int)(short)(SqlInt16.BitwiseAnd((SqlInt16)a, (SqlInt16)b));
        n = n * 31 + (int)(short)(SqlInt16.BitwiseOr((SqlInt16)a, (SqlInt16)b));
        n = n * 31 + (int)(short)(SqlInt16.Xor((SqlInt16)a, (SqlInt16)b));
        n = n * 31 + (int)(short)(~(SqlInt16)a);
        n = n * 31 + (int)(short)(SqlInt16.OnesComplement((SqlInt16)a));
        return n;
    }

    public static int SqlInt16Arithmetic(int v)
    {
        short a = (short)(v % 101), b = (short)3;
        int n = 0;
        n = n * 31 + (int)(short)((SqlInt16)a + (SqlInt16)b);
        n = n * 31 + (int)(short)((SqlInt16)a - (SqlInt16)b);
        n = n * 31 + (int)(short)((SqlInt16)a * (SqlInt16)b);
        n = n * 31 + (int)(short)((SqlInt16)a / (SqlInt16)b);
        n = n * 31 + (int)(short)((SqlInt16)a % (SqlInt16)b);
        n = n * 31 + (int)(short)(SqlInt16.Add((SqlInt16)a, (SqlInt16)b));
        n = n * 31 + (int)(short)(SqlInt16.Subtract((SqlInt16)a, (SqlInt16)b));
        n = n * 31 + (int)(short)(SqlInt16.Multiply((SqlInt16)a, (SqlInt16)b));
        n = n * 31 + (int)(short)(SqlInt16.Divide((SqlInt16)a, (SqlInt16)b));
        n = n * 31 + (int)(short)(SqlInt16.Mod((SqlInt16)a, (SqlInt16)b));
        n = n * 31 + (int)(short)(SqlInt16.Modulus((SqlInt16)a, (SqlInt16)b));
        n = n * 31 + (int)(short)(-(SqlInt16)a);
        return n;
    }

    public static int SqlInt32Compare(int v)
    {
        int a = (v % 101), b = 3;
        int n = 0;
        n = n * 31 + Bit((bool)((SqlInt32)a == (SqlInt32)b));
        n = n * 31 + Bit((bool)((SqlInt32)a != (SqlInt32)b));
        n = n * 31 + Bit((bool)((SqlInt32)a < (SqlInt32)b));
        n = n * 31 + Bit((bool)((SqlInt32)a > (SqlInt32)b));
        n = n * 31 + Bit((bool)((SqlInt32)a <= (SqlInt32)b));
        n = n * 31 + Bit((bool)((SqlInt32)a >= (SqlInt32)b));
        n = n * 31 + Bit((bool)(SqlInt32.Equals((SqlInt32)a, (SqlInt32)b)));
        n = n * 31 + Bit((bool)(SqlInt32.NotEquals((SqlInt32)a, (SqlInt32)b)));
        n = n * 31 + Bit((bool)(SqlInt32.LessThan((SqlInt32)a, (SqlInt32)b)));
        n = n * 31 + Bit((bool)(SqlInt32.GreaterThan((SqlInt32)a, (SqlInt32)b)));
        n = n * 31 + Bit((bool)(SqlInt32.LessThanOrEqual((SqlInt32)a, (SqlInt32)b)));
        n = n * 31 + Bit((bool)(SqlInt32.GreaterThanOrEqual((SqlInt32)a, (SqlInt32)b)));
        return n;
    }

    public static int SqlInt32Logical(int v)
    {
        int a = (v % 101), b = 3;
        int n = 0;
        n = n * 31 + (int)(int)((SqlInt32)a & (SqlInt32)b);
        n = n * 31 + (int)(int)((SqlInt32)a | (SqlInt32)b);
        n = n * 31 + (int)(int)((SqlInt32)a ^ (SqlInt32)b);
        n = n * 31 + (int)(int)(SqlInt32.BitwiseAnd((SqlInt32)a, (SqlInt32)b));
        n = n * 31 + (int)(int)(SqlInt32.BitwiseOr((SqlInt32)a, (SqlInt32)b));
        n = n * 31 + (int)(int)(SqlInt32.Xor((SqlInt32)a, (SqlInt32)b));
        n = n * 31 + (int)(int)(~(SqlInt32)a);
        n = n * 31 + (int)(int)(SqlInt32.OnesComplement((SqlInt32)a));
        return n;
    }

    public static int SqlInt32Arithmetic(int v)
    {
        int a = (v % 101), b = 3;
        int n = 0;
        n = n * 31 + (int)(int)((SqlInt32)a + (SqlInt32)b);
        n = n * 31 + (int)(int)((SqlInt32)a - (SqlInt32)b);
        n = n * 31 + (int)(int)((SqlInt32)a * (SqlInt32)b);
        n = n * 31 + (int)(int)((SqlInt32)a / (SqlInt32)b);
        n = n * 31 + (int)(int)((SqlInt32)a % (SqlInt32)b);
        n = n * 31 + (int)(int)(SqlInt32.Add((SqlInt32)a, (SqlInt32)b));
        n = n * 31 + (int)(int)(SqlInt32.Subtract((SqlInt32)a, (SqlInt32)b));
        n = n * 31 + (int)(int)(SqlInt32.Multiply((SqlInt32)a, (SqlInt32)b));
        n = n * 31 + (int)(int)(SqlInt32.Divide((SqlInt32)a, (SqlInt32)b));
        n = n * 31 + (int)(int)(SqlInt32.Mod((SqlInt32)a, (SqlInt32)b));
        n = n * 31 + (int)(int)(SqlInt32.Modulus((SqlInt32)a, (SqlInt32)b));
        n = n * 31 + (int)(int)(-(SqlInt32)a);
        return n;
    }

    public static int SqlInt64Compare(int v)
    {
        long a = ((long)v * 3), b = 3L;
        int n = 0;
        n = n * 31 + Bit((bool)((SqlInt64)a == (SqlInt64)b));
        n = n * 31 + Bit((bool)((SqlInt64)a != (SqlInt64)b));
        n = n * 31 + Bit((bool)((SqlInt64)a < (SqlInt64)b));
        n = n * 31 + Bit((bool)((SqlInt64)a > (SqlInt64)b));
        n = n * 31 + Bit((bool)((SqlInt64)a <= (SqlInt64)b));
        n = n * 31 + Bit((bool)((SqlInt64)a >= (SqlInt64)b));
        n = n * 31 + Bit((bool)(SqlInt64.Equals((SqlInt64)a, (SqlInt64)b)));
        n = n * 31 + Bit((bool)(SqlInt64.NotEquals((SqlInt64)a, (SqlInt64)b)));
        n = n * 31 + Bit((bool)(SqlInt64.LessThan((SqlInt64)a, (SqlInt64)b)));
        n = n * 31 + Bit((bool)(SqlInt64.GreaterThan((SqlInt64)a, (SqlInt64)b)));
        n = n * 31 + Bit((bool)(SqlInt64.LessThanOrEqual((SqlInt64)a, (SqlInt64)b)));
        n = n * 31 + Bit((bool)(SqlInt64.GreaterThanOrEqual((SqlInt64)a, (SqlInt64)b)));
        return n;
    }

    public static int SqlInt64Logical(int v)
    {
        long a = ((long)v * 3), b = 3L;
        int n = 0;
        n = n * 31 + (int)(long)((SqlInt64)a & (SqlInt64)b);
        n = n * 31 + (int)(long)((SqlInt64)a | (SqlInt64)b);
        n = n * 31 + (int)(long)((SqlInt64)a ^ (SqlInt64)b);
        n = n * 31 + (int)(long)(SqlInt64.BitwiseAnd((SqlInt64)a, (SqlInt64)b));
        n = n * 31 + (int)(long)(SqlInt64.BitwiseOr((SqlInt64)a, (SqlInt64)b));
        n = n * 31 + (int)(long)(SqlInt64.Xor((SqlInt64)a, (SqlInt64)b));
        n = n * 31 + (int)(long)(~(SqlInt64)a);
        n = n * 31 + (int)(long)(SqlInt64.OnesComplement((SqlInt64)a));
        return n;
    }

    public static int SqlInt64Arithmetic(int v)
    {
        long a = ((long)v * 3), b = 3L;
        int n = 0;
        n = n * 31 + (int)(long)((SqlInt64)a + (SqlInt64)b);
        n = n * 31 + (int)(long)((SqlInt64)a - (SqlInt64)b);
        n = n * 31 + (int)(long)((SqlInt64)a * (SqlInt64)b);
        n = n * 31 + (int)(long)((SqlInt64)a / (SqlInt64)b);
        n = n * 31 + (int)(long)((SqlInt64)a % (SqlInt64)b);
        n = n * 31 + (int)(long)(SqlInt64.Add((SqlInt64)a, (SqlInt64)b));
        n = n * 31 + (int)(long)(SqlInt64.Subtract((SqlInt64)a, (SqlInt64)b));
        n = n * 31 + (int)(long)(SqlInt64.Multiply((SqlInt64)a, (SqlInt64)b));
        n = n * 31 + (int)(long)(SqlInt64.Divide((SqlInt64)a, (SqlInt64)b));
        n = n * 31 + (int)(long)(SqlInt64.Mod((SqlInt64)a, (SqlInt64)b));
        n = n * 31 + (int)(long)(SqlInt64.Modulus((SqlInt64)a, (SqlInt64)b));
        n = n * 31 + (int)(long)(-(SqlInt64)a);
        return n;
    }

    public static int Conversions(int v)
    {
        byte b = (byte)v;
        short s = b;
        int i = s;
        long l = i;
        bool f = v > 0;
        int n = 0;
        n = n * 31 + Bit((bool)(SqlBoolean)(SqlByte)b);
        n = n * 31 + Bit((bool)(SqlBoolean)(SqlInt16)s);
        n = n * 31 + Bit((bool)(SqlBoolean)(SqlInt32)i);
        n = n * 31 + Bit((bool)(SqlBoolean)(SqlInt64)l);
        n = n * 31 + (int)(byte)(SqlByte)(SqlBoolean)f;
        n = n * 31 + (int)(byte)(SqlByte)(SqlInt16)s;
        n = n * 31 + (int)(byte)(SqlByte)(SqlInt32)i;
        n = n * 31 + (int)(byte)(SqlByte)(SqlInt64)l;
        n = n * 31 + (int)(short)(SqlInt16)(SqlBoolean)f;
        n = n * 31 + (int)(short)(SqlInt16)(SqlByte)b;
        n = n * 31 + (int)(short)(SqlInt16)(SqlInt32)i;
        n = n * 31 + (int)(short)(SqlInt16)(SqlInt64)l;
        n = n * 31 + (int)(int)(SqlInt32)(SqlBoolean)f;
        n = n * 31 + (int)(int)(SqlInt32)(SqlByte)b;
        n = n * 31 + (int)(int)(SqlInt32)(SqlInt16)s;
        n = n * 31 + (int)(int)(SqlInt32)(SqlInt64)l;
        n = n * 31 + (int)(long)(SqlInt64)(SqlBoolean)f;
        n = n * 31 + (int)(long)(SqlInt64)(SqlByte)b;
        n = n * 31 + (int)(long)(SqlInt64)(SqlInt16)s;
        n = n * 31 + (int)(long)(SqlInt64)(SqlInt32)i;
        return n;
    }

    public static int Faults(int v)
    {
        int n = 0;
        try { n += (byte)((SqlByte)(byte)255 + (SqlByte)(byte)1); }
        catch (OverflowException) { n++; }
        try { n += (short)((SqlInt16)short.MinValue % (SqlInt16)(short)-1); }
        catch (OverflowException) { n += 2; }
        try { n += (int)((SqlInt32)v / (SqlInt32)0); }
        catch (DivideByZeroException) { n += 4; }
        try { n += (int)(long)((SqlInt64)long.MinValue * (SqlInt64)1L); }
        catch (OverflowException) { n += 8; }
        try { n += (byte)(SqlByte)(SqlInt32)v; }
        catch (OverflowException) { n += 16; }
        return n;
    }
}
