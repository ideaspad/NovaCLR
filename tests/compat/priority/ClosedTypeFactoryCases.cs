using System;

public sealed class MirrorCell<T> { }
public sealed class MirrorPair<TLeft, TRight> { }
public sealed class MirrorLink<TBase, TChild> where TChild : TBase { }
public sealed class MirrorValue<T> where T : struct { }
public sealed class MirrorObject<T> where T : class, new() { }
public class MirrorParent { }
public sealed class MirrorChild : MirrorParent { }
public sealed class MirrorBounds<T, U> where T : struct where U : class, new()
{
    public void Accept<TItem>() where TItem : struct { }
}

public static class ClosedTypeFactoryCases
{
    public static int Single(int x)
    {
        Type expected = (x & 1) == 0 ? typeof(MirrorCell<string>) : typeof(MirrorCell<int>);
        Type actual = typeof(MirrorCell<>).MakeGenericType(expected.GetGenericArguments());
        if (actual != expected || actual.ContainsGenericParameters) return -1;
        if (actual.GetGenericTypeDefinition() != typeof(MirrorCell<>)) return -2;
        return x ^ 617;
    }

    public static int Framework(int x)
    {
        Type closed = x > 0 ? typeof(Tuple<int, string>) : typeof(Tuple<object, bool>);
        Type def = typeof(Tuple<,>);
        Type rebuilt = def.MakeGenericType(closed.GetGenericArguments());
        if (rebuilt != closed || rebuilt.GetGenericTypeDefinition() != def) return -1;
        if (rebuilt.ContainsGenericParameters || rebuilt.IsGenericTypeDefinition) return -2;
        return rebuilt.GenericTypeArguments[x & 1] == closed.GetGenericArguments()[x & 1] ? x ^ 673 : -3;
    }

    public static int FromConstraint(int x)
    {
        Type owner = typeof(MirrorLink<,>);
        Type parameter = owner.GetGenericArguments()[1];
        Type constraint = parameter.GetGenericParameterConstraints()[0];
        Type open = typeof(MirrorCell<>).MakeGenericType(constraint);
        if (!open.ContainsGenericParameters || open.GetGenericArguments()[0] != constraint) return -1;
        Type arg = x == 0 ? typeof(int) : typeof(string);
        Type made = open.GetGenericTypeDefinition().MakeGenericType(arg);
        return made.GetGenericArguments()[0] == arg && !made.ContainsGenericParameters ? x ^ 677 : -2;
    }

    public static int Pair(int x)
    {
        Type first = x > 0 ? typeof(string) : typeof(object);
        Type second = x < 0 ? typeof(MirrorChild) : typeof(int);
        Type[] source = { first, second };
        Type actual = typeof(MirrorPair<,>).MakeGenericType(source);
        source[0] = typeof(bool);
        if (actual.IsGenericTypeDefinition || !actual.IsGenericType || actual.ContainsGenericParameters) return -1;
        if (actual.GetGenericTypeDefinition() != typeof(MirrorPair<,>)) return -2;
        if (actual.GenericTypeArguments[0] != first || actual.GetGenericArguments()[1] != second) return -3;
        if (actual != actual.GetGenericTypeDefinition().MakeGenericType(first, second)) return -4;
        return x ^ 619;
    }

    public static int Open(int x)
    {
        Type parameter = typeof(MirrorCell<>).GetGenericArguments()[0];
        Type[] source = { parameter, typeof(int) };
        Type open = typeof(MirrorPair<,>).MakeGenericType(source);
        if (!open.ContainsGenericParameters || open.IsGenericTypeDefinition) return -1;
        if (open.GetGenericArguments()[0] != parameter || open.GenericTypeArguments[1] != typeof(int)) return -2;
        if (open.GetGenericArguments()[0].DeclaringType != typeof(MirrorCell<>)) return -3;
        Type result = open.GetGenericTypeDefinition().MakeGenericType(typeof(MirrorChild), typeof(object));
        return result.ContainsGenericParameters ? -4 : x ^ 631;
    }

    public static int Rebind(int x)
    {
        Type owner = typeof(MirrorLink<,>);
        Type parent = (x & 1) == 0 ? typeof(MirrorParent) : typeof(object);
        Type child = x == 0 ? typeof(MirrorParent) : typeof(MirrorChild);
        Type made = owner.MakeGenericType(parent, child);
        if (made.GetGenericTypeDefinition() != owner || made.ContainsGenericParameters) return -1;
        if (made.GenericTypeArguments[0] != parent || made.GetGenericArguments()[1] != child) return -2;
        return owner.MakeGenericType(made.GetGenericArguments()) == made ? x ^ 647 : -3;
    }

    public static int Specific(int x)
    {
        Type def = (x & 1) == 0 ? typeof(MirrorValue<>) : typeof(MirrorObject<>);
        Type arg = (x & 1) == 0 ? typeof(int) : typeof(MirrorChild);
        Type made = def.MakeGenericType(arg);
        if (made.GetGenericTypeDefinition() != def || made.GetGenericArguments()[0] != arg) return -1;
        return made.GenericTypeArguments[0] == arg ? x ^ 653 : -2;
    }

    public static int Arity(int x)
    {
        Type owner = typeof(MirrorPair<,>);
        try
        {
            owner.MakeGenericType(typeof(MirrorChild));
            return -1;
        }
        catch (ArgumentException error)
        {
            if (error.ParamName != "typeArguments") return -2;
        }
        Type made = owner.MakeGenericType(typeof(MirrorChild), typeof(MirrorParent));
        return made.GetGenericTypeDefinition() == owner ? x ^ 659 : -3;
    }

    public static int NullElement(int x)
    {
        Type owner = typeof(MirrorCell<>);
        try
        {
            owner.MakeGenericType(new Type[1]);
            return -1;
        }
        catch (ArgumentNullException)
        {
            Type item = x < 0 ? typeof(bool) : typeof(string);
            return owner.MakeGenericType(item).GetGenericArguments()[0] == item ? x ^ 661 : -2;
        }
    }

    public static int MixedDepth(int x)
    {
        Type leaf = (x & 1) == 0 ? typeof(string) : typeof(uint);
        Type inner = typeof(MirrorCell<>).MakeGenericType(leaf);
        Type outer = typeof(MirrorPair<,>).MakeGenericType(inner, typeof(MirrorParent));
        if (outer.ContainsGenericParameters || outer.GenericTypeArguments[0] != inner) return -1;
        if (outer.GetGenericArguments()[0].GetGenericArguments()[0] != leaf) return -2;
        if (outer != typeof(MirrorPair<,>).MakeGenericType(inner, typeof(MirrorParent))) return -3;
        return x ^ 683;
    }

    public static int Copy(int x)
    {
        Type[] values = { typeof(MirrorChild), typeof(MirrorParent) };
        Type owner = typeof(MirrorPair<,>);
        Type instance = owner.MakeGenericType(values);
        Type[] previous = instance.GetGenericArguments();
        previous[x & 1] = typeof(int);
        if (previous == values || instance.GetGenericArguments()[x & 1] != values[x & 1]) return -1;
        Type second = owner.MakeGenericType(previous);
        if (instance == second || second.GetGenericArguments()[x & 1] != typeof(int)) return -2;
        return instance == owner.MakeGenericType(values) ? x ^ 691 : -3;
    }

    public static int NullArray(int x)
    {
        Type owner = typeof(MirrorCell<>);
        Type[] missing = null;
        try
        {
            owner.MakeGenericType(missing);
            return -1;
        }
        catch (ArgumentNullException error)
        {
            if (error.ParamName != "typeArguments") return -2;
            return owner.MakeGenericType(typeof(int)).GetGenericTypeDefinition() == owner ? x ^ 701 : -3;
        }
    }

    public static int Empty(int x)
    {
        Type[] none = new Type[0];
        if (none == new Type[0]) return -1;
        try
        {
            typeof(MirrorCell<>).MakeGenericType(none);
            return -2;
        }
        catch (ArgumentException)
        {
            return x ^ 709;
        }
    }

    public static int OwnParameters(int x)
    {
        Type definition = typeof(MirrorLink<,>);
        Type same = definition.MakeGenericType(definition.GetGenericArguments());
        if (same != definition || !same.ContainsGenericParameters || !same.IsGenericTypeDefinition) return -1;
        return same.GetGenericArguments()[x & 1].DeclaringType == definition ? x ^ 719 : -2;
    }

    public static int VariableConstraints(int x)
    {
        Type scope = typeof(MirrorBounds<,>);
        Type value = x == 0 ? scope.GetGenericArguments()[0] : scope.GetMethod("Accept").GetGenericArguments()[0];
        Type reference = scope.GetGenericArguments()[1];
        Type left = typeof(MirrorValue<>).MakeGenericType(value);
        Type right = typeof(MirrorObject<>).MakeGenericType(reference);
        if (!left.ContainsGenericParameters || !right.ContainsGenericParameters) return -1;
        if (left.GetGenericArguments()[0] != value || right.GetGenericArguments()[0] != reference) return -2;
        Type final = left.GetGenericTypeDefinition().MakeGenericType(typeof(long));
        return !final.ContainsGenericParameters && final.GenericTypeArguments[0] == typeof(long) ? x ^ 733 : -3;
    }

    public static int OptionalValue(int x)
    {
        Type argument = (x & 1) == 0 ? typeof(int) : typeof(bool);
        Type made = typeof(Nullable<>).MakeGenericType(argument);
        if (made != ((x & 1) == 0 ? typeof(int?) : typeof(bool?))) return -1;
        if (made.GetGenericTypeDefinition() != typeof(Nullable<>)) return -2;
        return Nullable.GetUnderlyingType(made) == argument && made.GetGenericArguments()[0] == argument ? x ^ 739 : -3;
    }

    public static int ArrayArgument(int x)
    {
        Type next = x == 0 ? typeof(int[]) : typeof(string[]);
        Type item = typeof(MirrorCell<>).MakeGenericType(next);
        if (item.GetGenericArguments()[0] != next) return -1;
        return item.GetGenericTypeDefinition() == typeof(MirrorCell<>) ? x ^ 727 : -2;
    }
}
