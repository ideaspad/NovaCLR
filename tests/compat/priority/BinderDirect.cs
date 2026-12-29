#nullable disable
using System;
using System.Collections.ObjectModel;
using System.Dynamic;
using System.Linq.Expressions;
using Microsoft.CSharp.RuntimeBinder;

public static class BinderDirectCases
{
    public static int ConvertSite(int x)
    {
        var binder = (DynamicMetaObjectBinder)Binder.Convert(0, typeof(int), typeof(BinderDirectCases));
        var input = Expression.Parameter(typeof(int));
        var label = Expression.Label(typeof(int));
        var rule = (ConditionalExpression)binder.Bind(new object[] { x },
            new ReadOnlyCollection<ParameterExpression>(new[] { input }), label);
        var test = (TypeBinaryExpression)rule.Test;
        var jump = (GotoExpression)rule.IfTrue;
        if (test.Expression != input || (object)test.TypeOperand != (object)typeof(int)) return -1;
        if (jump.Value != input || jump.Target != label || jump.Kind != GotoExpressionKind.Return) return -2;
        if ((object)rule.Type != (object)typeof(void)) return -3;
        return unchecked(x + (int)test.NodeType + 100 * (int)rule.IfFalse.NodeType);
    }

    public static int UnarySite(int x)
    {
        var arg = CSharpArgumentInfo.Create(0, null);
        var binder = (DynamicMetaObjectBinder)Binder.UnaryOperation(0, ExpressionType.Negate,
            typeof(BinderDirectCases), new[] { arg });
        var input = Expression.Parameter(typeof(int));
        var label = Expression.Label(binder.ReturnType);
        var rule = (ConditionalExpression)binder.Bind(new object[] { x },
            new ReadOnlyCollection<ParameterExpression>(new[] { input }), label);
        var jump = (GotoExpression)rule.IfTrue;
        var box = (UnaryExpression)jump.Value;
        var negate = (UnaryExpression)box.Operand;
        if (negate.Operand != input || jump.Target != label) return -1;
        return unchecked(x + (int)box.NodeType + 100 * (int)negate.NodeType);
    }

    public static int MissingArgument(int x)
    {
        var binder = (DynamicMetaObjectBinder)Binder.Convert(0, typeof(int), typeof(BinderDirectCases));
        var input = Expression.Parameter(typeof(int));
        try
        {
            binder.Bind(new object[0], new ReadOnlyCollection<ParameterExpression>(new[] { input }),
                Expression.Label(typeof(int)));
            return -1;
        }
        catch (ArgumentOutOfRangeException) { return x; }
    }
}
