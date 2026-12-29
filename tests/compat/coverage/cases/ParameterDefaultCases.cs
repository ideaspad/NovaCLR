using System;
using System.Reflection;
using System.Runtime.InteropServices;

public sealed class ParameterDefaultProbe
{
    public readonly int Seed;
    public ParameterDefaultProbe(int seed = -41, string label = "café", bool enabled = true) =>
        Seed = enabled ? seed + label.Length : seed;

    public static int Mix(int required, int scale = 17, int offset = -23, string title = "Δelta",
                          string empty = null, bool active = false) =>
        active ? required * scale + offset : required + title.Length;

    public static int Absent(int required, [Optional] int argument, [Optional] object value) => required;

    public static int Narrow(short amount = -7, byte marker = 211, char letter = 'Q', long number = -9000000003L) =>
        (int)(amount + marker + letter + number);
}

public static class ParameterDefaultCases
{
    public static int IntDefaults(int x)
    {
        var p = typeof(ParameterDefaultProbe).GetMethod("Mix").GetParameters();
        if (!p[1].HasDefaultValue || !p[2].IsOptional || p[0].HasDefaultValue) return -1;
        return x * (int)p[1].DefaultValue + (int)p[2].RawDefaultValue;
    }

    public static int ConstructorDefaults(int x)
    {
        var p = typeof(ParameterDefaultProbe).GetConstructors()[0].GetParameters();
        if (p.Length != 3 || p[0].Name != "seed" || !p[0].HasDefaultValue || !p[2].IsOptional) return -1;
        return x + (int)p[0].RawDefaultValue + ((bool)p[2].DefaultValue ? 59 : 0);
    }

    public static int ConstructorText(int x)
    {
        var p = typeof(ParameterDefaultProbe).GetConstructors()[0].GetParameters()[1];
        return p.HasDefaultValue && (string)p.RawDefaultValue == "café" ? x + 29 : -1;
    }

    public static int NullConstant(int x)
    {
        var p = typeof(ParameterDefaultProbe).GetMethod("Mix").GetParameters()[4];
        return p.HasDefaultValue && p.DefaultValue == null && p.RawDefaultValue == null ? x - 47 : -1;
    }

    public static int TextAndBool(int x)
    {
        var p = typeof(ParameterDefaultProbe).GetMethod("Mix").GetParameters();
        return (string)p[3].DefaultValue == "Δelta" && !(bool)p[5].RawDefaultValue ? x ^ 41 : -1;
    }

    public static int MissingAndDbNull(int x)
    {
        var p = typeof(ParameterDefaultProbe).GetMethod("Absent").GetParameters();
        if (p[0].HasDefaultValue || p[1].HasDefaultValue || p[2].HasDefaultValue || !p[1].IsOptional) return -1;
        object missing = p[1].DefaultValue;
        GC.Collect();
        return p[0].DefaultValue == DBNull.Value && p[0].RawDefaultValue == DBNull.Value &&
            missing == Missing.Value && missing == Type.Missing && missing != DBNull.Value &&
            p[2].RawDefaultValue == Missing.Value ? x + 71 : -1;
    }

    public static int NarrowDefaults(int x)
    {
        var p = typeof(ParameterDefaultProbe).GetMethod("Narrow").GetParameters();
        return x + (short)p[0].DefaultValue + (byte)p[1].RawDefaultValue + (char)p[2].DefaultValue +
            (int)(long)p[3].RawDefaultValue;
    }

    public static int SentinelTypes(int x)
    {
        var p = typeof(ParameterDefaultProbe).GetMethod("Absent").GetParameters();
        var required = p[0].DefaultValue.GetType();
        var optional = p[2].RawDefaultValue.GetType();
        return required.FullName == "System.DBNull" && optional.FullName == "System.Reflection.Missing" &&
            required != optional && required == DBNull.Value.GetType() && optional == Type.Missing.GetType()
            ? x - 101 : -1;
    }
}
