using System;
using System.Reflection;

public sealed class MethodSpecOwner
{
    public static int Read<T>(int x)
    {
        MethodBase owner = MethodBase.GetCurrentMethod();
        Type[] parameters = owner.GetGenericArguments();
        if (parameters.Length != 1 || !parameters[0].IsGenericMethodParameter) return -1;
        if (parameters[0].DeclaringMethod != owner || parameters[0].GenericParameterPosition != 0) return -2;
        if (parameters[0].DeclaringType != typeof(MethodSpecOwner)) return -3;
        return x ^ 563;
    }

    public static void Pair<T, U>() { }
}

public static class TypeMethodSpecGapCases
{
    public static int LocalDeclaringMethod(int x)
    {
        Type[] parameters = typeof(MethodSpecOwner).GetMethod("Pair").GetGenericArguments();
        MethodBase owner = parameters[x & 1].DeclaringMethod;
        if (owner == null || owner.GetGenericArguments()[x & 1] != parameters[x & 1]) return -1;
        if (owner != typeof(MethodSpecOwner).GetMethod("Pair")) return -2;
        return x ^ 557;
    }

    public static int CurrentDefinition(int x)
    {
        return (x & 1) == 0 ? MethodSpecOwner.Read<int>(x) : MethodSpecOwner.Read<bool>(x);
    }
}
