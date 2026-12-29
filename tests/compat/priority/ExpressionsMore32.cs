#nullable disable
using System;
using System.Collections.Generic;
using System.Linq.Expressions;

public static class ExpressionsMore32Cases
{
    public static int Blocks(int x)
    {
        Expression[] body = { Expression.Empty(), Expression.Constant(x) };
        var v = Expression.Variable(typeof(int), "a");
        var vars = new ParameterExpression[] { v };
        var a = Expression.Block(body);
        var b = Expression.Block((IEnumerable<Expression>)body);
        var c = Expression.Block(vars, (IEnumerable<Expression>)body);
        var d = Expression.Block(typeof(int), (IEnumerable<Expression>)body);
        var e = Expression.Block(typeof(int), vars, body);
        var f = Expression.Block(typeof(int), vars, (IEnumerable<Expression>)body);
        body[1] = Expression.Constant(11);
        if (a.Result != b.Result || c.Result != d.Result || e.Result != f.Result || a.Result != f.Result) return -1;
        return Expression.Lambda<Func<int>>(f).Compile()();
    }

    public static int Controls(int x)
    {
        var p = Expression.Parameter(typeof(int), "p");
        var vars = Expression.RuntimeVariables((IEnumerable<ParameterExpression>)new ParameterExpression[] { p });
        var plain = Expression.Loop(Expression.Empty());
        var target = Expression.Label(typeof(int));
        var loop = Expression.Loop(Expression.Break(target, Expression.Constant(x)), target);
        if (vars.Variables[0] != p || plain.BreakLabel != null || loop.BreakLabel != target) return -1;
        var invoke = Expression.Invoke(Expression.Lambda<Func<int>>(loop),
            (IEnumerable<Expression>)new Expression[0]);
        return Expression.Lambda<Func<int>>(invoke).Compile(true)();
    }

    public static int Context(int x)
    {
        var p = Expression.Parameter(typeof(object), "ex");
        var body = Expression.Constant(x);
        var filter = Expression.Equal(body, Expression.Constant(7));
        var a = Expression.Catch(p, body);
        var b = Expression.Catch(typeof(object), body);
        var c = Expression.Catch(p, body, filter);
        var d = Expression.Catch(typeof(object), body, filter);
        var e = Expression.MakeCatchBlock(typeof(object), p, body, filter);
        if (a.Variable != p || b.Variable != null || c.Test != typeof(object) || d.Filter != filter) return -1;
        if (e.Update(p, filter, body) != e || e.Update(p, null, body) == e) return -2;
        return (int)((ConstantExpression)e.Body).Value;
    }

    public static int Handler(int x)
    {
        var body = Expression.Constant(x);
        var a = Expression.Catch(typeof(object), Expression.Constant(-1));
        var cleanup = Expression.Empty();
        var b = Expression.TryCatch(body, a);
        var c = Expression.TryCatchFinally(body, cleanup, a);
        var d = Expression.TryFault(body, cleanup);
        var e = Expression.TryFinally(body, cleanup);
        var handlers = new CatchBlock[] { a };
        var f = Expression.MakeTry(typeof(int), body, cleanup, null, handlers);
        handlers[0] = Expression.Catch(typeof(object), body);
        if (f.Body != body || b.Handlers.Count != 1 || f.Handlers[0] != a || c.Finally != cleanup) return -1;
        if (d.Fault != cleanup || e.Fault != null || e.Finally != cleanup || b.Finally != null) return -2;
        if (f.Update(body, f.Handlers, cleanup, null) != f) return -3;
        var changed = f.Update(body, f.Handlers, null, null);
        return (int)changed.NodeType + (changed.Type == typeof(int) ? 100 : 0) + (x & 7);
    }

    public static int RejectHandler(int x)
    {
        var value = Expression.Constant(x);
        try { _ = Expression.Catch(typeof(object), value, value); return -1; }
        catch (ArgumentException) { }
        try { _ = Expression.MakeTry(null, value, null, null, null); return -2; }
        catch (ArgumentException) { }
        try { _ = Expression.TryCatch(value, Expression.Catch(typeof(object), Expression.Empty())); return -3; }
        catch (ArgumentException) { return unchecked(x + 7); }
    }

    public static int Arrays(int x)
    {
        Expression[] args = { Expression.Constant(x), Expression.Constant(17) };
        var init = Expression.NewArrayInit(typeof(int), args);
        var init2 = Expression.NewArrayInit(typeof(int), (IEnumerable<Expression>)args);
        var bounds = new Expression[] { Expression.Constant(3) };
        var a = Expression.NewArrayBounds(typeof(int), bounds);
        var b = Expression.NewArrayBounds(typeof(int), (IEnumerable<Expression>)bounds);
        if (init.Expressions[1] != args[1] || init2.Expressions.Count != 2 || a.Type != b.Type) return -1;
        if (init.Update(args) != init || a.Update(bounds) != a) return -2;
        args[0] = Expression.Constant(9);
        if (init.Update(args) == init || init.Expressions[0] == args[0]) return -3;
        return (int)init.NodeType + (int)a.NodeType * 100 + (int)((ConstantExpression)init.Expressions[0]).Value;
    }

    public static int Index(int x)
    {
        var data = Expression.NewArrayInit(typeof(int), Expression.Constant(x), Expression.Constant(11));
        var index = Expression.Constant(x & 1);
        Expression[] indexes = { index };
        var a = Expression.ArrayAccess(data, indexes);
        var b = Expression.ArrayAccess(data, (IEnumerable<Expression>)indexes);
        var c = Expression.ArrayIndex(data, index);
        var d = Expression.ArrayIndex(data, indexes);
        var e = Expression.ArrayIndex(data, (IEnumerable<Expression>)indexes);
        if (a.Object != data || b.Arguments[0] != index || c.Left != data || c.Right != index) return -1;
        if (d.Object != data || e.Arguments[0] != index || d.Update(data, indexes) != d) return -2;
        if (a.Update(data, indexes) != a || a.Update(data, new Expression[] { Expression.Constant(0) }) == a) return -3;
        return (int)a.NodeType + (int)c.NodeType * 10 + (int)d.NodeType * 100 + (int)Expression.ArrayLength(data).Operand.NodeType;
    }

    public static int Read(int x)
    {
        var p = Expression.Parameter(typeof(int));
        var data = Expression.NewArrayInit(typeof(int), p, Expression.Add(p, Expression.Constant(11)));
        var index = Expression.And(p, Expression.Constant(1));
        var read = Expression.ArrayIndex(data, index);
        var length = Expression.ArrayLength(data);
        return Expression.Lambda<Func<int, int>>(Expression.Add(read, length), p).Compile()(x);
    }

    public static int Bounds(int x)
    {
        var data = Expression.NewArrayBounds(typeof(int), Expression.Constant(3));
        var index = Expression.Constant(x & 3);
        var access = Expression.ArrayAccess(data, index);
        var func = Expression.Lambda<Func<int>>(access).Compile();
        try { return func(); }
        catch (IndexOutOfRangeException) { return 19; }
    }

    public static int ExecuteHandler(int x)
    {
        var p = Expression.Parameter(typeof(int), "p");
        var saved = Expression.Variable(typeof(int), "saved");
        var divide = Expression.Divide(Expression.Constant(20), p);
        var caught = Expression.Catch(typeof(object), Expression.Constant(71));
        var cleanup = Expression.Assign(saved, Expression.Constant(3));
        var guarded = Expression.TryCatchFinally(divide, cleanup, caught);
        var body = Expression.Block(new ParameterExpression[] { saved }, Expression.Add(guarded, saved));
        return Expression.Lambda<Func<int, int>>(body, p).Compile()(x);
    }

    public static int Filter(int x)
    {
        var p = Expression.Parameter(typeof(int));
        var divide = Expression.Divide(Expression.Constant(1), Expression.Constant(0));
        var when = Expression.LessThan(p, Expression.Constant(1));
        var a = Expression.Catch(typeof(object), Expression.Constant(11), when);
        var b = Expression.Catch(typeof(object), Expression.Constant(21));
        var body = Expression.TryCatch(divide, a, b);
        return Expression.Lambda<Func<int, int>>(body, p).Compile(true)(x);
    }

    public static int CompiledFilter(int x)
    {
        var p = Expression.Parameter(typeof(int));
        var divide = Expression.Divide(Expression.Constant(1), Expression.Constant(0));
        var when = Expression.LessThan(p, Expression.Constant(1));
        var error = Expression.Parameter(typeof(Exception), "error");
        var a = Expression.Catch(error, Expression.Constant(11), when);
        var b = Expression.Catch(typeof(Exception), Expression.Constant(21));
        var body = Expression.TryCatch(divide, a, b);
        if (a.Test != typeof(Exception) || body.Handlers[0].Variable != error) return -7;
        return Expression.Lambda<Func<int, int>>(body, p).Compile(false)(x);
    }

    public static int FilterEffects(int x)
    {
        var p = Expression.Parameter(typeof(int));
        var seen = Expression.Variable(typeof(int));
        var data = Expression.NewArrayBounds(typeof(int), Expression.Constant(0));
        var read = Expression.ArrayIndex(data, p);
        var filter = Expression.Block(Expression.PreIncrementAssign(seen), Expression.Constant(true));
        var a = Expression.Catch(typeof(Exception), Expression.Constant(2), filter);
        var b = Expression.Catch(typeof(Exception), Expression.Constant(5));
        var guarded = Expression.TryCatch(read, a, b);
        var body = Expression.Block(new ParameterExpression[] { seen }, Expression.Add(guarded, seen));
        var lambda = Expression.Lambda<Func<int, int>>(body, p);
        return lambda.Compile(false)(x) * 10 + lambda.Compile(true)(x);
    }

    public static int SkipFilterException(int x)
    {
        var item = Expression.Constant(x);
        var divide = Expression.Divide(item, Expression.Constant(0));
        var filter = Expression.Equal(divide, item);
        var a = Expression.Catch(typeof(Exception), Expression.Constant(-2), filter);
        var b = Expression.Catch(typeof(Exception), item);
        var guarded = Expression.TryCatch(divide, a, b);
        return Expression.Lambda<Func<int>>(guarded).Compile()();
    }

    public static int FilterDepth(int x)
    {
        var p = Expression.Parameter(typeof(int));
        var one = Expression.Constant(1);
        var deep = Expression.Add(one, Expression.Add(one, Expression.Add(one, p)));
        var fail = Expression.Divide(one, Expression.Constant(0));
        var a = Expression.Catch(typeof(Exception), Expression.Constant(7), Expression.LessThan(p, one));
        var b = Expression.Catch(typeof(Exception), Expression.Constant(9));
        var single = Expression.TryCatch(fail, a, b);
        var nested = Expression.TryCatch(Expression.Add(one, fail), a, b);
        var first = Expression.Block(deep, single);
        var second = Expression.Block(deep, nested);
        return 10 * Expression.Lambda<Func<int, int>>(first, p).Compile(true)(x)
            + Expression.Lambda<Func<int, int>>(second, p).Compile(true)(x);
    }

    public static int ArrayType(int x)
    {
        var a = Expression.NewArrayInit(typeof(int), Expression.Constant(x));
        var b = Expression.NewArrayBounds(typeof(int), Expression.Constant(x & 7));
        if (a.Type != typeof(int[]) || b.Type != typeof(int[])) return -1;
        return Expression.Lambda<Func<int>>(Expression.ArrayLength(b)).Compile(true)();
    }

    public static int Fault(int x)
    {
        var p = Expression.Parameter(typeof(int));
        var seen = Expression.Variable(typeof(int));
        var divide = Expression.Divide(Expression.Constant(12), p);
        var inner = Expression.TryFault(divide, Expression.Assign(seen, Expression.Constant(37)));
        var caught = Expression.Catch(typeof(object), seen);
        var body = Expression.Block(new ParameterExpression[] { seen }, Expression.TryCatch(inner, caught));
        return Expression.Lambda<Func<int, int>>(body, p).Compile()(x);
    }

    public static int BadArrays(int x)
    {
        var item = Expression.Constant(x);
        try { _ = Expression.ArrayIndex(item, item); return -1; }
        catch (ArgumentException) { }
        try { _ = Expression.NewArrayInit(typeof(int), Expression.Constant("x")); return -2; }
        catch (InvalidOperationException) { }
        try { _ = Expression.NewArrayBounds(typeof(int), new Expression[0]); return -3; }
        catch (ArgumentException) { return unchecked(x - 9); }
    }

    public static int Length(int x)
    {
        var p = Expression.Parameter(typeof(int));
        var data = Expression.NewArrayBounds(typeof(int), Expression.Subtract(Expression.And(p, Expression.Constant(7)), Expression.Constant(1)));
        var f = Expression.Lambda<Func<int, int>>(Expression.ArrayLength(data), p).Compile();
        try { return f(x); }
        catch (OverflowException) { return 77; }
    }

    public static int EvaluationOrder(int x)
    {
        var v = Expression.Variable(typeof(int));
        var once = Expression.PostIncrementAssign(v);
        var data = Expression.NewArrayInit(typeof(int), once, once);
        var read = Expression.ArrayIndex(data, new Expression[] { Expression.And(v, Expression.Constant(1)) });
        var body = Expression.Block(new ParameterExpression[] { v }, Expression.Assign(v, Expression.Constant(x)), Expression.Add(read, v));
        return Expression.Lambda<Func<int>>(body).Compile()();
    }

    public static int TypedLambda(int x)
    {
        var p = Expression.Parameter(typeof(int), "arg");
        var parameters = new ParameterExpression[] { p };
        var t = typeof(Func<int, int>);
        var a = Expression.Lambda(t, p, parameters);
        var b = Expression.Lambda(t, p, (IEnumerable<ParameterExpression>)parameters);
        var c = Expression.Lambda(t, p, true, parameters);
        var d = Expression.Lambda(t, p, true, (IEnumerable<ParameterExpression>)parameters);
        var e = Expression.Lambda(t, p, "e", parameters);
        var f = Expression.Lambda(t, p, "f", true, parameters);
        if (a.Parameters[0] != p || b.ReturnType != typeof(int) || !c.TailCall || !d.TailCall) return -1;
        if (e.Name != "e" || f.Name != "f" || a.Type != t) return -2;
        var quote = Expression.Quote(a);
        return quote.Operand == a ? (int)quote.NodeType + (x & 7) : -3;
    }
}
