using System;

public static class TypeArgumentGapCases
{
    public static int NestedArgumentOrder(int x)
    {
        Type owner = typeof(Tuple<Func<int, string>, ValueTuple<long, bool>>);
        Type[] outer = owner.GetGenericArguments();
        if (outer.Length != 2 || outer[0] == outer[1]) return -1;
        Type child = outer[x & 1];
        Type[] args = child.GenericTypeArguments;
        if (args.Length != 2 || child.IsGenericParameter) return -2;
        if ((x & 1) == 0)
        {
            if (args[0] != typeof(int) || args[1] != typeof(string)) return -3;
            if (child.GetGenericTypeDefinition() != typeof(Func<,>)) return -4;
        }
        else
        {
            if (args[0] != typeof(long) || args[1] != typeof(bool)) return -5;
            if (child.GetGenericTypeDefinition() != typeof(ValueTuple<,>)) return -6;
        }
        return x ^ 397;
    }

    public static int NestedIdentity(int x)
    {
        Type[] args = typeof(Func<Tuple<byte, int>, Tuple<int, byte>, Tuple<byte, int>>).GenericTypeArguments;
        if (args.Length != 3 || args[0] != args[2] || args[0] == args[1]) return -1;
        Type standalone = typeof(Tuple<byte, int>);
        if (args[0] != standalone || args[1] == standalone) return -2;
        if (standalone.GetGenericTypeDefinition() != args[1].GetGenericTypeDefinition()) return -3;
        Type[] copy = args[x & 1].GetGenericArguments();
        copy[0] = null;
        Type[] next = args[x & 1].GenericTypeArguments;
        if (copy == next || next[0] != ((x & 1) == 0 ? typeof(byte) : typeof(int))) return -4;
        return x ^ 401;
    }

    public static int NestedParameterOwner(int x)
    {
        Type outer = typeof(Tuple<Func<string, ValueTuple<int[], bool>>, short>);
        Type inner = outer.GenericTypeArguments[0].GetGenericArguments()[1];
        Type definition = inner.GetGenericTypeDefinition();
        if (definition != typeof(ValueTuple<,>) || definition.GenericTypeArguments.Length != 0) return -1;
        Type parameter = definition.GetGenericArguments()[x & 1];
        if (!parameter.IsGenericParameter || parameter.GenericParameterPosition != (x & 1)) return -2;
        if (parameter.DeclaringType != definition || parameter == typeof(Tuple<,>).GetGenericArguments()[x & 1])
            return -3;
        Type[] args = inner.GetGenericArguments();
        if (args[0] != typeof(int[]) || args[1] != typeof(bool)) return -4;
        return x ^ 409;
    }
}
