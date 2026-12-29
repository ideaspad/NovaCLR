using System;
using System.Reflection;
using System.Runtime.CompilerServices;

public static class Reflect23Cases
{
    public static int Primitive(int x)
    {
        Type t = x < 0 ? typeof(bool) : typeof(char);
        if (!t.IsPrimitive || t.IsClass || t.IsInterface || t.IsAbstract || !t.IsSealed) return -1;
        return x ^ (typeof(long).IsPrimitive ? 101 : 13) ^ (typeof(TimeSpan).IsPrimitive ? 5 : 7);
    }

    public static int Nested(int x)
    {
        Type t = x < 0 ? typeof(DayOfWeek) : typeof(Environment.SpecialFolder);
        if (t.IsPrimitive || !t.IsVisible || !t.IsSealed || t.IsClass || t.IsInterface) return -2;
        return x ^ (t.IsPublic ? 11 : 13) ^ (t.IsNested ? 3 : 17) ^ (t.IsNestedPublic ? 5 : 31);
    }

    public static int NestedAccess(int x)
    {
        Type t = typeof(Environment.SpecialFolder);
        if (t.IsNestedPrivate || t.IsNestedAssembly || t.IsNestedFamily || t.IsNotPublic) return -3;
        return x ^ (t.IsNestedFamANDAssem ? 13 : 42) ^ (t.IsNestedFamORAssem ? 3 : 31);
    }

    public static int Class(int x)
    {
        Type t = x == 0 ? typeof(object) : typeof(string);
        if (!t.IsClass || !t.IsPublic || t.IsAbstract || t.IsInterface || t.IsValueType) return -4;
        return x ^ (t.IsSealed ? 37 : 19);
    }

    public static int Form(int x)
    {
        Type t = x == 0 ? typeof(string) : typeof(float);
        if (t.IsArray || t.IsSZArray || t.IsVariableBoundArray || t.HasElementType || t.IsByRef) return -5;
        if (t.IsPointer || t.IsByRefLike || t.IsFunctionPointer || t.IsUnmanagedFunctionPointer) return -6;
        return x ^ (t.IsTypeDefinition ? 21 : 24);
    }

    public static int Generic(int x)
    {
        Type t = x == 0 ? typeof(object) : typeof(ulong);
        if (t.IsGenericType || t.IsGenericTypeDefinition || t.IsConstructedGenericType) return -7;
        if (t.IsGenericParameter || t.IsGenericMethodParameter || t.IsGenericTypeParameter) return -8;
        if (t.ContainsGenericParameters || t.IsSignatureType) return -9;
        return x ^ (t.IsPrimitive ? 31 : 99);
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static void Hidden(Exception e) => throw e;

    [MethodImpl(MethodImplOptions.NoInlining)]
    internal static void Internal(Exception e) => throw e;

    public static int Access(int x)
    {
        try
        {
            if (x < 0) Internal(new Exception());
            Hidden(new Exception());
        }
        catch (Exception e)
        {
            var m = e.TargetSite!;
            if (!m.IsStatic || m.IsPublic || m.IsFamily || m.IsFamilyAndAssembly || m.IsFamilyOrAssembly) return -10;
            return x ^ (m.IsAssembly ? 13 : 19) ^ (m.IsPrivate ? 17 : 27);
        }
        return -11;
    }

    public static int Dispatch(int x)
    {
        try { Hidden(new Exception()); }
        catch (Exception e)
        {
            var m = e.TargetSite!;
            if (m.IsAbstract || m.IsVirtual || m.IsConstructor || m.IsSpecialName || m.IsFinal) return -12;
            return x ^ (m.IsHideBySig ? 77 : 42);
        }
        return -13;
    }

    public static int Flags(int x)
    {
        try { Internal(new Exception()); }
        catch (Exception e)
        {
            var m = e.TargetSite!;
            return x ^ (int)m.Attributes ^ ((int)m.CallingConvention << 16)
                     ^ ((int)m.GetMethodImplementationFlags() << 11) ^ (int)m.MethodImplementationFlags;
        }
        return -14;
    }

    public static int GenericMethod(int x)
    {
        try { Hidden(new Exception()); }
        catch (Exception e)
        {
            var m = e.TargetSite!;
            if (m.IsGenericMethod || m.IsGenericMethodDefinition || m.ContainsGenericParameters) return -15;
            return x ^ (m.IsConstructedGenericMethod ? 51 : 27);
        }
        return -16;
    }
}
