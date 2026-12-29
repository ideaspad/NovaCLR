using System;

public sealed class DeclarationHost<T>
{
    public static void Make<TMethod, TValue>() where TMethod : T where TValue : TMethod { }
    public void Other<TMethod>() { }
}

public sealed class SecondDeclarationHost<T>
{
    public static void Make<TMethod, TValue>() where TMethod : T where TValue : TMethod { }
}

public static class TypeDeclaringMethodGapCases
{
    public static int MethodOwner(int x)
    {
        Type owner = typeof(DeclarationHost<>);
        Type[] methods = owner.GetMethod("Make").GetGenericArguments();
        Type other = owner.GetMethod("Other").GetGenericArguments()[0];
        Type value = methods[x & 1];
        if (value.DeclaringMethod != owner.GetMethod("Make")) return -1;
        if (value.DeclaringMethod == other.DeclaringMethod) return -2;
        if (value.DeclaringMethod.DeclaringType != owner || other.DeclaringMethod != owner.GetMethod("Other")) return -3;
        if (value.DeclaringMethod.MetadataToken != owner.GetMethod("Make").MetadataToken) return -4;
        return x ^ 521;
    }

    public static int VariableKinds(int x)
    {
        Type owner = typeof(DeclarationHost<>);
        Type typeVariable = owner.GetGenericArguments()[0];
        Type methodVariable = owner.GetMethod("Make").GetGenericArguments()[x & 1];
        if (typeVariable.DeclaringMethod != null || !typeVariable.IsGenericTypeParameter ||
            typeVariable.IsGenericMethodParameter) return -1;
        if (!methodVariable.IsGenericMethodParameter || methodVariable.IsGenericTypeParameter) return -2;
        if (owner.IsGenericMethodParameter || owner.IsGenericTypeParameter) return -3;
        if (typeof(string).IsGenericMethodParameter || typeof(int).IsGenericTypeParameter) return -4;
        return x ^ 523;
    }

    public static int RoundTrip(int x)
    {
        Type[] one = typeof(DeclarationHost<>).GetMethod("Make").GetGenericArguments();
        Type[] two = typeof(SecondDeclarationHost<>).GetMethod("Make").GetGenericArguments();
        if (one[x & 1].DeclaringMethod == two[x & 1].DeclaringMethod) return -1;
        if (one[1].DeclaringMethod.GetGenericArguments()[x & 1] != one[x & 1]) return -2;
        if (two[1].DeclaringMethod.GetGenericArguments()[x & 1] != two[x & 1]) return -3;
        if (one[1].GetGenericParameterConstraints()[0].DeclaringMethod != one[1].DeclaringMethod) return -4;
        if (one[0].GetGenericParameterConstraints()[0].DeclaringMethod != null) return -5;
        return x ^ 541;
    }

    public static int NonParameter(int x)
    {
        try
        {
            Type nonVariable = x == 0 ? typeof(int) : typeof(DeclarationHost<>);
            return nonVariable.DeclaringMethod == null ? -1 : -2;
        }
        catch (InvalidOperationException)
        {
            return x ^ 547;
        }
    }

    public static int NullOwnerRecovery(int x)
    {
        Type owner = typeof(DeclarationHost<>);
        Type typeParameter = owner.GetGenericArguments()[0];
        try
        {
            return typeParameter.DeclaringMethod.GetGenericArguments().Length;
        }
        catch (NullReferenceException)
        {
            Type methodParameter = owner.GetMethod("Make").GetGenericArguments()[x & 1];
            if (methodParameter.DeclaringMethod != owner.GetMethod("Make")) return -1;
            return x ^ 569;
        }
    }

    public static int NestedOwner(int x)
    {
        Type owner = typeof(DeclarationScope<>.Inner<>);
        Type[] vars = owner.GetGenericArguments();
        Type[] args = owner.GetMethod("Assign").GetGenericArguments();
        if (vars.Length != 2 || args.Length != 2) return -1;
        if (!vars[x & 1].IsGenericTypeParameter || vars[x & 1].DeclaringMethod != null) return -2;
        if (!args[x & 1].IsGenericMethodParameter || args[x & 1].DeclaringMethod.DeclaringType != owner) return -3;
        if (args[x & 1].GetGenericParameterConstraints()[0] != vars[x & 1]) return -4;
        if (args[0].DeclaringMethod != args[1].DeclaringMethod) return -5;
        return x ^ 571;
    }
}

public sealed class DeclarationScope<T>
{
    public sealed class Inner<U>
    {
        public void Assign<TValue, UValue>() where TValue : T where UValue : U { }
    }
}
