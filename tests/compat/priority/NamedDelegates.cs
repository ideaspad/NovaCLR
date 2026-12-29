#nullable disable
using System;

public static class NamedDelegateCases
{
    private class Base
    {
        public int Total;
        public virtual int Apply(int x) => Total = unchecked(Total + x);
        public int Before(int x) => unchecked(x - Total);
        public static int Compute(int x) => unchecked(31 * x + 5);
    }

    private sealed class Target : Base
    {
        public override int Apply(int x) => Total = unchecked(Total - x);
        public int Apply(int x, int y) => unchecked(x + y);
        public static int ComputeText(string value) => value.Length;
        public static bool Odd(int value) => (value & 1) != 0;
        public static int Combine(int x, int y) => unchecked(17 * x - y);
    }

    public static int Instance(int x)
    {
        var first = new Target { Total = 17 };
        var second = new Target { Total = 23 };
        var one = (Func<int, int>)Delegate.CreateDelegate(typeof(Func<int, int>), first, "Apply");
        var two = (Func<int, int>)Delegate.CreateDelegate(typeof(Func<int, int>), second, "aPpLy", true);
        var inherited = (Func<int, int>)Delegate.CreateDelegate(typeof(Func<int, int>), first, "Before", false, false);
        return unchecked(one(x) * 13 + two(x) * 7 + inherited(x) + second.Total);
    }

    public static int Static(int x)
    {
        var one = (Func<int, int>)Delegate.CreateDelegate(typeof(Func<int, int>), typeof(Base), "Compute");
        var two = (Func<string, int>)Delegate.CreateDelegate(typeof(Func<string, int>), typeof(Target), "computetext", true);
        var predicate = (Predicate<int>)Delegate.CreateDelegate(typeof(Predicate<int>), typeof(Target), "Odd", false, true);
        return unchecked(one(x) + two("named") + (predicate(x) ? 37 : 19));
    }

    public static int Overloads(int x)
    {
        var target = new Target { Total = 41 };
        var first = (Func<int, int, int>)Delegate.CreateDelegate(typeof(Func<int, int, int>), target, "Apply");
        var second = (Func<int, int, int>)Delegate.CreateDelegate(typeof(Func<int, int, int>), typeof(Target), "Combine");
        return first(x, 2) ^ second(x, 3);
    }

    public static int DerivedReceiver(int x)
    {
        var source = new Base { Total = 99 };
        var bound = new Func<int, int>(source.Before);
        var open = (Func<Target, int, int>)Delegate.CreateDelegate(typeof(Func<Target, int, int>), bound.Method);
        var receiver = new Target { Total = 23 };
        var restricted = new Func<int, int, int>(receiver.Apply);
        var invalid = Delegate.CreateDelegate(typeof(Func<Base, int, int, int>), restricted.Method, false);
        return open(receiver, x) ^ (invalid == null ? 7 : 0);
    }

    public static int Mismatch(int x)
    {
        var target = new Target();
        int flags = 0;
        if (Delegate.CreateDelegate(typeof(Func<int, int>), target, "absent", true, false) == null) flags |= 1;
        if (Delegate.CreateDelegate(typeof(Func<int, int>), typeof(Target), "Odd", false, false) == null) flags |= 2;
        if (Delegate.CreateDelegate(typeof(Func<int, int>), typeof(Target), "Apply", false, false) == null) flags |= 4;
        try { Delegate.CreateDelegate(typeof(Func<int, int>), target, "apply", false); }
        catch (ArgumentException) { flags |= 8; }
        try { Delegate.CreateDelegate(typeof(Func<int, int>), typeof(Base), "compute"); }
        catch (ArgumentException) { flags |= 16; }
        try { Delegate.CreateDelegate(typeof(Func<int, int>), (object)null, "Apply", false, false); }
        catch (ArgumentNullException) { flags |= 32; }
        try { Delegate.CreateDelegate(typeof(Func<int, int>), typeof(Base), null, true, false); }
        catch (ArgumentNullException) { flags |= 64; }
        return x ^ flags;
    }
}
