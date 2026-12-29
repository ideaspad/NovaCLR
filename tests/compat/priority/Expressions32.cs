#nullable disable
using System;
using System.Collections.Generic;
using System.Linq.Expressions;

public static class Expressions32Cases
{
    public static int Arithmetic(int x)
    {
        var p = Expression.Parameter(typeof(int), "input");
        var b = Expression.Constant(3);
        var body = Expression.Subtract(Expression.Multiply(Expression.Add(p, b), p), Expression.Not(p));
        var lambda = Expression.Lambda<Func<int, int>>(body, p);
        var first = lambda.Compile();
        var second = lambda.Compile(true);
        return unchecked(first(x) + second(x + 1) - first(x - 2));
    }

    public static int TwoInputs(int x)
    {
        var p = Expression.Parameter(typeof(int), "x");
        var q = Expression.Parameter(typeof(int), "x");
        var parameters = new[] { q, p };
        var body = Expression.ExclusiveOr(Expression.RightShift(q, p), Expression.LeftShift(p, q));
        var lambda = Expression.Lambda<Func<int, int, int>>(body, "shift", true, parameters);
        parameters[1] = q;
        if (!lambda.TailCall || lambda.Name != "shift" || lambda.Parameters[1] != p) return -1;
        return lambda.Compile(false)(x, 3);
    }

    public static int Local(int x)
    {
        var p = Expression.Parameter(typeof(int));
        var v = Expression.Variable(typeof(int), "v");
        var body = Expression.Block(new[] { v },
            Expression.AddAssign(v, p),
            Expression.MultiplyAssign(v, Expression.Constant(7)),
            Expression.Add(Expression.PostIncrementAssign(v), Expression.PreDecrementAssign(v)));
        var f = Expression.Lambda<Func<int, int>>(body, true, p).Compile();
        return unchecked(f(x) + f(2));
    }

    public static int Conditional(int x)
    {
        var p = Expression.Parameter(typeof(int));
        var one = Expression.Constant(1);
        var zero = Expression.Default(typeof(int));
        var fault = Expression.Divide(one, zero);
        var test = Expression.OrElse(Expression.GreaterThanOrEqual(p, zero),
            Expression.AndAlso(Expression.GreaterThan(p, one), Expression.Equal(fault, p)));
        var body = Expression.Condition(test, Expression.Increment(p), Expression.Negate(p));
        return Expression.Lambda<Func<int, int>>(body, p).Compile(true)(x);
    }

    public static int Overflow(int x)
    {
        var p = Expression.Parameter(typeof(int));
        var f = Expression.Lambda<Func<int, int>>(
            Expression.AddChecked(p, Expression.Constant(int.MaxValue)), p).Compile();
        try { return f(x); }
        catch (OverflowException) { return 107; }
    }

    public static int Divide(int x)
    {
        var p = Expression.Parameter(typeof(int));
        var f = Expression.Lambda<Func<int, int>>(
            Expression.Divide(Expression.Constant(37), p), p).Compile(true);
        try { return f(x); }
        catch (DivideByZeroException) { return 113; }
    }

    public static int Unbound(int x)
    {
        var a = Expression.Parameter(typeof(int), "same");
        var b = Expression.Parameter(typeof(int), "same");
        var lambda = Expression.Lambda<Func<int, int>>(Expression.Add(a, b), a);
        try { return lambda.Compile()(x); }
        catch (InvalidOperationException) { return unchecked(x + 77); }
    }

    public static int Invoke(int x)
    {
        var p = Expression.Parameter(typeof(int));
        var q = Expression.Parameter(typeof(int));
        var inner = Expression.Lambda<Func<int, int>>(Expression.Subtract(p, q), q);
        var outer = Expression.Lambda<Func<int, int>>(
            Expression.Invoke(inner, Expression.Multiply(p, Expression.Constant(3))), p);
        return outer.Compile()(x);
    }

    public static int Closure(int x)
    {
        var v = Expression.Variable(typeof(int));
        var lambda = Expression.Lambda<Func<int>>(
            Expression.Block(new[] { v }, Expression.Assign(v, Expression.Constant(x)),
                Expression.Add(v, Expression.Constant(12))), new ParameterExpression[0]);
        var f = lambda.Compile();
        return unchecked(f() + f());
    }

    public static int Overloads(int x)
    {
        var p = Expression.Parameter(typeof(int));
        var body = Expression.Subtract(Expression.Constant(x), p);
        var parameters = new[] { p };
        var a = Expression.Lambda(body, (IEnumerable<ParameterExpression>)parameters);
        var b = Expression.Lambda(body, false, parameters);
        var c = Expression.Lambda(body, true, a.Parameters);
        var d = Expression.Lambda(body, "abc", b.Parameters);
        if (a.Body != body || b.TailCall || !c.TailCall || d.Name != "abc") return -1;
        var e = Expression.Lambda<Func<int, int>>(body, a.Parameters);
        var f = Expression.Lambda<Func<int, int>>(body, true, b.Parameters);
        var g = Expression.Lambda<Func<int, int>>(body, "test", c.Parameters);
        if (e.TailCall || !f.TailCall || g.Name != "test" || g.Parameters[0] != p) return -2;
        return unchecked(e.Compile()(2) + f.Compile()(3) + g.Compile()(4));
    }

    public static int Update(int x)
    {
        var p = Expression.Parameter(typeof(int), "x");
        var tree = Expression.Lambda<Func<int, int>>(p, "f", true, new[] { p });
        if (tree.Update(p, new[] { p }) != tree) return -11;
        var next = tree.Update(Expression.Decrement(p), tree.Parameters);
        if (next == tree || next.Name != tree.Name || !next.TailCall) return -12;
        return unchecked(next.Compile()(x) + tree.Compile()(x));
    }

    public static int Inferred(int x)
    {
        var p = Expression.Parameter(typeof(int));
        var lambda = Expression.Lambda(Expression.Negate(p), p);
        var first = (Func<int, int>)lambda.Compile();
        var second = (Func<int, int>)lambda.Compile(true);
        return unchecked(first(x) + second(9));
    }

    public static int DebugCompile(int x)
    {
        var p = Expression.Parameter(typeof(int));
        var tree = Expression.Lambda<Func<int, int>>(Expression.Increment(p), p);
        LambdaExpression other = tree;
        var first = tree.Compile((System.Runtime.CompilerServices.DebugInfoGenerator)null);
        var second = (Func<int, int>)other.Compile((System.Runtime.CompilerServices.DebugInfoGenerator)null);
        return second(first(x));
    }

    public static int Document(int x)
    {
        var language = new Guid(x, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10);
        var vendor = new Guid("738afcee-a08b-4e51-88fc-348ec2aa4936");
        var kind = new Guid("d330da87-571a-42b2-a3d1-fac18bb89127");
        var plain = Expression.SymbolDocument("f.cs");
        var a = Expression.SymbolDocument("a", language);
        var b = Expression.SymbolDocument("b", language, vendor);
        var c = Expression.SymbolDocument("c", language, vendor, kind);
        if (plain.FileName != "f.cs" || plain.Language != Guid.Empty || a.LanguageVendor != Guid.Empty) return -1;
        if (a.Language != language || b.Language != language || b.LanguageVendor != vendor) return -2;
        if (b.DocumentType != new Guid("5a869d0b-6611-11d3-bd2a-0000f80849bd")) return -3;
        if (c.DocumentType != kind || c.LanguageVendor != vendor || c.Language != language) return -4;
        return unchecked(x + 41);
    }

    public static int SequencePoints(int x)
    {
        var doc = Expression.SymbolDocument("a.cs");
        var line = (x & 7) + 1;
        var start = Expression.DebugInfo(doc, line, 2, line + 1, 3);
        var end = Expression.ClearDebugInfo(doc);
        if (start.IsClear || start.Document != doc || start.StartLine != line || start.StartColumn != 2) return -1;
        if (start.EndLine != line + 1 || start.EndColumn != 3 || !end.IsClear || end.Document != doc) return -2;
        if (end.StartColumn != 0 || end.EndLine != 0xfeefee || (object)start.Type != (object)typeof(void)) return -3;
        var p = Expression.Parameter(typeof(int));
        var body = Expression.Block(start, end, Expression.Add(p, Expression.Constant((int)start.NodeType)));
        return Expression.Lambda<Func<int, int>>(body, p).Compile()(x);
    }

    public static int DebugFailures(int x)
    {
        var doc = Expression.SymbolDocument("s");
        try { _ = Expression.DebugInfo(doc, 1, 0, 1, 3); return -1; }
        catch (ArgumentOutOfRangeException) { }
        try { _ = Expression.DebugInfo(doc, 1, 5, 1, 3); return -2; }
        catch (ArgumentException) { }
        try { _ = Expression.SymbolDocument(null); return -3; }
        catch (ArgumentNullException) { }
        return Expression.DebugInfo(doc, 0xfeefee, 0, 0xfeefee, 0).IsClear ? x : -4;
    }

    public static int Jumps(int x)
    {
        var end = Expression.Label();
        var typed = Expression.Label(typeof(int), "result");
        var v = Expression.Constant(x);
        var a = Expression.Break(end, typeof(int));
        var b = Expression.Break(typed, v, typeof(bool));
        var c = Expression.Continue(end, typeof(int));
        var d = Expression.Goto(typed, v);
        var e = Expression.Goto(end, typeof(int));
        var f = Expression.Goto(typed, v, typeof(bool));
        var g = Expression.Return(end, typeof(int));
        var h = Expression.Return(typed, v, typeof(bool));
        if (a.Target != end || b.Value != v || c.Kind != GotoExpressionKind.Continue || d.Value != v) return -1;
        if ((object)e.Type != (object)typeof(int) || f.Target != typed || g.Kind != GotoExpressionKind.Return) return -2;
        if ((object)h.Type != (object)typeof(bool) || h.Value != v) return -3;
        return unchecked(x + (int)a.Kind + (int)c.Kind + (int)g.Kind);
    }

    public static int Throws(int x)
    {
        var v = Expression.Constant("text");
        var a = Expression.Throw(v);
        var b = Expression.Throw(v, typeof(int));
        var c = Expression.Rethrow();
        var d = Expression.Rethrow(typeof(int));
        if (a.Operand != v || b.Operand != v || c.Operand != null || d.Operand != null) return -1;
        if (b.Update(v) != b || c.Update(v).Operand != v || (object)d.Type != (object)typeof(int)) return -2;
        if (Expression.MakeUnary(ExpressionType.Throw, null, typeof(int)).Operand != null) return -3;
        try { _ = Expression.Throw(Expression.Constant(x)); return -4; }
        catch (ArgumentException) { return unchecked(x + (int)a.NodeType); }
    }

    public static int Loop(int x)
    {
        var n = Expression.Parameter(typeof(int));
        var v = Expression.Variable(typeof(int), "sum");
        var end = Expression.Label(typeof(int), "exit");
        var next = Expression.Label("next");
        var loop = Expression.Loop(
            Expression.Block(
                Expression.IfThen(Expression.LessThanOrEqual(n, Expression.Constant(0)), Expression.Break(end, v)),
                Expression.PostDecrementAssign(n),
                Expression.IfThen(Expression.Equal(n, Expression.Constant(3)), Expression.Continue(next)),
                Expression.AddAssign(v, n)), end, next);
        var tree = Expression.Lambda<Func<int, int>>(Expression.Block(new[] { v }, loop), n);
        return tree.Compile()(x & 15);
    }

    public static int Labels(int x)
    {
        var p = Expression.Parameter(typeof(int));
        var end = Expression.Label(typeof(int), "done");
        var block = Expression.Block(
            Expression.IfThen(Expression.GreaterThan(p, Expression.Constant(0)), Expression.Return(end, p)),
            Expression.IfThen(Expression.Equal(p, Expression.Constant(0)), Expression.Goto(end, Expression.Constant(9))),
            Expression.Label(end, Expression.OnesComplement(p)));
        return Expression.Lambda<Func<int, int>>(block, p).Compile(true)(x);
    }

    public static int MissingLabel(int x)
    {
        var p = Expression.Parameter(typeof(int));
        var go = Expression.Goto(Expression.Label("outside"), typeof(int));
        var f = Expression.Lambda<Func<int, int>>(go, p);
        try { return f.Compile()(x); }
        catch (InvalidOperationException) { return unchecked(x + 91); }
    }

    public static int SideEffects(int x)
    {
        var p = Expression.Parameter(typeof(int));
        var left = Expression.TypeIs(Expression.PostIncrementAssign(p), typeof(object));
        var right = Expression.Not(Expression.TypeEqual(Expression.PostIncrementAssign(p), typeof(bool)));
        var expr = Expression.Condition(Expression.AndAlso(left, right), p, Expression.Constant(0));
        var f = Expression.Lambda<Func<int, int>>(expr, p).Compile();
        return f(x);
    }

    public static int Combination(int x)
    {
        var p = Expression.Parameter(typeof(int));
        var tree = Expression.Lambda<Func<int, int>>(Expression.Add(p, Expression.Constant(10)), p);
        var compiled = tree.Compile();
        var extra = Expression.Lambda<Func<int, int>>(Expression.Decrement(p), p).Compile();
        var both = compiled + extra;
        if (both == compiled || both - extra != compiled) return -1;
        return unchecked(both(x) + compiled(x));
    }

    public static int Booleans(int x)
    {
        var p = Expression.Parameter(typeof(int));
        var toggle = Expression.Variable(typeof(bool));
        var body = Expression.Block(new[] { toggle },
            Expression.Assign(toggle, Expression.Constant(true)),
            Expression.ExclusiveOrAssign(toggle, Expression.LessThan(p, Expression.Constant(0))),
            Expression.Condition(Expression.Not(toggle), Expression.Constant(12), Expression.Constant(7)));
        return Expression.Lambda<Func<int, int>>(body, p).Compile()(x);
    }

    public static int Switch(int x)
    {
        var p = Expression.Parameter(typeof(int));
        var first = Expression.SwitchCase(Expression.Constant(10), Expression.Constant(0), Expression.Constant(-1));
        var second = Expression.SwitchCase(Expression.Constant(15), Expression.Constant(1));
        var other = Expression.Constant(21);
        var cases = new[] { first, second };
        var select = Expression.Switch(p, other, cases);
        cases[0] = second;
        if (select.Cases.Count != 2 || select.Cases[0] != first || select.Comparison is not null) return -1;
        if (select.SwitchValue != p || select.DefaultBody != other || (object)select.Type != (object)typeof(int)) return -2;
        if (select.Update(p, select.Cases, other) != select) return -3;
        if (first.Update(first.TestValues, first.Body) != first || first.TestValues.Count != 2) return -4;
        var updated = first.Update(first.TestValues, Expression.Constant(30));
        var next = select.Update(p, new[] { updated, second }, other);
        if (next == select || next.Cases[0] != updated) return -5;
        var a = Expression.Lambda<Func<int, int>>(select, p).Compile();
        var b = Expression.Lambda<Func<int, int>>(next, p).Compile(true);
        return a(x) + b(x) + (int)select.NodeType;
    }

    public static int SwitchOverloads(int x)
    {
        var p = Expression.Parameter(typeof(int));
        var v = Expression.Constant(4);
        var other = Expression.Constant(7);
        var first = Expression.SwitchCase(v, Expression.Constant(0));
        var second = Expression.SwitchCase(other, first.TestValues);
        var a = Expression.Switch(p, other, (System.Reflection.MethodInfo)null, first);
        var b = Expression.Switch(p, other, null, a.Cases);
        var c = Expression.Switch(typeof(int), p, other, null, first);
        var d = Expression.Switch(typeof(int), p, v, null, c.Cases);
        var empty = Expression.Switch(p, Expression.SwitchCase(Expression.Empty(), v));
        if (empty.DefaultBody != null || empty.Cases.Count != 1 || second.Body != other) return -1;
        var body = Expression.Block(empty, Expression.Add(b, d));
        return Expression.Lambda<Func<int, int>>(body, p).Compile()(x);
    }

    public static int SwitchOrder(int x)
    {
        var p = Expression.Parameter(typeof(int));
        var first = Expression.SwitchCase(p, Expression.Constant(0), Expression.PostIncrementAssign(p));
        var fault = Expression.Divide(Expression.Constant(1), Expression.Default(typeof(int)));
        var select = Expression.Switch(p, fault, first, Expression.SwitchCase(fault, fault));
        return Expression.Lambda<Func<int, int>>(select, p).Compile()(x);
    }

    public static int SwitchFailures(int x)
    {
        var v = Expression.Constant(x);
        var b = Expression.Constant(true);
        try { _ = Expression.SwitchCase(v, new Expression[0]); return -1; }
        catch (ArgumentException) { }
        try { _ = Expression.Switch(v, Expression.SwitchCase(v, v)); return -2; }
        catch (ArgumentException) { }
        try { _ = Expression.Switch(v, v, Expression.SwitchCase(v, b)); return -3; }
        catch (InvalidOperationException) { }
        try { _ = Expression.Switch(v, v, Expression.SwitchCase(v, v, b)); return -4; }
        catch (ArgumentException) { return unchecked(x + 13); }
    }
}
