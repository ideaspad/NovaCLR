using System;
using System.Reflection;
using System.Runtime.CompilerServices;
using System.Runtime.InteropServices;

public sealed class AttributeDefaultProbe
{
    public AttributeDefaultProbe([Optional, DateTimeConstant(3155378975999999999L)] DateTime value) { }
    public static void Money(decimal amount = -123456789.00500m) { }
    public static void Explicit([DecimalConstant(12, 128, -1, 123456, -128)] decimal negative,
                                [DecimalConstant(28, 0, 0xFFFFFF01u, 0xEEE0ABCDu, 17u)] decimal positive) { }
    public static void Dates([DateTimeConstant(0)] DateTime first,
                             [Optional, DateTimeConstant(638999812345678901L)] DateTime second) { }
    public static void Absent(decimal required, [Optional] DateTime optional) { }
}

public static class AttributeDefaultCases
{
    public static int Types(int x)
    {
        var money = typeof(AttributeDefaultProbe).GetMethod("Money").GetParameters()[0];
        var when = typeof(AttributeDefaultProbe).GetMethod("Dates").GetParameters()[1];
        return money.ParameterType == typeof(decimal) && when.ParameterType == typeof(DateTime) &&
               money.IsOptional && when.IsOptional ? x + 101 : -1;
    }

    public static int HasDecimal(int x)
    {
        var p = typeof(AttributeDefaultProbe).GetMethod("Money").GetParameters()[0];
        return p.HasDefaultValue ? x + 102 : -1;
    }

    public static int HasDate(int x)
    {
        var p = typeof(AttributeDefaultProbe).GetMethod("Dates").GetParameters();
        return p[0].HasDefaultValue && !p[0].IsOptional && p[1].HasDefaultValue ? x + 103 : -1;
    }

    public static int DecimalValue(int x)
    {
        object boxed = typeof(AttributeDefaultProbe).GetMethod("Money").GetParameters()[0].DefaultValue;
        GC.Collect();
        int[] bits = decimal.GetBits((decimal)boxed);
        return x ^ bits[0] ^ bits[1] ^ bits[2] ^ bits[3];
    }

    public static int DecimalRaw(int x)
    {
        object boxed = typeof(AttributeDefaultProbe).GetMethod("Money").GetParameters()[0].RawDefaultValue;
        int[] bits = decimal.GetBits((decimal)boxed);
        return x ^ bits[0] ^ bits[1] ^ bits[2] ^ bits[3];
    }

    public static int DateValue(int x)
    {
        object boxed = typeof(AttributeDefaultProbe).GetMethod("Dates").GetParameters()[1].DefaultValue;
        GC.Collect();
        long ticks = ((DateTime)boxed).Ticks;
        return x ^ (int)ticks ^ (int)(ticks >> 32);
    }

    public static int DateRaw(int x)
    {
        object boxed = typeof(AttributeDefaultProbe).GetConstructors()[0].GetParameters()[0].RawDefaultValue;
        long ticks = ((DateTime)boxed).Ticks;
        return x ^ (int)ticks ^ (int)(ticks >> 32);
    }

    public static int Missing(int x)
    {
        var p = typeof(AttributeDefaultProbe).GetMethod("Absent").GetParameters();
        return !p[0].HasDefaultValue && p[0].DefaultValue == DBNull.Value &&
               !p[1].HasDefaultValue && p[1].RawDefaultValue == Type.Missing ? x - 93 : -1;
    }

    public static int ExplicitSigned(int x)
    {
        var p = typeof(AttributeDefaultProbe).GetMethod("Explicit").GetParameters()[0];
        int[] value = decimal.GetBits((decimal)p.DefaultValue);
        int[] raw = decimal.GetBits((decimal)p.RawDefaultValue);
        return !p.IsOptional && p.HasDefaultValue && value[0] == raw[0] && value[1] == raw[1] &&
               value[2] == raw[2] && value[3] == raw[3] ?
               x + value[0] + value[1] * 3 + value[2] * 5 + value[3] * 7 : -1;
    }

    public static int ExplicitUnsigned(int x)
    {
        var p = typeof(AttributeDefaultProbe).GetMethod("Explicit").GetParameters()[1];
        int[] raw = decimal.GetBits((decimal)p.RawDefaultValue);
        GC.Collect();
        int[] value = decimal.GetBits((decimal)p.DefaultValue);
        return p.HasDefaultValue && value[0] == raw[0] && value[1] == raw[1] &&
               value[2] == raw[2] && value[3] == raw[3] ?
               x ^ raw[0] ^ raw[1] ^ raw[2] ^ raw[3] : -1;
    }

    public static int DateBounds(int x)
    {
        var first = typeof(AttributeDefaultProbe).GetMethod("Dates").GetParameters()[0];
        var last = typeof(AttributeDefaultProbe).GetConstructors()[0].GetParameters()[0];
        var start = (DateTime)first.RawDefaultValue;
        var stop = (DateTime)last.DefaultValue;
        return start.Ticks == 0 && stop.Ticks == 3155378975999999999L &&
               start.Kind == DateTimeKind.Unspecified && stop.Kind == DateTimeKind.Unspecified ? x + 104 : -1;
    }

    public static int BoxTypes(int x)
    {
        var p = typeof(AttributeDefaultProbe).GetMethod("Money").GetParameters()[0];
        var d = typeof(AttributeDefaultProbe).GetMethod("Dates").GetParameters()[1];
        object amount = p.RawDefaultValue;
        object when = d.DefaultValue;
        GC.Collect();
        return amount.GetType() == p.ParameterType && when.GetType() == d.ParameterType &&
               amount is decimal && when is DateTime && !(when is decimal) && !(amount is DateTime)
               ? x + 105 : -1;
    }
}
