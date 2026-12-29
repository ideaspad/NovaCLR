#nullable disable
using System;
using System.Linq.Expressions;

public static class Expression18Cases
{
    public static int Block(int x)
    {
        var v = Expression.Variable(typeof(int), "v");
        var value = Expression.Constant(x);
        var write = Expression.Assign(v, value);
        var body = new Expression[] { write, v };
        var vars = new[] { v };
        var block = Expression.Block(vars, body);
        body[0] = null;
        vars[0] = null;
        if (block.Expressions[0] != write || block.Variables[0] != v || block.Result != v) return 40;
        if (block.Expressions.Count != 2 || block.Variables.Count != 1 || v.Name != "v") return 41;
        if (block.Update(block.Variables, block.Expressions) != block) return 42;
        if (write.Update(v, null, v).Right != v || write.Left != v) return 43;
        return unchecked((int)((ConstantExpression)write.Right).Value + (int)block.NodeType + (int)write.NodeType);
    }

    public static int Blocks(int x)
    {
        var value = Expression.Constant(x);
        var a = Expression.Block(value, value);
        var b = Expression.Block(a, value, a);
        var c = Expression.Block(a, b, a, b);
        var d = Expression.Block(a, b, c, value, a);
        var e = Expression.Block(typeof(void), new Expression[] { d, c });
        if ((object)e.Type != (object)typeof(void) || e.Result != c || d.Result != a) return 20;
        if (a.Expressions.Count != 2 || b.Expressions.Count != 3 || c.Expressions.Count != 4) return 21;
        return unchecked((int)((ConstantExpression)a.Result).Value + d.Expressions.Count + e.Expressions.Count);
    }

    public static int RuntimeVariables(int x)
    {
        var p = Expression.Parameter(typeof(int));
        var v = Expression.Variable(typeof(int));
        var result = Expression.RuntimeVariables(p, v, p);
        if (result.Variables.Count != 3 || result.Variables[1] != v) return 20;
        if (result.Update(result.Variables) != result || result.Update(new[] { p }).Variables.Count != 1) return 21;
        return unchecked(x + (int)result.NodeType);
    }

    public static int IfThen(int x)
    {
        var test = Expression.Constant(x > 0);
        var value = Expression.Constant(x);
        var branch = Expression.IfThen(test, value);
        var other = Expression.IfThenElse(test, value, test);
        if ((object)branch.Type != (object)typeof(void) || branch.IfFalse.NodeType != ExpressionType.Default) return 20;
        if (other.Update(test, test, value).IfFalse != value || other.IfTrue != value) return 21;
        return (int)((ConstantExpression)branch.IfTrue).Value;
    }

    public static int Label(int x)
    {
        var target = Expression.Label(typeof(int), "exit");
        var value = Expression.Constant(x);
        var label = Expression.Label(target, value);
        if (target.Name != "exit" || label.Target != target || label.DefaultValue != value) return 20;
        if (label.Update(target, value) != label || (object)target.Type != (object)typeof(int)) return 21;
        var end = Expression.Label(Expression.Label());
        if (end.DefaultValue != null || (object)end.Type != (object)typeof(void)) return 22;
        return unchecked(x + (int)label.NodeType);
    }

    public static int Loop(int x)
    {
        var stop = Expression.Label(typeof(int));
        var next = Expression.Label("next");
        var jump = Expression.Break(stop, Expression.Constant(x));
        var again = Expression.Continue(next);
        var body = Expression.Block(again, jump);
        var loop = Expression.Loop(body, stop, next);
        if (loop.Body != body || loop.BreakLabel != stop || loop.ContinueLabel != next) return 20;
        if (jump.Kind != GotoExpressionKind.Break || again.Kind != GotoExpressionKind.Continue) return 21;
        if (loop.Update(stop, next, body) != loop || (object)loop.Type != (object)typeof(int)) return 22;
        return unchecked((int)((ConstantExpression)jump.Value).Value + (int)loop.NodeType);
    }

    public static int Jump(int x)
    {
        var target = Expression.Label();
        var go = Expression.Goto(target);
        if (go.Value != null || go.Update(target, null) != go || go.Kind != GotoExpressionKind.Goto) return 20;
        var stop = Expression.Break(target);
        var ret = Expression.Return(target);
        var typed = Expression.MakeGoto(GotoExpressionKind.Goto, target, null, typeof(int));
        if (stop.Target != target || ret.Kind != GotoExpressionKind.Return || (object)typed.Type != (object)typeof(int)) return 21;
        return unchecked(x + (int)typed.NodeType + (int)stop.Kind);
    }

    public static int Invoke(int x)
    {
        Expression<Func<int, int>> increment = n => n + 1;
        var value = Expression.Constant(x);
        var args = new Expression[] { value };
        var invocation = Expression.Invoke(increment, args);
        args[0] = null;
        if (invocation.Expression != increment || invocation.Arguments[0] != value) return 20;
        if (invocation.Update(increment, invocation.Arguments) != invocation) return 21;
        if ((object)invocation.Type != (object)typeof(int) || invocation.Arguments.Count != 1) return 22;
        return unchecked((int)((ConstantExpression)invocation.Arguments[0]).Value + (int)invocation.NodeType);
    }

    public static int TypeUpdate(int x)
    {
        var value = Expression.Constant(x);
        var type = Expression.TypeIs(value, typeof(int));
        var changed = type.Update(Expression.Negate(value));
        if (type.Update(value) != type || changed.Expression == value) return 20;
        return (int)((ConstantExpression)((UnaryExpression)changed.Expression).Operand).Value;
    }

    public static int DuplicateVariable(int x)
    {
        var v = Expression.Variable(typeof(int));
        try { _ = Expression.Block(new[] { v, v }, v); return -1; }
        catch (ArgumentException) { return x; }
    }

    public static int InvalidAssignment(int x)
    {
        try { _ = Expression.Assign(Expression.Constant(x), Expression.Constant(x)); return -1; }
        catch (ArgumentException) { return x; }
    }

    public static int InvalidLoop(int x)
    {
        try { _ = Expression.Loop(Expression.Empty(), null, Expression.Label(typeof(int))); return -1; }
        catch (ArgumentException) { return x; }
    }

    public static int InvalidCount(int x)
    {
        Expression<Func<int, int>> identity = n => n;
        try { _ = Expression.Invoke(identity, new Expression[2] { Expression.Constant(x), Expression.Constant(x) }); return -1; }
        catch (InvalidOperationException) { return x; }
    }
}
