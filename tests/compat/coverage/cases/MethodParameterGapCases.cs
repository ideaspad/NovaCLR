using System;

public interface IMethodPair<T, U>
{
}

public class MethodHost<T>
{
    public static void Pick<U, V, W>() where U : T where V : U where W : IMethodPair<T, V> { }
    public static void Other<U>() where U : T { }
    public static void Plain() { }
}

public class AlternateMethodHost<T>
{
    public static void Pick<U, V, W>() where U : T where V : U where W : IMethodPair<T, V> { }
}

public class MethodLimits
{
    public static void Pick<U, V>() where U : class, new() where V : struct { }
}

public static class MethodParameterGapCases
{
    public static int Owners(int x)
    {
        Type owner = typeof(MethodHost<>);
        Type[] a = owner.GetMethod("Pick").GetGenericArguments();
        Type[] b = typeof(AlternateMethodHost<>).GetMethod("Pick").GetGenericArguments();
        if (a.Length != 3 || b.Length != 3 || a[0] == b[0]) return -1;
        if (a[0] == owner.GetGenericArguments()[0] || a[0] == owner.GetMethod("Other").GetGenericArguments()[0])
            return -2;
        if (a[x & 1].DeclaringType != owner || a[0].MetadataToken == b[0].MetadataToken) return -3;
        if (!a[1].IsGenericParameter || a[1].GenericParameterPosition != 1 || a[1] == a[0]) return -4;
        return x ^ 491;
    }

    public static int MixedVariables(int x)
    {
        Type owner = typeof(MethodHost<>);
        Type[] parameters = owner.GetMethod("Pick").GetGenericArguments();
        Type host = owner.GetGenericArguments()[0];
        if (parameters[0].GetGenericParameterConstraints()[0] != host) return -1;
        if (parameters[1].GetGenericParameterConstraints()[0] != parameters[0]) return -2;
        Type link = parameters[2].GetGenericParameterConstraints()[0];
        if (!link.ContainsGenericParameters || link.GetGenericTypeDefinition() != typeof(IMethodPair<,>)) return -3;
        Type[] args = link.GenericTypeArguments;
        if (args.Length != 2 || args[0] != host || args[1] != parameters[1]) return -4;
        if (link.GetGenericArguments()[x & 1] != args[x & 1]) return -5;
        Type[] other = typeof(AlternateMethodHost<>).GetMethod("Pick").GetGenericArguments();
        if (other[2].GetGenericParameterConstraints()[0] == link) return -6;
        return x ^ 499;
    }

    public static int FreshArrays(int x)
    {
        Type owner = typeof(MethodHost<>);
        Type[] first = owner.GetMethod("Pick").GetGenericArguments();
        Type[] again = owner.GetMethod("Pick").GetGenericArguments();
        if (first == again || first[x & 1] != again[x & 1]) return -1;
        first[x & 1] = null;
        if (again[x & 1] == null || again[x & 1] != owner.GetMethod("Pick").GetGenericArguments()[x & 1])
            return -2;
        if (owner.GetMethod("Plain").GetGenericArguments().Length != 0) return -3;
        return x ^ 503;
    }

    public static int SpecialConstraints(int x)
    {
        Type[] args = typeof(MethodLimits).GetMethod("Pick").GetGenericArguments();
        if (args.Length != 2 || args[x & 1].DeclaringType != typeof(MethodLimits)) return -1;
        if (args[0].GetGenericParameterConstraints().Length != 0) return -2;
        Type[] limits = args[1].GetGenericParameterConstraints();
        if (limits.Length != 1 || limits[0] != typeof(ValueType)) return -3;
        if (args[x & 1].GenericParameterPosition != (x & 1)) return -4;
        return x ^ 509;
    }
}
