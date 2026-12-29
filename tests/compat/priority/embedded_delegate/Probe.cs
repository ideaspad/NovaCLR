extern alias West;

using System;
using Projects;
using Other = West::Projects;

public delegate int Seed(int value);
public delegate string Text(string value);
public delegate bool Tester(int value);
public delegate void Sink(int value);
public delegate int Unsigned(uint value);

public static class Probe
{
    public static int WrongReturn(int x)
    {
        var t = new Router(x);
        var method = new Seed(t.Echo<int>).Method;
        try { method.CreateDelegate<Predicate<int>>(t); }
        catch (ArgumentException) { return new Seed(t.Echo<int>)(x ^ 59); }
        return -1;
    }

    public static int WrongArgument(int x)
    {
        var t = new Router(x);
        var method = new Seed(t.Echo<int>).Method;
        try { method.CreateDelegate<Func<string, int>>(t); }
        catch (ArgumentException) { return new Seed(t.Echo<int>)(x ^ 79); }
        return -1;
    }

    public static int WrongArity(int x)
    {
        var t = new Router(x);
        var method = new Seed(t.Echo<int>).Method;
        try { method.CreateDelegate<Func<int>>(t); }
        catch (ArgumentException) { return new Seed(t.Echo<int>)(x ^ 83); }
        return -1;
    }

    public static int WrongPredicate(int x)
    {
        var t = new Router(x);
        var method = new Seed(t.Apply<int>).Method;
        try { method.CreateDelegate<Func<int, bool>>(t); }
        catch (ArgumentException) { return new Seed(t.Apply<int>)(x); }
        return -1;
    }

    public static int Discard(int x)
    {
        var t = new Router(x);
        new Seed(t.Apply<int>).Method.CreateDelegate<Func<int, int>>(t);
        return x ^ 31;
    }

    public static int Invoke(int x)
    {
        var t = new Router(x);
        var method = new Seed(t.Apply<string>).Method;
        var selected = method.CreateDelegate<Func<int, int>>(t);
        GC.Collect();
        return selected.Method == method && ReferenceEquals(t, selected.Target)
            ? (int)selected.DynamicInvoke(x)! : -1;
    }

    public static int Static(int x)
    {
        var method = new Seed(Router.Show<int>).Method;
        var a = method.CreateDelegate<Converter<int, int>>();
        var b = method.CreateDelegate<Converter<int, int>>(null);
        return a == b && a.Method == method ? (int)b.DynamicInvoke(x ^ 47)! : -1;
    }

    public static int Distinct(int x)
    {
        var t = new Router(x);
        var method = new Seed(t.Apply<int>).Method;
        var a = method.CreateDelegate<Converter<int, int>>(t);
        var b = method.CreateDelegate<Func<int, int>>(t);
        return a.Method == b.Method && a.GetType() != b.GetType() && (Delegate)a != (Delegate)b
            ? (int)a.DynamicInvoke(x)! : -1;
    }

    public static int Combine(int x)
    {
        var t = new Router(x);
        var method = new Seed(t.Apply<int>).Method;
        var a = method.CreateDelegate<Converter<int, int>>(t);
        var b = method.CreateDelegate<Func<int, int>>(t);
        try { Delegate.Combine(a, b); }
        catch (ArgumentException) { return (int)b.DynamicInvoke(x)!; }
        return -1;
    }

    public static int TextResult(int x)
    {
        var t = new Router(x);
        var method = new Text(t.Echo<string>).Method;
        var a = method.CreateDelegate<Converter<string, string>>(t);
        return ((string)a.DynamicInvoke("bound")!).Length + x;
    }

    public static int Foreign(int x)
    {
        var east = new Router(x);
        var west = new Other.Router(x);
        var a = new Seed(east.Apply<int>).Method;
        var b = new Seed(west.Apply<int>).Method;
        try { a.CreateDelegate<Func<int, int>>(west); }
        catch (ArgumentException)
        {
            var left = a.CreateDelegate<Func<int, int>>(east);
            var right = b.CreateDelegate<Func<int, int>>(west);
            return a != b && a.MetadataToken == b.MetadataToken && a.Module != b.Module
                && left.Method == a && right.Method == b && !a.HasSameMetadataDefinitionAs(b)
                ? unchecked((int)left.DynamicInvoke(x)! * 3 + (int)right.DynamicInvoke(x)!) : -1;
        }
        return -1;
    }

    public static int Open(int x)
    {
        var t = new Router(x);
        var open = typeof(Router).GetMethod(nameof(Router.Apply))!;
        try { open.CreateDelegate<Converter<int, int>>(t); }
        catch (ArgumentException)
        {
            var valid = new Seed(t.Apply<int>).Method.CreateDelegate<Converter<int, int>>(t);
            return (int)valid.DynamicInvoke(x)!;
        }
        return -1;
    }

    public static int OpenStatic(int x)
    {
        var open = typeof(Router).GetMethod(nameof(Router.Show))!;
        try { open.CreateDelegate<Func<int, int>>(); }
        catch (ArgumentException)
        {
            var valid = new Seed(Router.Show<int>).Method.CreateDelegate<Func<int, int>>();
            return (int)valid.DynamicInvoke(x ^ 71)!;
        }
        return -1;
    }

    private static Converter<int, int> saved = null!;

    public static int Store(int x)
    {
        var t = new Router(x);
        saved = new Seed(t.Apply<int>).Method.CreateDelegate<Converter<int, int>>(t);
        return saved.Method.MetadataToken;
    }

    private static int RecallHelper(Converter<int, int> held, int x) => (int)held.DynamicInvoke(x)!;

    public static int Recall(int x)
    {
        GC.Collect();
        var again = saved.Method.CreateDelegate<Converter<int, int>>(saved.Target);
        return saved == again ? RecallHelper(saved, x) : -1;
    }

    private static bool Positive(int x) => x > 0;

    public static int Boolean(int x)
    {
        var method = new Tester(Positive).Method;
        var a = method.CreateDelegate<Predicate<int>>();
        var b = method.CreateDelegate<Func<int, bool>>();
        return a.GetType() != b.GetType() && (bool)a.DynamicInvoke(x)! == (bool)b.DynamicInvoke(x)!
            ? ((bool)a.DynamicInvoke(x)! ? 19 : 23) : -1;
    }

    private static int counter;
    private static void Add(int x) => counter = unchecked(counter + x);

    public static int Action(int x)
    {
        counter = 5;
        var method = new Sink(Add).Method;
        var a = method.CreateDelegate<Action<int>>();
        var b = method.CreateDelegate<Action<int>>(null);
        var chain = Delegate.Combine(a, b)!;
        GC.Collect();
        chain.DynamicInvoke(x);
        return counter;
    }

    public static int WrongAction(int x)
    {
        var t = new Router(x);
        var method = new Seed(t.Echo<int>).Method;
        try { method.CreateDelegate<Action<int>>(t); }
        catch (ArgumentException) { return new Seed(t.Echo<int>)(x ^ 101); }
        return -1;
    }

    private static int FromUnsigned(uint x) => unchecked((int)x);

    public static int WrongSignedness(int x)
    {
        var method = new Unsigned(FromUnsigned).Method;
        try { method.CreateDelegate<Func<int, int>>(); }
        catch (ArgumentException) { return x ^ 97; }
        return -1;
    }

    public static int Unknown(int x)
    {
        var t = new Router(x);
        var method = new Seed(t.Apply<int>).Method;
        var custom = method.CreateDelegate<West::System.Converter<int, int>>(t);
        return (int)custom.DynamicInvoke(x)!;
    }

    public static int Direct(int x)
    {
        var t = new Router(x);
        var first = new Route<int, int>(t.Apply<string>);
        var second = first.Method.CreateDelegate<Route<int, int>>(t);
        GC.Collect();
        return first == second && second.Method == first.Method && ReferenceEquals(t, second.Target)
            ? second(x) : -1;
    }

    public static int FromStatic(int x)
    {
        var first = new Route<int, int>(Router.Show<int>);
        var second = first.Method.CreateDelegate<Route<int, int>>();
        return first == second && second.Target == null ? second(x ^ 29) : -1;
    }

    public static int Collisions(int x)
    {
        var t = new Router(x);
        var method = new Seed(t.Apply<int>).Method;
        var left = method.CreateDelegate<Route<int, int>>(t);
        var right = method.CreateDelegate<Other.Route<int, int>>(t);
        try { Delegate.Combine(left, right); }
        catch (ArgumentException)
        {
            return left.GetType() != right.GetType() && (Delegate)left != (Delegate)right &&
                left.Method == right.Method ? unchecked(left(x) * 3 + right(x)) : -1;
        }
        return -1;
    }

    public static int Receivers(int x)
    {
        var left = new Router(x);
        var right = new Other.Router(x);
        var first = new Route<int, int>(left.Apply<int>).Method;
        var second = new Other.Route<int, int>(right.Apply<int>).Method;
        try { first.CreateDelegate<Other.Route<int, int>>(right); }
        catch (ArgumentException)
        {
            var a = first.CreateDelegate<Other.Route<int, int>>(left);
            var b = second.CreateDelegate<Route<int, int>>(right);
            return first.MetadataToken == second.MetadataToken && first.Module != second.Module &&
                a.Method == first && b.Method == second ? unchecked(a(x) + b(x) * 3) : -1;
        }
        return -1;
    }

    public static int MethodArguments(int x)
    {
        var t = new Router(x);
        var a = new Seed(t.Apply<int>).Method;
        var b = new Seed(t.Apply<string>).Method;
        var left = a.CreateDelegate<Route<int, int>>(t);
        var right = b.CreateDelegate<Route<int, int>>(t);
        return a != b && a.MetadataToken == b.MetadataToken && a.HasSameMetadataDefinitionAs(b)
            && left != right && left.Method == a && right.Method == b ? right(x) : -1;
    }

    public static int OpenImported(int x)
    {
        var t = new Router(x);
        var open = typeof(Router).GetMethod(nameof(Router.Apply))!;
        try { open.CreateDelegate<Route<int, int>>(t); }
        catch (ArgumentException)
        {
            var next = new Route<int, int>(t.Apply<string>).Method.CreateDelegate<Route<int, int>>(t);
            return next(x);
        }
        return -1;
    }

    public static int Phantom(int x)
    {
        var t = new Router(x);
        var method = new Seed(t.Apply<int>).Method;
        var a = method.CreateDelegate<Mark<int>>(t);
        var b = method.CreateDelegate<Mark<string>>(t);
        try { Delegate.Combine(a, b); }
        catch (ArgumentException)
        {
            return a.GetType() != b.GetType() && (Delegate)a != (Delegate)b ? (int)b.DynamicInvoke(x)! : -1;
        }
        return -1;
    }

    private static int Length(string text) => text.Length;
    private delegate int Measure(string text);

    public static int Reordered(int x)
    {
        var method = new Measure(Length).Method;
        var a = method.CreateDelegate<Reverse<int, string>>();
        return a("exact") + x;
    }

    public static int WrongImported(int x)
    {
        var t = new Router(x);
        var method = new Seed(t.Echo<int>).Method;
        try { method.CreateDelegate<Reverse<int, string>>(t); }
        catch (ArgumentException) { return new Route<int, int>(t.Echo<int>)(x ^ 43); }
        return -1;
    }

    public static int BooleanImported(int x)
    {
        var a = new Check<int>(Positive);
        var b = a.Method.CreateDelegate<Check<int>>();
        return (bool)b.DynamicInvoke(x)! == a(x) ? (b(x) ? 127 : 131) : -1;
    }

    public static int WrongBooleanImported(int x)
    {
        var t = new Router(x);
        var method = new Seed(t.Apply<int>).Method;
        try { method.CreateDelegate<Check<int>>(t); }
        catch (ArgumentException) { return new Seed(t.Apply<int>)(x); }
        return -1;
    }

    public static int VoidImported(int x)
    {
        counter = 3;
        var method = new Sink(Add).Method;
        var a = method.CreateDelegate<Record<int>>();
        var b = method.CreateDelegate<Record<int>>(null);
        var combined = Delegate.Combine(a, b)!;
        GC.Collect();
        combined.DynamicInvoke(x);
        return counter;
    }

    private static Other.Route<int, int> imported = null!;

    public static int SaveImported(int x)
    {
        var t = new Other.Router(x);
        imported = new Other.Route<int, int>(t.Apply<string>).Method.CreateDelegate<Other.Route<int, int>>(t);
        return imported.Method.MetadataToken;
    }

    public static int RecallImported(int x)
    {
        GC.Collect();
        var a = imported.Method.CreateDelegate<Other.Route<int, int>>(imported.Target);
        return a == imported && a.Method == imported.Method ? imported(x) : -1;
    }

    public static int ClosedBoolean(int x)
    {
        var a = new Route<int, bool>(Positive);
        var b = a.Method.CreateDelegate<Route<int, bool>>();
        return a == b && (bool)b.DynamicInvoke(x)! == a(x) ? (b(x) ? 17 : 29) : -1;
    }

    public static int Pair(int x)
    {
        var t = new Router(x);
        var original = new Duo<string, int, int>(t.Fuse<string>);
        var rebound = original.Method.CreateDelegate<Duo<string, int, int>>(t);
        return original == rebound ? rebound("argument", x) : -1;
    }

    public static int ConstrainedText(int x)
    {
        var t = new Router(x);
        var first = new Variant<string, string>(t.Echo<string>);
        var rebound = first.Method.CreateDelegate<Variant<string, string>>(t);
        return first == rebound ? rebound("tested").Length + x : -1;
    }

    private static object Same(object value) => value;

    public static int ObjectIdentity(int x)
    {
        var t = new Router(x);
        var original = new Route<object, object>(Same);
        var copy = original.Method.CreateDelegate<Route<object, object>>();
        return ReferenceEquals(t, copy(t)) ? x ^ 151 : -1;
    }

    public static int Recover(int x) => new Router(x).Echo<int>(x ^ 53);
}
