#nullable disable
using System;
using System.Dynamic;
using System.Linq;
using System.Linq.Expressions;
using Microsoft.CSharp.RuntimeBinder;

public sealed class OrdinaryDynamic : DynamicObject
{
    public int State;
}

public static class DynamicRulesCases
{
    public static int DefaultMember(int x)
    {
        var source = new OrdinaryDynamic { State = x };
        var info = CSharpArgumentInfo.Create(0, null);
        var get = (GetMemberBinder)Binder.GetMember(0, "State", typeof(DynamicRulesCases), new[] { info });
        var set = (SetMemberBinder)Binder.SetMember(0, "State", typeof(DynamicRulesCases), new[] { info, info });
        object result = x;
        if (source.TryGetMember(get, out result) || result != null) return 31;
        if (source.TrySetMember(set, 12) || source.TryDeleteMember(null)) return 32;
        return source.State;
    }

    public static int DefaultIndex(int x)
    {
        var source = new OrdinaryDynamic();
        var info = CSharpArgumentInfo.Create(0, null);
        var get = (GetIndexBinder)Binder.GetIndex(0, typeof(DynamicRulesCases), new[] { info, info });
        var set = (SetIndexBinder)Binder.SetIndex(0, typeof(DynamicRulesCases), new[] { info, info, info });
        var indexes = new object[] { x };
        object result = indexes[0];
        if (source.TryGetIndex(get, indexes, out result) || result != null) return 33;
        if (source.TrySetIndex(set, indexes, x) || source.TryDeleteIndex(null, indexes)) return 34;
        return (int)indexes[0];
    }

    public static int DefaultInvoke(int x)
    {
        var source = new OrdinaryDynamic();
        var args = new object[] { x };
        object result = x;
        if (source.TryInvoke(null, args, out result) || result != null) return 35;
        result = x;
        if (source.TryInvokeMember(null, args, out result) || result != null) return 36;
        result = x;
        if (source.TryCreateInstance(null, args, out result) || result != null) return 37;
        return (int)args[0];
    }

    public static int DefaultOperation(int x)
    {
        var source = new OrdinaryDynamic();
        object result = x;
        if (source.TryBinaryOperation(null, x, out result) || result != null) return 38;
        result = x;
        if (source.TryUnaryOperation(null, out result) || result != null) return 39;
        result = x;
        if (source.TryConvert(null, out result) || result != null) return 40;
        return x;
    }

    public static int DefaultMeta(int x)
    {
        var source = new OrdinaryDynamic { State = x };
        var expr = Expression.Constant(source);
        var meta = source.GetMetaObject(expr);
        if (meta.Expression != expr || meta.Value != source || !meta.HasValue) return 41;
        if ((object)meta.LimitType != (object)typeof(OrdinaryDynamic)) return 42;
        if (meta.Restrictions != BindingRestrictions.Empty || source.GetDynamicMemberNames().Count() != 0) return 43;
        return source.State + meta.GetDynamicMemberNames().Count();
    }

    public static int NullExpression(int x)
    {
        var source = new OrdinaryDynamic();
        try { source.GetMetaObject(null); return -1; }
        catch (ArgumentNullException) { return x; }
    }

    public static int InvokeMember(int x)
    {
        var arg = CSharpArgumentInfo.Create(0, null);
        var method = (InvokeMemberBinder)Binder.InvokeMember(0, "Substring", null,
            typeof(DynamicRulesCases), new[] { arg, arg });
        var source = DynamicMetaObject.Create("abc", Expression.Constant("abc"));
        var args = new[] { DynamicMetaObject.Create(x, Expression.Constant(x)) };
        var body = (MethodCallExpression)source.BindInvokeMember(method, args).Expression;
        if (body.Object != source.Expression || (object)body.Type != (object)source.RuntimeType) return -1;
        return (int)method.FallbackInvokeMember(source, args).Expression.NodeType +
            10 * (int)method.FallbackInvokeMember(source, args, null).Restrictions.ToExpression().NodeType +
            100 * (int)method.Bind(source, args).Expression.NodeType;
    }

    public static int InvokeBox(int x)
    {
        var arg = CSharpArgumentInfo.Create(0, null);
        var method = (InvokeMemberBinder)Binder.InvokeMember(0, "Contains", null,
            typeof(DynamicRulesCases), new[] { arg, arg });
        var source = DynamicMetaObject.Create("sample", Expression.Constant("sample"));
        var args = new[] { DynamicMetaObject.Create("s", Expression.Constant("s")) };
        var body = (UnaryExpression)method.Bind(source, args).Expression;
        if (((MethodCallExpression)body.Operand).Object != source.Expression) return -1;
        return unchecked(x + (int)body.NodeType + 100 * (int)body.Operand.NodeType);
    }

    public static int Concat(int x)
    {
        var arg = CSharpArgumentInfo.Create(0, null);
        var method = (BinaryOperationBinder)Binder.BinaryOperation(0, ExpressionType.Add,
            typeof(DynamicRulesCases), new[] { arg, arg });
        var source = DynamicMetaObject.Create("abc", Expression.Constant("abc"));
        var result = method.Bind(source, new[] { source });
        var body = (BinaryExpression)result.Expression;
        if (body.Left != source.Expression || body.Right != source.Expression) return -1;
        return unchecked(x + (int)body.NodeType + (int)result.Restrictions.ToExpression().NodeType);
    }

    public static int ReadOnlyProperty(int x)
    {
        var arg = CSharpArgumentInfo.Create(0, null);
        var set = (SetMemberBinder)Binder.SetMember(0, "Length", typeof(DynamicRulesCases), new[] { arg, arg });
        var source = DynamicMetaObject.Create("abc", Expression.Constant("abc"));
        var value = DynamicMetaObject.Create(x, Expression.Constant(x));
        if (set.FallbackSetMember(source, value, value) != value) return -1;
        var body = (UnaryExpression)source.BindSetMember(set, value).Expression;
        return (int)body.Operand.NodeType + 100 * (int)set.FallbackSetMember(source, value).Expression.NodeType;
    }

    public static int ReadOnlyIndex(int x)
    {
        var arg = CSharpArgumentInfo.Create(0, null);
        var set = (SetIndexBinder)Binder.SetIndex(0, typeof(DynamicRulesCases), new[] { arg, arg, arg });
        var source = DynamicMetaObject.Create("abc", Expression.Constant("abc"));
        var value = DynamicMetaObject.Create(x, Expression.Constant(x));
        var indexes = new[] { value };
        if (set.FallbackSetIndex(source, indexes, value, value) != value) return -1;
        return (int)source.BindSetIndex(set, indexes, value).Expression.NodeType +
            100 * (int)set.FallbackSetIndex(source, indexes, value).Restrictions.ToExpression().NodeType;
    }

    public static int NotCallable(int x)
    {
        var arg = CSharpArgumentInfo.Create(0, null);
        var invoke = (InvokeBinder)Binder.Invoke(0, typeof(DynamicRulesCases), new[] { arg, arg });
        var source = DynamicMetaObject.Create("abc", Expression.Constant("abc"));
        var value = DynamicMetaObject.Create(x, Expression.Constant(x));
        var args = new[] { value };
        if (invoke.FallbackInvoke(source, args, source) != source) return -1;
        return (int)source.BindInvoke(invoke, args).Expression.NodeType +
            100 * (int)invoke.FallbackInvoke(source, args).Restrictions.ToExpression().NodeType;
    }
}
