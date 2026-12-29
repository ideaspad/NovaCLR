extern alias West;

using System;
using Projects;
using Other = West::Projects;

public delegate int Seed(int value);

public static class Probe
{
    public static int Direct(int x)
    {
        var target = new Mailbox<int>(x ^ 23);
        var fn = new Route<int, int>(target.Read<int>);
        GC.Collect();
        return ReferenceEquals(fn.Target, target) ? fn(x) : -1;
    }

    public static int Bound(int x)
    {
        var target = new Mailbox<int>(x ^ 67);
        var original = new Route<int, int>(target.Read<string>);
        var method = original.Method;
        var next = method.CreateDelegate<Route<int, int>>(target);
        GC.Collect();
        return next == original && next.Method == method && ReferenceEquals(next.Target, target) ? next(x) : -1;
    }

    public static int Dynamic(int x)
    {
        var target = new Mailbox<int>(x ^ 89);
        var method = new Seed(target.ThroughGC<int>).Method;
        var fn = method.CreateDelegate<Hidden<int, int>>(target);
        GC.Collect();
        return (int)fn.DynamicInvoke(x)!;
    }

    public static int Distinct(int x)
    {
        var target = new Mailbox<int>(x ^ 19);
        var a = new Route<int, int>(target.Read<int>).Method;
        var b = new Route<int, int>(target.Read<string>).Method;
        var left = a.CreateDelegate<Route<int, int>>(target);
        var right = b.CreateDelegate<Route<int, int>>(target);
        return a != b && left != right && a.MetadataToken == b.MetadataToken &&
            a.HasSameMetadataDefinitionAs(b) && left.Method == a && right.Method == b ? right(x) : -1;
    }

    public static int WrongOwner(int x)
    {
        var target = new Mailbox<int>(x);
        var other = new Mailbox<string>("other");
        var a = new Route<int, int>(target.Echo<int>).Method;
        var b = new Route<int, int>(other.Echo<int>).Method;
        try { a.CreateDelegate<Route<int, int>>(other); }
        catch (ArgumentException)
        {
            var valid = b.CreateDelegate<Route<int, int>>(other);
            return a != b && a.MetadataToken == b.MetadataToken && valid.Method == b ? valid(x ^ 17) : -1;
        }
        return -1;
    }

    public static int WrongImage(int x)
    {
        var east = new Mailbox<int>(x ^ 101);
        var west = new Other.Mailbox<int>(x ^ 117);
        var a = new Route<int, int>(east.Read<int>).Method;
        var b = new Other.Route<int, int>(west.Read<int>).Method;
        try { a.CreateDelegate<Other.Route<int, int>>(west); }
        catch (ArgumentException)
        {
            var left = a.CreateDelegate<Other.Route<int, int>>(east);
            var right = b.CreateDelegate<Route<int, int>>(west);
            GC.Collect();
            return a.Module != b.Module && a.MetadataToken == b.MetadataToken && a != b &&
                !a.HasSameMetadataDefinitionAs(b) && left.Method == a && right.Method == b
                ? unchecked(left(x) * 3 + right(x)) : -1;
        }
        return -1;
    }

    public static int WrongSignature(int x)
    {
        var target = new Mailbox<int>(x ^ 127);
        var method = new Seed(target.Read<string>).Method;
        try { method.CreateDelegate<Route<string, int>>(target); }
        catch (ArgumentException) { return method.CreateDelegate<Route<int, int>>(target)(x); }
        return -1;
    }

    public static int Mixed(int x)
    {
        var target = new Mailbox<int>(x ^ 31);
        var first = new Route<string, int>(target.Return<string>);
        return first.Method.CreateDelegate<Route<string, int>>(target)("input");
    }

    public static int Multi(int x)
    {
        var target = new Mailbox<int>(x ^ 59);
        var a = new Route<int, int>(target.First<int, string>).Method;
        var b = new Route<int, int>(target.First<string, int>).Method;
        var left = a.CreateDelegate<Route<int, int>>(target);
        var right = b.CreateDelegate<Route<int, int>>(target);
        return a != b && a.HasSameMetadataDefinitionAs(b) && left != right &&
            left.Method == a && right.Method == b ? left(x) : -1;
    }

    public static int Join(int x)
    {
        var target = new Mailbox<int>(x ^ 71);
        var fn = new Join<string, int, int>(target.Both<string, int>);
        return fn.Method.CreateDelegate<Join<string, int, int>>(target)("text", x);
    }

    public static int Nested(int x)
    {
        var target = new Mailbox<int>(x ^ 37);
        var fn = new Route<int, int>(target.Forward<string>);
        return fn.Method.CreateDelegate<Route<int, int>>(target)(x);
    }

    public static int Literal(int x)
    {
        var east = new Mailbox<string>("left");
        var west = new Other.Mailbox<string>("right");
        var a = new Route<int, int>(east.Adjust<int>);
        var b = new Route<int, int>(west.Adjust<int>);
        var left = a.Method.CreateDelegate<Route<int, int>>(east);
        var right = b.Method.CreateDelegate<Route<int, int>>(west);
        return unchecked(left(x) * 7 + right(x));
    }

    public static int Multicast(int x)
    {
        var target = new Mailbox<int>(x);
        var write = new Route<int, int>(target.Update<string>);
        var read = new Route<int, int>(target.ThroughGC<string>);
        var chain = write + read;
        GC.Collect();
        return chain(x ^ 73);
    }

    private static Route<string, string> saved = null!;

    public static int Store(int x)
    {
        var target = new Mailbox<string>(x == int.MaxValue ? "retained" : "other");
        var first = new Route<string, string>(target.ThroughGC<int>);
        saved = first.Method.CreateDelegate<Route<string, string>>(target);
        return saved.Method.MetadataToken;
    }

    public static int Recall(int x)
    {
        GC.Collect();
        var rebound = saved.Method.CreateDelegate<Route<string, string>>(saved.Target);
        return rebound == saved && saved.Method == rebound.Method ? saved("argument").Length + x : -1;
    }

    public static int Plain(int x)
    {
        var t = new Open<int>(x ^ 83);
        var a = new Route<int, int>(t.Read<int>);
        return a.Method.CreateDelegate<Route<int, int>>(t)(x);
    }

    public static int Virtual(int x)
    {
        var t = new Open<int>(x);
        var a = new Route<int, int>(t.Virtual<string>);
        return a.Method.CreateDelegate<Route<int, int>>(t)(x ^ 43);
    }

    public static int FreshTarget(int x)
    {
        var first = new Mailbox<int>(x ^ 11);
        var target = new Mailbox<int>(x ^ 53);
        var old = new Route<int, int>(first.Read<int>);
        var next = old.Method.CreateDelegate<Route<int, int>>(target);
        GC.Collect();
        return old != next && ReferenceEquals(next.Target, target) && next.Method == old.Method
            ? next(x) : -1;
    }

    public static int OpenMethod(int x)
    {
        var target = new Mailbox<int>(x ^ 137);
        var open = typeof(Mailbox<int>).GetMethod(nameof(Mailbox<int>.Read))!;
        try { open.CreateDelegate<Route<int, int>>(target); }
        catch (ArgumentException)
        {
            var actual = new Route<int, int>(target.Read<string>);
            return open != actual.Method && open.MetadataToken == actual.Method.MetadataToken
                ? actual.Method.CreateDelegate<Route<int, int>>(target)(x) : -1;
        }
        return -1;
    }

    public static int AddressAndCall(int x)
    {
        var target = new Mailbox<int>(x ^ 61);
        var fn = new Route<int, int>(target.Read<int>);
        return unchecked(fn(x) * 3 + target.Read<int>(0));
    }

    public static int ExceptionRecovery(int x)
    {
        var target = new Mailbox<int>(x ^ 97);
        var first = new Route<int, int>(target.Divide<string>);
        var fn = first.Method.CreateDelegate<Route<int, int>>(target);
        try { return fn(0); }
        catch (DivideByZeroException)
        {
            GC.Collect();
            return fn(2) + new Route<int, int>(target.Read<int>)(x);
        }
    }

    public static int DynamicRecovery(int x)
    {
        var target = new Mailbox<int>(x);
        var method = new Seed(target.Divide<int>).Method;
        var fn = method.CreateDelegate<Hidden<int, int>>(target);
        try { fn.DynamicInvoke(0); }
        catch (System.Reflection.TargetInvocationException e)
        {
            return e.InnerException is DivideByZeroException ? (int)fn.DynamicInvoke(3)! + x : -1;
        }
        return -1;
    }

    public static int Metadata(int x)
    {
        var t = new Mailbox<int>(x ^ 103);
        var a = new Route<int, int>(t.First<string, int>).Method;
        var types = a.GetGenericArguments();
        return a.DeclaringType == typeof(Mailbox<int>) && a.ReflectedType == typeof(Mailbox<int>) &&
            types.Length == 2 && types[0] == typeof(string) && types[1] == typeof(int)
            ? a.CreateDelegate<Route<int, int>>(t)(x) : -1;
    }

    private static Other.Route<int, int> pair = null!;

    public static int SavePair(int x)
    {
        var owner = new Other.Mailbox<int>(x ^ 41);
        var original = new Other.Route<int, int>(owner.First<int, string>);
        pair = original.Method.CreateDelegate<Other.Route<int, int>>(owner);
        return pair.Method.MetadataToken;
    }

    public static int RecallPair(int x)
    {
        GC.Collect();
        var method = pair.Method;
        var args = method.GetGenericArguments();
        var same = method.CreateDelegate<Other.Route<int, int>>(pair.Target);
        return pair == same && method.DeclaringType == typeof(Other.Mailbox<int>) &&
            args.Length == 2 && args[0] == typeof(int) && args[1] == typeof(string) ? same(x) + x : -1;
    }

    public static int NonVirtualOnly(int x)
    {
        var t = new PlainOwner<int>(x ^ 193);
        var a = new Route<int, int>(t.Project<int>);
        return a.Method.CreateDelegate<Route<int, int>>(t)(x);
    }

    public static int Recover(int x) => x ^ 47;
}
