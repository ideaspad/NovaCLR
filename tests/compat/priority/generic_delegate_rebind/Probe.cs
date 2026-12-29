extern alias West;

using System;
using Projects;
using Other = West::Projects;
using Map = System.Func<int, int>;
using Text = System.Func<string, string>;

public sealed class Local : Handler<int>
{
    public override U Echo<U>(U value) => value;
}

public static class Probe
{
    public static int Direct(int x) => new Map(new Router(x).Apply<int>)(x);

    public static int Rebind(int x)
    {
        var source = new Router(x);
        var target = new Router(x ^ 3);
        var first = new Map(source.Apply<int>);
        var next = first.Method.CreateDelegate<Map>(target);
        GC.Collect();
        return first.Method == next.Method && ReferenceEquals(target, next.Target)
            ? unchecked(first(17) * 31 + next(x)) : -1;
    }

    public static int NonGeneric(int x)
    {
        var first = new Map(new Router(x).Echo<int>);
        var next = (Map)first.Method.CreateDelegate(typeof(Map), new Router(7));
        return first.Method == next.Method ? next(x ^ 31) : -1;
    }

    public static int Closed(int x)
    {
        var t = new Router(x);
        var a = new Map(t.Echo<int>).Method;
        var b = new Text(t.Echo<string>).Method;
        var c = typeof(Router).GetMethod(nameof(Router.Echo))!;
        return (a != b ? 1 : 0) | (a != c ? 2 : 0) | (a.HasSameMetadataDefinitionAs(b) ? 4 : 0)
            | (b.HasSameMetadataDefinitionAs(c) ? 8 : 0) | (a.MetadataToken == c.MetadataToken ? 16 : 0);
    }

    public static int Flags(int x)
    {
        var a = new Map(new Router(x).Echo<int>).Method;
        var b = typeof(Router).GetMethod(nameof(Router.Echo))!;
        return (a.IsGenericMethod ? 1 : 0) | (!a.IsGenericMethodDefinition ? 2 : 0)
            | (!a.ContainsGenericParameters ? 4 : 0) | (b.IsGenericMethodDefinition ? 8 : 0)
            | (b.ContainsGenericParameters ? 16 : 0);
    }

    public static int SameSignature(int x)
    {
        var t = new Router(x);
        var a = new Map(t.Apply<int>).Method;
        var b = new Map(t.Apply<string>).Method;
        var target = new Router(x ^ 17);
        var first = a.CreateDelegate<Map>(target);
        var second = b.CreateDelegate<Map>(target);
        return a != b && first.Method == a && second.Method == b && first != second
            && a.MetadataToken == b.MetadataToken ? unchecked(first(x) * 17 + second(x)) : -1;
    }

    public static int Wrong(int x)
    {
        var t = new Router(x);
        var method = new Map(t.Echo<int>).Method;
        var text = new Text(t.Echo<string>).Method;
        try { method.CreateDelegate<Text>(t); }
        catch (ArgumentException)
        {
            return text.CreateDelegate<Text>(t)("held").Length + method.CreateDelegate<Map>(t)(x);
        }
        return -1;
    }

    public static int Foreign(int x)
    {
        var east = new Router(x);
        var west = new Other.Router(x);
        var a = new Map(east.Apply<int>).Method;
        var b = new Map(west.Apply<int>).Method;
        try { a.CreateDelegate<Map>(west); }
        catch (ArgumentException)
        {
            return a != b && a.MetadataToken == b.MetadataToken && a.Module != b.Module
                && !a.HasSameMetadataDefinitionAs(b)
                ? unchecked(a.CreateDelegate<Map>(east)(x) * 3 + b.CreateDelegate<Map>(west)(x)) : -1;
        }
        return -1;
    }

    public static int Virtual(int x)
    {
        var first = new Map(new Router(x).Apply<int>);
        Router t = new Derived(7);
        var next = first.Method.CreateDelegate<Map>(t);
        var actual = new Map(t.Apply<int>);
        return next == actual && next.Method == actual.Method && first.Method != next.Method
            && next.Method.MetadataToken == typeof(Derived).GetMethod(nameof(Derived.Apply))!.MetadataToken
            ? next(x) : -1;
    }

    public static int Incompatible(int x)
    {
        Router t = new Derived(7);
        var a = new Map(t.Apply<int>).Method;
        try { a.CreateDelegate<Map>(new Router(x)); }
        catch (ArgumentException) { return a.CreateDelegate<Map>(t)(x); }
        return -1;
    }

    public static int Open(int x)
    {
        var t = new Router(x);
        var first = new Map(t.Echo<int>);
        var open = typeof(Router).GetMethod(nameof(Router.Echo))!;
        try { open.CreateDelegate<Map>(t); }
        catch (ArgumentException) { return first.Method.CreateDelegate<Map>(t)(x ^ 19); }
        return -1;
    }

    public static int OpenStatic(int x)
    {
        var value = Router.Show(x);
        var open = typeof(Router).GetMethod(nameof(Router.Show))!;
        try { return open.CreateDelegate<Map>()(value); }
        catch (ArgumentException) { return unchecked(value + 57); }
    }

    public static int Owner(int x)
    {
        var t = new Handler<int>();
        var a = new Map(t.Echo<int>).Method;
        var b = new Map(new Handler<string>().Echo<int>).Method;
        var c = typeof(Handler<int>).GetMethod(nameof(Handler<int>.Echo))!;
        return a != b && a != c && a.HasSameMetadataDefinitionAs(b)
            && a.DeclaringType == typeof(Handler<int>) && b.ReflectedType == typeof(Handler<string>)
            && a.MetadataToken == c.MetadataToken ? a.CreateDelegate<Map>(t)(x ^ 53) : -1;
    }

    public static int WrongOwner(int x)
    {
        var t = new Handler<string>();
        var a = new Map(t.Echo<int>).Method;
        try { a.CreateDelegate<Map>(new Handler<int>()); }
        catch (ArgumentException) { return a.CreateDelegate<Map>(t)(x ^ 47); }
        return -1;
    }

    public static int Ordered(int x)
    {
        var t = new Handler<int>();
        var a = new Map(t.Concurrent<int, string>).Method;
        var b = new Map(t.Concurrent<string, int>).Method;
        var next = a.CreateDelegate<Map>(t);
        return a != b && a.HasSameMetadataDefinitionAs(b)
            && a.MetadataToken == b.MetadataToken && next.Method == a ? next(x ^ 61) : -1;
    }

    public static int Owners(int x)
    {
        var t = new Pair<string, int>();
        var a = new Map(t.Pick<int>).Method;
        var b = new Map(new Pair<int, string>().Pick<int>).Method;
        return a != b && a.HasSameMetadataDefinitionAs(b) && a.DeclaringType == typeof(Pair<string, int>)
            ? a.CreateDelegate<Map>(t)(x) : -1;
    }

    public static int Arguments(int x)
    {
        var t = new Handler<int>();
        var a = new Map(t.Concurrent<int, string>).Method;
        var args = a.GetGenericArguments();
        return args.Length == 2 && args[0] == typeof(int) && args[1] == typeof(string) ? x ^ 7 : -1;
    }

    public static int NewReceiver(int x)
    {
        var first = new Map(new Handler<int>().Echo<int>);
        Handler<int> local = new Local();
        var next = first.Method.CreateDelegate<Map>(local);
        var direct = new Map(local.Echo<int>);
        return next == direct ? next(x ^ 103) : -1;
    }

    public static int Plain(int x)
    {
        var t = new Router(x);
        var first = new Map(t.Plain<int>);
        var next = first.Method.CreateDelegate<Map>(new Router(3));
        return next.Method == first.Method ? next(x ^ 109) : -1;
    }

    public static int Static(int x)
    {
        var first = new Map(Router.Show<int>);
        var next = first.Method.CreateDelegate<Map>();
        return next.Method == first.Method && next.Target == null ? next(x ^ 117) : -1;
    }

    public static int StaticOpen(int x)
    {
        var first = new Map(Router.Show<int>);
        var open = typeof(Router).GetMethod(nameof(Router.Show))!;
        try { open.CreateDelegate<Map>(); }
        catch (ArgumentException) { return first(Router.Show(x ^ 73)); }
        return -1;
    }

    public static int OpenOwner(int x)
    {
        var t = new Handler<int>();
        var first = new Map(t.Echo<int>);
        var open = typeof(Handler<int>).GetMethod(nameof(Handler<int>.Echo))!;
        try { open.CreateDelegate<Map>(t); }
        catch (ArgumentException) { return first(x ^ 123); }
        return -1;
    }

    public static int WrongReturn(int x)
    {
        var t = new Router(x);
        var method = new Map(t.Echo<int>).Method;
        try { method.CreateDelegate<Predicate<int>>(t)(x); }
        catch (ArgumentException) { return method.CreateDelegate<Map>(t)(x ^ 59); }
        return -1;
    }

    public static int WrongArgument(int x)
    {
        var t = new Router(x);
        var method = new Map(t.Echo<int>).Method;
        try { method.CreateDelegate<Func<string, int>>(t)("bad"); }
        catch (ArgumentException) { return method.CreateDelegate<Map>(t)(x ^ 79); }
        return -1;
    }

    public static int WrongArity(int x)
    {
        var t = new Router(x);
        var method = new Map(t.Echo<int>).Method;
        try { method.CreateDelegate<Func<int>>(t)(); }
        catch (ArgumentException) { return method.CreateDelegate<Map>(t)(x ^ 83); }
        return -1;
    }

    public static int Token(int x) => new Map(new Router(x).Apply<int>).Method.MetadataToken;

    private static Map saved = null!;

    public static int Store(int x)
    {
        saved = new Map(new Router(x).Apply<string>);
        return saved(x);
    }

    public static int Reopen(int x)
    {
        GC.Collect();
        var method = saved.Method;
        var next = method.CreateDelegate<Map>(new Router(7));
        return method == next.Method && method.GetGenericArguments()[0] == typeof(string)
            ? unchecked(saved(x) * 5 + next(x)) : -1;
    }

    public static int StaticTypes(int x)
    {
        var first = new Map(Router.Show<int>);
        var other = new Text(Router.Show<string>);
        var a = first.Method;
        var b = other.Method;
        try { b.CreateDelegate<Map>(); }
        catch (ArgumentException)
        {
            return a != b && a.HasSameMetadataDefinitionAs(b) && b.GetGenericArguments()[0] == typeof(string)
                && a.GetGenericArguments()[0] == typeof(int) && a.Module == b.Module
                ? a.CreateDelegate<Map>()(x) + b.CreateDelegate<Text>()("actual").Length : -1;
        }
        return -1;
    }

    public static int Unbound(int x)
    {
        var method = typeof(Router).GetMethod(nameof(Router.Show))!;
        try { return method.CreateDelegate<Map>()(x); }
        catch (ArgumentException) { return x ^ 37; }
    }

    public static int StaticStore(int x)
    {
        saved = new Map(Router.Show<int>);
        return saved(x);
    }

    public static int StaticRecall(int x)
    {
        GC.Collect();
        var next = saved.Method.CreateDelegate<Map>();
        return saved == next ? next(x ^ 31) : -1;
    }

    public static int Recover(int x) => new Router(x).Echo<int>(x ^ 67);

    public static void Main()
    {
        foreach (var type in new[] { typeof(Router), typeof(Other.Router), typeof(Derived),
                                     typeof(Handler<int>), typeof(Pair<int, string>) })
        {
            foreach (var method in type.GetMethods())
            {
                if (method.DeclaringType != type || !method.IsGenericMethod) continue;
                Console.WriteLine("#\t" + type.Assembly.GetName().Name + "\tProjects." + type.Name +
                                  "::" + method.Name + "\t" + method.MetadataToken);
            }
        }
        foreach (var method in typeof(Probe).GetMethods())
        {
            if (!method.IsStatic || method.ReturnType != typeof(int)) continue;
            var fn = method.CreateDelegate<Map>();
            Console.Write("Probe\t" + method.Name);
            foreach (var x in new[] { 0, 1, -1, int.MinValue, int.MaxValue })
                Console.Write("\t" + fn(x));
            Console.WriteLine();
        }
    }
}
