#nullable disable
using System;
using System.Dynamic;
using System.Linq.Expressions;
using Microsoft.CSharp.RuntimeBinder;
using Meta = System.Dynamic.DynamicMetaObject;

internal sealed class LocalMetaBinder : DynamicMetaObjectBinder
{
    public override Meta Bind(Meta target, Meta[] args) => args.Length == 0 ? target : args[0];
}

internal sealed class LocalBinaryOperation : BinaryOperationBinder
{
    public LocalBinaryOperation() : base(ExpressionType.Add) { }
    public override Meta FallbackBinaryOperation(Meta target, Meta argument, Meta suggestion) => suggestion ?? argument;
}

internal sealed class LocalUnaryOperation : UnaryOperationBinder
{
    public LocalUnaryOperation() : base(ExpressionType.Negate) { }
    public override Meta FallbackUnaryOperation(Meta target, Meta suggestion) => suggestion ?? target;
}

internal sealed class LocalConvert : ConvertBinder
{
    public LocalConvert() : base(typeof(DynamicBindersCases), true) { }
    public override Meta FallbackConvert(Meta target, Meta suggestion) => suggestion ?? target;
}

internal sealed class LocalCreateInstance : CreateInstanceBinder
{
    public LocalCreateInstance() : base(new CallInfo(1)) { }
    public override Meta FallbackCreateInstance(Meta target, Meta[] args, Meta suggestion) => suggestion ?? args[0];
}

internal sealed class LocalDeleteIndex : DeleteIndexBinder
{
    public LocalDeleteIndex() : base(new CallInfo(1)) { }
    public override Meta FallbackDeleteIndex(Meta target, Meta[] args, Meta suggestion) => suggestion ?? args[0];
}

internal sealed class LocalDeleteMember : DeleteMemberBinder
{
    public LocalDeleteMember(string name) : base(name, true) { }
    public override Meta FallbackDeleteMember(Meta target, Meta suggestion) => suggestion ?? target;
}

internal sealed class LocalGetIndex : GetIndexBinder
{
    public LocalGetIndex() : base(new CallInfo(1)) { }
    public override Meta FallbackGetIndex(Meta target, Meta[] args, Meta suggestion) => suggestion ?? args[0];
}

internal sealed class LocalGetMember : GetMemberBinder
{
    public LocalGetMember() : base("Read", true) { }
    public override Meta FallbackGetMember(Meta target, Meta suggestion) => suggestion ?? target;
}

internal sealed class LocalInvoke : InvokeBinder
{
    public LocalInvoke() : base(new CallInfo(1)) { }
    public override Meta FallbackInvoke(Meta target, Meta[] args, Meta suggestion) => suggestion ?? args[0];
}

internal sealed class LocalInvokeMember : InvokeMemberBinder
{
    public LocalInvokeMember() : base("Run", false, new CallInfo(1)) { }
    public override Meta FallbackInvokeMember(Meta target, Meta[] args, Meta suggestion) => suggestion ?? args[0];
    public override Meta FallbackInvoke(Meta target, Meta[] args, Meta suggestion) => suggestion ?? target;
}

internal sealed class LocalSetMember : SetMemberBinder
{
    public LocalSetMember() : base("Write", false) { }
    public override Meta FallbackSetMember(Meta target, Meta argument, Meta suggestion) => suggestion ?? argument;
}

internal sealed class LocalSetIndex : SetIndexBinder
{
    public LocalSetIndex() : base(new CallInfo(1)) { }
    public override Meta FallbackSetIndex(Meta target, Meta[] args, Meta argument, Meta suggestion) => suggestion ?? argument;
}

public static class DynamicBindersCases
{
    public static int BinaryOperation(int x)
    {
        var binder = new LocalBinaryOperation();
        if (binder.Operation != ExpressionType.Add) return -1;
        var target = Meta.Create(x, Expression.Constant(x));
        var other = Meta.Create(~x, Expression.Constant(~x));
        if (target.BindBinaryOperation(binder, other) != other) return -2;
        if (binder.Bind(target, new[] { other }) != other) return -3;
        return (int)other.Value;
    }

    public static int UnaryOperation(int x)
    {
        var binder = new LocalUnaryOperation();
        if (binder.Operation != ExpressionType.Negate) return -1;
        var target = Meta.Create(x, Expression.Constant(x));
        var other = Meta.Create(~x, Expression.Constant(~x));
        if (target.BindUnaryOperation(binder) != target) return -2;
        if (binder.Bind(target, Meta.EmptyMetaObjects) != target) return -3;
        return (int)target.Value;
    }

    public static int Convert(int x)
    {
        var binder = new LocalConvert();
        if (!binder.Explicit || (object)binder.Type != (object)typeof(DynamicBindersCases)) return -1;
        var target = Meta.Create(x, Expression.Constant(x));
        var other = Meta.Create(~x, Expression.Constant(~x));
        if (target.BindConvert(binder) != target) return -2;
        if (binder.Bind(target, Meta.EmptyMetaObjects) != target) return -3;
        return (int)target.Value;
    }

    public static int CreateInstance(int x)
    {
        var binder = new LocalCreateInstance();
        if (binder.CallInfo.ArgumentCount != 1) return -1;
        var target = Meta.Create(x, Expression.Constant(x));
        var other = Meta.Create(~x, Expression.Constant(~x));
        var args = new[] { other };
        if (target.BindCreateInstance(binder, args) != other) return -2;
        if (binder.Bind(target, args) != other) return -3;
        if (binder.FallbackCreateInstance(target, args) != other) return -4;
        if (binder.FallbackCreateInstance(target, args, target) != target) return -5;
        return (int)other.Value;
    }

    public static int DeleteIndex(int x)
    {
        var binder = new LocalDeleteIndex();
        if (binder.CallInfo.ArgumentCount != 1) return -1;
        var target = Meta.Create(x, Expression.Constant(x));
        var other = Meta.Create(~x, Expression.Constant(~x));
        var args = new[] { other };
        if (target.BindDeleteIndex(binder, args) != other) return -2;
        if (binder.Bind(target, args) != other) return -3;
        if (binder.FallbackDeleteIndex(target, args) != other) return -4;
        if (binder.FallbackDeleteIndex(target, args, target) != target) return -5;
        return (int)other.Value;
    }

    public static int DeleteMember(int x)
    {
        var binder = new LocalDeleteMember("X");
        if (!binder.IgnoreCase || binder.Name != "X") return -1;
        var target = Meta.Create(x, Expression.Constant(x));
        var other = Meta.Create(~x, Expression.Constant(~x));
        if (target.BindDeleteMember(binder) != target) return -2;
        if (binder.Bind(target, Meta.EmptyMetaObjects) != target) return -3;
        if (binder.FallbackDeleteMember(target) != target) return -4;
        if (binder.FallbackDeleteMember(target, other) != other) return -5;
        return (int)target.Value;
    }

    public static int GetIndex(int x)
    {
        var binder = new LocalGetIndex();
        if (binder.CallInfo.ArgumentCount != 1) return -1;
        var target = Meta.Create(x, Expression.Constant(x));
        var other = Meta.Create(~x, Expression.Constant(~x));
        var args = new[] { other };
        if (target.BindGetIndex(binder, args) != other) return -2;
        if (binder.Bind(target, args) != other) return -3;
        return (int)other.Value;
    }

    public static int GetMember(int x)
    {
        var binder = new LocalGetMember();
        if (!binder.IgnoreCase || binder.Name != "Read") return -1;
        var target = Meta.Create(x, Expression.Constant(x));
        var other = Meta.Create(~x, Expression.Constant(~x));
        if (target.BindGetMember(binder) != target) return -2;
        if (binder.Bind(target, Meta.EmptyMetaObjects) != target) return -3;
        return (int)target.Value;
    }

    public static int Invoke(int x)
    {
        var binder = new LocalInvoke();
        if (binder.CallInfo.ArgumentCount != 1) return -1;
        var target = Meta.Create(x, Expression.Constant(x));
        var other = Meta.Create(~x, Expression.Constant(~x));
        var args = new[] { other };
        if (target.BindInvoke(binder, args) != other) return -2;
        if (binder.Bind(target, args) != other) return -3;
        return (int)other.Value;
    }

    public static int InvokeMember(int x)
    {
        var binder = new LocalInvokeMember();
        if (binder.IgnoreCase || binder.Name != "Run" || binder.CallInfo.ArgumentCount != 1) return -1;
        var target = Meta.Create(x, Expression.Constant(x));
        var other = Meta.Create(~x, Expression.Constant(~x));
        var args = new[] { other };
        if (target.BindInvokeMember(binder, args) != other) return -2;
        if (binder.Bind(target, args) != other) return -3;
        return (int)other.Value;
    }

    public static int SetMember(int x)
    {
        var binder = new LocalSetMember();
        if (binder.IgnoreCase || binder.Name != "Write") return -1;
        var target = Meta.Create(x, Expression.Constant(x));
        var other = Meta.Create(~x, Expression.Constant(~x));
        if (target.BindSetMember(binder, other) != other) return -2;
        if (binder.Bind(target, new[] { other }) != other) return -3;
        return (int)other.Value;
    }

    public static int SetIndex(int x)
    {
        var binder = new LocalSetIndex();
        if (binder.CallInfo.ArgumentCount != 1) return -1;
        var target = Meta.Create(x, Expression.Constant(x));
        var other = Meta.Create(~x, Expression.Constant(~x));
        var args = new[] { other };
        if (target.BindSetIndex(binder, args, other) != other) return -2;
        if (binder.Bind(target, new[] { target, other }) != other) return -3;
        return (int)other.Value;
    }

    public static int DirectBinder(int x)
    {
        var binder = new LocalMetaBinder();
        var target = Meta.Create(x, Expression.Constant(x));
        var other = Meta.Create(~x, Expression.Constant(~x));
        if (binder.Bind(target, Meta.EmptyMetaObjects) != target) return -1;
        return (int)binder.Bind(target, new[] { other }).Value;
    }

    public static int NullName(int x)
    {
        try { _ = new LocalDeleteMember(null); return -1; }
        catch (ArgumentNullException) { return x; }
    }

    public static int Defer(int x)
    {
        var arg = CSharpArgumentInfo.Create(0, null);
        var binder = (DynamicMetaObjectBinder)Binder.BinaryOperation(0, ExpressionType.Add,
            typeof(DynamicBindersCases), new[] { arg, arg });
        var expression = Expression.Constant(x);
        var rule = BindingRestrictions.GetTypeRestriction(expression, expression.Type);
        var value = new Meta(expression, rule, x);
        var one = binder.Defer(new[] { value });
        var two = binder.Defer(value, new[] { value });
        if (one.HasValue || two.HasValue || one.Restrictions != rule) return -1;
        if ((object)two.Expression.Type != (object)binder.ReturnType) return -2;
        return (int)one.Expression.NodeType + 100 * (int)two.Restrictions.ToExpression().NodeType;
    }

    public static int Update(int x)
    {
        var binder = new LocalMetaBinder();
        var expr = Expression.Constant(x);
        var update = (GotoExpression)binder.GetUpdateExpression(expr.Type);
        if ((object)update.Type != (object)expr.Type) return -1;
        return (int)update.NodeType + 100 * (int)update.Kind;
    }

    public static int InvokeFallback(int x)
    {
        var arg = CSharpArgumentInfo.Create(0, null);
        var binder = (InvokeMemberBinder)Binder.InvokeMember(0, "M", null,
            typeof(DynamicBindersCases), new[] { arg, arg });
        var value = Meta.Create(x, Expression.Constant(x));
        var result = binder.FallbackInvoke(value, new[] { value }, null);
        return (int)result.Expression.NodeType + 100 * (int)result.Restrictions.ToExpression().NodeType;
    }

    public static int ArgumentEquality(int x)
    {
        var left = new CallInfo(2, "first", "second");
        var right = new CallInfo(2, "first", x < 0 ? "SECOND" : "second");
        if (left.Equals(null) || left.Equals(new CallInfo(3, "first", "second"))) return -1;
        if (left.Equals(right) && left.GetHashCode() != right.GetHashCode()) return -2;
        return new CallInfo(2).GetHashCode() + (left.Equals(right) ? 1 : 0);
    }
}
