#nullable disable
using System;
using System.Collections.Generic;
using System.Dynamic;
using System.Linq.Expressions;
using System.Reflection;

internal sealed class DynamicReceiver
{
    public int Count;
    public int First(int x) { Count = unchecked(Count * 7 + x); return Count; }
    public int Second(int x) { Count = unchecked(Count * 3 - x); return ~Count; }
    public int Fail(int x) { Count = x; throw new InvalidOperationException("failed"); }
    public void Tick() { Count++; }
}

public static class DynamicCallCases
{
    private static int Add(int x, int y) => unchecked(x + 11 * y);
    private static string Echo(string x) => x;
    private static int Zero() => 19;

    public static int InvokeStatic(int x)
    {
        var f = new Func<int, int, int>(Add);
        object[] args = new object[] { x, ~x };
        int first = (int)f.DynamicInvoke(args);
        args[1] = null;
        return unchecked(first + (int)f.DynamicInvoke(args));
    }

    public static int InvokeInstance(int x)
    {
        var item = new DynamicReceiver();
        var a = new Func<int, int>(item.First);
        var b = new Func<int, int>(item.Second);
        var both = Delegate.Combine(a, b);
        int result = (int)both.DynamicInvoke(new object[] { x });
        return unchecked(item.Count * 13 + result);
    }

    public static int InvokeEmpty(int x)
    {
        var f = new Func<int>(Zero);
        var item = new DynamicReceiver();
        var action = new Action(item.Tick);
        object result = action.DynamicInvoke(null);
        return result != null ? -1 : unchecked(x + item.Count + (int)f.DynamicInvoke(new object[0]));
    }

    public static int InvokeString(int x)
    {
        var f = new Func<string, string>(Echo);
        string value = x < 0 ? null : "dynamic";
        return f.DynamicInvoke(new object[] { value }) == (object)value ? 1 : 0;
    }

    public static int InvokeCount(int x)
    {
        var f = new Func<int, int, int>(Add);
        try { return (int)f.DynamicInvoke(x < 0 ? null : new object[1]); }
        catch (TargetParameterCountException) { return 101; }
    }

    public static int InvokeType(int x)
    {
        var f = new Func<int, int, int>(Add);
        try { return (int)f.DynamicInvoke(new object[] { x, "wrong" }); }
        catch (ArgumentException) { return 102; }
    }

    public static int InvokeThrow(int x)
    {
        var item = new DynamicReceiver();
        var both = Delegate.Combine(new Func<int, int>(item.Fail), new Func<int, int>(item.Second));
        try { return (int)both.DynamicInvoke(new object[] { x }); }
        catch (TargetInvocationException e) { return e.InnerException.Message == "failed" ? item.Count : 103; }
    }

    public static int MetaValue(int x)
    {
        var expr = Expression.Constant(x);
        var limits = BindingRestrictions.GetTypeRestriction(expr, __reftype(__makeref(x)));
        var meta = new DynamicMetaObject(expr, limits, ~x);
        if (!meta.HasValue || meta.Expression != expr || meta.Restrictions != limits) return 101;
        if ((object)meta.RuntimeType != (object)expr.Type || (object)meta.LimitType != (object)expr.Type) return 102;
        return unchecked((int)meta.Value + 3 * (int)expr.Value);
    }

    public static int MetaUnknown(int x)
    {
        var expr = Expression.Constant(x);
        var meta = new DynamicMetaObject(expr, BindingRestrictions.Empty);
        if (meta.HasValue || meta.Value != null || (object)meta.RuntimeType != null) return 0;
        return (object)meta.LimitType == (object)expr.Type ? 1 : 2;
    }

    public static int MetaCreate(int x)
    {
        var expr = Expression.Constant(null);
        object value = x < 0 ? null : (object)x;
        var meta = DynamicMetaObject.Create(value, expr);
        if (!meta.HasValue || meta.Value != value || meta.Restrictions != BindingRestrictions.Empty) return 1;
        if (x < 0) return (object)meta.RuntimeType == null && (object)meta.LimitType == (object)expr.Type ? 2 : 3;
        return (object)meta.RuntimeType == (object)__reftype(__makeref(x)) ? 4 : 5;
    }

    public static int Restrict(int x)
    {
        var expr = Expression.Constant(x);
        var typed = BindingRestrictions.GetTypeRestriction(expr, __reftype(__makeref(x)));
        var test = BindingRestrictions.GetExpressionRestriction(Expression.Constant(x < 0));
        if (typed.Merge(BindingRestrictions.Empty) != typed || BindingRestrictions.Empty.Merge(test) != test) return -1;
        var merged = typed.Merge(test);
        return 100 * (int)merged.ToExpression().NodeType + (int)typed.Merge(typed).ToExpression().NodeType;
    }

    public static int Instance(int x)
    {
        object item = x < 0 ? null : new object();
        var expr = Expression.Constant(item);
        var rule = BindingRestrictions.GetInstanceRestriction(expr, item);
        return (int)rule.ToExpression().NodeType;
    }

    public static int InvalidRestriction(int x)
    {
        try { return (int)BindingRestrictions.GetExpressionRestriction(Expression.Constant(x)).ToExpression().NodeType; }
        catch (ArgumentException) { return 104; }
    }

    public static int NullMeta(int x)
    {
        try
        {
            if (x < 0) return DynamicMetaObject.Create(null, null).HasValue ? 1 : 2;
            if (x == 0) return new DynamicMetaObject(null, BindingRestrictions.Empty).HasValue ? 3 : 4;
            return new DynamicMetaObject(Expression.Constant(x), null).HasValue ? 5 : 6;
        }
        catch (ArgumentNullException) { return 105; }
    }

    public static int NamedArguments(int x)
    {
        string[] names = new[] { "left", "right" };
        var info = new CallInfo(3, names);
        var other = new CallInfo(4, (IEnumerable<string>)names);
        names[0] = "changed";
        int index = x & 1;
        return info.ArgumentCount * 100 + other.ArgumentNames.Count * 10 + info.ArgumentNames[index].Length;
    }

    public static int InvalidCount(int x)
    {
        try { return new CallInfo(x < 0 ? -1 : 0, new[] { "name" }).ArgumentCount; }
        catch (ArgumentException) { return 106; }
    }
}
