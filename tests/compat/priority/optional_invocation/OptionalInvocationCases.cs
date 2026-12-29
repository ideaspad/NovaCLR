using System;
using System.Reflection;
using System.Runtime.CompilerServices;
using System.Runtime.InteropServices;

public static class OptionalTargets
{
    public static int Blend(int x, int amount = -37) => x * 3 + amount;
    public static int Several(int x, int a = -4, int b = 0, int c = 12, int d = 77)
    {
        GC.Collect();
        return x + a * 3 + b + c * 5 + d;
    }
    public static int Unspecified([Optional] object item) => item == Type.Missing ? 11 : item == DBNull.Value ? 23 : 31;
    public static int UnspecifiedInt([Optional] int value) => value;
    public static int Label(int x, string text = "zero") => x + text.Length;
    public static int Nothing(int x, object item = null) => item == null ? x + 19 : x - 7;
    public static int Throws(int x, int y = 1) => throw new InvalidOperationException();
    public static int Money(int x, decimal value = -21.75m) => value < 0m ? x + 29 : x - 11;
    public static int Date(int x, [Optional, DateTimeConstant(638999812345678901L)] DateTime date)
        => date.Ticks > 0 ? x * 3 : x - 19;
    public static int Required(int x) => x;
    public static int Empty() => 13;
}

public static class OptionalInvocationCases
{
    public static int DefaultInt(int x)
    {
        object[] a = { x, Type.Missing };
        int y = (int)typeof(OptionalTargets).GetMethod("Blend").Invoke(null, a);
        return y + (int)a[1];
    }
    public static int Mixed(int x)
    {
        object[] a = { x, Missing.Value, Type.Missing, 5, Type.Missing };
        int y = (int)typeof(OptionalTargets).GetMethod("Several").Invoke(null, a);
        return y + (int)a[1] + (int)a[2] + (int)a[4];
    }
    public static int ExplicitInt(int x)
    {
        object[] a = { x, -2 };
        int y = (int)typeof(OptionalTargets).GetMethod("Blend").Invoke(null, a);
        return y + (int)a[1];
    }
    public static int ExplicitNull(int x)
    {
        object[] a = { x, null };
        int y = (int)typeof(OptionalTargets).GetMethod("Blend").Invoke(null, a);
        return a[1] == null ? y + 53 : y - 1;
    }
    public static int RequiredMissing(int x)
    {
        object[] a = { Type.Missing };
        try { return (int)typeof(OptionalTargets).GetMethod("Required").Invoke(null, a); }
        catch (ArgumentException) { return a[0] == Type.Missing ? x + 5 : x - 101; }
    }
    public static int NoConstant(int x)
    {
        object[] a = { Type.Missing };
        int y = (int)typeof(OptionalTargets).GetMethod("Unspecified").Invoke(null, a);
        return a[0] == Missing.Value ? y + x : y - x;
    }
    public static int NoIntConstant(int x)
    {
        object[] a = { Missing.Value };
        try { return (int)typeof(OptionalTargets).GetMethod("UnspecifiedInt").Invoke(null, a); }
        catch (ArgumentException) { return a[0] == Type.Missing ? x + 9 : x - 102; }
    }
    public static int Database(int x)
    {
        object[] a = { DBNull.Value };
        int y = (int)typeof(OptionalTargets).GetMethod("Unspecified").Invoke(null, a);
        return a[0] == DBNull.Value ? y + x : y - x;
    }
    public static int RejectDb(int x)
    {
        object[] a = { x, DBNull.Value };
        try { return (int)typeof(OptionalTargets).GetMethod("Blend").Invoke(null, a); }
        catch (ArgumentException) { return a[1] == DBNull.Value ? x - 13 : x - 103; }
    }
    public static int Short(int x)
    {
        try { return (int)typeof(OptionalTargets).GetMethod("Blend").Invoke(null, new object[] { x }); }
        catch (TargetParameterCountException) { return x - 17; }
    }
    public static int Text(int x)
    {
        object[] a = { x, Type.Missing };
        int y = (int)typeof(OptionalTargets).GetMethod("Label").Invoke(null, a);
        return y + ((string)a[1]).Length;
    }
    public static int NullDefault(int x)
    {
        object[] a = { x, Type.Missing };
        int y = (int)typeof(OptionalTargets).GetMethod("Nothing").Invoke(null, a);
        return a[1] == null ? y + 7 : y - 104;
    }
    public static int Rollback(int x)
    {
        object[] a = { x, Type.Missing, 12, DBNull.Value, Type.Missing };
        try { return (int)typeof(OptionalTargets).GetMethod("Several").Invoke(null, a); }
        catch (ArgumentException) { return a[1] == Type.Missing ? x + 10 : x - 105; }
    }
    public static int Wrapped(int x)
    {
        object[] a = { x, Type.Missing };
        try { return (int)typeof(OptionalTargets).GetMethod("Throws").Invoke(null, a); }
        catch (TargetInvocationException) { return a[1] == Type.Missing ? x * 5 : x - 106; }
    }
    public static int Flags(int x)
    {
        object[] a = { x, Type.Missing };
        try { return (int)typeof(OptionalTargets).GetMethod("Throws").Invoke(null, BindingFlags.DoNotWrapExceptions, null, a, null); }
        catch (InvalidOperationException) { return a[1] == Type.Missing ? x * 7 : x - 107; }
    }
    public static int AttributeMoney(int x)
    {
        object[] a = { x, Type.Missing };
        int y = (int)typeof(OptionalTargets).GetMethod("Money").Invoke(null, a);
        return (decimal)a[1] < 0m ? y + 43 : y - 108;
    }
    public static int AttributeDate(int x)
    {
        object[] a = { x, Type.Missing };
        int y = (int)typeof(OptionalTargets).GetMethod("Date").Invoke(null, a);
        return ((DateTime)a[1]).Ticks > 0 ? y + 51 : y - 109;
    }

    public static int RequiredDetails(int x)
    {
        try { return (int)typeof(OptionalTargets).GetMethod("Required").Invoke(null, new object[] { Type.Missing }); }
        catch (ArgumentException e) { return x + e.HResult + e.ParamName.Length; }
    }
    public static int OptionalBinding(int x)
    {
        object[] a = { x, Missing.Value };
        int y = (int)typeof(OptionalTargets).GetMethod("Blend").Invoke(null,
            BindingFlags.OptionalParamBinding, null, a, null);
        GC.Collect();
        return y + (int)a[1];
    }
    public static int Reuse(int x)
    {
        var method = typeof(OptionalTargets).GetMethod("Money");
        object[] a = { x, Type.Missing };
        int first = (int)method.Invoke(null, a);
        a[0] = first;
        GC.Collect();
        return (int)method.Invoke(null, a);
    }
    public static int ZeroArguments(int x)
    {
        return x + (int)typeof(OptionalTargets).GetMethod("Empty").Invoke(null, null);
    }
    public static int CountFirst(int x)
    {
        object[] a = { Type.Missing };
        try { return (int)typeof(OptionalTargets).GetMethod("Blend").Invoke(null, a); }
        catch (TargetParameterCountException) { return a[0] == Type.Missing ? x + 59 : x - 110; }
    }
    public static int FromParameter(int x)
    {
        var method = typeof(OptionalTargets).GetMethod("Unspecified");
        var marker = method.GetParameters()[0].DefaultValue;
        return x + (int)method.Invoke(null, new object[] { marker });
    }
    public static int DateAfterGc(int x)
    {
        object[] a = { x, Missing.Value };
        int y = (int)typeof(OptionalTargets).GetMethod("Date").Invoke(null, a);
        GC.Collect();
        return ((DateTime)a[1]).Ticks == 638999812345678901L ? y + 67 : y - 111;
    }
}
