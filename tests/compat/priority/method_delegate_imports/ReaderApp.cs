extern alias East;
extern alias West;
using System;
using E = East::Shared.Reader;
using W = West::Shared.Reader;
using D = East::Shared.Derived;
using F = West::Shared.Derived;
using Map = System.Func<int, int>;

public static class ReaderApp
{
    public static int Existing(int value)
    {
        var method = new Func<int, int>(E.Read).Method;
        var other = new Func<int, int>(W.Read).Method;
        var left = method.CreateDelegate<Map>();
        var right = (Map)other.CreateDelegate(typeof(Map));
        return left.Method != right.Method ? unchecked(left(value) * 31 + right(value)) : -1;
    }
    public static int Static(int value)
    {
        var method = typeof(E).GetMethod(nameof(E.Read))!;
        var other = typeof(W).GetMethod(nameof(W.Read))!;
        var left = method.CreateDelegate<Map>();
        var right = (Map)other.CreateDelegate(typeof(Map));
        return left.Method != right.Method ? unchecked(left(value) * 31 + right(value)) : -1;
    }
    public static int Instance(int value)
    {
        var target = new E(5);
        var a = typeof(E).GetMethod(nameof(E.Fixed))!.CreateDelegate<Func<int, int>>(target);
        var b = (Map)typeof(W).GetMethod(nameof(W.Fixed))!.CreateDelegate(typeof(Map), new W(11));
        GC.Collect();
        return ReferenceEquals(a.Target, target) ? unchecked(a(value) * 31 + b(value)) : -1;
    }
    public static int Virtual(int value)
    {
        var a = typeof(E).GetMethod(nameof(E.Apply))!.CreateDelegate<Map>(new D());
        var b = typeof(W).GetMethod(nameof(W.Apply))!.CreateDelegate<Map>(new F());
        GC.Collect();
        return unchecked(a(value) * 31 + b(value));
    }
    public static int Mismatch(int value)
    {
        var method = typeof(E).GetMethod(nameof(E.Apply))!;
        try { method.CreateDelegate<Map>(new F()); }
        catch (ArgumentException) { return method.CreateDelegate<Map>(new D())(value); }
        return -1;
    }
    public static int WrongShape(int value)
    {
        var method = typeof(W).GetMethod(nameof(W.Read))!;
        try { method.CreateDelegate<Action<int>>()(value); }
        catch (ArgumentException) { return method.CreateDelegate<Map>()(value); }
        return -1;
    }
    public static int Identity(int value)
    {
        var left = typeof(E).GetMethod(nameof(E.Read))!;
        var right = typeof(W).GetMethod(nameof(W.Read))!;
        var copy = left.CreateDelegate<Map>();
        var other = right.CreateDelegate<Map>();
        return copy.Method == left && other.Method == right && copy.Method != other.Method &&
               left.MetadataToken == right.MetadataToken ? copy(value) : -1;
    }
    public static int Inherited(int value) =>
        typeof(D).GetMethod(nameof(E.Fixed))!.CreateDelegate<Map>(new D())(value);
    public static void Main()
    {
        foreach (var name in new[] { nameof(Existing), nameof(Static), nameof(Instance),
                                     nameof(Virtual), nameof(Mismatch), nameof(WrongShape), nameof(Identity),
                                     nameof(Inherited) })
        {
            var map = typeof(ReaderApp).GetMethod(name)!.CreateDelegate<Map>();
            Console.Write("ReaderApp\t" + name);
            foreach (int x in new[] {0, 1, -1, int.MinValue, int.MaxValue})
                Console.Write("\t" + map(x));
            Console.WriteLine();
        }
    }
}
