using System;
using System.Reflection;
using System.Runtime.InteropServices;

public class ParameterRefProbe
{
    public int Value;

    public static int Compute(ref int live, out int doubled, in int delta, int amount)
    {
        live += delta;
        doubled = live * 2;
        return amount - doubled;
    }

    public virtual int Read(in int source) => source;

    public static void Touch([In, Out] ref int number, out string text, ref uint unsigned, bool byValue)
    {
        number += byValue ? 1 : 2;
        text = "m";
        unsigned++;
    }

    public static ref readonly int View(ref readonly int cell) => ref cell;

    public ref readonly int this[int row] => ref Value;
}

public static class ParameterRefCases
{
    public static int DirectionAndCall(int x)
    {
        var p = typeof(ParameterRefProbe).GetMethod("Compute").GetParameters();
        if (p.Length != 4 || p[0].IsIn || p[0].IsOut || !p[1].IsOut || p[1].IsIn ||
            !p[2].IsIn || p[2].IsOut || p[3].ParameterType.IsByRef) return -7;
        int live = x ^ 11;
        int delta = x + 1;
        int result = ParameterRefProbe.Compute(ref live, out int doubled, in delta, x * 5);
        return result ^ (doubled + live * 3);
    }

    public static int ParameterIdentity(int x)
    {
        var p = typeof(ParameterRefProbe).GetMethod("Compute").GetParameters();
        var type = p[0].ParameterType;
        return type.IsByRef && type.HasElementType && !type.IsPointer && !type.IsArray &&
            type == p[1].ParameterType && type == p[2].ParameterType && type != p[3].ParameterType &&
            type.GetElementType() == typeof(int) ? x + 13 : -7;
    }

    public static int DirectionNames(int x)
    {
        var p = typeof(ParameterRefProbe).GetMethod("Compute").GetParameters();
        return p[1].Position == 1 && p[1].Name == "doubled" && p[2].Name == "delta" &&
            p[3].Name == "amount" ? x ^ ((int)p[1].Attributes * 5 + (int)p[2].Attributes) : -7;
    }

    public static int BothFlags(int x)
    {
        var p = typeof(ParameterRefProbe).GetMethod("Touch").GetParameters();
        return p[0].IsIn && p[0].IsOut && p[1].IsOut && !p[1].IsIn &&
            p[0].ParameterType != p[2].ParameterType && p[2].ParameterType.GetElementType() == typeof(uint) &&
            p[3].ParameterType == typeof(bool) ? x + 23 : -7;
    }

    public static int ReferenceNames(int x)
    {
        var p = typeof(ParameterRefProbe).GetMethod("Touch").GetParameters();
        var type = p[1].ParameterType;
        return type.Name == "String&" && type.FullName == "System.String&" && type.Namespace == "System" &&
            type.IsByRef && type.GetElementType() == typeof(string) && type.BaseType == null ? x - 23 : -7;
    }

    public static int VirtualInput(int x)
    {
        var info = typeof(ParameterRefProbe).GetMethod("Read").GetParameters()[0];
        return info.IsIn && !info.IsOut && info.ParameterType.IsByRef &&
            info.ParameterType.GetElementType() == typeof(int) ? x + 31 : -7;
    }

    public static int ReadOnlyReturn(int x)
    {
        var m = typeof(ParameterRefProbe).GetMethod("View");
        var info = m.GetParameters()[0];
        return info.IsIn && info.ParameterType == m.ReturnType && m.ReturnType.IsByRef &&
            m.ReturnType.GetElementType() == typeof(int) ? x - 31 : -7;
    }

    public static int ReadOnlyIndex(int x)
    {
        var property = typeof(ParameterRefProbe).GetProperty("Item");
        var p = property.GetIndexParameters();
        return p.Length == 1 && p[0].Name == "row" && property.PropertyType.IsByRef &&
            p[0].ParameterType == property.PropertyType.GetElementType() ? x + 43 : -7;
    }
}
