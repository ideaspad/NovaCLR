using System;
using System.Reflection;
using System.Runtime.InteropServices;

public enum EnumDefaultLeft { Below = -42, Above = 57 }
public enum EnumDefaultRight { Shadow = -42 }
public enum EnumDefaultTiny : sbyte { Floor = -119 }
public enum EnumDefaultWide : ulong { Upper = 0xfadcb10981234567UL }
public enum EnumDefaultOctet : byte { High = 249 }
public enum EnumDefaultShort : short { Low = -29701 }
public enum EnumDefaultWord : ushort { High = 63489 }
public enum EnumDefaultUnsigned : uint { Mask = 0xf135790bU }
public enum EnumDefaultLong : long { Low = -0x74ca1234f3a4791L }

public sealed class EnumDefaultProbe
{
    public EnumDefaultProbe(EnumDefaultRight value = EnumDefaultRight.Shadow) { }

    public static int Pair(EnumDefaultLeft left = EnumDefaultLeft.Below,
                           EnumDefaultRight right = EnumDefaultRight.Shadow,
                           EnumDefaultLeft unnamed = (EnumDefaultLeft)321, int extra = 73) => extra;
    public static int Widths(EnumDefaultTiny small = EnumDefaultTiny.Floor,
                             EnumDefaultWide large = EnumDefaultWide.Upper) => (int)small;
    public static int Narrow(EnumDefaultOctet octet = EnumDefaultOctet.High,
                             EnumDefaultShort signed = EnumDefaultShort.Low,
                             EnumDefaultWord word = EnumDefaultWord.High) => (int)word;
    public static int HighBits(EnumDefaultUnsigned mask = EnumDefaultUnsigned.Mask,
                               EnumDefaultLong first = EnumDefaultLong.Low) => (int)mask;
    public static int Absent(EnumDefaultLeft required, [Optional] EnumDefaultRight optional) => (int)required;
}

public static class EnumDefaultCases
{
    public static int Declaration(int x)
    {
        var p = typeof(EnumDefaultProbe).GetMethod("Pair").GetParameters();
        return p.Length == 4 && p[0].Name == "left" && p[1].Position == 1 &&
            p[0].ParameterType == typeof(EnumDefaultLeft) && p[1].ParameterType == typeof(EnumDefaultRight) &&
            p[2].ParameterType == p[0].ParameterType && p[1].IsOptional ? x + 21 : -1;
    }

    public static int DistinctBoxes(int x)
    {
        var p = typeof(EnumDefaultProbe).GetMethod("Pair").GetParameters();
        object a = p[0].DefaultValue;
        object b = p[1].DefaultValue;
        GC.Collect();
        return a.GetType() == typeof(EnumDefaultLeft) && b.GetType() == typeof(EnumDefaultRight) &&
            a.GetType() != b.GetType() && !a.Equals(b) && !a.Equals(p[0].RawDefaultValue) &&
            a.Equals(p[0].DefaultValue) ? x + (int)(EnumDefaultLeft)a : -1;
    }

    public static int Underlying(int x)
    {
        var p = typeof(EnumDefaultProbe).GetMethod("Pair").GetParameters();
        object a = p[0].RawDefaultValue;
        object b = p[1].RawDefaultValue;
        return a.GetType() == typeof(int) && b.GetType() == typeof(int) && a.Equals(b) &&
            p[0].HasDefaultValue && p[1].HasDefaultValue ? x * (int)a + (int)p[3].DefaultValue : -1;
    }

    public static int Unnamed(int x)
    {
        var p = typeof(EnumDefaultProbe).GetMethod("Pair").GetParameters()[2];
        return p.DefaultValue.GetType() == p.ParameterType && p.DefaultValue is EnumDefaultLeft &&
            !(p.DefaultValue is EnumDefaultRight) && !(p.DefaultValue is int) && !(p.RawDefaultValue is EnumDefaultLeft) ?
            x + (int)(EnumDefaultLeft)p.DefaultValue - (int)p.RawDefaultValue * 3 : -1;
    }

    public static int Constructor(int x)
    {
        var p = typeof(EnumDefaultProbe).GetConstructors()[0].GetParameters()[0];
        return p.HasDefaultValue && p.IsOptional && p.DefaultValue.GetType() == typeof(EnumDefaultRight) &&
            p.RawDefaultValue.GetType() == typeof(int) ? x ^ (int)(EnumDefaultRight)p.DefaultValue : -1;
    }

    public static int Missing(int x)
    {
        var p = typeof(EnumDefaultProbe).GetMethod("Absent").GetParameters();
        return !p[0].HasDefaultValue && p[0].DefaultValue == DBNull.Value &&
            !p[1].HasDefaultValue && p[1].RawDefaultValue == Type.Missing ? x - 93 : -1;
    }

    public static int Widths(int x)
    {
        var p = typeof(EnumDefaultProbe).GetMethod("Widths").GetParameters();
        return p[0].DefaultValue.GetType() == p[0].ParameterType &&
            p[1].DefaultValue.GetType() == p[1].ParameterType &&
            p[0].RawDefaultValue.GetType() == typeof(sbyte) && p[1].RawDefaultValue.GetType() == typeof(ulong) ?
            x + (sbyte)p[0].RawDefaultValue + (int)((ulong)p[1].RawDefaultValue >> 32) +
            (sbyte)p[0].DefaultValue + (int)(ulong)p[1].DefaultValue : -1;
    }

    public static int Narrow(int x)
    {
        var p = typeof(EnumDefaultProbe).GetMethod("Narrow").GetParameters();
        return p[0].DefaultValue.GetType() == p[0].ParameterType &&
            p[1].DefaultValue.GetType() == p[1].ParameterType && p[2].DefaultValue.GetType() == p[2].ParameterType &&
            (byte)p[0].RawDefaultValue == (byte)p[0].DefaultValue &&
            (short)p[1].RawDefaultValue == (short)p[1].DefaultValue &&
            (ushort)p[2].RawDefaultValue == (ushort)p[2].DefaultValue ?
            x + (byte)p[0].DefaultValue + (short)p[1].DefaultValue + (ushort)p[2].DefaultValue : -1;
    }

    public static int HighBits(int x)
    {
        var p = typeof(EnumDefaultProbe).GetMethod("HighBits").GetParameters();
        object a = p[0].DefaultValue;
        object b = p[1].DefaultValue;
        return a.GetType() == p[0].ParameterType && b.GetType() == p[1].ParameterType &&
            (uint)p[0].RawDefaultValue == (uint)a && (long)p[1].RawDefaultValue == (long)b ?
            x ^ (int)(uint)a ^ (int)((long)b >> 32) : -1;
    }
}
