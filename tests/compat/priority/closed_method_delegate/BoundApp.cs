extern alias East;
extern alias West;
using System;
using R = East::Values.Replies<int>;
using S = East::Values.Replies<string>;
using W = West::Values.Replies<int>;
using B = East::Values.Parent<int>;
using Map = System.Func<int, int>;

public sealed class Child : B {}

public static class BoundApp
{
    public static int Bound(int x)
    {
        var target = new R(x ^ 13);
        var method = typeof(R).GetMethod(nameof(R.Read))!;
        var fn = method.CreateDelegate<Map>(target);
        GC.Collect();
        return ReferenceEquals(fn.Target, target) && fn.Method == method ? fn(x) : -23;
    }

    public static int NonGeneric(int x)
    {
        var method = typeof(R).GetMethod(nameof(R.Echo))!;
        return ((Map)method.CreateDelegate(typeof(Map), new R(23)))(x);
    }

    public static int WrongReceiver(int x)
    {
        var target = new S("other");
        var method = typeof(R).GetMethod(nameof(R.Read))!;
        try { method.CreateDelegate<Map>(target); }
        catch (ArgumentException) { return method.CreateDelegate<Map>(new R(x ^ 73))(0); }
        return -1;
    }

    public static int Distinct(int x)
    {
        var first = typeof(R).GetMethod(nameof(R.Read))!;
        var other = typeof(S).GetMethod(nameof(S.Read))!;
        var a = first.CreateDelegate<Map>(new R(x ^ 7));
        var b = other.CreateDelegate<Func<string, string>>(new S("stored"));
        GC.Collect();
        return first != other && a.Method == first && b.Method == other &&
            first.MetadataToken == other.MetadataToken && b("new").Length == 6 ? a(x) : -1;
    }

    public static int Foreign(int x)
    {
        var left = typeof(R).GetMethod(nameof(R.Read))!;
        var right = typeof(W).GetMethod(nameof(W.Read))!;
        var west = new W(x ^ 29);
        var other = right.CreateDelegate<Map>(west);
        try { left.CreateDelegate<Map>(west); }
        catch (ArgumentException)
        {
            var map = left.CreateDelegate<Map>(new R(x ^ 91));
            return left != right && left.MetadataToken == right.MetadataToken ?
                unchecked(map(x) * 31 + other(x)) : -1;
        }
        return -1;
    }

    public static int ChildTarget(int x)
    {
        var method = typeof(B).GetMethod(nameof(B.Echo))!;
        var target = new Child();
        var fn = method.CreateDelegate<Map>(target);
        return ReferenceEquals(fn.Target, target) ? fn(x) : -1;
    }

    public static int Inherited(int x)
    {
        var method = typeof(Child).GetMethod(nameof(B.Echo))!;
        return method.CreateDelegate<Map>(new Child())(x);
    }

    public static int Declaring(int x)
    {
        var method = typeof(R).GetMethod(nameof(R.Echo))!;
        return method.DeclaringType == typeof(R) && method.ReflectedType == typeof(R) ?
            method.CreateDelegate<Map>(new R(8))(x) : -1;
    }

    public static int ChildDirect(int x) => new Child().Echo(x);
    public static int Direct(int x) => new R(x ^ 13).Read(x);

    public static int EmptyParameters(int x)
    {
        var method = typeof(R).GetMethod(nameof(R.Peek))!;
        return method.CreateDelegate<Func<int>>(new R(x ^ 5))();
    }

    public static int Rebind(int x)
    {
        var method = typeof(R).GetMethod(nameof(R.Read))!;
        var first = method.CreateDelegate<Map>(new R(x ^ 61));
        var next = first.Method.CreateDelegate<Map>(new R(x ^ 3));
        GC.Collect();
        return next.Method == method && next.Method.DeclaringType == typeof(R) ?
            unchecked(first(0) * 17 + next(0)) : -1;
    }

    public static int WrongShape(int x)
    {
        var method = typeof(R).GetMethod(nameof(R.Read))!;
        var target = new R(x ^ 23);
        try { method.CreateDelegate<Func<string, string>>(target); }
        catch (ArgumentException) { return method.CreateDelegate<Map>(target)(x); }
        return -1;
    }

    public static int Definitions(int x)
    {
        var first = typeof(R).GetMethod(nameof(R.Read))!;
        var next = typeof(S).GetMethod(nameof(S.Read))!;
        var other = typeof(W).GetMethod(nameof(W.Read))!;
        var a = first.CreateDelegate<Map>(new R(x ^ 19));
        var b = next.CreateDelegate<Func<string, string>>(new S("abc"));
        var c = other.CreateDelegate<Map>(new W(x ^ 33));
        return first.HasSameMetadataDefinitionAs(next) && !first.HasSameMetadataDefinitionAs(other)
            && a.Method != b.Method && c.Method == other ? a(0) : -1;
    }

    public static int Views(int x)
    {
        var inherited = typeof(Child).GetMethod(nameof(B.Echo))!;
        var direct = typeof(B).GetMethod(nameof(B.Echo))!;
        var child = inherited.CreateDelegate<Map>(new Child());
        var parent = direct.CreateDelegate<Map>(new Child());
        return inherited.DeclaringType == typeof(B) && inherited.ReflectedType == typeof(Child)
            && inherited != direct && inherited.HasSameMetadataDefinitionAs(direct)
            && child.Method == direct && child.Method == parent.Method ? child(x) : x ^ 41;
    }

    private static Map saved = null!;

    public static int Store(int x)
    {
        saved = typeof(R).GetMethod(nameof(R.Read))!.CreateDelegate<Map>(new R(x ^ 88));
        return saved(x);
    }

    public static int Recall(int x)
    {
        GC.Collect();
        return saved!(x) ^ x;
    }

    public static int Reopen(int x)
    {
        var a = saved.Method.CreateDelegate<Map>(new R(x ^ 53));
        GC.Collect();
        return saved.Method == a.Method ? a(0) : -1;
    }

    public static int NullNoRead(int x)
    {
        var method = typeof(R).GetMethod(nameof(R.Echo))!;
        var fn = method.CreateDelegate<Map>(null);
        return fn.Target == null ? fn(x) : -1;
    }

    public static int NullRead(int x)
    {
        var method = typeof(R).GetMethod(nameof(R.Read))!;
        var fn = method.CreateDelegate<Map>(null);
        try { return fn(x); }
        catch (NullReferenceException) { return method.CreateDelegate<Map>(new R(x ^ 47))(x); }
    }

    public static int OwnerMismatch(int x)
    {
        var method = typeof(B).GetMethod(nameof(B.Echo))!;
        try { method.CreateDelegate<Map>(new R(x)); }
        catch (ArgumentException) { return method.CreateDelegate<Map>(new Child())(x); }
        return -1;
    }

    public static void Main()
    {
        foreach (var method in typeof(BoundApp).GetMethods())
        {
            if (!method.IsStatic || method.ReturnType != typeof(int)) continue;
            var fn = method.CreateDelegate<Map>();
            Console.Write("BoundApp\t" + method.Name);
            foreach (var x in new[] {0, 1, -1, int.MinValue, int.MaxValue})
                Console.Write("\t" + fn(x));
            Console.WriteLine();
        }
    }
}
