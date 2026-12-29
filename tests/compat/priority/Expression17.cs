#nullable disable
using System;
using System.Linq.Expressions;

public static class Expression17Cases
{
    public static int Constant(int x)
    {
        var c = Expression.Constant(x, typeof(int));
        if (c.CanReduce || c.Reduce() != c || (object)c.Type != (object)typeof(int)) return 25;
        return (int)c.Value;
    }

    public static int Parameter(int x)
    {
        var p = Expression.Parameter(typeof(int), "amount");
        if (p.Name != "amount" || p.IsByRef || p.CanReduce || p.Reduce() != p) return -1;
        var d = Expression.Default(p.Type);
        var e = Expression.Empty();
        if ((object)d.Type != (object)p.Type || (object)e.Type != (object)typeof(void)) return -2;
        return unchecked(x + (int)d.NodeType + 100 * (int)e.NodeType);
    }

    public static int Arithmetic(int x)
    {
        var a = Expression.Constant(x);
        var b = Expression.Constant(2);
        var sum = Expression.Add(a, b);
        if (sum.Left != a || sum.Right != b || sum.IsLifted || sum.IsLiftedToNull) return -1;
        var product = Expression.Multiply(sum, Expression.Subtract(a, b));
        if (product.Update(sum, null, product.Right) != product) return -2;
        if (product.Update(b, null, a).Left != b) return -3;
        return unchecked((int)a.Value + (int)product.NodeType + 100 * (int)product.Right.NodeType);
    }

    public static int Operations(int x)
    {
        var a = Expression.Constant(x);
        var b = Expression.Constant(2);
        var c = Expression.AddChecked(Expression.SubtractChecked(a, b), Expression.MultiplyChecked(a, b));
        var d = Expression.Divide(Expression.Modulo(a, b), b);
        var e = Expression.LeftShift(Expression.RightShift(a, b), b);
        var f = Expression.ExclusiveOr(Expression.And(a, b), Expression.Or(a, b));
        return (int)c.NodeType + (int)d.NodeType + (int)e.NodeType + (int)f.NodeType;
    }

    public static int Comparison(int x)
    {
        var a = Expression.Constant(x);
        var b = Expression.Constant(2);
        var less = Expression.OrElse(Expression.LessThan(a, b), Expression.LessThanOrEqual(a, b));
        var more = Expression.AndAlso(Expression.GreaterThan(a, b), Expression.GreaterThanOrEqual(a, b));
        var equal = Expression.Equal(Expression.Equal(a, b), Expression.NotEqual(a, b));
        if ((object)less.Type != (object)more.Type || (object)equal.Type != (object)less.Type) return -1;
        return (int)less.NodeType + 100 * (int)more.NodeType + 1000 * (int)equal.NodeType;
    }

    public static int Unary(int x)
    {
        var operand = Expression.Constant(x);
        var n = Expression.Negate(operand);
        if (n.IsLifted || n.IsLiftedToNull || n.Update(operand) != n || n.Update(n).Operand != n) return -1;
        var a = Expression.UnaryPlus(Expression.NegateChecked(n));
        var b = Expression.Decrement(Expression.Increment(Expression.OnesComplement(operand)));
        var c = Expression.ConvertChecked(Expression.Convert(b, typeof(int)), typeof(int));
        return (int)a.NodeType + (int)a.Operand.NodeType + (int)b.NodeType + (int)c.NodeType;
    }

    public static int Conditional(int x)
    {
        var test = Expression.Constant(x > 0);
        var yes = Expression.Constant(x);
        var no = Expression.Negate(yes);
        var choice = Expression.Condition(test, yes, no);
        if (choice.IfTrue != yes || choice.IfFalse != no || choice.Test != test) return -1;
        if (choice.Update(test, yes, no) != choice || choice.Update(test, no, yes).IfFalse != yes) return -2;
        var negative = Expression.Not(Expression.IsFalse(test));
        return (int)negative.NodeType + 100 * (int)Expression.IsTrue(test).NodeType;
    }

    public static int Typed(int x)
    {
        var input = Expression.Constant(x);
        var test = Expression.TypeIs(input, typeof(int));
        var exact = Expression.TypeEqual(input, typeof(int));
        if (test.Expression != input || (object)exact.TypeOperand != (object)typeof(int)) return -1;
        return (int)test.NodeType + (int)exact.NodeType;
    }

    public static int Make(int x)
    {
        var input = Expression.Constant(x);
        var a = Expression.MakeUnary(ExpressionType.Not, input, typeof(int));
        var b = Expression.MakeBinary(ExpressionType.Subtract, a, input);
        return (int)a.NodeType + 100 * (int)b.NodeType;
    }

    public static int NamedLambda(int x)
    {
        var parameter = Expression.Parameter(typeof(int), "v");
        var input = new[] { parameter };
        var body = Expression.Add(parameter, Expression.Constant(x));
        var f = Expression.Lambda(body, "offset", true, input);
        input[0] = null;
        if (f.Name != "offset" || !f.TailCall || f.Body != body || f.Parameters[0] != parameter) return -1;
        if (f.Parameters.Count != 1 || (object)f.ReturnType != (object)typeof(int)) return -2;
        return unchecked(x + (int)f.NodeType);
    }

    public static int Lambda(int x)
    {
        var p = Expression.Parameter(typeof(int));
        var f = Expression.Lambda(Expression.Multiply(p, p), p);
        var g = Expression.Lambda<Func<int, int>>(Expression.Add(p, Expression.Constant(x)), p);
        if (f.Name != null || f.TailCall || g.Parameters[0] != p || g.Parameters.Count != 1) return -1;
        return (int)((ConstantExpression)((BinaryExpression)g.Body).Right).Value;
    }

    public static int LiftedSyntax(int x)
    {
        Expression<Func<int, int, int>> f = (a, b) => a + b;
        var body = (BinaryExpression)f.Body;
        if (f.Parameters.Count != 2 || body.Left != f.Parameters[0] || body.Right != f.Parameters[1]) return -1;
        if (f.Parameters[0].Name != "a" || f.Parameters[1].Name != "b") return -2;
        return unchecked(x + (int)f.NodeType);
    }

    public static int BadConstant(int x)
    {
        try { _ = Expression.Constant(null, typeof(int)); return -1; }
        catch (ArgumentException) { return x; }
    }

    public static int BadOperator(int x)
    {
        try { _ = Expression.Add(Expression.Constant(x), Expression.Constant(true)); return -1; }
        catch (InvalidOperationException) { return x; }
    }

    public static int RepeatedParameter(int x)
    {
        var p = Expression.Parameter(typeof(int));
        try { _ = Expression.Lambda(p, p, p); return -1; }
        catch (ArgumentException) { return x; }
    }

    public static int DynamicIndex(int x)
    {
        dynamic source = "tΩst";
        return (char)source[x & 3];
    }

    public static int BadIndex(int x)
    {
        dynamic source = "test";
        try { return (char)source[x < 0 ? -1 : 4]; }
        catch (IndexOutOfRangeException) { return x; }
    }
}
