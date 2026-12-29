#nullable disable
using System;
using System.Dynamic;
using System.Linq;
using System.Linq.Expressions;
using Microsoft.CSharp.RuntimeBinder;

public static class DynamicMoreCases
{
    public static int Combine(int x)
    {
        if (BindingRestrictions.Combine(DynamicMetaObject.EmptyMetaObjects) != BindingRestrictions.Empty) return -1;
        var expr = Expression.Constant(x);
        var typed = BindingRestrictions.GetTypeRestriction(expr, __reftype(__makeref(x)));
        var one = new DynamicMetaObject(expr, typed, x);
        var two = new DynamicMetaObject(expr, BindingRestrictions.GetExpressionRestriction(Expression.Constant(true)));
        var entries = new DynamicMetaObject[] { one, null, x < 0 ? one : two };
        if (entries.Length != 3 || entries[0] != one) return -2;
        var combined = BindingRestrictions.Combine(entries);
        entries[0] = null;
        return (int)combined.ToExpression().NodeType;
    }

    public static int MemberNames(int x)
    {
        var source = DynamicMetaObject.Create(x, Expression.Constant(x));
        var provider = new ExpandoObject();
        var meta = ((IDynamicMetaObjectProvider)provider).GetMetaObject(Expression.Constant(null));
        if (!meta.HasValue || source.GetDynamicMemberNames().Count() != 0) return -1;
        return x ^ meta.GetDynamicMemberNames().Count();
    }

    public static int BinaryBinding(int x)
    {
        var arg = CSharpArgumentInfo.Create(0, null);
        var binder = (BinaryOperationBinder)Binder.BinaryOperation(CSharpBinderFlags.CheckedContext,
            ExpressionType.Add, typeof(DynamicMoreCases), new[] { arg, arg });
        var left = DynamicMetaObject.Create(x, Expression.Constant(x));
        var right = DynamicMetaObject.Create(7, Expression.Constant(7));
        var bound = left.BindBinaryOperation(binder, right);
        var sum = (BinaryExpression)((UnaryExpression)bound.Expression).Operand;
        if (bound.HasValue || (object)bound.LimitType != (object)binder.ReturnType) return -1;
        if (sum.Left != left.Expression || sum.Right != right.Expression) return -2;
        var fallback = binder.FallbackBinaryOperation(left, right);
        var explicitFallback = binder.FallbackBinaryOperation(left, right, null);
        return (int)sum.NodeType + (int)binder.Operation + 10 * (int)bound.Restrictions.ToExpression().NodeType
             + 100 * (int)fallback.Expression.NodeType + 10000 * (int)explicitFallback.Expression.NodeType;
    }

    public static int UnaryBinding(int x)
    {
        var arg = CSharpArgumentInfo.Create(0, null);
        var binder = (UnaryOperationBinder)Binder.UnaryOperation(0, ExpressionType.Negate,
            typeof(DynamicMoreCases), new[] { arg });
        var operand = DynamicMetaObject.Create(x, Expression.Constant(x));
        var result = operand.BindUnaryOperation(binder);
        var unary = (UnaryExpression)((UnaryExpression)result.Expression).Operand;
        if (unary.Operand != operand.Expression || unary.NodeType != binder.Operation) return -1;
        return (int)binder.FallbackUnaryOperation(operand).Expression.NodeType * 100
             + (int)binder.FallbackUnaryOperation(operand, null).Restrictions.ToExpression().NodeType;
    }

    public static int ConvertBinding(int x)
    {
        var binder = (ConvertBinder)Binder.Convert(CSharpBinderFlags.ConvertExplicit,
            __reftype(__makeref(x)), typeof(DynamicMoreCases));
        var value = DynamicMetaObject.Create(x, Expression.Constant(x));
        var result = value.BindConvert(binder);
        if (!binder.Explicit || (object)binder.Type != (object)result.LimitType) return -1;
        if (result.Expression != value.Expression || (object)binder.ReturnType != (object)value.RuntimeType) return -2;
        return 100 * (int)binder.FallbackConvert(value).Expression.NodeType
             + (int)binder.FallbackConvert(value, null).Restrictions.ToExpression().NodeType;
    }

    public static int MemberBinding(int x)
    {
        var arg = CSharpArgumentInfo.Create(0, null);
        var binder = (GetMemberBinder)Binder.GetMember(CSharpBinderFlags.ResultIndexed,
            "Length", typeof(DynamicMoreCases), new[] { arg });
        var value = DynamicMetaObject.Create("abcd", Expression.Constant("abcd"));
        var result = value.BindGetMember(binder);
        var member = (MemberExpression)((UnaryExpression)result.Expression).Operand;
        if (member.Expression != value.Expression || binder.Name != "Length" || binder.IgnoreCase) return -1;
        if (((IInvokeOnGetBinder)binder).InvokeOnGet) return -2;
        return unchecked(x + (int)binder.FallbackGetMember(value).Expression.NodeType * 100
            + (int)binder.FallbackGetMember(value, null).Restrictions.ToExpression().NodeType);
    }

    public static int IndexBinding(int x)
    {
        var arg = CSharpArgumentInfo.Create(0, null);
        var binder = (GetIndexBinder)Binder.GetIndex(0, typeof(DynamicMoreCases), new[] { arg, arg });
        var source = DynamicMetaObject.Create("text", Expression.Constant("text"));
        var indexes = new[] { DynamicMetaObject.Create(x, Expression.Constant(x)) };
        var result = source.BindGetIndex(binder, indexes);
        var index = (IndexExpression)((UnaryExpression)result.Expression).Operand;
        if (index.Object != source.Expression || binder.CallInfo.ArgumentCount != 1) return -1;
        return (int)binder.FallbackGetIndex(source, indexes).Expression.NodeType * 100
             + (int)binder.FallbackGetIndex(source, indexes, null).Restrictions.ToExpression().NodeType;
    }

    public static int Invocation(int x)
    {
        var arg = CSharpArgumentInfo.Create(0, null);
        var named = CSharpArgumentInfo.Create(CSharpArgumentInfoFlags.NamedArgument, "right");
        var array = new[] { arg, arg, named };
        var invoke = (InvokeBinder)Binder.Invoke(0, typeof(DynamicMoreCases), array);
        var member = (InvokeMemberBinder)Binder.InvokeMember(0, "Apply", null, typeof(DynamicMoreCases), array);
        array[2] = arg;
        if (member.Name != "Apply" || member.IgnoreCase || invoke.CallInfo.ArgumentNames[0] != "right") return -1;
        return unchecked(x + invoke.CallInfo.ArgumentCount + 10 * member.CallInfo.ArgumentCount
            + 100 * member.CallInfo.ArgumentNames.Count);
    }

    public static int Assignment(int x)
    {
        var arg = CSharpArgumentInfo.Create(0, null);
        var named = CSharpArgumentInfo.Create(CSharpArgumentInfoFlags.NamedArgument, "index");
        var member = (SetMemberBinder)Binder.SetMember(0, "Value", typeof(DynamicMoreCases), new[] { arg, arg });
        var index = (SetIndexBinder)Binder.SetIndex(0, typeof(DynamicMoreCases), new[] { arg, named, arg });
        if (member.Name != "Value" || member.IgnoreCase || index.CallInfo.ArgumentNames[0] != "index") return -1;
        return unchecked(x + index.CallInfo.ArgumentCount);
    }

    public static int BinderTypes(int x)
    {
        var arg = CSharpArgumentInfo.Create(0, null);
        var ctor = (DynamicMetaObjectBinder)Binder.InvokeConstructor(0, typeof(DynamicMoreCases), new[] { arg });
        var evt = (DynamicMetaObjectBinder)Binder.IsEvent(0, "Updated", typeof(DynamicMoreCases));
        if ((object)ctor.ReturnType != (object)Expression.Constant(null).Type) return -1;
        if ((object)evt.ReturnType != (object)Expression.Constant(x < 0).Type) return -2;
        return evt is ConvertBinder ? 1 : 0;
    }

    public static int Cache(int x)
    {
        var a = CSharpArgumentInfo.Create(0, null);
        var b = CSharpArgumentInfo.Create(0, null);
        var first = Binder.GetMember(0, "A", typeof(DynamicMoreCases), new[] { a });
        var second = Binder.GetMember(CSharpBinderFlags.CheckedContext, x < 0 ? "B" : "A",
            typeof(DynamicMoreCases), new[] { b });
        return first == second ? 1 : 0;
    }

    public static int Lowering(int x)
    {
        var arg = CSharpArgumentInfo.Create(0, null);
        var value = DynamicMetaObject.Create(x, Expression.Constant(x));
        var unary = (UnaryOperationBinder)Binder.UnaryOperation(0, ExpressionType.OnesComplement,
            typeof(DynamicMoreCases), new[] { arg });
        var compound = (BinaryOperationBinder)Binder.BinaryOperation(0, ExpressionType.AddAssign,
            typeof(DynamicMoreCases), new[] { arg, arg });
        var box = (ConvertBinder)Binder.Convert(0, Expression.Constant(null).Type, typeof(DynamicMoreCases));
        var complement = (UnaryExpression)value.BindUnaryOperation(unary).Expression;
        var sum = (UnaryExpression)value.BindBinaryOperation(compound, value).Expression;
        if (((UnaryExpression)value.BindConvert(box).Expression).Operand != value.Expression) return -1;
        return (int)complement.Operand.NodeType + 100 * (int)sum.Operand.NodeType;
    }

    public static int InvalidOperation(int x)
    {
        var arg = CSharpArgumentInfo.Create(0, null);
        try
        {
            if (x < 0) Binder.BinaryOperation(0, ExpressionType.Negate, typeof(DynamicMoreCases), new[] { arg, arg });
            else Binder.UnaryOperation(0, ExpressionType.Add, typeof(DynamicMoreCases), new[] { arg });
            return 0;
        }
        catch (ArgumentException) { return 71; }
    }

    public static int InvalidBinderCast(int x)
    {
        var binder = Binder.Convert(0, __reftype(__makeref(x)), typeof(DynamicMoreCases));
        try { return (int)((UnaryOperationBinder)binder).Operation; }
        catch (InvalidCastException) { return 72; }
    }
}
