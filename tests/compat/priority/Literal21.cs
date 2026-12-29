using System;
using Microsoft.VisualBasic;

public static class Literal21Cases
{
    private static class Local
    {
        public const float NegativeZero = -0.0f;
        public const double NegativeInfinity = double.NegativeInfinity;
        public const float Fraction = -1.0625f;
        public const double Smallest = double.Epsilon;
    }

    public static int SingleBits(int x)
    {
        var field = typeof(float).GetField(x < 0 ? "NaN" : "Epsilon")!;
        object value = field.GetValue(null)!;
        if (value.GetType() != typeof(float) || !(value is float) || value is double) return 401;
        if (!object.Equals(value, field.GetRawConstantValue())) return 402;
        return BitConverter.SingleToInt32Bits((float)value) ^ x;
    }

    public static int DoubleBits(int x)
    {
        var field = typeof(double).GetField(x < 0 ? "NegativeInfinity" : "MaxValue")!;
        object value = field.GetRawConstantValue()!;
        if (value.GetType() != typeof(double) || !(value is double) || value is float) return 403;
        long bits = BitConverter.DoubleToInt64Bits((double)value);
        return (int)(bits >> 32) ^ (int)bits ^ x;
    }

    public static int MathConstants(int x)
    {
        var pi = typeof(Math).GetField("PI")!;
        var tau = typeof(MathF).GetField("Tau")!;
        if (!pi.IsLiteral || !tau.IsLiteral || !tau.IsStatic) return 404;
        return (int)BitConverter.DoubleToInt64Bits((double)pi.GetValue(null)!) ^
            BitConverter.SingleToInt32Bits((float)tau.GetValue(null)!) ^ x;
    }

    public static int LocalSingle(int x)
    {
        var field = typeof(Local).GetField(x < 0 ? "NegativeZero" : "Fraction")!;
        var raw = field.GetRawConstantValue()!;
        if (x < 0 && !object.Equals(raw, (object)0.0f)) return 405;
        return BitConverter.SingleToInt32Bits((float)raw) ^ x;
    }

    public static int LocalDouble(int x)
    {
        var field = typeof(Local).GetField(x < 0 ? "NegativeInfinity" : "Smallest")!;
        var bits = BitConverter.DoubleToInt64Bits((double)field.GetValue(null)!);
        return (int)bits ^ (int)(bits >> 32) ^ x;
    }

    public static int NanEquality(int x)
    {
        object value = typeof(double).GetField("NaN")!.GetValue(null)!;
        object other = BitConverter.Int64BitsToDouble(0x7ff8000000000001L ^ (uint)x);
        if (!object.Equals(value, other) || object.Equals(value, (object)float.NaN)) return 406;
        return (int)BitConverter.DoubleToInt64Bits((double)other) ^ x;
    }

    public static int WrongWidth(int x)
    {
        try { return (int)(float)typeof(double).GetField("Epsilon")!.GetValue(null)!; }
        catch (InvalidCastException) { return x ^ 407; }
    }

    public static int Bytes(int x)
    {
        var signed = typeof(sbyte).GetField("MinValue")!.GetValue(null)!;
        var unsigned = typeof(byte).GetField("MaxValue")!.GetRawConstantValue()!;
        if (signed.GetType() != typeof(sbyte) || unsigned.GetType() != typeof(byte)) return 408;
        return (sbyte)signed * 256 + (byte)unsigned + x;
    }

    public static int Shorts(int x)
    {
        var signed = typeof(short).GetField("MinValue")!.GetRawConstantValue()!;
        var unsigned = typeof(ushort).GetField("MaxValue")!.GetValue(null)!;
        if (signed.GetType() != typeof(short) || unsigned.GetType() != typeof(ushort)) return 409;
        return (short)signed * 65536 + (ushort)unsigned + x;
    }

    public static int Enum16(int x)
    {
        var field = typeof(Constants).GetField(x < 0 ? "vbMaximizedFocus" : "vbHide")!;
        object value = field.GetValue(null)!;
        object raw = field.GetRawConstantValue()!;
        if (value.GetType() != typeof(AppWinStyle) || raw.GetType() != typeof(short)) return 410;
        if (object.Equals(value, raw) || !object.Equals(value, field.GetValue(null))) return 411;
        return (short)value ^ x;
    }

    public static int Enum32(int x)
    {
        var field = typeof(Constants).GetField("vbAbort")!;
        object value = field.GetValue(null)!;
        if (value.GetType() != typeof(MsgBoxResult)) return 412;
        var other = typeof(MsgBoxResult).GetField("Abort")!.GetValue(null)!;
        if (!object.Equals(other, value)) return 413;
        return (int)field.GetRawConstantValue()! ^ x;
    }
}
