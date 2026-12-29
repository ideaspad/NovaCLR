#nullable disable
using System;
using System.Linq.Expressions;

public static class Query32Cases
{
    public static int Compound(int x)
    {
        var a = Expression.Variable(typeof(int), "a");
        var b = Expression.Constant(x);
        var sum = Expression.AddAssignChecked(a, b);
        var reduced = (BinaryExpression)sum.ReduceAndCheck();
        if (reduced.Left != a || reduced.CanReduce || reduced.NodeType != ExpressionType.Assign) return -1;
        var body = (BinaryExpression)reduced.Right;
        if (body.NodeType != ExpressionType.AddChecked || body.Left != a || body.Right != b) return -2;
        if (!sum.CanReduce || sum.Method is not null || sum.Conversion is not null) return -3;
        if (sum.ReduceExtensions() != sum || sum.Update(a, null, b) != sum) return -4;
        var changed = sum.Update(a, null, Expression.Constant(42));
        if (changed == sum || changed.Left != a || changed.Right == b || sum.Right != b) return -5;
        return unchecked((int)changed.NodeType + (int)((ConstantExpression)body.Right).Value);
    }

    public static int Postfix(int x)
    {
        var variable = Expression.Parameter(typeof(int), "counter");
        var post = Expression.PostDecrementAssign(variable, null);
        var block = (BlockExpression)post.Reduce();
        if (!post.CanReduce || block.Variables.Count != 1 || block.Expressions.Count != 3) return -1;
        var saved = block.Variables[0];
        var first = (BinaryExpression)block.Expressions[0];
        var second = (BinaryExpression)block.Expressions[1];
        var value = (UnaryExpression)second.Right;
        if (first.Left != saved || first.Right != variable || block.Result != saved) return -2;
        if (second.Left != variable || value.Operand != saved || value.NodeType != ExpressionType.Decrement) return -3;
        if (post.Update(variable) != post || post.Method is not null || post.Operand != variable) return -4;
        var pre = Expression.PreIncrementAssign(saved);
        var write = (BinaryExpression)pre.Reduce();
        if (write.Left != saved || ((UnaryExpression)write.Right).Operand != saved) return -5;
        return unchecked(x + (int)write.Right.NodeType + (int)post.Update(saved).NodeType);
    }

    public static int BuiltinBinary(int x)
    {
        var a = Expression.Constant(x);
        var b = Expression.Constant(3);
        var t = Expression.Constant(x > 0);
        var f = Expression.Constant(false);
        int hash = x;
        hash = unchecked(hash * 31 + (int)Expression.Add(a, b, null).NodeType);
        hash = unchecked(hash * 31 + (int)Expression.AddChecked(a, b, null).NodeType);
        hash = unchecked(hash * 31 + (int)Expression.And(a, b, null).NodeType);
        hash = unchecked(hash * 31 + (int)Expression.Divide(a, b, null).NodeType);
        hash = unchecked(hash * 31 + (int)Expression.ExclusiveOr(a, b, null).NodeType);
        hash = unchecked(hash * 31 + (int)Expression.LeftShift(a, b, null).NodeType);
        hash = unchecked(hash * 31 + (int)Expression.Modulo(a, b, null).NodeType);
        hash = unchecked(hash * 31 + (int)Expression.Multiply(a, b, null).NodeType);
        hash = unchecked(hash * 31 + (int)Expression.MultiplyChecked(a, b, null).NodeType);
        hash = unchecked(hash * 31 + (int)Expression.Or(a, b, null).NodeType);
        hash = unchecked(hash * 31 + (int)Expression.RightShift(a, b, null).NodeType);
        hash = unchecked(hash * 31 + (int)Expression.Subtract(a, b, null).NodeType);
        hash = unchecked(hash * 31 + (int)Expression.SubtractChecked(a, b, null).NodeType);
        hash = unchecked(hash * 31 + (int)Expression.AndAlso(t, f, null).NodeType);
        hash = unchecked(hash * 31 + (int)Expression.OrElse(t, f, null).NodeType);
        hash = unchecked(hash * 31 + (int)Expression.Equal(a, b, true, null).NodeType);
        hash = unchecked(hash * 31 + (int)Expression.NotEqual(a, b, true, null).NodeType);
        hash = unchecked(hash * 31 + (int)Expression.GreaterThan(a, b, true, null).NodeType);
        hash = unchecked(hash * 31 + (int)Expression.GreaterThanOrEqual(a, b, true, null).NodeType);
        hash = unchecked(hash * 31 + (int)Expression.LessThan(a, b, true, null).NodeType);
        hash = unchecked(hash * 31 + (int)Expression.LessThanOrEqual(a, b, true, null).NodeType);
        var m = Expression.MakeBinary(ExpressionType.Equal, a, b, false, null);
        var n = Expression.MakeBinary(ExpressionType.Add, a, b, false, null, null);
        if (m.IsLifted || n.IsLiftedToNull || (object)m.Type != (object)typeof(bool)) return -1;
        return unchecked(hash + (int)n.NodeType + (int)m.NodeType);
    }

    public static int BuiltinUnary(int x)
    {
        var a = Expression.Constant(x);
        var t = Expression.Constant(x == 0);
        int hash = x;
        hash = unchecked(hash * 31 + (int)Expression.Negate(a, null).NodeType);
        hash = unchecked(hash * 31 + (int)Expression.NegateChecked(a, null).NodeType);
        hash = unchecked(hash * 31 + (int)Expression.UnaryPlus(a, null).NodeType);
        hash = unchecked(hash * 31 + (int)Expression.OnesComplement(a, null).NodeType);
        hash = unchecked(hash * 31 + (int)Expression.Increment(a, null).NodeType);
        hash = unchecked(hash * 31 + (int)Expression.Decrement(a, null).NodeType);
        hash = unchecked(hash * 31 + (int)Expression.Not(a, null).NodeType);
        hash = unchecked(hash * 31 + (int)Expression.IsFalse(t, null).NodeType);
        hash = unchecked(hash * 31 + (int)Expression.IsTrue(t, null).NodeType);
        var c = Expression.Convert(a, typeof(object), null);
        var u = Expression.Unbox(c, typeof(int));
        var b = Expression.ConvertChecked(u, typeof(int), null);
        var op = Expression.MakeUnary(ExpressionType.Not, b, null, null);
        if (op.Operand != b || b.Operand != u || u.Operand != c || c.Operand != a) return -1;
        return unchecked(hash + (int)u.NodeType + (int)op.NodeType);
    }

    public static int Assignments(int x)
    {
        var a = Expression.Parameter(typeof(int));
        var b = Expression.Constant(x);
        int hash = x;
        hash = unchecked(hash * 31 + (int)Expression.AddAssign(a, b).NodeType);
        hash = unchecked(hash * 31 + (int)Expression.AddAssign(a, b, null).Right.NodeType);
        hash = unchecked(hash * 31 + (int)((BinaryExpression)Expression.AddAssign(a, b, null, null).Reduce()).Right.NodeType);
        hash = unchecked(hash * 31 + (int)Expression.AndAssign(a, b).NodeType);
        hash = unchecked(hash * 31 + (int)Expression.AndAssign(a, b, null).Right.NodeType);
        hash = unchecked(hash * 31 + (int)((BinaryExpression)Expression.AndAssign(a, b, null, null).Reduce()).Right.NodeType);
        hash = unchecked(hash * 31 + (int)Expression.DivideAssign(a, b).NodeType);
        hash = unchecked(hash * 31 + (int)Expression.DivideAssign(a, b, null).Right.NodeType);
        hash = unchecked(hash * 31 + (int)((BinaryExpression)Expression.DivideAssign(a, b, null, null).Reduce()).Right.NodeType);
        hash = unchecked(hash * 31 + (int)Expression.ExclusiveOrAssign(a, b).NodeType);
        hash = unchecked(hash * 31 + (int)Expression.ExclusiveOrAssign(a, b, null).Right.NodeType);
        hash = unchecked(hash * 31 + (int)((BinaryExpression)Expression.ExclusiveOrAssign(a, b, null, null).Reduce()).Right.NodeType);
        hash = unchecked(hash * 31 + (int)Expression.LeftShiftAssign(a, b).NodeType);
        hash = unchecked(hash * 31 + (int)Expression.LeftShiftAssign(a, b, null).Right.NodeType);
        hash = unchecked(hash * 31 + (int)((BinaryExpression)Expression.LeftShiftAssign(a, b, null, null).Reduce()).Right.NodeType);
        hash = unchecked(hash * 31 + (int)Expression.ModuloAssign(a, b).NodeType);
        hash = unchecked(hash * 31 + (int)Expression.ModuloAssign(a, b, null).Right.NodeType);
        hash = unchecked(hash * 31 + (int)((BinaryExpression)Expression.ModuloAssign(a, b, null, null).Reduce()).Right.NodeType);
        hash = unchecked(hash * 31 + (int)Expression.MultiplyAssign(a, b).NodeType);
        hash = unchecked(hash * 31 + (int)Expression.MultiplyAssign(a, b, null).Right.NodeType);
        hash = unchecked(hash * 31 + (int)((BinaryExpression)Expression.MultiplyAssign(a, b, null, null).Reduce()).Right.NodeType);
        hash = unchecked(hash * 31 + (int)Expression.OrAssign(a, b).NodeType);
        hash = unchecked(hash * 31 + (int)Expression.OrAssign(a, b, null).Right.NodeType);
        hash = unchecked(hash * 31 + (int)((BinaryExpression)Expression.OrAssign(a, b, null, null).Reduce()).Right.NodeType);
        hash = unchecked(hash * 31 + (int)Expression.RightShiftAssign(a, b).NodeType);
        hash = unchecked(hash * 31 + (int)Expression.RightShiftAssign(a, b, null).Right.NodeType);
        hash = unchecked(hash * 31 + (int)((BinaryExpression)Expression.RightShiftAssign(a, b, null, null).Reduce()).Right.NodeType);
        hash = unchecked(hash * 31 + (int)Expression.SubtractAssign(a, b).NodeType);
        hash = unchecked(hash * 31 + (int)Expression.SubtractAssign(a, b, null).Right.NodeType);
        hash = unchecked(hash * 31 + (int)((BinaryExpression)Expression.SubtractAssign(a, b, null, null).Reduce()).Right.NodeType);
        hash = unchecked(hash * 31 + (int)Expression.AddAssignChecked(a, b).NodeType);
        hash = unchecked(hash * 31 + (int)Expression.AddAssignChecked(a, b, null).Right.NodeType);
        hash = unchecked(hash * 31 + (int)((BinaryExpression)Expression.AddAssignChecked(a, b, null, null).Reduce()).Right.NodeType);
        hash = unchecked(hash * 31 + (int)Expression.MultiplyAssignChecked(a, b).NodeType);
        hash = unchecked(hash * 31 + (int)Expression.MultiplyAssignChecked(a, b, null).Right.NodeType);
        hash = unchecked(hash * 31 + (int)((BinaryExpression)Expression.MultiplyAssignChecked(a, b, null, null).Reduce()).Right.NodeType);
        hash = unchecked(hash * 31 + (int)Expression.SubtractAssignChecked(a, b).NodeType);
        hash = unchecked(hash * 31 + (int)Expression.SubtractAssignChecked(a, b, null).Right.NodeType);
        hash = unchecked(hash * 31 + (int)((BinaryExpression)Expression.SubtractAssignChecked(a, b, null, null).Reduce()).Right.NodeType);
        var v = Expression.Parameter(typeof(bool));
        var logical = Expression.ExclusiveOrAssign(v, Expression.Constant(true));
        if ((object)logical.Type != (object)typeof(bool)) return -1;
        return unchecked(hash + (int)logical.NodeType);
    }

    public static int Updates(int x)
    {
        var v = Expression.Variable(typeof(int));
        var a = Expression.PreIncrementAssign(v, null);
        var b = Expression.PreDecrementAssign(v);
        var c = Expression.PreDecrementAssign(v, null);
        var d = Expression.PostIncrementAssign(v);
        var e = Expression.PostIncrementAssign(v, null);
        var f = Expression.PostDecrementAssign(v);
        var m = Expression.MakeUnary(ExpressionType.PostIncrementAssign, v, null);
        var n = Expression.MakeBinary(ExpressionType.AndAssign, v, Expression.Constant(x));
        if (!m.CanReduce || !n.CanReduce) return -1;
        return unchecked(x + (int)a.NodeType + (int)b.NodeType + (int)c.NodeType +
            (int)d.NodeType + (int)e.NodeType + (int)f.NodeType + (int)n.NodeType);
    }

    public static int References(int x)
    {
        var value = Expression.Constant(x, typeof(object));
        var text = Expression.TypeAs(value, typeof(string));
        var other = Expression.Constant("alt");
        var eq = Expression.ReferenceEqual(value, text);
        var neq = Expression.ReferenceNotEqual(text, other);
        var fallback = Expression.Coalesce(text, other);
        var result = Expression.Coalesce(value, fallback, null);
        var choice = Expression.Condition(neq, other, result, typeof(object));
        if (eq.Left != value || eq.Right != text || choice.IfTrue != other || choice.Test != neq) return -1;
        if ((object)fallback.Type != (object)typeof(string) || (object)choice.Type != (object)typeof(object)) return -2;
        if (choice.Update(neq, other, result) != choice || eq.Update(value, null, other).Right != other) return -3;
        var statement = Expression.Condition(eq, Expression.Empty(), text, typeof(void));
        if ((object)statement.Type != (object)typeof(void)) return -4;
        return unchecked(x + (int)eq.NodeType + (int)neq.NodeType + (int)choice.NodeType + (int)result.NodeType);
    }

    public static int Rejections(int x)
    {
        var a = Expression.Constant(x);
        var variable = Expression.Variable(typeof(int));
        int score = 0;
        try { _ = Expression.AddAssign(a, variable); }
        catch (ArgumentException) { score += 1; }
        try { _ = Expression.PostDecrementAssign(a); }
        catch (ArgumentException) { score += 2; }
        try { _ = Expression.OrAssign(variable, Expression.Constant(false)); }
        catch (InvalidOperationException) { score += 4; }
        try { _ = Expression.ReferenceEqual(a, variable); }
        catch (InvalidOperationException) { score += 8; }
        try { _ = a.ReduceAndCheck(); }
        catch (ArgumentException) { score += 16; }
        try { _ = Expression.Coalesce(a, variable); }
        catch (InvalidOperationException) { score += 32; }
        try { _ = Expression.Unbox(Expression.Constant("s"), typeof(int)); }
        catch (ArgumentException) { score += 64; }
        try { _ = Expression.TypeAs(variable, typeof(int)); }
        catch (ArgumentException) { score += 128; }
        try { _ = Expression.AddAssign(variable, null); }
        catch (ArgumentNullException) { score += 256; }
        return score ^ x;
    }
}
