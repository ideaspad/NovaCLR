using System;

public class ConstraintBase
{
}

public interface IConstraintMarker
{
}

public interface IConstraintLink<T>
{
}

public sealed class ConstraintSet<T, U, V, W>
    where T : ConstraintBase, IConstraintMarker, new()
    where U : T
    where V : IConstraintLink<U>
    where W : class, new()
{
}

public class ConstraintContainer<T>
{
    public sealed class Inner<U> where U : T, IConstraintLink<T>
    {
    }
}

public static class TypeConstraintGapCases
{
    public static int OrderedConstraints(int x)
    {
        Type[] parameters = typeof(ConstraintSet<,,,>).GetGenericArguments();
        Type[] first = parameters[0].GetGenericParameterConstraints();
        Type[] second = parameters[0].GetGenericParameterConstraints();
        if (first == second || first.Length != 2 || second.Length != 2) return -1;
        if (first[0] != typeof(ConstraintBase) || first[1] != typeof(IConstraintMarker)) return -2;
        first[x & 1] = null;
        if (second[x & 1] == null || second[x & 1] != parameters[0].GetGenericParameterConstraints()[x & 1])
            return -3;
        if (parameters[3].GetGenericParameterConstraints().Length != 0) return -4;
        return x ^ 461;
    }

    public static int OpenParameter(int x)
    {
        Type[] parameters = typeof(ConstraintSet<,,,>).GetGenericArguments();
        Type direct = parameters[1].GetGenericParameterConstraints()[0];
        if (direct != parameters[0] || direct == parameters[1]) return -1;
        Type link = parameters[2].GetGenericParameterConstraints()[0];
        if (!link.IsGenericType || link.IsGenericTypeDefinition || !link.ContainsGenericParameters) return -2;
        if (link.GetGenericTypeDefinition() != typeof(IConstraintLink<>)) return -3;
        if (link.GetGenericArguments()[0] != parameters[1] || link.GenericTypeArguments[0] != parameters[1]) return -4;
        if (parameters[2].GetGenericParameterConstraints()[0] != link) return -5;
        return x ^ 463;
    }

    public static int NestedDefinition(int x)
    {
        Type owner = typeof(ConstraintContainer<>.Inner<>);
        Type[] args = owner.GetGenericArguments();
        Type[] limits = args[1].GetGenericParameterConstraints();
        if (args.Length != 2 || limits.Length != 2) return -1;
        if (owner.DeclaringType != typeof(ConstraintContainer<>) || args[0].DeclaringType != owner) return -2;
        if (limits[0] != args[0] || args[0] == owner.DeclaringType.GetGenericArguments()[0]) return -3;
        if (limits[1].GetGenericTypeDefinition() != typeof(IConstraintLink<>)) return -4;
        if (limits[1].GetGenericArguments()[0] != args[0]) return -5;
        if (limits[1] == typeof(ConstraintSet<,,,>).GetGenericArguments()[2].GetGenericParameterConstraints()[0])
            return -6;
        return x ^ 467;
    }

    public static int FrameworkConstraints(int x)
    {
        Type item = typeof(Nullable<>).GetGenericArguments()[0];
        Type[] limits = item.GetGenericParameterConstraints();
        if (limits.Length != 1 || limits[0] != typeof(ValueType)) return -1;
        if (typeof(Func<,>).GetGenericArguments()[x & 1].GetGenericParameterConstraints().Length != 0) return -2;
        if (limits[0].IsGenericParameter || limits[0].ContainsGenericParameters) return -3;
        return x ^ 479;
    }

    public static int InvalidReceiver(int x)
    {
        try
        {
            Type value = x == 0 ? typeof(int) : typeof(ConstraintContainer<>);
            return value.GetGenericParameterConstraints().Length;
        }
        catch (InvalidOperationException)
        {
            return x ^ 487;
        }
    }
}
